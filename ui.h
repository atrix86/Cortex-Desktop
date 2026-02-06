#ifndef UI_H
#define UI_H

#include <X11/Xlib.h>
#include "window.h"

/* UI Rendering with Cairo */

#define TOOLBAR_HEIGHT 50
#define STATUSBAR_HEIGHT 30
#define TITLEBAR_HEIGHT 30
#define WINDOW_STATUSBAR_HEIGHT 20
#define RESIZE_GRIP_SIZE 20

/* Initialize UI */
void ui_init(Display *dpy, int screen_width, int screen_height);

/* Cleanup UI */
void ui_cleanup(void);

/* Draw desktop layer (toolbar + statusbar + background) */
void ui_draw_desktop(void);

/* Draw titlebar for a window */
void ui_draw_titlebar(ManagedWindow *win);

/* Get work area (area where windows can be placed) */
void ui_get_work_area(int *x, int *y, int *width, int *height);

/* Check if click is on titlebar close button */
int ui_titlebar_close_button_hit(ManagedWindow *win, int x, int y);

/* Draw window statusbar with resize grip */
void ui_draw_window_statusbar(ManagedWindow *win);

/* Check if click is on resize grip (bottom-right) */
int ui_resize_grip_hit(ManagedWindow *win, int x, int y);

/* Toolbar functions */
void ui_toolbar_update_hover(int mouse_x, int mouse_y);
const char* ui_toolbar_handle_click(int mouse_x, int mouse_y);

/* Execute dialog */
void ui_show_exe_dialog(void);
void ui_hide_exe_dialog(void);
int ui_exe_dialog_visible(void);
Window ui_exe_dialog_window(void);
void ui_exe_dialog_handle_key(XKeyEvent *ev);
void ui_exe_dialog_draw(void);

#endif /* UI_H */
