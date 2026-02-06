/* Cortex Window Manager - UI Rendering with Cairo */

#include <stdio.h>
#include <string.h>
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>
#include <X11/Xlib.h>
#include "ui.h"
#include "wm.h"

static Display *display = NULL;
static int screen_width = 0;
static int screen_height = 0;
static Window desktop_window = 0;
static int visual_screen = 0;

/* Colors */
#define COLOR_BG_R 0.11
#define COLOR_BG_G 0.11
#define COLOR_BG_B 0.11

#define COLOR_TOOLBAR_R 0.16
#define COLOR_TOOLBAR_G 0.16
#define COLOR_TOOLBAR_B 0.16

#define COLOR_FOCUSED_R 0.2
#define COLOR_FOCUSED_G 0.4
#define COLOR_FOCUSED_B 0.8

#define COLOR_UNFOCUSED_R 0.25
#define COLOR_UNFOCUSED_G 0.25
#define COLOR_UNFOCUSED_B 0.25

#define COLOR_CLOSE_R 0.8
#define COLOR_CLOSE_G 0.2
#define COLOR_CLOSE_B 0.2

/* Initialize UI */
void ui_init(Display *dpy, int width, int height) {
    display = dpy;
    screen_width = width;
    screen_height = height;
    visual_screen = DefaultScreen(display);

    /* Create desktop window (background layer) */
    Window root = wm_get_root();

    desktop_window = XCreateSimpleWindow(
        display, root,
        0, 0,
        screen_width, screen_height,
        0,
        BlackPixel(display, visual_screen),
        0x1c1c1c  /* Dark background */
    );

    /* We want expose events */
    XSelectInput(display, desktop_window, ExposureMask);

    /* Map it and lower it to the bottom */
    XMapWindow(display, desktop_window);
    XLowerWindow(display, desktop_window);

    /* Draw initial desktop */
    ui_draw_desktop();

    printf("ui_init() - UI initialized (%dx%d)\n", width, height);
}

/* Cleanup UI */
void ui_cleanup(void) {
    if (desktop_window && display) {
        XDestroyWindow(display, desktop_window);
        desktop_window = 0;
    }
    printf("ui_cleanup() - Done\n");
}

/* Draw desktop layer (toolbar + statusbar + background) */
void ui_draw_desktop(void) {
    if (!desktop_window || !display) return;

    Visual *visual = DefaultVisual(display, visual_screen);
    cairo_surface_t *surface = cairo_xlib_surface_create(
        display, desktop_window, visual,
        screen_width, screen_height
    );
    cairo_t *cr = cairo_create(surface);

    /* Background */
    cairo_set_source_rgb(cr, COLOR_BG_R, COLOR_BG_G, COLOR_BG_B);
    cairo_paint(cr);

    /* Toolbar at top */
    cairo_set_source_rgb(cr, COLOR_TOOLBAR_R, COLOR_TOOLBAR_G, COLOR_TOOLBAR_B);
    cairo_rectangle(cr, 0, 0, screen_width, TOOLBAR_HEIGHT);
    cairo_fill(cr);

    /* Toolbar text */
    cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 16);
    cairo_move_to(cr, 15, 32);
    cairo_show_text(cr, "Cortex WM");

    /* Statusbar at bottom */
    int statusbar_y = screen_height - STATUSBAR_HEIGHT;
    cairo_set_source_rgb(cr, COLOR_TOOLBAR_R, COLOR_TOOLBAR_G, COLOR_TOOLBAR_B);
    cairo_rectangle(cr, 0, statusbar_y, screen_width, STATUSBAR_HEIGHT);
    cairo_fill(cr);

    /* Statusbar text */
    cairo_set_source_rgb(cr, 0.7, 0.7, 0.7);
    cairo_set_font_size(cr, 12);
    cairo_move_to(cr, 10, statusbar_y + 20);
    cairo_show_text(cr, "Ready");

    /* Cleanup */
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    XFlush(display);
}

/* Draw titlebar for a window */
void ui_draw_titlebar(ManagedWindow *win) {
    if (!win || !display) return;

    Visual *visual = DefaultVisual(display, visual_screen);
    cairo_surface_t *surface = cairo_xlib_surface_create(
        display, win->frame_window, visual,
        win->width, TITLEBAR_HEIGHT
    );
    cairo_t *cr = cairo_create(surface);

    /* Titlebar background - different color for focused/unfocused */
    if (win->focused) {
        cairo_set_source_rgb(cr, COLOR_FOCUSED_R, COLOR_FOCUSED_G, COLOR_FOCUSED_B);
    } else {
        cairo_set_source_rgb(cr, COLOR_UNFOCUSED_R, COLOR_UNFOCUSED_G, COLOR_UNFOCUSED_B);
    }
    cairo_rectangle(cr, 0, 0, win->width, TITLEBAR_HEIGHT);
    cairo_fill(cr);

    /* Title text */
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 13);

    /* Truncate title if too long */
    char title[64];
    strncpy(title, win->title, 60);
    title[60] = '\0';
    if (strlen(win->title) > 60) {
        strcat(title, "...");
    }

    cairo_move_to(cr, 10, 20);
    cairo_show_text(cr, title);

    /* Close button (X) in top-right */
    int btn_size = 20;
    int btn_x = win->width - btn_size - 5;
    int btn_y = 5;

    /* Button background */
    cairo_set_source_rgb(cr, COLOR_CLOSE_R, COLOR_CLOSE_G, COLOR_CLOSE_B);
    cairo_rectangle(cr, btn_x, btn_y, btn_size, btn_size);
    cairo_fill(cr);

    /* X symbol */
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_set_line_width(cr, 2);
    cairo_move_to(cr, btn_x + 5, btn_y + 5);
    cairo_line_to(cr, btn_x + btn_size - 5, btn_y + btn_size - 5);
    cairo_move_to(cr, btn_x + btn_size - 5, btn_y + 5);
    cairo_line_to(cr, btn_x + 5, btn_y + btn_size - 5);
    cairo_stroke(cr);

    /* Cleanup */
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    XFlush(display);
}

/* Get work area (area where windows can be placed) */
void ui_get_work_area(int *x, int *y, int *width, int *height) {
    if (x) *x = 0;
    if (y) *y = TOOLBAR_HEIGHT;
    if (width) *width = screen_width;
    if (height) *height = screen_height - TOOLBAR_HEIGHT - STATUSBAR_HEIGHT;
}

/* Check if click is on titlebar close button */
int ui_titlebar_close_button_hit(ManagedWindow *win, int x, int y) {
    if (!win) return 0;

    int btn_size = 20;
    int btn_x = win->width - btn_size - 5;
    int btn_y = 5;

    return (x >= btn_x && x <= btn_x + btn_size &&
            y >= btn_y && y <= btn_y + btn_size);
}
