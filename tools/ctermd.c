/* ctermd - Cortex Shared Terminal Daemon
 * PTY-based terminal that LLM and user can share
 *
 * Creates a window with a pseudo-terminal where:
 * - User can type normally
 * - LLM can read screen content via socket
 * - LLM can send input via socket
 *
 * Usage: ctermd --id=ID [--cmd=COMMAND] [--cols=80] [--rows=24]
 *
 * Socket commands:
 *   READ\n           - Returns screen buffer content
 *   WRITE:text\n     - Sends text to PTY
 *   RESIZE:cols,rows - Resize terminal
 *   CLOSE\n          - Close terminal
 */

#define _XOPEN_SOURCE 600
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <fcntl.h>
#include <errno.h>
#include <pty.h>
#include <utmp.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>

#define DEFAULT_COLS 100
#define DEFAULT_ROWS 30
#define MAX_COLS 256
#define MAX_ROWS 128
#define CHAR_WIDTH 8
#define CHAR_HEIGHT 16
#define TITLEBAR_HEIGHT 25
#define SOCKET_PATH_FMT "/tmp/cterm-%s.sock"
#define PID_PATH_FMT "/tmp/cterm-%s.pid"

/* Terminal state */
static int cols = DEFAULT_COLS;
static int rows = DEFAULT_ROWS;
static char **screen;           /* Screen buffer [rows][cols+1] */
static int cursor_x = 0;
static int cursor_y = 0;
static int saved_cursor_x = 0;
static int saved_cursor_y = 0;

/* PTY */
static int pty_master = -1;
static pid_t child_pid = -1;

/* X11 */
static Display *display;
static Window window;
static int x11_screen;
static Visual *visual;
static int running = 1;

/* IPC */
static int sock_fd = -1;
static char server_id[32] = "";
static char socket_path[128] = "";
static char pid_path[128] = "";
static char command[256] = "/bin/bash";

/* Colors */
static double fg_r = 0.8, fg_g = 0.8, fg_b = 0.8;
static double bg_r = 0.05, bg_g = 0.05, bg_b = 0.05;

/* ANSI color palette */
static double ansi_colors[16][3] = {
    {0.0, 0.0, 0.0},       /* 0: black */
    {0.8, 0.0, 0.0},       /* 1: red */
    {0.0, 0.8, 0.0},       /* 2: green */
    {0.8, 0.8, 0.0},       /* 3: yellow */
    {0.0, 0.0, 0.8},       /* 4: blue */
    {0.8, 0.0, 0.8},       /* 5: magenta */
    {0.0, 0.8, 0.8},       /* 6: cyan */
    {0.8, 0.8, 0.8},       /* 7: white */
    {0.4, 0.4, 0.4},       /* 8: bright black */
    {1.0, 0.0, 0.0},       /* 9: bright red */
    {0.0, 1.0, 0.0},       /* 10: bright green */
    {1.0, 1.0, 0.0},       /* 11: bright yellow */
    {0.0, 0.0, 1.0},       /* 12: bright blue */
    {1.0, 0.0, 1.0},       /* 13: bright magenta */
    {0.0, 1.0, 1.0},       /* 14: bright cyan */
    {1.0, 1.0, 1.0},       /* 15: bright white */
};

/* Allocate screen buffer - returns 0 on success, -1 on failure */
static int alloc_screen(void) {
    screen = malloc(rows * sizeof(char*));
    if (!screen) {
        fprintf(stderr, "Failed to allocate screen buffer\n");
        return -1;
    }

    for (int i = 0; i < rows; i++) {
        screen[i] = malloc(cols + 1);
        if (!screen[i]) {
            fprintf(stderr, "Failed to allocate screen row %d\n", i);
            /* Free already allocated rows */
            for (int j = 0; j < i; j++) {
                free(screen[j]);
            }
            free(screen);
            screen = NULL;
            return -1;
        }
        memset(screen[i], ' ', cols);
        screen[i][cols] = '\0';
    }
    return 0;
}

/* Free screen buffer */
static void free_screen(void) {
    if (screen) {
        for (int i = 0; i < rows; i++) {
            free(screen[i]);
        }
        free(screen);
        screen = NULL;
    }
}

