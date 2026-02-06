/* cmcp - Cortex MCP Control
 * Control panel for MCP daemon
 *
 * Shows status and allows start/stop of cmcpd
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/stat.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>

#define WINDOW_WIDTH 300
#define WINDOW_HEIGHT 150
#define PID_FILE "/tmp/cmcpd.pid"
#define DAEMON_PATH "/opt/cortex-c/tools/cmcpd"
#define DEFAULT_PORT 8081

static Display *display;
static Window window;
static int screen;
static Visual *visual;
static int running = 1;

static int daemon_port = DEFAULT_PORT;
static int daemon_running = 0;
static pid_t daemon_pid = 0;

/* Button areas */
static struct { int x, y, w, h; } btn_start = {20, 90, 80, 30};
static struct { int x, y, w, h; } btn_stop = {110, 90, 80, 30};
static struct { int x, y, w, h; } btn_close = {200, 90, 80, 30};

/* Check if daemon is running */
static void check_daemon_status(void) {
    FILE *f = fopen(PID_FILE, "r");
    if (!f) {
        daemon_running = 0;
        daemon_pid = 0;
        return;
    }

    if (fscanf(f, "%d", &daemon_pid) == 1) {
        /* Check if process exists */
        if (kill(daemon_pid, 0) == 0) {
            daemon_running = 1;
        } else {
            daemon_running = 0;
            daemon_pid = 0;
            /* Clean up stale PID file */
            unlink(PID_FILE);
        }
    }
    fclose(f);
}

/* Start daemon */
static void start_daemon(void) {
    if (daemon_running) return;

    pid_t pid = fork();
    if (pid == 0) {
        /* Child process */
        setsid();

        /* Redirect output to log */
        freopen("/tmp/cmcpd.log", "a", stdout);
        freopen("/tmp/cmcpd.log", "a", stderr);

        char port_str[16];
        snprintf(port_str, sizeof(port_str), "%d", daemon_port);

        execlp("python3", "python3", DAEMON_PATH, "--port", port_str, NULL);
        perror("exec failed");
        exit(1);
    }

    /* Wait a moment for daemon to start */
    usleep(500000);
    check_daemon_status();
}

/* Stop daemon */
static void stop_daemon(void) {
    if (!daemon_running || daemon_pid == 0) return;

    kill(daemon_pid, SIGTERM);
    usleep(200000);
    check_daemon_status();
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
    cairo_move_to(cr, 20, 30);
    cairo_show_text(cr, "MCP Server Control");

    /* Status */
    cairo_set_font_size(cr, 12);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);

    cairo_move_to(cr, 20, 55);
    cairo_set_source_rgb(cr, 0.7, 0.7, 0.7);
    cairo_show_text(cr, "Status:");

    cairo_move_to(cr, 80, 55);
    if (daemon_running) {
        cairo_set_source_rgb(cr, 0.0, 0.8, 0.0);
        cairo_show_text(cr, "Running");
    } else {
        cairo_set_source_rgb(cr, 0.8, 0.0, 0.0);
        cairo_show_text(cr, "Stopped");
    }

    /* Port info */
    cairo_move_to(cr, 20, 75);
    cairo_set_source_rgb(cr, 0.7, 0.7, 0.7);
    char port_info[64];
    if (daemon_running) {
        snprintf(port_info, sizeof(port_info), "Port: %d  PID: %d", daemon_port, daemon_pid);
    } else {
        snprintf(port_info, sizeof(port_info), "Port: %d", daemon_port);
    }
    cairo_show_text(cr, port_info);

    /* Buttons */
    /* Start button */
    if (daemon_running) {
        cairo_set_source_rgb(cr, 0.2, 0.2, 0.2);
    } else {
        cairo_set_source_rgb(cr, 0.0, 0.4, 0.0);
    }
    cairo_rectangle(cr, btn_start.x, btn_start.y, btn_start.w, btn_start.h);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.0, 0.6, 0.0);
    cairo_rectangle(cr, btn_start.x, btn_start.y, btn_start.w, btn_start.h);
    cairo_stroke(cr);

    cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
    cairo_move_to(cr, btn_start.x + 20, btn_start.y + 20);
    cairo_show_text(cr, "Start");

    /* Stop button */
    if (!daemon_running) {
        cairo_set_source_rgb(cr, 0.2, 0.2, 0.2);
    } else {
        cairo_set_source_rgb(cr, 0.4, 0.0, 0.0);
    }
    cairo_rectangle(cr, btn_stop.x, btn_stop.y, btn_stop.w, btn_stop.h);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.6, 0.0, 0.0);
    cairo_rectangle(cr, btn_stop.x, btn_stop.y, btn_stop.w, btn_stop.h);
    cairo_stroke(cr);

    cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
    cairo_move_to(cr, btn_stop.x + 22, btn_stop.y + 20);
    cairo_show_text(cr, "Stop");

    /* Close button */
    cairo_set_source_rgb(cr, 0.25, 0.25, 0.25);
    cairo_rectangle(cr, btn_close.x, btn_close.y, btn_close.w, btn_close.h);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
    cairo_rectangle(cr, btn_close.x, btn_close.y, btn_close.w, btn_close.h);
    cairo_stroke(cr);

    cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
    cairo_move_to(cr, btn_close.x + 18, btn_close.y + 20);
    cairo_show_text(cr, "Close");

    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    XFlush(display);
}

/* Check if point is in button */
static int in_button(int x, int y, int bx, int by, int bw, int bh) {
    return x >= bx && x <= bx + bw && y >= by && y <= by + bh;
}

/* Handle mouse click */
static void handle_click(int x, int y) {
    if (in_button(x, y, btn_start.x, btn_start.y, btn_start.w, btn_start.h)) {
        if (!daemon_running) {
            start_daemon();
            draw();
        }
    } else if (in_button(x, y, btn_stop.x, btn_stop.y, btn_stop.w, btn_stop.h)) {
        if (daemon_running) {
            stop_daemon();
            draw();
        }
    } else if (in_button(x, y, btn_close.x, btn_close.y, btn_close.w, btn_close.h)) {
        running = 0;
    }
}

/* Handle key press */
static void handle_key(XKeyEvent *ev) {
    KeySym keysym;
    XLookupString(ev, NULL, 0, &keysym, NULL);

    if (keysym == XK_Escape || keysym == XK_q) {
        running = 0;
    } else if (keysym == XK_s) {
        start_daemon();
        draw();
    } else if (keysym == XK_x) {
        stop_daemon();
        draw();
    }
}

int main(int argc, char *argv[]) {
    /* Parse port argument */
    if (argc > 1) {
        daemon_port = atoi(argv[1]);
        if (daemon_port <= 0 || daemon_port > 65535) {
            daemon_port = DEFAULT_PORT;
        }
    }

    /* Check initial daemon status */
    check_daemon_status();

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
    long win_type = 1;  /* WIN_DIALOG */
    XChangeProperty(display, window, atom_type, XA_CARDINAL, 32,
                    PropModeReplace, (unsigned char*)&win_type, 1);

    /* Select events */
    XSelectInput(display, window, ExposureMask | KeyPressMask | ButtonPressMask);

    /* Map window */
    XMapWindow(display, window);

    /* Event loop */
    XEvent ev;
    while (running) {
        XNextEvent(display, &ev);

        switch (ev.type) {
            case Expose:
                if (ev.xexpose.count == 0) {
                    draw();
                }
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
