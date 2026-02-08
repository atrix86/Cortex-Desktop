/* cmcp - Cortex MCP Control
 * Control panel for multiple MCP daemon instances
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>

#define WINDOW_WIDTH 350
#define WINDOW_HEIGHT 280
#define SERVERS_DIR "/tmp/cmcpd-servers"
#define DAEMON_PATH "/home/cortex/Cortex-Desktop/tools/cmcpd"
#define MAX_SERVERS 10

static Display *display;
static Window window;
static int screen;
static Visual *visual;
static int running = 1;

/* Server info */
typedef struct {
    int port;
    int pid;
    char id[16];
    int active;
    int auth;  /* 1 if authentication required */
} ServerInfo;

static ServerInfo servers[MAX_SERVERS];
static int server_count = 0;
static int selected_server = -1;

/* Port input */
static char port_input[8] = "8081";

/* Secret input */
static char secret_input[32] = "";
static int input_focus = 0;  /* 0 = port, 1 = secret */

/* Button areas */
static struct { int x, y, w, h; } btn_start = {20, 210, 70, 35};
static struct { int x, y, w, h; } btn_stop = {100, 210, 90, 35};
static struct { int x, y, w, h; } btn_close = {260, 210, 70, 35};

/* Scan for active servers */
static void scan_servers(void) {
    server_count = 0;
    memset(servers, 0, sizeof(servers));

    DIR *dir = opendir(SERVERS_DIR);
    if (!dir) return;

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && server_count < MAX_SERVERS) {
        if (entry->d_name[0] == '.') continue;

        char path[256];
        snprintf(path, sizeof(path), "%s/%s", SERVERS_DIR, entry->d_name);

        FILE *f = fopen(path, "r");
        if (!f) continue;

        char buf[256];
        if (fgets(buf, sizeof(buf), f)) {
            /* Parse JSON: {"id":"xxx","port":8081,"pid":1234} */
            ServerInfo *s = &servers[server_count];

            char *id_start = strstr(buf, "\"id\":\"");
            if (id_start) {
                id_start += 6;
                char *id_end = strchr(id_start, '"');
                if (id_end) {
                    int len = id_end - id_start;
                    if (len > 15) len = 15;
                    strncpy(s->id, id_start, len);
                }
            }

            char *port_start = strstr(buf, "\"port\":");
            if (port_start) {
                s->port = atoi(port_start + 7);
            }

            char *pid_start = strstr(buf, "\"pid\":");
            if (pid_start) {
                s->pid = atoi(pid_start + 6);
            }

            char *auth_start = strstr(buf, "\"auth\":");
            if (auth_start) {
                s->auth = (strncmp(auth_start + 7, "true", 4) == 0) ? 1 : 0;
            }

            /* Check if process is still running */
            if (s->pid > 0 && kill(s->pid, 0) == 0) {
                s->active = 1;
                server_count++;
            } else {
                /* Clean up stale file */
                fclose(f);
                unlink(path);
                continue;
            }
        }
        fclose(f);
    }
    closedir(dir);
}

/* Start new daemon */
static void start_daemon(int port, const char *secret) {
    /* Check if port already in use */
    for (int i = 0; i < server_count; i++) {
        if (servers[i].port == port && servers[i].active) {
            return;  /* Already running */
        }
    }

    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        freopen("/tmp/cmcpd.log", "a", stdout);
        freopen("/tmp/cmcpd.log", "a", stderr);

        char port_str[16];
        snprintf(port_str, sizeof(port_str), "%d", port);

        if (secret && strlen(secret) > 0) {
            char secret_arg[64];
            snprintf(secret_arg, sizeof(secret_arg), "--secret=%s", secret);
            execlp("python3", "python3", DAEMON_PATH, "--port", port_str, secret_arg, NULL);
        } else {
            execlp("python3", "python3", DAEMON_PATH, "--port", port_str, NULL);
        }
        perror("exec failed");
        exit(1);
    }

    usleep(500000);
    scan_servers();
}

/* Send HTTP GET request to server */
static int http_get(int port, const char *path) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = inet_addr("127.0.0.1");

    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        close(sock);
        return -1;
    }

    char request[256];
    snprintf(request, sizeof(request),
        "GET %s HTTP/1.0\r\n"
        "Host: 127.0.0.1:%d\r\n"
        "Connection: close\r\n\r\n",
        path, port);

    write(sock, request, strlen(request));

    /* Read response (just drain it) */
    char buf[512];
    while (read(sock, buf, sizeof(buf)) > 0);

    close(sock);
    return 0;
}

