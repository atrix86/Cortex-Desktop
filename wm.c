/* Cortex Window Manager - WM Core */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <libgen.h>
#include <limits.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/cursorfont.h>
#include "wm.h"
#include "window.h"
#include "ui.h"

/* Base directory of the executable (for resolving tool paths) */
static char exe_dir[PATH_MAX] = ".";

static Display *display = NULL;
static int screen;
static Window root;
static int screen_width, screen_height;
static int running = 1;

/* IPC Atoms */
static Atom atom_cortex_cmd;      /* _CORTEX_CMD - command message */
static Atom atom_cortex_response; /* _CORTEX_RESPONSE - response property */
static Atom atom_cortex_spawn;    /* _CORTEX_SPAWN - spawn command string */

/* IPC Commands (sent in data.l[0]) */
#define CORTEX_CMD_EXIT         1
#define CORTEX_CMD_LIST_WINDOWS 2
#define CORTEX_CMD_FOCUS_WINDOW 3
#define CORTEX_CMD_CLOSE_WINDOW 4
#define CORTEX_CMD_SPAWN        5
#define CORTEX_CMD_GET_FOCUSED  6
#define CORTEX_CMD_MOVE_WINDOW  7
#define CORTEX_CMD_RESIZE_WINDOW 8

/* For drag operations */
static int drag_start_x, drag_start_y;
static int drag_window_x, drag_window_y;
static ManagedWindow *drag_window = NULL;

/* For resize operations */
static int resize_active = 0;
static int resize_start_x, resize_start_y;
static int resize_original_width, resize_original_height;
static ManagedWindow *resize_window = NULL;

/* Error handler to detect if another WM is running */
static int wm_detected = 0;
static int on_wm_detected(Display *dpy, XErrorEvent *ev) {
    (void)dpy;
    (void)ev;
    wm_detected = 1;
    return 0;
}

/* Default error handler */
static int on_x_error(Display *dpy, XErrorEvent *ev) {
    (void)dpy;
    /* Ignore BadWindow errors - windows can disappear */
    if (ev->error_code == BadWindow) {
        return 0;
    }
    printf("X Error: request=%d, error=%d\n", ev->request_code, ev->error_code);
    return 0;
}

/* Initialize WM */
int wm_init(void) {
    /* Resolve executable directory for tool paths */
    char exe_path[PATH_MAX];
    ssize_t len = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
    if (len > 0) {
        exe_path[len] = '\0';
        char *dir = dirname(exe_path);
        strncpy(exe_dir, dir, sizeof(exe_dir) - 1);
        exe_dir[sizeof(exe_dir) - 1] = '\0';
    }

    display = XOpenDisplay(NULL);
    if (!display) {
        fprintf(stderr, "Cannot open display\n");
        return -1;
    }

    screen = DefaultScreen(display);
    root = RootWindow(display, screen);
    screen_width = DisplayWidth(display, screen);
    screen_height = DisplayHeight(display, screen);

    /* Initialize IPC atoms */
    atom_cortex_cmd = XInternAtom(display, "_CORTEX_CMD", False);
    atom_cortex_response = XInternAtom(display, "_CORTEX_RESPONSE", False);
    atom_cortex_spawn = XInternAtom(display, "_CORTEX_SPAWN", False);

    printf("wm_init() - Display opened: %dx%d\n", screen_width, screen_height);
    printf("wm_init() - IPC atoms initialized\n");
    return 0;
}

/* Cleanup WM */
void wm_cleanup(void) {
    if (display) {
        XCloseDisplay(display);
        display = NULL;
    }
    printf("wm_cleanup() - Display closed\n");
}