/* Clear screen */
static void clear_screen(void) {
    for (int i = 0; i < rows; i++) {
        memset(screen[i], ' ', cols);
    }
    cursor_x = 0;
    cursor_y = 0;
}

/* Clear line from cursor to end */
static void clear_to_eol(void) {
    for (int i = cursor_x; i < cols; i++) {
        screen[cursor_y][i] = ' ';
    }
}

/* Clear line from start to cursor */
static void clear_to_bol(void) {
    for (int i = 0; i <= cursor_x && i < cols; i++) {
        screen[cursor_y][i] = ' ';
    }
}

/* Clear entire line */
static void clear_line(void) {
    memset(screen[cursor_y], ' ', cols);
}

/* Scroll screen up by one line */
static void scroll_up(void) {
    char *tmp = screen[0];
    for (int i = 0; i < rows - 1; i++) {
        screen[i] = screen[i + 1];
    }
    screen[rows - 1] = tmp;
    memset(screen[rows - 1], ' ', cols);
}

/* Scroll screen down by one line */
static void scroll_down(void) {
    char *tmp = screen[rows - 1];
    for (int i = rows - 1; i > 0; i--) {
        screen[i] = screen[i - 1];
    }
    screen[0] = tmp;
    memset(screen[0], ' ', cols);
}

/* Insert lines at cursor position */
static void insert_lines(int n) {
    for (int i = 0; i < n && cursor_y + i < rows; i++) {
        scroll_down();
    }
}

/* Delete lines at cursor position */
static void delete_lines(int n) {
    for (int i = 0; i < n && cursor_y < rows; i++) {
        scroll_up();
    }
}

/* Move cursor with bounds checking */
static void move_cursor(int x, int y) {
    cursor_x = x;
    cursor_y = y;
    if (cursor_x < 0) cursor_x = 0;
    if (cursor_x >= cols) cursor_x = cols - 1;
    if (cursor_y < 0) cursor_y = 0;
    if (cursor_y >= rows) cursor_y = rows - 1;
}

/* Put character at cursor, advance cursor */
static void put_char(char c) {
    if (cursor_x >= 0 && cursor_x < cols && cursor_y >= 0 && cursor_y < rows) {
        screen[cursor_y][cursor_x] = c;
    }
    cursor_x++;
    if (cursor_x >= cols) {
        cursor_x = 0;
        cursor_y++;
        if (cursor_y >= rows) {
            scroll_up();
            cursor_y = rows - 1;
        }
    }
}

/* ANSI escape sequence parser state */
static enum { STATE_NORMAL, STATE_ESC, STATE_CSI, STATE_OSC } parse_state = STATE_NORMAL;
static char csi_buf[64];
static int csi_len = 0;

/* Parse CSI parameters (e.g., "1;2;3" -> array of ints) */
static int parse_csi_params(const char *buf, int *params, int max_params) {
    int count = 0;
    const char *p = buf;

    while (*p && count < max_params) {
        if (*p >= '0' && *p <= '9') {
            params[count] = atoi(p);
            count++;
            while (*p >= '0' && *p <= '9') p++;
        }
        if (*p == ';') p++;
        else break;
    }
    return count;
}

