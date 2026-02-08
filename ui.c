/* Cortex Window Manager - UI Rendering with Cairo */

#include <stdio.h>
#include <stdint.h>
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

/* Toolbar button structure */
typedef struct {
    int x, y, width, height;
    char label[8];
    uint32_t color;
    int hovered;
} ToolbarButton;

/* Toolbar buttons */
static ToolbarButton btn_mcp;
static ToolbarButton btn_exe;
static ToolbarButton btn_info;
static ToolbarButton btn_exit;
static int toolbar_initialized = 0;

/* Helper: Convert hex color to RGB */
static void hex_to_rgb(uint32_t hex, double *r, double *g, double *b) {
    *r = ((hex >> 16) & 0xFF) / 255.0;
    *g = ((hex >> 8) & 0xFF) / 255.0;
    *b = (hex & 0xFF) / 255.0;
}

/* Helper: Check if point is in button */
static int button_contains(ToolbarButton *btn, int x, int y) {
    return x >= btn->x && x <= btn->x + btn->width &&
           y >= btn->y && y <= btn->y + btn->height;
}

/* Initialize toolbar buttons */
static void init_toolbar_buttons(int screen_w) {
    if (toolbar_initialized) return;

    int btn_width = 50;
    int btn_height = 30;
    int btn_y = 10;
    int spacing = 8;

    /* EXIT button (rightmost) */
    btn_exit.x = screen_w - 10 - btn_width;
    btn_exit.y = btn_y;
    btn_exit.width = btn_width;
    btn_exit.height = btn_height;
    strncpy(btn_exit.label, "EXIT", sizeof(btn_exit.label));
    btn_exit.color = 0xaa0000;  /* Red */
    btn_exit.hovered = 0;

    /* INFO button */
    btn_info.x = btn_exit.x - spacing - btn_width;
    btn_info.y = btn_y;
    btn_info.width = btn_width;
    btn_info.height = btn_height;
    strncpy(btn_info.label, "INFO", sizeof(btn_info.label));
    btn_info.color = 0x00aaaa;  /* Cyan */
    btn_info.hovered = 0;

    /* EXE button */
    btn_exe.x = btn_info.x - spacing - btn_width;
    btn_exe.y = btn_y;
    btn_exe.width = btn_width;
    btn_exe.height = btn_height;
    strncpy(btn_exe.label, "EXE", sizeof(btn_exe.label));
    btn_exe.color = 0x00aa00;  /* Green */
    btn_exe.hovered = 0;

    /* MCP button */
    btn_mcp.x = btn_exe.x - spacing - btn_width;
    btn_mcp.y = btn_y;
    btn_mcp.width = btn_width;
    btn_mcp.height = btn_height;
    strncpy(btn_mcp.label, "MCP", sizeof(btn_mcp.label));
    btn_mcp.color = 0xaaaa00;  /* Yellow */
    btn_mcp.hovered = 0;

    toolbar_initialized = 1;
}

