/* Cortex Window Manager - Window Management */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include "window.h"
#include "wm.h"
#include "ui.h"

#define MAX_WINDOWS 100

static Display *display = NULL;
static ManagedWindow windows[MAX_WINDOWS];
static int window_count = 0;
static ManagedWindow *focused_window = NULL;

/* Atom for custom window type property */
static Atom atom_cortex_window_type = 0;

/* Initialize window manager */
void window_init(Display *dpy) {
    display = dpy;
    window_count = 0;
    focused_window = NULL;
    memset(windows, 0, sizeof(windows));

    /* Initialize atom for window type detection */
    atom_cortex_window_type = XInternAtom(display, "_CORTEX_WINDOW_TYPE", False);

    printf("window_init() - Window management initialized\n");
}

/* Detect window type from X11 properties */
static WindowType detect_window_type(Window client) {
    Atom actual_type;
    int actual_format;
    unsigned long nitems, bytes_after;
    unsigned char *data = NULL;

    /* First check our custom _CORTEX_WINDOW_TYPE property */
    int result = XGetWindowProperty(display, client, atom_cortex_window_type,
                                    0, 1, False, XA_CARDINAL,
                                    &actual_type, &actual_format,
                                    &nitems, &bytes_after, &data);

    if (result == Success && data && nitems > 0) {
        WindowType type = (WindowType)(*(long*)data);
        XFree(data);
        printf("  Window has _CORTEX_WINDOW_TYPE = %d\n", type);
        return type;
    }
    if (data) XFree(data);

    /* Check WM_TRANSIENT_FOR - dialogs are transient */
    Window transient_for = None;
    if (XGetTransientForHint(display, client, &transient_for)) {
        if (transient_for != None) {
            printf("  Window is transient (dialog)\n");
            return WIN_DIALOG;
        }
    }

    /* Default to normal window */
    return WIN_NORMAL;
}

/* Get window title via WM_NAME or _NET_WM_NAME */
static void get_window_title(Window win, char *title, int max_len) {
    XTextProperty text_prop;

    if (XGetWMName(display, win, &text_prop) && text_prop.value) {
        strncpy(title, (char*)text_prop.value, max_len - 1);
        title[max_len - 1] = '\0';
        XFree(text_prop.value);
    } else {
        strncpy(title, "Untitled", max_len - 1);
    }
}