/* Handle CSI sequence */
static void handle_csi(char cmd) {
    int params[16] = {0};
    int nparams = parse_csi_params(csi_buf, params, 16);

    switch (cmd) {
        case 'A': /* Cursor up */
            move_cursor(cursor_x, cursor_y - (nparams > 0 ? params[0] : 1));
            break;
        case 'B': /* Cursor down */
            move_cursor(cursor_x, cursor_y + (nparams > 0 ? params[0] : 1));
            break;
        case 'C': /* Cursor forward */
            move_cursor(cursor_x + (nparams > 0 ? params[0] : 1), cursor_y);
            break;
        case 'D': /* Cursor back */
            move_cursor(cursor_x - (nparams > 0 ? params[0] : 1), cursor_y);
            break;
        case 'E': /* Cursor next line */
            move_cursor(0, cursor_y + (nparams > 0 ? params[0] : 1));
            break;
        case 'F': /* Cursor previous line */
            move_cursor(0, cursor_y - (nparams > 0 ? params[0] : 1));
            break;
        case 'G': /* Cursor horizontal absolute */
            move_cursor((nparams > 0 ? params[0] : 1) - 1, cursor_y);
            break;
        case 'H': /* Cursor position */
        case 'f':
            move_cursor(
                (nparams > 1 ? params[1] : 1) - 1,
                (nparams > 0 ? params[0] : 1) - 1
            );
            break;
        case 'J': /* Erase in display */
            if (nparams == 0 || params[0] == 0) {
                /* Clear from cursor to end of screen */
                clear_to_eol();
                for (int i = cursor_y + 1; i < rows; i++) {
                    memset(screen[i], ' ', cols);
                }
            } else if (params[0] == 1) {
                /* Clear from start to cursor */
                for (int i = 0; i < cursor_y; i++) {
                    memset(screen[i], ' ', cols);
                }
                clear_to_bol();
            } else if (params[0] == 2 || params[0] == 3) {
                /* Clear entire screen */
                clear_screen();
            }
            break;
        case 'K': /* Erase in line */
            if (nparams == 0 || params[0] == 0) {
                clear_to_eol();
            } else if (params[0] == 1) {
                clear_to_bol();
            } else if (params[0] == 2) {
                clear_line();
            }
            break;
        case 'L': /* Insert lines */
            insert_lines(nparams > 0 ? params[0] : 1);
            break;
        case 'M': /* Delete lines */
            delete_lines(nparams > 0 ? params[0] : 1);
            break;
        case 'P': /* Delete characters */
            {
                int n = nparams > 0 ? params[0] : 1;
                for (int i = cursor_x; i < cols - n; i++) {
                    screen[cursor_y][i] = screen[cursor_y][i + n];
                }
                for (int i = cols - n; i < cols; i++) {
                    screen[cursor_y][i] = ' ';
                }
            }
            break;
        case '@': /* Insert characters */
            {
                int n = nparams > 0 ? params[0] : 1;
                for (int i = cols - 1; i >= cursor_x + n; i--) {
                    screen[cursor_y][i] = screen[cursor_y][i - n];
                }
                for (int i = cursor_x; i < cursor_x + n && i < cols; i++) {
                    screen[cursor_y][i] = ' ';
                }
            }
            break;
        case 'm': /* SGR - Select Graphic Rendition (colors) */
            /* For now, just ignore colors but don't break */
            break;
        case 's': /* Save cursor position */
            saved_cursor_x = cursor_x;
            saved_cursor_y = cursor_y;
            break;
        case 'u': /* Restore cursor position */
            cursor_x = saved_cursor_x;
            cursor_y = saved_cursor_y;
            break;
        case 'r': /* Set scrolling region - ignore for now */
            break;
        case 'h': /* Set mode */
        case 'l': /* Reset mode */
            /* Ignore mode changes for now */
            break;
        case 'c': /* Device attributes - respond with basic VT100 */
            {
                const char *response = "\033[?1;0c";
                write(pty_master, response, strlen(response));
            }
            break;
        case 'n': /* Device status report */
            if (params[0] == 6) {
                /* Report cursor position */
                char response[32];
                snprintf(response, sizeof(response), "\033[%d;%dR", cursor_y + 1, cursor_x + 1);
                write(pty_master, response, strlen(response));
            }
            break;
        default:
            /* Unknown CSI sequence */
            break;
    }
}