/* Become the window manager */
int wm_become_wm(void) {
    /* Set temporary error handler to detect other WM */
    wm_detected = 0;
    XSetErrorHandler(on_wm_detected);

    /* Try to select SubstructureRedirect on root - only one WM can do this */
    XSelectInput(display, root,
        SubstructureRedirectMask |  /* Intercept MapRequest, ConfigureRequest */
        SubstructureNotifyMask |    /* Get MapNotify, UnmapNotify, DestroyNotify */
        ButtonPressMask |           /* Get button presses on root */
        ButtonReleaseMask |
        PointerMotionMask |
        ExposureMask
    );
    XSync(display, False);

    if (wm_detected) {
        fprintf(stderr, "Another window manager is already running!\n");
        return -1;
    }

    /* Set the real error handler */
    XSetErrorHandler(on_x_error);

    /* Set a nice cursor (arrow instead of X) */
    Cursor cursor = XCreateFontCursor(display, XC_left_ptr);
    XDefineCursor(display, root, cursor);

    printf("wm_become_wm() - Registered as window manager\n");
    return 0;
}

/* Forward declaration for spawn */
static void spawn(const char *cmd);

/* Escape a string for safe JSON embedding (handles ", \, control chars) */
static void json_escape_string(const char *src, char *dst, size_t dst_size) {
    size_t j = 0;
    for (size_t i = 0; src[i] && j < dst_size - 2; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') {
            if (j + 2 >= dst_size - 1) break;
            dst[j++] = '\\';
            dst[j++] = c;
        } else if (c == '\n') {
            if (j + 2 >= dst_size - 1) break;
            dst[j++] = '\\';
            dst[j++] = 'n';
        } else if (c == '\r') {
            if (j + 2 >= dst_size - 1) break;
            dst[j++] = '\\';
            dst[j++] = 'r';
        } else if (c == '\t') {
            if (j + 2 >= dst_size - 1) break;
            dst[j++] = '\\';
            dst[j++] = 't';
        } else if (c < 0x20) {
            /* Other control chars: skip */
            continue;
        } else {
            dst[j++] = c;
        }
    }
    dst[j] = '\0';
}

/* IPC: Set response property on root window */
static void ipc_set_response(const char *response) {
    XChangeProperty(display, root, atom_cortex_response,
                    XA_STRING, 8, PropModeReplace,
                    (unsigned char *)response, strlen(response));
    XFlush(display);
    printf("IPC Response: %s\n", response);
}