/* Manage a new window (reparent it) */
void window_manage(Window client) {
    if (window_count >= MAX_WINDOWS) {
        fprintf(stderr, "Too many windows!\n");
        return;
    }

    /* Check if we already manage this window */
    if (window_find_by_client(client)) {
        printf("Window %lu already managed\n", client);
        return;
    }

    /* Get window geometry */
    XWindowAttributes attr;
    if (!XGetWindowAttributes(display, client, &attr)) {
        fprintf(stderr, "Failed to get window attributes\n");
        return;
    }

    /* Skip override-redirect windows (popups, menus, etc.) */
    if (attr.override_redirect) {
        printf("Skipping override-redirect window %lu\n", client);
        XMapWindow(display, client);
        return;
    }

    /* Detect window type */
    WindowType win_type = detect_window_type(client);

    /* Calculate frame position and size */
    int frame_x = attr.x;
    int frame_y = attr.y;
    int frame_width = attr.width;
    int frame_height = attr.height + TITLEBAR_HEIGHT + WINDOW_STATUSBAR_HEIGHT;

    /* Ensure window is within work area */
    int work_x, work_y, work_w, work_h;
    ui_get_work_area(&work_x, &work_y, &work_w, &work_h);

    if (frame_x < work_x) frame_x = work_x;
    if (frame_y < work_y) frame_y = work_y;
    if (frame_x + frame_width > work_x + work_w) {
        frame_x = work_x + (work_w - frame_width) / 2;
    }
    if (frame_y + frame_height > work_y + work_h) {
        frame_y = work_y + (work_h - frame_height) / 2;
    }

    /* Create frame window */
    Window root = wm_get_root();
    int scr = wm_get_screen();

    Window frame = XCreateSimpleWindow(
        display, root,
        frame_x, frame_y,
        frame_width, frame_height,
        1,                                      /* border width */
        BlackPixel(display, scr),               /* border color */
        0x2d2d2d                                /* background - dark gray */
    );

    /* Select events on frame */
    XSelectInput(display, frame,
        SubstructureRedirectMask |
        SubstructureNotifyMask |
        ButtonPressMask |
        ButtonReleaseMask |
        PointerMotionMask |
        ExposureMask |
        EnterWindowMask
    );

    /* Reparent client into frame */
    XReparentWindow(display, client, frame, 0, TITLEBAR_HEIGHT);

    /* CRITICAL: Grab button clicks on client window to intercept focus clicks */
    XGrabButton(display, Button1, AnyModifier, client,
                True, ButtonPressMask,
                GrabModeSync, GrabModeAsync, None, None);

    /* Watch the client for title (WM_NAME/_NET_WM_NAME) changes so the titlebar
     * stays in sync after the initial map. */
    XSelectInput(display, client, PropertyChangeMask);

    /* Map both windows */
    XMapWindow(display, frame);
    XMapWindow(display, client);

    /* Add to windows array */
    ManagedWindow *win = &windows[window_count++];
    win->client_window = client;
    win->frame_window = frame;
    win->x = frame_x;
    win->y = frame_y;
    win->width = frame_width;
    win->height = frame_height;
    win->focused = 0;
    win->type = win_type;

    /* Get window title */
    get_window_title(client, win->title, MAX_TITLE_LEN);

    printf("window_manage() - Managed %s '%s' (client: %lu, frame: %lu)\n",
           win_type == WIN_DIALOG ? "dialog" : "window",
           win->title, client, frame);
    printf("  Position: %d,%d  Size: %dx%d\n", frame_x, frame_y, frame_width, frame_height);

    /* Draw titlebar and statusbar */
    ui_draw_titlebar(win);
    ui_draw_window_statusbar(win);

    /* CRITICAL - Focus the new window! */
    window_focus(win);
}

/* ============================================== */
/* CRITICAL: Set keyboard focus to a window      */
/* THIS IS THE KEY FUNCTION THAT WAS MISSING!    */
/* ============================================== */
void window_focus(ManagedWindow *win) {
    if (!win) return;

    printf("window_focus() - Focusing '%s'\n", win->title);

    /* Unfocus old window */
    if (focused_window && focused_window != win) {
        focused_window->focused = 0;
        /* Redraw old titlebar with unfocused color */
        ui_draw_titlebar(focused_window);
    }

    /* Focus new window */
    win->focused = 1;
    focused_window = win;

    /* ============================================== */
    /* THIS IS THE CRITICAL PART THAT WAS MISSING!!! */
    /* ============================================== */
    XSetInputFocus(display, win->client_window, RevertToPointerRoot, CurrentTime);

    /* Raise window to top */
    XRaiseWindow(display, win->frame_window);

    /* Redraw titlebar with focused color */
    ui_draw_titlebar(win);

    /* Flush to ensure focus is set immediately */
    XFlush(display);

    printf("  -> XSetInputFocus() called on client %lu\n", win->client_window);
}

/* Find window at position */
ManagedWindow* window_at_position(int x, int y) {
    /* Search in reverse order (top windows first) */
    for (int i = window_count - 1; i >= 0; i--) {
        ManagedWindow *win = &windows[i];
        if (x >= win->x && x < win->x + win->width &&
            y >= win->y && y < win->y + win->height) {
            return win;
        }
    }
    return NULL;
}

/* Find managed window by client Window */
ManagedWindow* window_find_by_client(Window client) {
    for (int i = 0; i < window_count; i++) {
        if (windows[i].client_window == client) {
            return &windows[i];
        }
    }
    return NULL;
}

/* Find managed window by frame Window */
ManagedWindow* window_find_by_frame(Window frame) {
    for (int i = 0; i < window_count; i++) {
        if (windows[i].frame_window == frame) {
            return &windows[i];
        }
    }
    return NULL;
}