/* Process one byte from PTY */
static void process_byte(unsigned char c) {
    switch (parse_state) {
        case STATE_NORMAL:
            if (c == '\033') {
                parse_state = STATE_ESC;
            } else if (c == '\n') {
                cursor_y++;
                if (cursor_y >= rows) {
                    scroll_up();
                    cursor_y = rows - 1;
                }
            } else if (c == '\r') {
                cursor_x = 0;
            } else if (c == '\b') {
                if (cursor_x > 0) cursor_x--;
            } else if (c == '\t') {
                cursor_x = (cursor_x + 8) & ~7;
                if (cursor_x >= cols) cursor_x = cols - 1;
            } else if (c == '\007') {
                /* Bell - ignore */
            } else if (c >= 32 && c < 127) {
                put_char(c);
            } else if (c >= 128) {
                /* UTF-8 - just display as-is for now */
                put_char(c);
            }
            break;

        case STATE_ESC:
            if (c == '[') {
                parse_state = STATE_CSI;
                csi_len = 0;
                csi_buf[0] = '\0';
            } else if (c == ']') {
                parse_state = STATE_OSC;
            } else if (c == 'c') {
                /* Reset terminal */
                clear_screen();
                parse_state = STATE_NORMAL;
            } else if (c == 'D') {
                /* Index - move cursor down, scroll if needed */
                cursor_y++;
                if (cursor_y >= rows) {
                    scroll_up();
                    cursor_y = rows - 1;
                }
                parse_state = STATE_NORMAL;
            } else if (c == 'M') {
                /* Reverse index - move cursor up, scroll if needed */
                cursor_y--;
                if (cursor_y < 0) {
                    scroll_down();
                    cursor_y = 0;
                }
                parse_state = STATE_NORMAL;
            } else if (c == '7') {
                /* Save cursor */
                saved_cursor_x = cursor_x;
                saved_cursor_y = cursor_y;
                parse_state = STATE_NORMAL;
            } else if (c == '8') {
                /* Restore cursor */
                cursor_x = saved_cursor_x;
                cursor_y = saved_cursor_y;
                parse_state = STATE_NORMAL;
            } else {
                parse_state = STATE_NORMAL;
            }
            break;

        case STATE_CSI:
            if (c >= 0x40 && c <= 0x7E) {
                /* Final byte */
                handle_csi(c);
                parse_state = STATE_NORMAL;
            } else if (csi_len < (int)sizeof(csi_buf) - 1) {
                csi_buf[csi_len++] = c;
                csi_buf[csi_len] = '\0';
            }
            break;

        case STATE_OSC:
            /* Operating System Command - ignore until BEL or ST */
            if (c == '\007' || c == '\\') {
                parse_state = STATE_NORMAL;
            }
            break;
    }
}

/* Draw terminal window */
static void draw(void) {
    int win_width = cols * CHAR_WIDTH;
    int win_height = rows * CHAR_HEIGHT + TITLEBAR_HEIGHT;

    cairo_surface_t *surface = cairo_xlib_surface_create(
        display, window, visual, win_width, win_height
    );
    cairo_t *cr = cairo_create(surface);

    /* Background */
    cairo_set_source_rgb(cr, bg_r, bg_g, bg_b);
    cairo_paint(cr);

    /* Titlebar */
    cairo_set_source_rgb(cr, 0.15, 0.15, 0.15);
    cairo_rectangle(cr, 0, 0, win_width, TITLEBAR_HEIGHT);
    cairo_fill(cr);

    /* Title text */
    cairo_set_source_rgb(cr, 0.6, 0.9, 0.6);
    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 12);

    char title[128];
    snprintf(title, sizeof(title), "Terminal [%s] - %s", server_id, command);
    cairo_move_to(cr, 8, 17);
    cairo_show_text(cr, title);

    /* Terminal content */
    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 13);

    for (int y = 0; y < rows; y++) {
        cairo_set_source_rgb(cr, fg_r, fg_g, fg_b);
        cairo_move_to(cr, 2, TITLEBAR_HEIGHT + (y + 1) * CHAR_HEIGHT - 3);

        /* Draw line, replacing nulls with spaces */
        char line[MAX_COLS + 1];
        strncpy(line, screen[y], cols);
        line[cols] = '\0';
        cairo_show_text(cr, line);
    }

    /* Cursor */
    cairo_set_source_rgb(cr, 0.0, 1.0, 0.0);
    cairo_rectangle(cr,
        cursor_x * CHAR_WIDTH + 2,
        TITLEBAR_HEIGHT + cursor_y * CHAR_HEIGHT,
        CHAR_WIDTH, CHAR_HEIGHT);
    cairo_fill(cr);

    /* Draw character under cursor in inverse */
    if (cursor_y < rows && cursor_x < cols) {
        char ch[2] = {screen[cursor_y][cursor_x], '\0'};
        cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
        cairo_move_to(cr, cursor_x * CHAR_WIDTH + 2,
                      TITLEBAR_HEIGHT + (cursor_y + 1) * CHAR_HEIGHT - 3);
        cairo_show_text(cr, ch);
    }

    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    XFlush(display);
}