/* Stop daemon via /exit endpoint */
static void stop_daemon(int index) {
    if (index < 0 || index >= server_count) return;
    if (!servers[index].active) return;

    /* Try graceful shutdown via HTTP /exit */
    if (http_get(servers[index].port, "/exit") < 0) {
        /* Fallback to SIGTERM if HTTP fails */
        kill(servers[index].pid, SIGTERM);
    }

    usleep(500000);  /* Wait for shutdown */
    scan_servers();
    selected_server = -1;
}

/* Draw UI */
static void draw(void) {
    cairo_surface_t *surface = cairo_xlib_surface_create(
        display, window, visual, WINDOW_WIDTH, WINDOW_HEIGHT
    );
    cairo_t *cr = cairo_create(surface);

    /* Background */
    cairo_set_source_rgb(cr, 0.12, 0.12, 0.12);
    cairo_paint(cr);

    /* Title */
    cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 14);
    cairo_move_to(cr, 20, 25);
    cairo_show_text(cr, "MCP Servers");

    /* Server list header */
    cairo_set_font_size(cr, 10);
    cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
    cairo_move_to(cr, 20, 50);
    cairo_show_text(cr, "PORT");
    cairo_move_to(cr, 80, 50);
    cairo_show_text(cr, "ID");
    cairo_move_to(cr, 160, 50);
    cairo_show_text(cr, "PID");
    cairo_move_to(cr, 220, 50);
    cairo_show_text(cr, "AUTH");
    cairo_move_to(cr, 270, 50);
    cairo_show_text(cr, "STATUS");

    /* Server list */
    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11);

    int y = 70;
    for (int i = 0; i < server_count && i < 5; i++) {
        /* Selection highlight */
        if (i == selected_server) {
            cairo_set_source_rgb(cr, 0.2, 0.3, 0.4);
            cairo_rectangle(cr, 15, y - 12, WINDOW_WIDTH - 30, 18);
            cairo_fill(cr);
        }

        cairo_set_source_rgb(cr, 0.8, 0.8, 0.8);

        char buf[32];
        snprintf(buf, sizeof(buf), "%d", servers[i].port);
        cairo_move_to(cr, 20, y);
        cairo_show_text(cr, buf);

        cairo_move_to(cr, 80, y);
        cairo_show_text(cr, servers[i].id);

        snprintf(buf, sizeof(buf), "%d", servers[i].pid);
        cairo_move_to(cr, 160, y);
        cairo_show_text(cr, buf);

        /* Auth status */
        if (servers[i].auth) {
            cairo_set_source_rgb(cr, 0.8, 0.8, 0.0);  /* Yellow for locked */
            cairo_move_to(cr, 220, y);
            cairo_show_text(cr, "YES");
        } else {
            cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
            cairo_move_to(cr, 220, y);
            cairo_show_text(cr, "NO");
        }

        if (servers[i].active) {
            cairo_set_source_rgb(cr, 0.0, 0.8, 0.0);
            cairo_move_to(cr, 270, y);
            cairo_show_text(cr, "RUN");
        }

        y += 20;
    }

    if (server_count == 0) {
        cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
        cairo_move_to(cr, 20, 70);
        cairo_show_text(cr, "(no servers running)");
    }

    /* Port input field */
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11);

    /* Port field background - highlight if focused */
    if (input_focus == 0) {
        cairo_set_source_rgb(cr, 0.15, 0.2, 0.15);  /* Greenish bg when focused */
    } else {
        cairo_set_source_rgb(cr, 0.08, 0.08, 0.08);
    }
    cairo_rectangle(cr, 20, 170, 80, 22);
    cairo_fill(cr);

    /* Port field border */
    cairo_set_source_rgb(cr, input_focus == 0 ? 0.0 : 0.3, input_focus == 0 ? 0.8 : 0.4, 0.3);
    cairo_set_line_width(cr, input_focus == 0 ? 2 : 1);
    cairo_rectangle(cr, 20, 170, 80, 22);
    cairo_stroke(cr);

    /* Port label and text */
    cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
    cairo_move_to(cr, 25, 183);
    cairo_show_text(cr, "Port:");
    cairo_set_source_rgb(cr, 0.0, 1.0, 0.0);
    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_move_to(cr, 55, 183);
    cairo_show_text(cr, port_input);

    /* Secret field background - highlight if focused */
    if (input_focus == 1) {
        cairo_set_source_rgb(cr, 0.2, 0.2, 0.1);  /* Yellowish bg when focused */
    } else {
        cairo_set_source_rgb(cr, 0.08, 0.08, 0.08);
    }
    cairo_rectangle(cr, 110, 170, 220, 22);
    cairo_fill(cr);

    /* Secret field border */
    cairo_set_source_rgb(cr, input_focus == 1 ? 0.8 : 0.3, input_focus == 1 ? 0.8 : 0.4, input_focus == 1 ? 0.0 : 0.3);
    cairo_set_line_width(cr, input_focus == 1 ? 2 : 1);
    cairo_rectangle(cr, 110, 170, 220, 22);
    cairo_stroke(cr);

    /* Secret label and text */
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
    cairo_move_to(cr, 115, 183);
    cairo_show_text(cr, "Secret:");
    cairo_set_source_rgb(cr, 0.8, 0.8, 0.0);
    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_move_to(cr, 165, 183);
    cairo_show_text(cr, strlen(secret_input) > 0 ? secret_input : "(optional)");

    /* Start button */
    cairo_set_source_rgb(cr, 0.0, 0.4, 0.0);
    cairo_rectangle(cr, btn_start.x, btn_start.y, btn_start.w, btn_start.h);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.0, 0.8, 0.0);
    cairo_rectangle(cr, btn_start.x, btn_start.y, btn_start.w, btn_start.h);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 11);
    cairo_move_to(cr, btn_start.x + 15, btn_start.y + 22);
    cairo_show_text(cr, "Start");

    /* Stop button - show selected server port */
    int can_stop = (selected_server >= 0 && selected_server < server_count);
    if (can_stop) {
        cairo_set_source_rgb(cr, 0.5, 0.0, 0.0);
    } else {
        cairo_set_source_rgb(cr, 0.15, 0.15, 0.15);
    }
    cairo_rectangle(cr, btn_stop.x, btn_stop.y, btn_stop.w, btn_stop.h);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, can_stop ? 0.8 : 0.3, 0.0, 0.0);
    cairo_rectangle(cr, btn_stop.x, btn_stop.y, btn_stop.w, btn_stop.h);
    cairo_stroke(cr);

    /* Stop button text - show port if selected */
    if (can_stop) {
        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
        char stop_label[32];
        snprintf(stop_label, sizeof(stop_label), "Stop %d", servers[selected_server].port);
        cairo_move_to(cr, btn_stop.x + 8, btn_stop.y + 22);
        cairo_show_text(cr, stop_label);
    } else {
        cairo_set_source_rgb(cr, 0.4, 0.4, 0.4);
        cairo_move_to(cr, btn_stop.x + 10, btn_stop.y + 16);
        cairo_show_text(cr, "Stop");
        cairo_set_font_size(cr, 8);
        cairo_move_to(cr, btn_stop.x + 5, btn_stop.y + 28);
        cairo_show_text(cr, "(select above)");
        cairo_set_font_size(cr, 11);
    }

    /* Close button */
    cairo_set_source_rgb(cr, 0.25, 0.25, 0.25);
    cairo_rectangle(cr, btn_close.x, btn_close.y, btn_close.w, btn_close.h);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
    cairo_rectangle(cr, btn_close.x, btn_close.y, btn_close.w, btn_close.h);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
    cairo_move_to(cr, btn_close.x + 12, btn_close.y + 22);
    cairo_show_text(cr, "Close");

    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    XFlush(display);
}