/* IPC: Handle incoming command */
static void handle_client_message(XClientMessageEvent *ev) {
    if (ev->message_type != atom_cortex_cmd) {
        return;  /* Not our command */
    }

    int cmd = ev->data.l[0];
    long arg1 = ev->data.l[1];
    long arg2 = ev->data.l[2];
    long arg3 = ev->data.l[3];
    char response[1024];

    printf("IPC Command received: %d (args: %ld, %ld, %ld)\n", cmd, arg1, arg2, arg3);

    switch (cmd) {
        case CORTEX_CMD_EXIT:
            ipc_set_response("OK:exit");
            running = 0;
            break;

        case CORTEX_CMD_LIST_WINDOWS: {
            /* Build JSON-like list of windows with bounds checking */
            size_t remaining = sizeof(response) - 1;
            char *p = response;
            int written = snprintf(p, remaining, "[");
            if (written > 0 && (size_t)written < remaining) {
                p += written;
                remaining -= written;
            }
            int count = window_get_count();
            for (int i = 0; i < count && remaining > 100; i++) {
                ManagedWindow *win = window_get(i);
                if (win) {
                    /* Escape title for valid JSON */
                    char safe_title[128];
                    json_escape_string(win->title, safe_title, sizeof(safe_title));

                    written = snprintf(p, remaining, "%s{\"id\":%lu,\"title\":\"%s\",\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"focused\":%d}",
                                 i > 0 ? "," : "",
                                 win->client_window, safe_title,
                                 win->x, win->y, win->width, win->height,
                                 win->focused);
                    if (written > 0 && (size_t)written < remaining) {
                        p += written;
                        remaining -= written;
                    }
                }
            }
            snprintf(p, remaining, "]");
            ipc_set_response(response);
            break;
        }

        case CORTEX_CMD_FOCUS_WINDOW: {
            ManagedWindow *win = window_find_by_client((Window)arg1);
            if (win) {
                window_focus(win);
                ipc_set_response("OK:focused");
            } else {
                ipc_set_response("ERR:window not found");
            }
            break;
        }

        case CORTEX_CMD_CLOSE_WINDOW: {
            ManagedWindow *win = window_find_by_client((Window)arg1);
            if (win) {
                window_close(win);
                ipc_set_response("OK:closed");
            } else {
                ipc_set_response("ERR:window not found");
            }
            break;
        }

        case CORTEX_CMD_SPAWN: {
            /* Read command from _CORTEX_SPAWN property on root */
            Atom actual_type;
            int actual_format;
            unsigned long nitems, bytes_after;
            unsigned char *cmd_data = NULL;

            int result = XGetWindowProperty(display, root, atom_cortex_spawn,
                                            0, 1024, True, XA_STRING,
                                            &actual_type, &actual_format,
                                            &nitems, &bytes_after, &cmd_data);

            if (result == Success && cmd_data && nitems > 0) {
                char *cmd = (char*)cmd_data;
                printf("IPC Spawn: %s\n", cmd);
                spawn(cmd);
                XFree(cmd_data);
                ipc_set_response("OK:spawned");
            } else {
                if (cmd_data) XFree(cmd_data);
                ipc_set_response("ERR:no command in _CORTEX_SPAWN");
            }
            break;
        }

        case CORTEX_CMD_GET_FOCUSED: {
            ManagedWindow *win = window_get_focused();
            if (win) {
                char safe_title[128];
                json_escape_string(win->title, safe_title, sizeof(safe_title));
                snprintf(response, sizeof(response),
                         "{\"id\":%lu,\"title\":\"%s\",\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d}",
                         win->client_window, safe_title,
                         win->x, win->y, win->width, win->height);
                ipc_set_response(response);
            } else {
                ipc_set_response("null");
            }
            break;
        }

        case CORTEX_CMD_MOVE_WINDOW: {
            ManagedWindow *win = window_find_by_client((Window)arg1);
            if (win) {
                window_move(win, (int)arg2, (int)arg3);
                ipc_set_response("OK:moved");
            } else {
                ipc_set_response("ERR:window not found");
            }
            break;
        }

        case CORTEX_CMD_RESIZE_WINDOW: {
            ManagedWindow *win = window_find_by_client((Window)arg1);
            if (win) {
                window_resize(win, (int)arg2, (int)arg3);
                ipc_set_response("OK:resized");
            } else {
                ipc_set_response("ERR:window not found");
            }
            break;
        }

        default:
            snprintf(response, sizeof(response), "ERR:unknown command %d", cmd);
            ipc_set_response(response);
            break;
    }
}

/* Event handlers */
static void handle_toolbar_action(const char *action);

static void handle_map_request(XMapRequestEvent *ev) {
    printf("MapRequest for window %lu\n", ev->window);
    window_manage(ev->window);
}

static void handle_unmap_notify(XUnmapEvent *ev) {
    /* Only handle if it's a client window we manage */
    ManagedWindow *win = window_find_by_client(ev->window);
    if (win) {
        printf("UnmapNotify for managed window %lu\n", ev->window);
        window_unmanage(ev->window);
    }
}

static void handle_destroy_notify(XDestroyWindowEvent *ev) {
    ManagedWindow *win = window_find_by_client(ev->window);
    if (win) {
        printf("DestroyNotify for managed window %lu\n", ev->window);
        window_unmanage(ev->window);
    }
}