/* Setup PTY and fork child process */
static int setup_pty(void) {
    struct winsize ws;
    ws.ws_col = cols;
    ws.ws_row = rows;
    ws.ws_xpixel = cols * CHAR_WIDTH;
    ws.ws_ypixel = rows * CHAR_HEIGHT;

    child_pid = forkpty(&pty_master, NULL, NULL, &ws);

    if (child_pid < 0) {
        perror("forkpty");
        return -1;
    }

    if (child_pid == 0) {
        /* Child process */
        setenv("TERM", "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);

        /* Execute command */
        execlp("/bin/sh", "sh", "-c", command, NULL);
        perror("exec");
        exit(1);
    }

    /* Parent - set non-blocking */
    int flags = fcntl(pty_master, F_GETFL, 0);
    fcntl(pty_master, F_SETFL, flags | O_NONBLOCK);

    return 0;
}

/* Setup Unix socket for IPC */
static int setup_socket(void) {
    sock_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock_fd < 0) {
        perror("socket");
        return -1;
    }

    unlink(socket_path);

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, socket_path, sizeof(addr.sun_path) - 1);

    if (bind(sock_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(sock_fd);
        return -1;
    }

    if (listen(sock_fd, 5) < 0) {
        perror("listen");
        close(sock_fd);
        return -1;
    }

    int flags = fcntl(sock_fd, F_GETFL, 0);
    fcntl(sock_fd, F_SETFL, flags | O_NONBLOCK);

    return 0;
}

/* Handle IPC command from client */
static void handle_client(int client_fd) {
    char buf[4096];
    int n = read(client_fd, buf, sizeof(buf) - 1);

    if (n <= 0) {
        close(client_fd);
        return;
    }

    buf[n] = '\0';

    /* Remove trailing newline */
    if (n > 0 && buf[n-1] == '\n') buf[--n] = '\0';

    if (strcmp(buf, "READ") == 0) {
        /* Return screen buffer */
        char response[MAX_ROWS * (MAX_COLS + 2) + 64];
        char *p = response;

        /* First line: dimensions */
        p += sprintf(p, "SIZE:%d,%d\n", cols, rows);

        /* Screen content */
        for (int y = 0; y < rows; y++) {
            memcpy(p, screen[y], cols);
            p += cols;
            *p++ = '\n';
        }
        *p = '\0';

        write(client_fd, response, p - response);
    }
    else if (strncmp(buf, "WRITE:", 6) == 0) {
        /* Send input to PTY */
        char *input = buf + 6;

        /* Unescape special sequences */
        char decoded[4096];
        char *out = decoded;
        char *in = input;

        while (*in) {
            if (*in == '\\' && *(in+1)) {
                in++;
                switch (*in) {
                    case 'n': *out++ = '\n'; break;
                    case 'r': *out++ = '\r'; break;
                    case 't': *out++ = '\t'; break;
                    case 'e': *out++ = '\033'; break;
                    case '\\': *out++ = '\\'; break;
                    default: *out++ = *in; break;
                }
                in++;
            } else {
                *out++ = *in++;
            }
        }
        *out = '\0';

        write(pty_master, decoded, out - decoded);
        write(client_fd, "OK\n", 3);
    }
    else if (strncmp(buf, "RESIZE:", 7) == 0) {
        /* Resize terminal */
        int new_cols, new_rows;
        if (sscanf(buf + 7, "%d,%d", &new_cols, &new_rows) == 2) {
            if (new_cols > 0 && new_cols <= MAX_COLS &&
                new_rows > 0 && new_rows <= MAX_ROWS) {
                /* TODO: Implement proper resize */
                write(client_fd, "OK\n", 3);
            } else {
                write(client_fd, "ERR:invalid size\n", 17);
            }
        } else {
            write(client_fd, "ERR:parse error\n", 16);
        }
    }
    else if (strcmp(buf, "CLOSE") == 0) {
        write(client_fd, "OK\n", 3);
        running = 0;
    }
    else if (strcmp(buf, "CURSOR") == 0) {
        /* Return cursor position */
        char response[32];
        snprintf(response, sizeof(response), "CURSOR:%d,%d\n", cursor_x, cursor_y);
        write(client_fd, response, strlen(response));
    }
    else {
        write(client_fd, "ERR:unknown command\n", 20);
    }

    close(client_fd);
}

