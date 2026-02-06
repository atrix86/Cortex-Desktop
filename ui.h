#ifndef UI_H
#define UI_H

#include <X11/Xlib.h>
#include "window.h"

/* UI Rendering with Cairo */

#define TOOLBAR_HEIGHT 50
#define STATUSBAR_HEIGHT 30
#define TITLEBAR_HEIGHT 30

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

#endif /* UI_H */