/* Draw a toolbar button */
static void draw_toolbar_button(cairo_t *cr, ToolbarButton *btn) {
    double r, g, b;

    /* Button background */
    if (btn->hovered) {
        cairo_set_source_rgb(cr, 0.25, 0.25, 0.25);
    } else {
        hex_to_rgb(btn->color, &r, &g, &b);
        cairo_set_source_rgb(cr, r * 0.3, g * 0.3, b * 0.3);
    }
    cairo_rectangle(cr, btn->x, btn->y, btn->width, btn->height);
    cairo_fill(cr);

    /* Button border */
    hex_to_rgb(btn->color, &r, &g, &b);
    cairo_set_source_rgb(cr, r, g, b);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, btn->x, btn->y, btn->width, btn->height);
    cairo_stroke(cr);

    /* Button text */
    cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 11);

    cairo_text_extents_t extents;
    cairo_text_extents(cr, btn->label, &extents);
    int text_x = btn->x + (btn->width - extents.width) / 2;
    int text_y = btn->y + (btn->height + extents.height) / 2;

    cairo_move_to(cr, text_x, text_y);
    cairo_show_text(cr, btn->label);
}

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

    /* Initialize toolbar buttons */
    init_toolbar_buttons(width);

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
    if (!surface || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        if (surface) cairo_surface_destroy(surface);
        return;
    }
    cairo_t *cr = cairo_create(surface);
    if (!cr || cairo_status(cr) != CAIRO_STATUS_SUCCESS) {
        if (cr) cairo_destroy(cr);
        cairo_surface_destroy(surface);
        return;
    }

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

    /* Toolbar buttons */
    draw_toolbar_button(cr, &btn_mcp);
    draw_toolbar_button(cr, &btn_exe);
    draw_toolbar_button(cr, &btn_info);
    draw_toolbar_button(cr, &btn_exit);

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
    if (!surface || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        if (surface) cairo_surface_destroy(surface);
        return;
    }
    cairo_t *cr = cairo_create(surface);
    if (!cr || cairo_status(cr) != CAIRO_STATUS_SUCCESS) {
        if (cr) cairo_destroy(cr);
        cairo_surface_destroy(surface);
        return;
    }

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

    /* Truncate title if too long - use snprintf for safety */
    char title[64];
    size_t title_len = strlen(win->title);
    if (title_len > 60) {
        snprintf(title, sizeof(title), "%.60s...", win->title);
    } else {
        snprintf(title, sizeof(title), "%s", win->title);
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

/* Draw window statusbar with resize grip */
void ui_draw_window_statusbar(ManagedWindow *win) {
    if (!win || !display) return;

    Visual *visual = DefaultVisual(display, visual_screen);

    /* Statusbar is at bottom of frame */
    int statusbar_y = win->height - WINDOW_STATUSBAR_HEIGHT;

    cairo_surface_t *surface = cairo_xlib_surface_create(
        display, win->frame_window, visual,
        win->width, win->height
    );
    if (!surface || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        if (surface) cairo_surface_destroy(surface);
        return;
    }
    cairo_t *cr = cairo_create(surface);
    if (!cr || cairo_status(cr) != CAIRO_STATUS_SUCCESS) {
        if (cr) cairo_destroy(cr);
        cairo_surface_destroy(surface);
        return;
    }

    /* Statusbar background - slightly darker than titlebar */
    cairo_set_source_rgb(cr, 0.18, 0.18, 0.18);
    cairo_rectangle(cr, 0, statusbar_y, win->width, WINDOW_STATUSBAR_HEIGHT);
    cairo_fill(cr);

    /* Resize grip only for normal windows (not dialogs) */
    if (win->type != WIN_DIALOG) {
        int grip_x = win->width - RESIZE_GRIP_SIZE;
        int grip_y = statusbar_y;

        /* Draw grip lines (diagonal pattern) */
        cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
        cairo_set_line_width(cr, 1);

        /* Three diagonal lines */
        for (int i = 0; i < 3; i++) {
            int offset = 5 + i * 5;
            cairo_move_to(cr, grip_x + RESIZE_GRIP_SIZE - offset, grip_y + WINDOW_STATUSBAR_HEIGHT);
            cairo_line_to(cr, grip_x + RESIZE_GRIP_SIZE, grip_y + WINDOW_STATUSBAR_HEIGHT - offset);
            cairo_stroke(cr);
        }
    }

    /* Cleanup */
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    XFlush(display);
}

/* Check if click is on resize grip (bottom-right) */
int ui_resize_grip_hit(ManagedWindow *win, int x, int y) {
    if (!win) return 0;

    /* Dialogs don't have resize grip */
    if (win->type == WIN_DIALOG) return 0;

    int grip_x = win->width - RESIZE_GRIP_SIZE;
    int grip_y = win->height - WINDOW_STATUSBAR_HEIGHT;

    return (x >= grip_x && x <= win->width &&
            y >= grip_y && y <= win->height);
}

/* Update toolbar button hover states */
void ui_toolbar_update_hover(int mouse_x, int mouse_y) {
    /* Save old states */
    int old_mcp = btn_mcp.hovered;
    int old_exe = btn_exe.hovered;
    int old_info = btn_info.hovered;
    int old_exit = btn_exit.hovered;

    /* Update hover states */
    if (mouse_y > TOOLBAR_HEIGHT) {
        btn_mcp.hovered = 0;
        btn_exe.hovered = 0;
        btn_info.hovered = 0;
        btn_exit.hovered = 0;
    } else {
        btn_mcp.hovered = button_contains(&btn_mcp, mouse_x, mouse_y);
        btn_exe.hovered = button_contains(&btn_exe, mouse_x, mouse_y);
        btn_info.hovered = button_contains(&btn_info, mouse_x, mouse_y);
        btn_exit.hovered = button_contains(&btn_exit, mouse_x, mouse_y);
    }

    /* Only redraw if something changed */
    if (old_mcp != btn_mcp.hovered || old_exe != btn_exe.hovered ||
        old_info != btn_info.hovered || old_exit != btn_exit.hovered) {
        ui_draw_desktop();
    }
}

/* Handle toolbar button click */
const char* ui_toolbar_handle_click(int mouse_x, int mouse_y) {
    /* Only handle if in toolbar area */
    if (mouse_y > TOOLBAR_HEIGHT) {
        return NULL;
    }

    if (button_contains(&btn_mcp, mouse_x, mouse_y)) {
        return "mcp";
    }
    if (button_contains(&btn_exe, mouse_x, mouse_y)) {
        return "exe";
    }
    if (button_contains(&btn_info, mouse_x, mouse_y)) {
        return "info";
    }
    if (button_contains(&btn_exit, mouse_x, mouse_y)) {
        return "exit";
    }

    return NULL;
}