/* Handle X11 key press */
static void handle_key(XKeyEvent *ev) {
    char buf[32];
    KeySym keysym;
    int len = XLookupString(ev, buf, sizeof(buf), &keysym, NULL);

    /* Handle special keys */
    switch (keysym) {
        case XK_Return:
            write(pty_master, "\r", 1);
            return;
        case XK_BackSpace:
            write(pty_master, "\177", 1);
            return;
        case XK_Tab:
            write(pty_master, "\t", 1);
            return;
        case XK_Escape:
            write(pty_master, "\033", 1);
            return;
        case XK_Up:
            write(pty_master, "\033[A", 3);
            return;
        case XK_Down:
            write(pty_master, "\033[B", 3);
            return;
        case XK_Right:
            write(pty_master, "\033[C", 3);
            return;
        case XK_Left:
            write(pty_master, "\033[D", 3);
            return;
        case XK_Home:
            write(pty_master, "\033[H", 3);
            return;
        case XK_End:
            write(pty_master, "\033[F", 3);
            return;
        case XK_Page_Up:
            write(pty_master, "\033[5~", 4);
            return;
        case XK_Page_Down:
            write(pty_master, "\033[6~", 4);
            return;
        case XK_Insert:
            write(pty_master, "\033[2~", 4);
            return;
        case XK_Delete:
            write(pty_master, "\033[3~", 4);
            return;
        case XK_F1: write(pty_master, "\033OP", 3); return;
        case XK_F2: write(pty_master, "\033OQ", 3); return;
        case XK_F3: write(pty_master, "\033OR", 3); return;
        case XK_F4: write(pty_master, "\033OS", 3); return;
        case XK_F5: write(pty_master, "\033[15~", 5); return;
        case XK_F6: write(pty_master, "\033[17~", 5); return;
        case XK_F7: write(pty_master, "\033[18~", 5); return;
        case XK_F8: write(pty_master, "\033[19~", 5); return;
        case XK_F9: write(pty_master, "\033[20~", 5); return;
        case XK_F10: write(pty_master, "\033[21~", 5); return;
        case XK_F11: write(pty_master, "\033[23~", 5); return;
        case XK_F12: write(pty_master, "\033[24~", 5); return;
    }

    /* Handle Ctrl+key */
    if (ev->state & ControlMask && len == 1) {
        if (buf[0] >= 'a' && buf[0] <= 'z') {
            char ctrl = buf[0] - 'a' + 1;
            write(pty_master, &ctrl, 1);
            return;
        }
        if (buf[0] >= 'A' && buf[0] <= 'Z') {
            char ctrl = buf[0] - 'A' + 1;
            write(pty_master, &ctrl, 1);
            return;
        }
    }

    /* Regular characters */
    if (len > 0) {
        write(pty_master, buf, len);
    }
}

/* Write PID file */
static void write_pid(void) {
    FILE *f = fopen(pid_path, "w");
    if (f) {
        fprintf(f, "%d", getpid());
        fclose(f);
    }
}

/* Cleanup */
static void cleanup(void) {
    if (child_pid > 0) {
        kill(child_pid, SIGTERM);
        waitpid(child_pid, NULL, WNOHANG);
    }
    if (pty_master >= 0) close(pty_master);
    if (sock_fd >= 0) {
        close(sock_fd);
        unlink(socket_path);
    }
    unlink(pid_path);
    free_screen();
}

static void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

static void child_handler(int sig) {
    (void)sig;
    int status;
    if (waitpid(child_pid, &status, WNOHANG) > 0) {
        running = 0;
    }
}

