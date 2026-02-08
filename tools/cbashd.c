/* cbashd - Cortex Bash Daemon
 * Terminal window for LLM bash commands
 *
 * Creates a window showing command history for a specific MCP server ID.
 * Listens on Unix socket for commands, executes them, displays output.
 *
 * Usage: cbashd --id=SERVER_ID
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/select.h>
#include <fcntl.h>
#include <errno.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>

#define WINDOW_WIDTH 700
#define WINDOW_HEIGHT 500
#define MAX_LINES 100
#define MAX_LINE_LEN 256
#define MAX_CMD_LEN 4096
#define MAX_OUTPUT_LEN 65536
#define SOCKET_PATH_FMT "/tmp/cbash-%s.sock"
#define PID_PATH_FMT "/tmp/cbash-%s.pid"

static Display *display;
static Window window;
static int screen;
static Visual *visual;
static int running = 1;
static int sock_fd = -1;

static char server_id[32] = "";
static char socket_path[128] = "";
static char pid_path[128] = "";

/* Line buffer for display */
typedef struct {
    char text[MAX_LINE_LEN];
    int is_command;  /* 1 = command (green), 0 = output (white) */
} Line;

static Line lines[MAX_LINES];
static int line_count = 0;
static int scroll_offset = 0;

/* Add a line to the display */
static void add_line(const char *text, int is_command) {
    if (line_count >= MAX_LINES) {
        /* Shift lines up */
        memmove(&lines[0], &lines[1], sizeof(Line) * (MAX_LINES - 1));
        line_count = MAX_LINES - 1;
    }

    strncpy(lines[line_count].text, text, MAX_LINE_LEN - 1);
    lines[line_count].text[MAX_LINE_LEN - 1] = '\0';
    lines[line_count].is_command = is_command;
    line_count++;

    /* Auto-scroll to bottom */
    int visible_lines = (WINDOW_HEIGHT - 40) / 16;
    if (line_count > visible_lines) {
        scroll_offset = line_count - visible_lines;
    }
}

/* Add multiple lines from text (split by newlines) */
static void add_text(const char *text, int is_command) {
    char buf[MAX_LINE_LEN];
    const char *p = text;

    while (*p) {
        const char *nl = strchr(p, '\n');
        int len;

        if (nl) {
            len = nl - p;
            if (len >= MAX_LINE_LEN) len = MAX_LINE_LEN - 1;
            strncpy(buf, p, len);
            buf[len] = '\0';
            add_line(buf, is_command);
            p = nl + 1;
        } else {
            add_line(p, is_command);
            break;
        }
    }
}

/* Draw the window */
static void draw(void) {
    cairo_surface_t *surface = cairo_xlib_surface_create(
        display, window, visual, WINDOW_WIDTH, WINDOW_HEIGHT
    );
    cairo_t *cr = cairo_create(surface);

    /* Background */
    cairo_set_source_rgb(cr, 0.05, 0.05, 0.05);
    cairo_paint(cr);

    /* Header bar */
    cairo_set_source_rgb(cr, 0.1, 0.1, 0.1);
    cairo_rectangle(cr, 0, 0, WINDOW_WIDTH, 30);
    cairo_fill(cr);

    /* Header text */
    cairo_set_source_rgb(cr, 0.6, 0.8, 0.6);
    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 12);

    char header[64];
    snprintf(header, sizeof(header), "Bash [%s]", server_id);
    cairo_move_to(cr, 10, 20);
    cairo_show_text(cr, header);

    /* Lines */
    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 12);

    int y = 50;
    int visible_lines = (WINDOW_HEIGHT - 40) / 16;

    for (int i = scroll_offset; i < line_count && i < scroll_offset + visible_lines; i++) {
        if (lines[i].is_command) {
            cairo_set_source_rgb(cr, 0.0, 1.0, 0.0);  /* Green for commands */
        } else {
            cairo_set_source_rgb(cr, 0.8, 0.8, 0.8);  /* White for output */
        }

        cairo_move_to(cr, 10, y);
        cairo_show_text(cr, lines[i].text);
        y += 16;
    }

    /* Scroll indicator */
    if (line_count > visible_lines) {
        cairo_set_source_rgb(cr, 0.3, 0.3, 0.3);
        int bar_height = (visible_lines * (WINDOW_HEIGHT - 40)) / line_count;
        int bar_y = 35 + (scroll_offset * (WINDOW_HEIGHT - 40)) / line_count;
        cairo_rectangle(cr, WINDOW_WIDTH - 8, bar_y, 5, bar_height);
        cairo_fill(cr);
    }

    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    XFlush(display);
}

/* Execute command and return output */
static char* execute_command(const char *cmd) {
    static char output[MAX_OUTPUT_LEN];
    output[0] = '\0';

    FILE *fp = popen(cmd, "r");
    if (!fp) {
        snprintf(output, sizeof(output), "Error: %s", strerror(errno));
        return output;
    }

    char buf[1024];
    int total = 0;

    /* Use position tracking instead of strcat for O(n) performance */
    while (fgets(buf, sizeof(buf), fp)) {
        int len = strlen(buf);
        /* Check if there's room for this chunk */
        if (total + len >= MAX_OUTPUT_LEN - 1) {
            len = MAX_OUTPUT_LEN - 1 - total;
            if (len <= 0) break;
        }
        memcpy(output + total, buf, len);
        total += len;
        output[total] = '\0';
    }

    pclose(fp);

    /* Remove trailing newline */
    if (total > 0 && output[total-1] == '\n') {
        output[total-1] = '\0';
    }

    return output;
}