/* Check if point in rect */
static int in_rect(int x, int y, int rx, int ry, int rw, int rh) {
    return x >= rx && x <= rx + rw && y >= ry && y <= ry + rh;
}

/* Handle click */
static void handle_click(int x, int y) {
    /* Check server list clicks */
    if (x >= 15 && x <= WINDOW_WIDTH - 15 && y >= 55 && y < 55 + server_count * 20) {
        selected_server = (y - 55) / 20;
        if (selected_server >= server_count) selected_server = -1;
        draw();
        return;
    }

    /* Port input field click */
    if (in_rect(x, y, 20, 170, 80, 22)) {
        input_focus = 0;
        draw();
        return;
    }

    /* Secret input field click */
    if (in_rect(x, y, 110, 170, 220, 22)) {
        input_focus = 1;
        draw();
        return;
    }

    /* Start button */
    if (in_rect(x, y, btn_start.x, btn_start.y, btn_start.w, btn_start.h)) {
        int port = atoi(port_input);
        if (port > 0 && port < 65536) {
            start_daemon(port, secret_input);
            /* Clear secret after start for security */
            memset(secret_input, 0, sizeof(secret_input));
            draw();
        }
        return;
    }

    /* Stop button */
    if (in_rect(x, y, btn_stop.x, btn_stop.y, btn_stop.w, btn_stop.h)) {
        if (selected_server >= 0) {
            stop_daemon(selected_server);
            draw();
        }
        return;
    }

    /* Close button */
    if (in_rect(x, y, btn_close.x, btn_close.y, btn_close.w, btn_close.h)) {
        running = 0;
    }
}