int main(int argc, char *argv[]) {
    /* Parse arguments */
    for (int i = 1; i < argc; i++) {
        if (strncmp(argv[i], "--id=", 5) == 0) {
            strncpy(server_id, argv[i] + 5, sizeof(server_id) - 1);
        } else if (strncmp(argv[i], "--cmd=", 6) == 0) {
            strncpy(command, argv[i] + 6, sizeof(command) - 1);
        } else if (strncmp(argv[i], "--cols=", 7) == 0) {
            cols = atoi(argv[i] + 7);
            if (cols < 10) cols = 10;
            if (cols > MAX_COLS) cols = MAX_COLS;
        } else if (strncmp(argv[i], "--rows=", 7) == 0) {
            rows = atoi(argv[i] + 7);
            if (rows < 5) rows = 5;
            if (rows > MAX_ROWS) rows = MAX_ROWS;
        }
    }

    if (strlen(server_id) == 0) {
        fprintf(stderr, "Usage: ctermd --id=ID [--cmd=COMMAND] [--cols=N] [--rows=N]\n");
        return 1;
    }

    /* Setup paths */
    snprintf(socket_path, sizeof(socket_path), SOCKET_PATH_FMT, server_id);
    snprintf(pid_path, sizeof(pid_path), PID_PATH_FMT, server_id);

    /* Setup signals */
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    signal(SIGCHLD, child_handler);

    /* Allocate screen buffer */
    if (alloc_screen() < 0) {
        return 1;
    }
    clear_screen();

    /* Open display */
    display = XOpenDisplay(NULL);
    if (!display) {
        fprintf(stderr, "Cannot open display\n");
        free_screen();
        return 1;
    }

    x11_screen = DefaultScreen(display);
    visual = DefaultVisual(display, x11_screen);
    Window root = RootWindow(display, x11_screen);

    /* Calculate window size */
    int win_width = cols * CHAR_WIDTH;
    int win_height = rows * CHAR_HEIGHT + TITLEBAR_HEIGHT;

    /* Position window */
    int screen_w = DisplayWidth(display, x11_screen);
    int win_x = screen_w - win_width - 50;
    int win_y = 150;

    /* Create window */
    window = XCreateSimpleWindow(
        display, root,
        win_x, win_y,
        win_width, win_height,
        0,
        BlackPixel(display, x11_screen),
        0x0d0d0d
    );

    char title[128];
    snprintf(title, sizeof(title), "Terminal [%s]", server_id);
    XStoreName(display, window, title);

    /* Set window class */
    XClassHint *class_hint = XAllocClassHint();
    class_hint->res_name = server_id;
    class_hint->res_class = "CortexTerm";
    XSetClassHint(display, window, class_hint);
    XFree(class_hint);

    XSelectInput(display, window, ExposureMask | KeyPressMask | StructureNotifyMask);
    XMapWindow(display, window);

    /* Setup PTY */
    if (setup_pty() < 0) {
        XDestroyWindow(display, window);
        XCloseDisplay(display);
        free_screen();
        return 1;
    }

    /* Setup socket */
    if (setup_socket() < 0) {
        cleanup();
        XDestroyWindow(display, window);
        XCloseDisplay(display);
        return 1;
    }

    /* Write PID file */
    write_pid();

    printf("ctermd started\n");
    printf("  ID: %s\n", server_id);
    printf("  Command: %s\n", command);
    printf("  Size: %dx%d\n", cols, rows);
    printf("  Socket: %s\n", socket_path);
    printf("  PID: %d\n", getpid());

    int x11_fd = ConnectionNumber(display);

    /* Main loop */
    while (running) {
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(x11_fd, &read_fds);
        FD_SET(pty_master, &read_fds);
        FD_SET(sock_fd, &read_fds);

        int max_fd = x11_fd;
        if (pty_master > max_fd) max_fd = pty_master;
        if (sock_fd > max_fd) max_fd = sock_fd;

        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 50000; /* 50ms */

        int ret = select(max_fd + 1, &read_fds, NULL, NULL, &tv);

        if (ret < 0) {
            if (errno == EINTR) continue;
            break;
        }

        /* Read from PTY */
        if (FD_ISSET(pty_master, &read_fds)) {
            unsigned char buf[4096];
            int n = read(pty_master, buf, sizeof(buf));
            if (n > 0) {
                for (int i = 0; i < n; i++) {
                    process_byte(buf[i]);
                }
                draw();
            } else if (n < 0 && errno != EAGAIN) {
                running = 0;
            }
        }

        /* Handle X11 events */
        while (XPending(display)) {
            XEvent ev;
            XNextEvent(display, &ev);

            switch (ev.type) {
                case Expose:
                    if (ev.xexpose.count == 0) draw();
                    break;
                case KeyPress:
                    handle_key(&ev.xkey);
                    break;
                case DestroyNotify:
                    running = 0;
                    break;
            }
        }

        /* Handle socket connections */
        if (FD_ISSET(sock_fd, &read_fds)) {
            int client_fd = accept(sock_fd, NULL, NULL);
            if (client_fd >= 0) {
                handle_client(client_fd);
            }
        }
    }

    cleanup();
    XDestroyWindow(display, window);
    XCloseDisplay(display);

    printf("ctermd stopped\n");
    return 0;
}