/* Move window */
void window_move(ManagedWindow *win, int x, int y) {
    if (!win) return;

    win->x = x;
    win->y = y;
    XMoveWindow(display, win->frame_window, x, y);
}

/* Resize window (bottom-right) */
void window_resize(ManagedWindow *win, int new_width, int new_height) {
    if (!win) return;

    /* Minimum size constraints */
    if (new_width < 200) new_width = 200;
    if (new_height < 100 + TITLEBAR_HEIGHT + WINDOW_STATUSBAR_HEIGHT) {
        new_height = 100 + TITLEBAR_HEIGHT + WINDOW_STATUSBAR_HEIGHT;
    }

    win->width = new_width;
    win->height = new_height;

    /* Resize frame */
    XResizeWindow(display, win->frame_window, new_width, new_height);

    /* Resize client (without titlebar and statusbar) */
    int client_height = new_height - TITLEBAR_HEIGHT - WINDOW_STATUSBAR_HEIGHT;
    XResizeWindow(display, win->client_window, new_width, client_height);

    /* Redraw decorations */
    ui_draw_titlebar(win);
    ui_draw_window_statusbar(win);

    XFlush(display);
}

/* Close window */
void window_close(ManagedWindow *win) {
    if (!win) return;

    printf("window_close() - Closing '%s'\n", win->title);

    /* Try WM_DELETE_WINDOW protocol first */
    Atom wm_protocols = XInternAtom(display, "WM_PROTOCOLS", False);
    Atom wm_delete = XInternAtom(display, "WM_DELETE_WINDOW", False);

    Atom *protocols;
    int n_protocols;
    int supports_delete = 0;

    if (XGetWMProtocols(display, win->client_window, &protocols, &n_protocols)) {
        for (int i = 0; i < n_protocols; i++) {
            if (protocols[i] == wm_delete) {
                supports_delete = 1;
                break;
            }
        }
        XFree(protocols);
    }

    if (supports_delete) {
        /* Send WM_DELETE_WINDOW message */
        XEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.xclient.type = ClientMessage;
        ev.xclient.window = win->client_window;
        ev.xclient.message_type = wm_protocols;
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = wm_delete;
        ev.xclient.data.l[1] = CurrentTime;
        XSendEvent(display, win->client_window, False, NoEventMask, &ev);
        printf("  Sent WM_DELETE_WINDOW\n");
    } else {
        /* Force kill */
        XKillClient(display, win->client_window);
        printf("  Killed client\n");
    }
}

/* Unmanage window (when it closes) */
void window_unmanage(Window client) {
    int found = -1;
    for (int i = 0; i < window_count; i++) {
        if (windows[i].client_window == client) {
            found = i;
            break;
        }
    }

    if (found < 0) return;

    ManagedWindow *win = &windows[found];
    printf("window_unmanage() - Unmanaging '%s'\n", win->title);

    /* Clear focused if this was focused */
    if (focused_window == win) {
        focused_window = NULL;
    }

    /* Destroy frame */
    XDestroyWindow(display, win->frame_window);

    /* Remove from array by shifting */
    for (int i = found; i < window_count - 1; i++) {
        windows[i] = windows[i + 1];
    }
    window_count--;

    /* Focus another window if available */
    if (window_count > 0 && !focused_window) {
        window_focus(&windows[window_count - 1]);
    }
}

/* Re-read a managed window's title (e.g. after a WM_NAME change) and redraw */
void window_update_title(Window client) {
    ManagedWindow *win = window_find_by_client(client);
    if (!win) return;

    get_window_title(client, win->title, MAX_TITLE_LEN);
    ui_draw_titlebar(win);
}

/* Get focused window */
ManagedWindow* window_get_focused(void) {
    return focused_window;
}

/* Get window count (for IPC) */
int window_get_count(void) {
    return window_count;
}

/* Get window by index (for IPC) */
ManagedWindow* window_get(int index) {
    if (index < 0 || index >= window_count) return NULL;
    return &windows[index];
}