static void handle_button_press(XButtonEvent *ev) {
    printf("ButtonPress at %d,%d (window: %lu)\n", ev->x_root, ev->y_root, ev->window);

    /* Check toolbar click */
    const char *toolbar_action = ui_toolbar_handle_click(ev->x_root, ev->y_root);
    if (toolbar_action) {
        handle_toolbar_action(toolbar_action);
        return;
    }

    /* Find window by frame, client, or position */
    ManagedWindow *win = window_find_by_frame(ev->window);
    if (!win) {
        win = window_find_by_client(ev->window);
    }
    if (!win) {
        win = window_at_position(ev->x_root, ev->y_root);
    }

    if (win) {
        /* CRITICAL: Focus the window! */
        window_focus(win);

        /* Pointer position relative to the frame's top-left. Derived from root
         * coordinates so it is correct no matter whether the event was reported
         * against the frame, the (reparented) client, or the root window - all
         * three lookup paths above feed into this. Using ev->x/ev->y directly
         * would be client-relative or root-relative in those cases. */
        int fx = ev->x_root - win->x;
        int fy = ev->y_root - win->y;

        /* Check if click is on close button */
        if (ui_titlebar_close_button_hit(win, fx, fy)) {
            printf("Close button clicked!\n");
            window_close(win);
            return;
        }

        /* Check if click is on resize grip (bottom-right) */
        if (ui_resize_grip_hit(win, fx, fy)) {
            resize_active = 1;
            resize_window = win;
            resize_start_x = ev->x_root;
            resize_start_y = ev->y_root;
            resize_original_width = win->width;
            resize_original_height = win->height;
            printf("Starting resize on window\n");
            return;
        }

        /* Check if click is on titlebar (for dragging) */
        if (fy < TITLEBAR_HEIGHT) {
            drag_window = win;
            drag_start_x = ev->x_root;
            drag_start_y = ev->y_root;
            drag_window_x = win->x;
            drag_window_y = win->y;
            printf("Starting drag on window\n");
        }

        /* Pass click through to client */
        XAllowEvents(display, ReplayPointer, CurrentTime);
    }
}

static void handle_button_release(XButtonEvent *ev) {
    (void)ev;
    if (resize_active) {
        printf("Resize ended\n");
        resize_active = 0;
        resize_window = NULL;
        return;
    }
    if (drag_window) {
        printf("Drag ended\n");
        drag_window = NULL;
    }
}

/* Spawn a program */
static void spawn(const char *cmd) {
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return;
    }
    if (pid == 0) {
        setsid();
        execlp("/bin/sh", "sh", "-c", cmd, NULL);
        exit(1);
    }
}

/* Handle toolbar button actions */
static void handle_toolbar_action(const char *action) {
    printf("Toolbar action: %s\n", action);

    if (strcmp(action, "mcp") == 0) {
        char path[PATH_MAX + 32];
        snprintf(path, sizeof(path), "%s/tools/cmcp", exe_dir);
        printf("MCP button - launching %s\n", path);
        spawn(path);
    } else if (strcmp(action, "exe") == 0) {
        char path[PATH_MAX + 32];
        snprintf(path, sizeof(path), "%s/tools/cexe", exe_dir);
        printf("EXE button - launching %s\n", path);
        spawn(path);
    } else if (strcmp(action, "info") == 0) {
        printf("INFO button clicked - not implemented yet\n");
    } else if (strcmp(action, "exit") == 0) {
        printf("EXIT button clicked - shutting down\n");
        running = 0;  /* Clean shutdown via event loop */
    }
}

/* Handle key press */
static void handle_key_press(XKeyEvent *ev) {
    (void)ev;
    /* Reserved for future keyboard shortcuts */
}

static void handle_motion_notify(XMotionEvent *ev) {
    /* Update toolbar hover */
    ui_toolbar_update_hover(ev->x_root, ev->y_root);

    /* Handle resize */
    if (resize_active && resize_window) {
        int dx = ev->x_root - resize_start_x;
        int dy = ev->y_root - resize_start_y;
        int new_width = resize_original_width + dx;
        int new_height = resize_original_height + dy;
        window_resize(resize_window, new_width, new_height);
        return;
    }

    /* Handle drag */
    if (drag_window) {
        int dx = ev->x_root - drag_start_x;
        int dy = ev->y_root - drag_start_y;
        int new_x = drag_window_x + dx;
        int new_y = drag_window_y + dy;
        window_move(drag_window, new_x, new_y);
    }
}

static void handle_expose(XExposeEvent *ev) {
    if (ev->count != 0) return; /* Only handle last expose */

    /* Check if it's a frame window */
    ManagedWindow *win = window_find_by_frame(ev->window);
    if (win) {
        ui_draw_titlebar(win);
        ui_draw_window_statusbar(win);
    }
}