/* Handle incoming command from socket */
static void handle_command(int client_fd) {
    char cmd[MAX_CMD_LEN];
    int n = read(client_fd, cmd, sizeof(cmd) - 1);

    if (n <= 0) {
        close(client_fd);
        return;
    }

    cmd[n] = '\0';

    /* Remove trailing newline */
    if (n > 0 && cmd[n-1] == '\n') cmd[n-1] = '\0';

    /* Display command */
    char cmd_display[MAX_LINE_LEN];
    snprintf(cmd_display, sizeof(cmd_display), "$ %s", cmd);
    add_line(cmd_display, 1);
    draw();

    /* Execute */
    char *output = execute_command(cmd);

    /* Display output */
    if (strlen(output) > 0) {
        add_text(output, 0);
    }
    add_line("", 0);  /* Empty line after output */
    draw();

    /* Send output back */
    write(client_fd, output, strlen(output));
    close(client_fd);
}

/* Setup socket */
static int setup_socket(void) {
    sock_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock_fd < 0) {
        perror("socket");
        return -1;
    }

    /* Remove old socket */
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

    /* Make non-blocking */
    int flags = fcntl(sock_fd, F_GETFL, 0);
    fcntl(sock_fd, F_SETFL, flags | O_NONBLOCK);

    return 0;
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
    if (sock_fd >= 0) {
        close(sock_fd);
        unlink(socket_path);
    }
    unlink(pid_path);
}

static void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

int main(int argc, char *argv[]) {
    /* Parse --id argument */
    for (int i = 1; i < argc; i++) {
        if (strncmp(argv[i], "--id=", 5) == 0) {
            strncpy(server_id, argv[i] + 5, sizeof(server_id) - 1);
        }
    }

    if (strlen(server_id) == 0) {
        fprintf(stderr, "Usage: cbashd --id=SERVER_ID\n");
        return 1;
    }

    /* Setup paths */
    snprintf(socket_path, sizeof(socket_path), SOCKET_PATH_FMT, server_id);
    snprintf(pid_path, sizeof(pid_path), PID_PATH_FMT, server_id);

    /* Setup signals */
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    /* Open display */
    display = XOpenDisplay(NULL);
    if (!display) {
        fprintf(stderr, "Cannot open display\n");
        return 1;
    }

    screen = DefaultScreen(display);
    visual = DefaultVisual(display, screen);
    Window root = RootWindow(display, screen);

    /* Create window */
    int screen_w = DisplayWidth(display, screen);
    int win_x = screen_w - WINDOW_WIDTH - 50;
    int win_y = 100;

    window = XCreateSimpleWindow(
        display, root,
        win_x, win_y,
        WINDOW_WIDTH, WINDOW_HEIGHT,
        0,
        BlackPixel(display, screen),
        0x0d0d0d
    );

    char title[64];
    snprintf(title, sizeof(title), "Bash [%s]", server_id);
    XStoreName(display, window, title);

    /* Set window class for identification */
    XClassHint *class_hint = XAllocClassHint();
    class_hint->res_name = server_id;
    class_hint->res_class = "CortexBash";
    XSetClassHint(display, window, class_hint);
    XFree(class_hint);

    XSelectInput(display, window, ExposureMask | KeyPressMask | ButtonPressMask);
    XMapWindow(display, window);

    /* Setup socket */
    if (setup_socket() < 0) {
        XDestroyWindow(display, window);
        XCloseDisplay(display);
        return 1;
    }

    /* Write PID file */
    write_pid();

    /* Initial message */
    char msg[128];
    snprintf(msg, sizeof(msg), "# Bash terminal for MCP server [%s]", server_id);
    add_line(msg, 0);
    add_line("# Waiting for commands...", 0);
    add_line("", 0);

    /* Get X11 connection fd */
    int x11_fd = ConnectionNumber(display);

    printf("cbashd started for server %s\n", server_id);
    printf("  Socket: %s\n", socket_path);
    printf("  PID: %d\n", getpid());

    /* Main loop */
    while (running) {
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(x11_fd, &read_fds);
        FD_SET(sock_fd, &read_fds);

        int max_fd = (x11_fd > sock_fd) ? x11_fd : sock_fd;

        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 100000;  /* 100ms */

        int ret = select(max_fd + 1, &read_fds, NULL, NULL, &tv);

        if (ret < 0) {
            if (errno == EINTR) continue;
            break;
        }

        /* Handle X11 events */
        while (XPending(display)) {
            XEvent ev;
            XNextEvent(display, &ev);

            switch (ev.type) {
                case Expose:
                    if (ev.xexpose.count == 0) draw();
                    break;
                case KeyPress: {
                    KeySym keysym;
                    XLookupString(&ev.xkey, NULL, 0, &keysym, NULL);
                    if (keysym == XK_Escape) {
                        running = 0;
                    } else if (keysym == XK_Page_Up) {
                        if (scroll_offset > 0) {
                            scroll_offset -= 5;
                            if (scroll_offset < 0) scroll_offset = 0;
                            draw();
                        }
                    } else if (keysym == XK_Page_Down) {
                        int visible = (WINDOW_HEIGHT - 40) / 16;
                        if (scroll_offset < line_count - visible) {
                            scroll_offset += 5;
                            draw();
                        }
                    }
                    break;
                }
            }
        }

        /* Handle socket connections */
        if (FD_ISSET(sock_fd, &read_fds)) {
            int client_fd = accept(sock_fd, NULL, NULL);
            if (client_fd >= 0) {
                handle_command(client_fd);
            }
        }
    }

    cleanup();
    XDestroyWindow(display, window);
    XCloseDisplay(display);

    printf("cbashd stopped\n");
    return 0;
}
