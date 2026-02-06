/* ccmd - Cortex Command Client
 * Send IPC commands to Cortex WM and receive responses
 *
 * Usage:
 *   ccmd exit                    - Shutdown WM
 *   ccmd list                    - List all windows (JSON)
 *   ccmd focus <window_id>       - Focus window
 *   ccmd close <window_id>       - Close window
 *   ccmd focused                 - Get focused window (JSON)
 *   ccmd move <id> <x> <y>       - Move window
 *   ccmd resize <id> <w> <h>     - Resize window
 *   ccmd spawn <command>         - Spawn a program
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xatom.h>

/* IPC Commands - must match wm.c */
#define CORTEX_CMD_EXIT         1
#define CORTEX_CMD_LIST_WINDOWS 2
#define CORTEX_CMD_FOCUS_WINDOW 3
#define CORTEX_CMD_CLOSE_WINDOW 4
#define CORTEX_CMD_SPAWN        5
#define CORTEX_CMD_GET_FOCUSED  6
#define CORTEX_CMD_MOVE_WINDOW  7
#define CORTEX_CMD_RESIZE_WINDOW 8

static Display *display;
static Window root;
static Atom atom_cortex_cmd;
static Atom atom_cortex_response;
static Atom atom_cortex_spawn;

/* Send command to WM */
static void send_cmd(int cmd, long arg1, long arg2, long arg3) {
    XEvent ev;
    memset(&ev, 0, sizeof(ev));

    ev.xclient.type = ClientMessage;
    ev.xclient.window = root;
    ev.xclient.message_type = atom_cortex_cmd;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = cmd;
    ev.xclient.data.l[1] = arg1;
    ev.xclient.data.l[2] = arg2;
    ev.xclient.data.l[3] = arg3;
    ev.xclient.data.l[4] = 0;

    XSendEvent(display, root, False, SubstructureRedirectMask, &ev);
    XFlush(display);
}

/* Read response from WM (with timeout) */
static char* read_response(int timeout_ms) {
    static char buffer[4096];
    int waited = 0;
    int interval = 10;  /* 10ms polling interval */

    while (waited < timeout_ms) {
        Atom actual_type;
        int actual_format;
        unsigned long nitems, bytes_after;
        unsigned char *data = NULL;

        int result = XGetWindowProperty(display, root, atom_cortex_response,
                                        0, 4096, False, XA_STRING,
                                        &actual_type, &actual_format,
                                        &nitems, &bytes_after, &data);

        if (result == Success && data && nitems > 0) {
            strncpy(buffer, (char*)data, sizeof(buffer) - 1);
            buffer[sizeof(buffer) - 1] = '\0';
            XFree(data);

            /* Clear the response property */
            XDeleteProperty(display, root, atom_cortex_response);
            XFlush(display);

            return buffer;
        }

        if (data) XFree(data);

        usleep(interval * 1000);
        waited += interval;
    }

    return NULL;
}