static void handle_configure_request(XConfigureRequestEvent *ev) {
    ManagedWindow *win = window_find_by_client(ev->window);

    if (win) {
        /* Managed window: the WM owns placement. Honor client size requests by
         * resizing the frame around the requested content size; ignore client
         * position requests. The client always lives at (0, TITLEBAR_HEIGHT). */
        if (ev->value_mask & (CWWidth | CWHeight)) {
            int content_w = (ev->value_mask & CWWidth)
                ? ev->width : win->width;
            int content_h = (ev->value_mask & CWHeight)
                ? ev->height
                : win->height - TITLEBAR_HEIGHT - WINDOW_STATUSBAR_HEIGHT;
            window_resize(win, content_w,
                          content_h + TITLEBAR_HEIGHT + WINDOW_STATUSBAR_HEIGHT);
        }

        /* Pin the client inside the frame and send it a ConfigureNotify so it
         * learns its real geometry (never the frame's root coordinates). */
        XWindowChanges changes;
        changes.x = 0;
        changes.y = TITLEBAR_HEIGHT;
        changes.width = win->width;
        changes.height = win->height - TITLEBAR_HEIGHT - WINDOW_STATUSBAR_HEIGHT;
        XConfigureWindow(display, win->client_window,
                         CWX | CWY | CWWidth | CWHeight, &changes);
    } else {
        /* Unmanaged window: grant the request verbatim */
        XWindowChanges changes;
        changes.x = ev->x;
        changes.y = ev->y;
        changes.width = ev->width;
        changes.height = ev->height;
        changes.border_width = ev->border_width;
        changes.sibling = ev->above;
        changes.stack_mode = ev->detail;
        XConfigureWindow(display, ev->window, ev->value_mask, &changes);
    }
}

static void handle_property_notify(XPropertyEvent *ev) {
    static Atom net_wm_name = None;
    if (net_wm_name == None) {
        net_wm_name = XInternAtom(display, "_NET_WM_NAME", False);
    }
    /* A window's title changed - refresh its titlebar */
    if (ev->atom == XA_WM_NAME || ev->atom == net_wm_name) {
        window_update_title(ev->window);
    }
}

/* Main event loop */
void wm_event_loop(void) {
    XEvent ev;

    printf("Entering event loop...\n");

    while (running) {
        XNextEvent(display, &ev);

        switch (ev.type) {
            case MapRequest:
                handle_map_request(&ev.xmaprequest);
                break;
            case UnmapNotify:
                handle_unmap_notify(&ev.xunmap);
                break;
            case DestroyNotify:
                handle_destroy_notify(&ev.xdestroywindow);
                break;
            case ButtonPress:
                handle_button_press(&ev.xbutton);
                break;
            case ButtonRelease:
                handle_button_release(&ev.xbutton);
                break;
            case KeyPress:
                handle_key_press(&ev.xkey);
                break;
            case MotionNotify:
                /* Compress motion events */
                while (XCheckTypedEvent(display, MotionNotify, &ev));
                handle_motion_notify(&ev.xmotion);
                break;
            case Expose:
                handle_expose(&ev.xexpose);
                break;
            case ConfigureRequest:
                handle_configure_request(&ev.xconfigurerequest);
                break;
            case PropertyNotify:
                handle_property_notify(&ev.xproperty);
                break;
            case ClientMessage:
                handle_client_message(&ev.xclient);
                break;
            default:
                break;
        }
    }
}

/* Get display */
Display* wm_get_display(void) {
    return display;
}

/* Get root window */
Window wm_get_root(void) {
    return root;
}

/* Get screen */
int wm_get_screen(void) {
    return screen;
}

/* Get screen dimensions */
void wm_get_screen_size(int *width, int *height) {
    if (width) *width = screen_width;
    if (height) *height = screen_height;
}

/* Called by window_unmanage() to clear stale pointers after array shift */
void wm_on_window_removed(void *removed_ptr) {
    if (drag_window == (ManagedWindow *)removed_ptr) {
        drag_window = NULL;
    }
    if (resize_window == (ManagedWindow *)removed_ptr) {
        resize_window = NULL;
        resize_active = 0;
    }
}
