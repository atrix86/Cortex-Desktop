#ifndef WINDOW_H
#define WINDOW_H

#include <X11/Xlib.h>

/* Window Management - Reparenting and FOCUS handling */

#define MAX_TITLE_LEN 256

/* Window types */
typedef enum {
    WIN_NORMAL,     /* Standard program window - has resize grip */
    WIN_DIALOG,     /* Dialog window - no resize, can be IPC controlled */
    WIN_TOOL,       /* Tool window - always on top (future) */
    WIN_SPLASH      /* Splash screen - no decorations (future) */
} WindowType;

/* Managed window structure */
typedef struct {
    Window client_window;   /* The actual application window */
    Window frame_window;    /* Our frame with titlebar */
    int x, y;              /* Position */
    int width, height;     /* Size */
    char title[MAX_TITLE_LEN]; /* Window title */
    int focused;           /* Is this window focused? */
    WindowType type;       /* Window type for different behavior */
} ManagedWindow;

/* Initialize window manager */
void window_init(Display *dpy);

/* Manage a new window (reparent it) */
void window_manage(Window client);

/* CRITICAL: Set keyboard focus to a window */
void window_focus(ManagedWindow *win);

/* Find window at position */
ManagedWindow* window_at_position(int x, int y);

/* Find managed window by client or frame Window */
ManagedWindow* window_find_by_client(Window client);
ManagedWindow* window_find_by_frame(Window frame);

/* Move window */
void window_move(ManagedWindow *win, int x, int y);

/* Resize window (bottom-right) */
void window_resize(ManagedWindow *win, int new_width, int new_height);

/* Close window */
void window_close(ManagedWindow *win);

/* Re-read a managed window's title and redraw its titlebar */
void window_update_title(Window client);

/* Unmanage window (when it closes) */
void window_unmanage(Window client);

/* Get focused window */
ManagedWindow* window_get_focused(void);

/* Get window count and access by index (for IPC) */
int window_get_count(void);
ManagedWindow* window_get(int index);

#endif /* WINDOW_H */