static void usage(const char *prog) {
    fprintf(stderr, "Usage: %s <command> [args...]\n", prog);
    fprintf(stderr, "\nCommands:\n");
    fprintf(stderr, "  exit                    Shutdown Cortex WM\n");
    fprintf(stderr, "  list                    List all windows (JSON)\n");
    fprintf(stderr, "  focus <window_id>       Focus a window\n");
    fprintf(stderr, "  close <window_id>       Close a window\n");
    fprintf(stderr, "  focused                 Get focused window (JSON)\n");
    fprintf(stderr, "  move <id> <x> <y>       Move window to position\n");
    fprintf(stderr, "  resize <id> <w> <h>     Resize window\n");
    fprintf(stderr, "  spawn <command>         Spawn a program\n");
    fprintf(stderr, "\nExamples:\n");
    fprintf(stderr, "  %s list\n", prog);
    fprintf(stderr, "  %s focus 12345678\n", prog);
    fprintf(stderr, "  %s spawn firefox\n", prog);
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        usage(argv[0]);
        return 1;
    }

    /* Open display */
    display = XOpenDisplay(NULL);
    if (!display) {
        fprintf(stderr, "Cannot open display\n");
        return 1;
    }

    root = DefaultRootWindow(display);

    /* Get atoms */
    atom_cortex_cmd = XInternAtom(display, "_CORTEX_CMD", False);
    atom_cortex_response = XInternAtom(display, "_CORTEX_RESPONSE", False);
    atom_cortex_spawn = XInternAtom(display, "_CORTEX_SPAWN", False);

    /* Clear any old response */
    XDeleteProperty(display, root, atom_cortex_response);
    XFlush(display);

    const char *cmd = argv[1];
    char *response;

    if (strcmp(cmd, "exit") == 0) {
        send_cmd(CORTEX_CMD_EXIT, 0, 0, 0);
        response = read_response(1000);
        if (response) printf("%s\n", response);

    } else if (strcmp(cmd, "list") == 0) {
        send_cmd(CORTEX_CMD_LIST_WINDOWS, 0, 0, 0);
        response = read_response(1000);
        if (response) printf("%s\n", response);
        else fprintf(stderr, "No response from WM\n");

    } else if (strcmp(cmd, "focused") == 0) {
        send_cmd(CORTEX_CMD_GET_FOCUSED, 0, 0, 0);
        response = read_response(1000);
        if (response) printf("%s\n", response);
        else fprintf(stderr, "No response from WM\n");

    } else if (strcmp(cmd, "focus") == 0) {
        if (argc < 3) {
            fprintf(stderr, "Usage: %s focus <window_id>\n", argv[0]);
            return 1;
        }
        long wid = strtol(argv[2], NULL, 0);
        send_cmd(CORTEX_CMD_FOCUS_WINDOW, wid, 0, 0);
        response = read_response(1000);
        if (response) printf("%s\n", response);

    } else if (strcmp(cmd, "close") == 0) {
        if (argc < 3) {
            fprintf(stderr, "Usage: %s close <window_id>\n", argv[0]);
            return 1;
        }
        long wid = strtol(argv[2], NULL, 0);
        send_cmd(CORTEX_CMD_CLOSE_WINDOW, wid, 0, 0);
        response = read_response(1000);
        if (response) printf("%s\n", response);

    } else if (strcmp(cmd, "move") == 0) {
        if (argc < 5) {
            fprintf(stderr, "Usage: %s move <window_id> <x> <y>\n", argv[0]);
            return 1;
        }
        long wid = strtol(argv[2], NULL, 0);
        long x = strtol(argv[3], NULL, 0);
        long y = strtol(argv[4], NULL, 0);
        send_cmd(CORTEX_CMD_MOVE_WINDOW, wid, x, y);
        response = read_response(1000);
        if (response) printf("%s\n", response);

    } else if (strcmp(cmd, "resize") == 0) {
        if (argc < 5) {
            fprintf(stderr, "Usage: %s resize <window_id> <width> <height>\n", argv[0]);
            return 1;
        }
        long wid = strtol(argv[2], NULL, 0);
        long w = strtol(argv[3], NULL, 0);
        long h = strtol(argv[4], NULL, 0);
        send_cmd(CORTEX_CMD_RESIZE_WINDOW, wid, w, h);
        response = read_response(1000);
        if (response) printf("%s\n", response);

    } else if (strcmp(cmd, "spawn") == 0) {
        if (argc < 3) {
            fprintf(stderr, "Usage: %s spawn <command>\n", argv[0]);
            return 1;
        }
        /* Build command string from remaining args */
        char spawn_cmd[1024] = "";
        for (int i = 2; i < argc; i++) {
            if (i > 2) strcat(spawn_cmd, " ");
            strcat(spawn_cmd, argv[i]);
        }
        /* Set command in _CORTEX_SPAWN property */
        XChangeProperty(display, root, atom_cortex_spawn,
                        XA_STRING, 8, PropModeReplace,
                        (unsigned char*)spawn_cmd, strlen(spawn_cmd));
        XFlush(display);
        /* Send spawn command */
        send_cmd(CORTEX_CMD_SPAWN, 0, 0, 0);
        response = read_response(1000);
        if (response) printf("%s\n", response);

    } else {
        fprintf(stderr, "Unknown command: %s\n", cmd);
        usage(argv[0]);
        XCloseDisplay(display);
        return 1;
    }

    XCloseDisplay(display);
    return 0;
}
