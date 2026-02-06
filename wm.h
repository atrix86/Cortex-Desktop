#ifndef WM_H
#define WM_H

#include <X11/Xlib.h>

/* WM Core - Handles X11 connection and event loop */

/* Initialize WM */
int wm_init(void);

/* Cleanup WM */
void wm_cleanup(void);

/* Become the window manager (register with X) */
int wm_become_wm(void);

/* Main event loop */
void wm_event_loop(void);

/* Get display */
Display* wm_get_display(void);

/* Get root window */
Window wm_get_root(void);

/* Get screen number */
int wm_get_screen(void);

/* Get screen dimensions */
void wm_get_screen_size(int *width, int *height);

#endif /* WM_H */