/* Handle key */
static void handle_key(XKeyEvent *ev) {
    char buf[8];
    KeySym keysym;
    int len = XLookupString(ev, buf, sizeof(buf), &keysym, NULL);

    if (keysym == XK_Escape) {
        running = 0;
        return;
    }

    if (keysym == XK_Tab) {
        input_focus = (input_focus + 1) % 2;
        draw();
        return;
    }

    if (keysym == XK_Return) {
        int port = atoi(port_input);
        if (port > 0 && port < 65536) {
            start_daemon(port, secret_input);
            memset(secret_input, 0, sizeof(secret_input));
            draw();
        }
        return;
    }

    if (keysym == XK_BackSpace) {
        if (input_focus == 0) {
            int plen = strlen(port_input);
            if (plen > 0) {
                port_input[plen - 1] = '\0';
                draw();
            }
        } else {
            int slen = strlen(secret_input);
            if (slen > 0) {
                secret_input[slen - 1] = '\0';
                draw();
            }
        }
        return;
    }

    /* Character input */
    if (len > 0 && buf[0] >= 32 && buf[0] < 127) {
        if (input_focus == 0) {
            /* Port: only numbers */
            if (buf[0] >= '0' && buf[0] <= '9') {
                int plen = strlen(port_input);
                if (plen < 5) {
                    port_input[plen] = buf[0];
                    port_input[plen + 1] = '\0';
                    draw();
                }
            }
        } else {
            /* Secret: any printable character */
            int slen = strlen(secret_input);
            if (slen < 30) {
                secret_input[slen] = buf[0];
                secret_input[slen + 1] = '\0';
                draw();
            }
        }
    }
}

int main(void) {
    /* Initial scan */
    scan_servers();

    /* Open display */
    display = XOpenDisplay(NULL);
    if (!display) {
        fprintf(stderr, "Cannot open display\n");
        return 1;
    }

    screen = DefaultScreen(display);
    visual = DefaultVisual(display, screen);
    Window root = RootWindow(display, screen);

    /* Center window */
    int screen_w = DisplayWidth(display, screen);
    int screen_h = DisplayHeight(display, screen);
    int win_x = (screen_w - WINDOW_WIDTH) / 2;
    int win_y = (screen_h - WINDOW_HEIGHT) / 2 - 50;

    /* Create window */
    window = XCreateSimpleWindow(
        display, root,
        win_x, win_y,
        WINDOW_WIDTH, WINDOW_HEIGHT,
        0,
        BlackPixel(display, screen),
        0x1e1e1e
    );

    XStoreName(display, window, "MCP Control");

    /* Fixed size */
    XSizeHints *hints = XAllocSizeHints();
    hints->flags = PMinSize | PMaxSize;
    hints->min_width = hints->max_width = WINDOW_WIDTH;
    hints->min_height = hints->max_height = WINDOW_HEIGHT;
    XSetWMNormalHints(display, window, hints);
    XFree(hints);

    /* Mark as dialog */
    Atom atom_type = XInternAtom(display, "_CORTEX_WINDOW_TYPE", False);
    long win_type = 1;
    XChangeProperty(display, window, atom_type, XA_CARDINAL, 32,
                    PropModeReplace, (unsigned char*)&win_type, 1);

    XSelectInput(display, window, ExposureMask | KeyPressMask | ButtonPressMask);
    XMapWindow(display, window);

    XEvent ev;
    while (running) {
        XNextEvent(display, &ev);

        switch (ev.type) {
            case Expose:
                if (ev.xexpose.count == 0) draw();
                break;
            case KeyPress:
                handle_key(&ev.xkey);
                break;
            case ButtonPress:
                if (ev.xbutton.button == Button1) {
                    handle_click(ev.xbutton.x, ev.xbutton.y);
                }
                break;
        }
    }

    XDestroyWindow(display, window);
    XCloseDisplay(display);
    return 0;
}
