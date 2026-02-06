/* Cortex Window Manager - UI Rendering with Cairo */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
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
    cairo_t *cr = cairo_create(surface);

    /* Statusbar background - slightly darker than titlebar */
    cairo_set_source_rgb(cr, 0.18, 0.18, 0.18);
    cairo_rectangle(cr, 0, statusbar_y, win->width, WINDOW_STATUSBAR_HEIGHT);
    cairo_fill(cr);

    /* Resize grip in bottom-right corner */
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

    /* Cleanup */
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    XFlush(display);
}

/* Check if click is on resize grip (bottom-right) */
int ui_resize_grip_hit(ManagedWindow *win, int x, int y) {
    if (!win) return 0;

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

/* ========== Execute Dialog ========== */

#define DIALOG_WIDTH 500
#define DIALOG_HEIGHT 120
#define INPUT_MAX 256

#define EXE_DEFAULT_CMD "/usr/bin/xterm"

static Window exe_dialog_window = 0;
static int exe_dialog_active = 0;
static char exe_input[INPUT_MAX] = EXE_DEFAULT_CMD;
static int exe_cursor = 0;  /* Will be set in ui_show_exe_dialog */

void ui_show_exe_dialog(void) {
    if (exe_dialog_active) return;

    /* Set cursor to end of input */
    exe_cursor = strlen(exe_input);

    Window root = wm_get_root();

    /* Center dialog on screen */
    int dialog_x = (screen_width - DIALOG_WIDTH) / 2;
    int dialog_y = (screen_height - DIALOG_HEIGHT) / 2;

    exe_dialog_window = XCreateSimpleWindow(
        display, root,
        dialog_x, dialog_y,
        DIALOG_WIDTH, DIALOG_HEIGHT,
        2,
        0x3366cc,  /* Blue border */
        0x2d2d2d   /* Dark background */
    );

    /* Override redirect so WM doesn't manage this window */
    XSetWindowAttributes attrs;
    attrs.override_redirect = True;
    XChangeWindowAttributes(display, exe_dialog_window, CWOverrideRedirect, &attrs);

    /* Select events */
    XSelectInput(display, exe_dialog_window,
        ExposureMask | KeyPressMask | ButtonPressMask);

    XMapRaised(display, exe_dialog_window);

    /* Grab keyboard focus */
    XSetInputFocus(display, exe_dialog_window, RevertToPointerRoot, CurrentTime);

    exe_dialog_active = 1;

    /* Draw initial content */
    ui_exe_dialog_draw();
}

void ui_hide_exe_dialog(void) {
    if (!exe_dialog_active) return;

    XDestroyWindow(display, exe_dialog_window);
    exe_dialog_window = 0;
    exe_dialog_active = 0;
}

int ui_exe_dialog_visible(void) {
    return exe_dialog_active;
}

Window ui_exe_dialog_window(void) {
    return exe_dialog_window;
}

void ui_exe_dialog_draw(void) {
    if (!exe_dialog_active || !exe_dialog_window) return;

    Visual *visual = DefaultVisual(display, visual_screen);
    cairo_surface_t *surface = cairo_xlib_surface_create(
        display, exe_dialog_window, visual,
        DIALOG_WIDTH, DIALOG_HEIGHT
    );
    cairo_t *cr = cairo_create(surface);

    /* Background */
    cairo_set_source_rgb(cr, 0.18, 0.18, 0.18);
    cairo_paint(cr);

    /* Title */
    cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 14);
    cairo_move_to(cr, 15, 25);
    cairo_show_text(cr, "Execute Command:");

    /* Input field background */
    cairo_set_source_rgb(cr, 0.1, 0.1, 0.1);
    cairo_rectangle(cr, 15, 40, DIALOG_WIDTH - 30, 30);
    cairo_fill(cr);

    /* Input field border */
    cairo_set_source_rgb(cr, 0.4, 0.4, 0.4);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 15, 40, DIALOG_WIDTH - 30, 30);
    cairo_stroke(cr);

    /* Input text */
    cairo_set_source_rgb(cr, 0.0, 1.0, 0.0);  /* Green text */
    cairo_select_font_face(cr, "Monospace", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 14);
    cairo_move_to(cr, 20, 60);
    cairo_show_text(cr, exe_input);

    /* Cursor */
    cairo_text_extents_t extents;
    char temp[INPUT_MAX];
    strncpy(temp, exe_input, exe_cursor);
    temp[exe_cursor] = '\0';
    cairo_text_extents(cr, temp, &extents);

    cairo_set_source_rgb(cr, 0.0, 1.0, 0.0);
    cairo_rectangle(cr, 20 + extents.x_advance, 47, 2, 18);
    cairo_fill(cr);

    /* Hint text */
    cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11);
    cairo_move_to(cr, 15, 95);
    cairo_show_text(cr, "Enter = Execute  |  Escape = Cancel");

    /* Cleanup */
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    XFlush(display);
}

void ui_exe_dialog_handle_key(XKeyEvent *ev) {
    if (!exe_dialog_active) return;

    char buf[32];
    KeySym keysym;
    int len = XLookupString(ev, buf, sizeof(buf), &keysym, NULL);

    if (keysym == XK_Escape) {
        /* Cancel */
        ui_hide_exe_dialog();
        return;
    }

    if (keysym == XK_Return || keysym == XK_KP_Enter) {
        /* Execute command */
        if (strlen(exe_input) > 0) {
            printf("Executing: %s\n", exe_input);
            if (fork() == 0) {
                setsid();
                execlp("/bin/sh", "sh", "-c", exe_input, NULL);
                exit(1);
            }
        }
        ui_hide_exe_dialog();
        return;
    }

    if (keysym == XK_BackSpace) {
        /* Delete character */
        if (exe_cursor > 0) {
            memmove(&exe_input[exe_cursor - 1], &exe_input[exe_cursor],
                    strlen(exe_input) - exe_cursor + 1);
            exe_cursor--;
            ui_exe_dialog_draw();
        }
        return;
    }

    if (keysym == XK_Delete) {
        /* Delete forward */
        if (exe_cursor < (int)strlen(exe_input)) {
            memmove(&exe_input[exe_cursor], &exe_input[exe_cursor + 1],
                    strlen(exe_input) - exe_cursor);
            ui_exe_dialog_draw();
        }
        return;
    }

    if (keysym == XK_Left) {
        if (exe_cursor > 0) {
            exe_cursor--;
            ui_exe_dialog_draw();
        }
        return;
    }

    if (keysym == XK_Right) {
        if (exe_cursor < (int)strlen(exe_input)) {
            exe_cursor++;
            ui_exe_dialog_draw();
        }
        return;
    }

    if (keysym == XK_Home) {
        exe_cursor = 0;
        ui_exe_dialog_draw();
        return;
    }

    if (keysym == XK_End) {
        exe_cursor = strlen(exe_input);
        ui_exe_dialog_draw();
        return;
    }

    /* Regular character input */
    if (len > 0 && buf[0] >= 32 && buf[0] < 127) {
        int input_len = strlen(exe_input);
        if (input_len < INPUT_MAX - 1) {
            memmove(&exe_input[exe_cursor + 1], &exe_input[exe_cursor],
                    input_len - exe_cursor + 1);
            exe_input[exe_cursor] = buf[0];
            exe_cursor++;
            ui_exe_dialog_draw();
        }
    }
}
