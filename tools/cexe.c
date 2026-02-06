/* cexe - Cortex Execute Dialog
 * A simple command launcher for Cortex WM
 * Usage: cexe [default_command]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>

#define WINDOW_WIDTH 450
#define WINDOW_HEIGHT 60
#define INPUT_MAX 512
#define DEFAULT_CMD "/usr/bin/xterm"

static Display *display;
static Window window;
static int screen;
static Visual *visual;
static int running = 1;

static char input[INPUT_MAX];
static int cursor = 0;

static void draw(void) {
    cairo_surface_t *surface = cairo_xlib_surface_create(
        display, window, visual, WINDOW_WIDTH, WINDOW_HEIGHT
    );
    cairo_t *cr = cairo_create(surface);

    /* Background */
    cairo_set_source_rgb(cr, 0.12, 0.12, 0.12);
    cairo_paint(cr);

    /* Input field background */
    cairo_set_source_rgb(cr, 0.08, 0.08, 0.08);
    cairo_rectangle(cr, 10, 15, WINDOW_WIDTH - 20, 30);
    cairo_fill(cr);

    /* Input field border */
    cairo_set_source_rgb(cr, 0.3, 0.5, 0.3);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 10, 15, WINDOW_WIDTH - 20, 30);
    cairo_stroke(cr);

    /* Input text */
    cairo_set_source_rgb(cr, 0.0, 1.0, 0.0);
    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 14);
    cairo_move_to(cr, 15, 36);
    cairo_show_text(cr, input);

    /* Cursor */
    char temp[INPUT_MAX];
    strncpy(temp, input, cursor);
    temp[cursor] = '\0';

    cairo_text_extents_t extents;
    cairo_text_extents(cr, temp, &extents);

    cairo_set_source_rgb(cr, 0.0, 1.0, 0.0);
    cairo_rectangle(cr, 15 + extents.x_advance, 20, 2, 20);
    cairo_fill(cr);

    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    XFlush(display);
}

static void execute_command(void) {
    if (strlen(input) == 0) return;

    printf("Executing: %s\n", input);

    if (fork() == 0) {
        setsid();
        execlp("/bin/sh", "sh", "-c", input, NULL);
        perror("exec failed");
        exit(1);
    }
}

static void handle_key(XKeyEvent *ev) {
    char buf[32];
    KeySym keysym;
    int len = XLookupString(ev, buf, sizeof(buf), &keysym, NULL);

    if (keysym == XK_Escape) {
        running = 0;
        return;
    }

    if (keysym == XK_Return || keysym == XK_KP_Enter) {
        execute_command();
        running = 0;
        return;
    }

    if (keysym == XK_BackSpace) {
        if (cursor > 0) {
            memmove(&input[cursor - 1], &input[cursor],
                    strlen(input) - cursor + 1);
            cursor--;
            draw();
        }
        return;
    }

    if (keysym == XK_Delete) {
        if (cursor < (int)strlen(input)) {
            memmove(&input[cursor], &input[cursor + 1],
                    strlen(input) - cursor);
            draw();
        }
        return;
    }

    if (keysym == XK_Left) {
        if (cursor > 0) {
            cursor--;
            draw();
        }
        return;
    }

    if (keysym == XK_Right) {
        if (cursor < (int)strlen(input)) {
            cursor++;
            draw();
        }
        return;
    }

    if (keysym == XK_Home) {
        cursor = 0;
        draw();
        return;
    }

    if (keysym == XK_End) {
        cursor = strlen(input);
        draw();
        return;
    }

    /* Regular character input */
    if (len > 0 && buf[0] >= 32 && buf[0] < 127) {
        int input_len = strlen(input);
        if (input_len < INPUT_MAX - 1) {
            memmove(&input[cursor + 1], &input[cursor],
                    input_len - cursor + 1);
            input[cursor] = buf[0];
            cursor++;
            draw();
        }
    }
}

int main(int argc, char *argv[]) {
    /* Set default or use argument */
    if (argc > 1) {
        strncpy(input, argv[1], INPUT_MAX - 1);
        input[INPUT_MAX - 1] = '\0';
    } else {
        strncpy(input, DEFAULT_CMD, INPUT_MAX - 1);
    }
    cursor = strlen(input);

    /* Open display */
    display = XOpenDisplay(NULL);
    if (!display) {
        fprintf(stderr, "Cannot open display\n");
        return 1;
    }

    screen = DefaultScreen(display);
    visual = DefaultVisual(display, screen);
    Window root = RootWindow(display, screen);

    /* Get screen size for centering */
    int screen_w = DisplayWidth(display, screen);
    int screen_h = DisplayHeight(display, screen);
    int win_x = (screen_w - WINDOW_WIDTH) / 2;
    int win_y = (screen_h - WINDOW_HEIGHT) / 2 - 100;  /* Slightly above center */

    /* Create window */
    window = XCreateSimpleWindow(
        display, root,
        win_x, win_y,
        WINDOW_WIDTH, WINDOW_HEIGHT,
        0,
        BlackPixel(display, screen),
        0x1e1e1e
    );

    /* Set window title */
    XStoreName(display, window, "Execute");

    /* Set size hints (fixed size) */
    XSizeHints *hints = XAllocSizeHints();
    hints->flags = PMinSize | PMaxSize;
    hints->min_width = hints->max_width = WINDOW_WIDTH;
    hints->min_height = hints->max_height = WINDOW_HEIGHT;
    XSetWMNormalHints(display, window, hints);
    XFree(hints);

    /* Mark as dialog window for Cortex WM */
    Atom atom_type = XInternAtom(display, "_CORTEX_WINDOW_TYPE", False);
    long win_type = 1;  /* WIN_DIALOG = 1 */
    XChangeProperty(display, window, atom_type, XA_CARDINAL, 32,
                    PropModeReplace, (unsigned char*)&win_type, 1);

    /* Select events */
    XSelectInput(display, window, ExposureMask | KeyPressMask);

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
        }
    }

    XDestroyWindow(display, window);
    XCloseDisplay(display);

    return 0;
}
