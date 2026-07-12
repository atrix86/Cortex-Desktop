# Cortex-Desktop Architektur

**Vollständige technische Dokumentation basierend auf dem tatsächlichen Code.**

**Letzte Aktualisierung:** 2026-07-12
**Basis:** Code-Analyse (WM: 1.605 Zeilen C + 142 Zeilen Header · Tools: 3.162 Zeilen C + 823 Zeilen Python)

---

## System-Übersicht

```
┌──────────────────────────────────────────────────────────┐
│                    X11 DISPLAY SERVER                    │
└────────────────────────┬─────────────────────────────────┘
                         │ Xlib Protocol
┌────────────────────────┴─────────────────────────────────┐
│              CORTEX WINDOW MANAGER (C)                   │
│                                                           │
│  ┌──────────┐   ┌──────────┐   ┌──────────┐   ┌──────┐ │
│  │  main.c  │──▶│   wm.c   │──▶│ window.c │──▶│ ui.c │ │
│  │  90 LOC  │   │  648 LOC │   │  406 LOC │   │461LOC│ │
│  └──────────┘   └────┬─────┘   └─────┬────┘   └──┬───┘ │
│                      │                │            │     │
│              Event Loop       Reparenting    Cairo      │
│              IPC Handler      FOKUS-FIX!    Rendering   │
└──────────────────────┴──────────────┴────────────┴──────┘
                       │
         ┌─────────────┴─────────────┐
         │                           │
    X11 Properties            Unix Sockets
         │                           │
    ┌────▼─────┐              ┌─────▼──────┐
    │   ccmd   │              │ cbashd     │
    │ (Client) │              │ ctermd     │
    └──────────┘              │ cmcpd      │
                              └────────────┘
```

---

## 1. MAIN.C - Entry Point (90 Zeilen)

### Hauptfunktion

```c
int main(int argc, char *argv[])
```

**Initialisierungssequenz:**

1. **Signal Handler** (SIGCHLD)
   ```c
   struct sigaction sa;
   sa.sa_handler = sigchld_handler;
   sigemptyset(&sa.sa_mask);
   sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
   sigaction(SIGCHLD, &sa, NULL);
   ```
   - Verhindert Zombie-Prozesse
   - Reap mit `waitpid(-1, NULL, WNOHANG)`

2. **WM Initialisierung**
   ```c
   wm_init()          // X11 Display öffnen
   wm_become_wm()     // Als WM registrieren
   wm_get_screen_size(&screen_w, &screen_h)
   ```

3. **Subsystem Init**
   ```c
   window_init(wm_get_display())
   ui_init(wm_get_display(), screen_w, screen_h)
   ```

4. **Initiale Programme** (nach 1s delay)
   ```c
   spawn("xterm -title 'Terminal 1' -geometry 80x24+100+100");
   spawn("xterm -title 'Terminal 2' -geometry 80x24+300+200");
   ```

5. **Event Loop**
   ```c
   wm_event_loop();  // Blockiert bis Exit
   ```

6. **Cleanup**
   ```c
   ui_cleanup();
   wm_cleanup();
   ```

### Spawn-Funktion

```c
static void spawn(const char *cmd)
```

**Implementation:**
```c
if (fork() == 0) {
    setsid();  // Neue Session (detach from parent)
    execlp("/bin/sh", "sh", "-c", cmd, NULL);
    perror("execlp failed");
    exit(1);
}
```

**Wichtig:**
- `setsid()` trennt Child von Parent-Session
- `/bin/sh -c` erlaubt Shell-Syntax
- Parent wartet NICHT (non-blocking)

---

## 2. WM.C - Window Manager Core (648 Zeilen)

### 2.1 Globale Variablen

```c
static char exe_dir[PATH_MAX] = ".";  // Verzeichnis des Binaries (für Tool-Pfade)
static Display *display = NULL;
static int screen;
static Window root;
static int screen_width, screen_height;
static int running = 1;  // Event-Loop Flag
```

**exe_dir** wird in `wm_init()` per `readlink("/proc/self/exe")` aufgelöst — die
Toolbar-Aktionen starten `<exe_dir>/tools/cmcp` bzw. `<exe_dir>/tools/cexe`. Der WM ist
dadurch **relozierbar** (keine hartkodierten Installationspfade mehr).

### 2.2 IPC Atoms

```c
static Atom atom_cortex_cmd;      // _CORTEX_CMD
static Atom atom_cortex_response; // _CORTEX_RESPONSE
static Atom atom_cortex_spawn;    // _CORTEX_SPAWN
```

**Initialisierung in `wm_init()`:**
```c
atom_cortex_cmd = XInternAtom(display, "_CORTEX_CMD", False);
atom_cortex_response = XInternAtom(display, "_CORTEX_RESPONSE", False);
atom_cortex_spawn = XInternAtom(display, "_CORTEX_SPAWN", False);
```

### 2.3 IPC-Kommandos (Constants)

```c
#define CORTEX_CMD_EXIT         1
#define CORTEX_CMD_LIST_WINDOWS 2
#define CORTEX_CMD_FOCUS_WINDOW 3
#define CORTEX_CMD_CLOSE_WINDOW 4
#define CORTEX_CMD_SPAWN        5
#define CORTEX_CMD_GET_FOCUSED  6
#define CORTEX_CMD_MOVE_WINDOW  7
#define CORTEX_CMD_RESIZE_WINDOW 8
```

### 2.4 Drag & Resize State

```c
// Drag
static int drag_start_x, drag_start_y;
static int drag_window_x, drag_window_y;
static ManagedWindow *drag_window = NULL;

// Resize
static int resize_active = 0;
static int resize_start_x, resize_start_y;
static int resize_original_width, resize_original_height;
static ManagedWindow *resize_window = NULL;
```

### 2.5 Kern-Funktionen

#### wm_init()

```c
int wm_init(void)
```

**Ablauf:**
1. `XOpenDisplay(NULL)` - Öffnet X11 Verbindung
2. `DefaultScreen(display)` - Holt Screen Number
3. `RootWindow(display, screen)` - Holt Root Window
4. `DisplayWidth/Height()` - Screen-Dimensionen
5. Atoms initialisieren (siehe 2.2)

**Return:** 0 = Success, -1 = Fehler

#### wm_become_wm()

```c
int wm_become_wm(void)
```

**Registrierung als Window Manager:**

1. **Temporärer Error Handler** (um anderen WM zu detektieren)
   ```c
   wm_detected = 0;
   XSetErrorHandler(on_wm_detected);
   ```

2. **SubstructureRedirect auf Root** (NUR EIN WM kann das!)
   ```c
   XSelectInput(display, root,
       SubstructureRedirectMask |   // MapRequest, ConfigureRequest
       SubstructureNotifyMask |     // MapNotify, UnmapNotify, DestroyNotify
       ButtonPressMask |            // Mouse
       ButtonReleaseMask |
       PointerMotionMask |
       ExposureMask
   );
   XSync(display, False);
   ```

3. **Check ob Fehler** (anderer WM läuft)
   ```c
   if (wm_detected) {
       fprintf(stderr, "Another window manager is already running!\n");
       return -1;
   }
   ```

4. **Realer Error Handler**
   ```c
   XSetErrorHandler(on_x_error);
   ```

5. **Schöner Cursor**
   ```c
   Cursor cursor = XCreateFontCursor(display, XC_left_ptr);
   XDefineCursor(display, root, cursor);
   ```

**Return:** 0 = Success, -1 = Anderer WM läuft

#### wm_event_loop()

```c
void wm_event_loop(void)
```

**Haupt-Event-Loop:**

```c
while (running) {
    XNextEvent(display, &ev);  // Blockiert bis Event

    switch (ev.type) {
        case MapRequest:       handle_map_request(); break;
        case UnmapNotify:      handle_unmap_notify(); break;
        case DestroyNotify:    handle_destroy_notify(); break;
        case ButtonPress:      handle_button_press(); break;
        case ButtonRelease:    handle_button_release(); break;
        case KeyPress:         handle_key_press(); break;
        case MotionNotify:     // Event Compression!
            while (XCheckTypedEvent(display, MotionNotify, &ev));
            handle_motion_notify();
            break;
        case Expose:           handle_expose(); break;
        case ConfigureRequest: handle_configure_request(); break;
        case PropertyNotify:   handle_property_notify(); break;
        case ClientMessage:    handle_client_message(); break;
    }
}
```

**Event Compression:**
- MotionNotify: Überspringt zwischenliegende Events
- Wichtig für Performance bei schnellem Drag

#### handle_configure_request() (überarbeitet in 811a465)

Verwaltete Fenster: der WM besitzt die Platzierung. **Größenwünsche** des Clients werden
respektiert (Frame wird um den gewünschten Content herum resized), **Positionswünsche
ignoriert**. Anschließend wird der Client im Frame gepinnt — `(0, TITLEBAR_HEIGHT)`,
Content-Größe — und bekommt per `XConfigureWindow` ein ConfigureNotify mit seiner ECHTEN
Geometrie (nie die Root-Koordinaten des Frames). Unverwaltete Fenster: Request wird 1:1
durchgereicht.

#### handle_property_notify() (neu in 811a465)

Reagiert auf `XA_WM_NAME` / `_NET_WM_NAME`: Titel neu lesen (`window_update_title()`)
und Titlebar neu zeichnen — Fenstertitel bleiben nach dem ersten Map aktuell (z.B.
xterm-Titelwechsel). Dafür abonniert `window_manage()` auf jedem Client
`PropertyChangeMask`.

#### wm_on_window_removed()

Aufräum-Hook gegen stale Pointer (`drag_window`/`resize_window`) nach dem Array-Shift in
`window_unmanage()`. **ACHTUNG: derzeit toter Code** — definiert in wm.c, aber weder im
Header deklariert noch von window.c aufgerufen (siehe „Bekannte Probleme").

### 2.6 IPC Handler

#### handle_client_message()

```c
static void handle_client_message(XClientMessageEvent *ev)
```

**Protokoll:**
```c
if (ev->message_type != atom_cortex_cmd) return;

int cmd = ev->data.l[0];   // Command ID
long arg1 = ev->data.l[1]; // Argument 1
long arg2 = ev->data.l[2]; // Argument 2
long arg3 = ev->data.l[3]; // Argument 3
```

**Command Switch:**

**EXIT:**
```c
case CORTEX_CMD_EXIT:
    ipc_set_response("OK:exit");
    running = 0;  // Stoppt Event-Loop
    break;
```

**LIST_WINDOWS:**
```c
case CORTEX_CMD_LIST_WINDOWS:
    // Baut JSON Array mit bounds checking
    snprintf(response, remaining, "[");
    for (int i = 0; i < window_get_count(); i++) {
        ManagedWindow *win = window_get(i);
        // Title JSON-escapen (", \, \n, \r, \t; andere Control-Chars raus)
        char safe_title[128];
        json_escape_string(win->title, safe_title, sizeof(safe_title));
        snprintf(p, remaining,
            "%s{\"id\":%lu,\"title\":\"%s\",\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"focused\":%d}",
            i > 0 ? "," : "", win->client_window, safe_title,
            win->x, win->y, win->width, win->height, win->focused);
    }
    snprintf(p, remaining, "]");
    ipc_set_response(response);
    break;
```

**json_escape_string()** (seit f700a1e): eigene Escape-Routine, damit Fenstertitel mit
`"`/`\`/Zeilenumbrüchen das JSON in `LIST_WINDOWS`/`GET_FOCUSED` nicht zerbrechen —
vorher wurden Titel nur auf 60 Zeichen gekürzt.

**FOCUS_WINDOW:**
```c
case CORTEX_CMD_FOCUS_WINDOW:
    ManagedWindow *win = window_find_by_client((Window)arg1);
    if (win) {
        window_focus(win);  // KRITISCH!
        ipc_set_response("OK:focused");
    } else {
        ipc_set_response("ERR:window not found");
    }
    break;
```

**SPAWN:**
```c
case CORTEX_CMD_SPAWN:
    // Liest Command aus _CORTEX_SPAWN Property
    XGetWindowProperty(display, root, atom_cortex_spawn,
                       0, 1024, True, XA_STRING, ...);
    if (result == Success && cmd_data && nitems > 0) {
        spawn((char*)cmd_data);
        XFree(cmd_data);
        ipc_set_response("OK:spawned");
    }
    break;
```

**MOVE_WINDOW:**
```c
case CORTEX_CMD_MOVE_WINDOW:
    ManagedWindow *win = window_find_by_client((Window)arg1);
    if (win) {
        window_move(win, (int)arg2, (int)arg3);
        ipc_set_response("OK:moved");
    }
    break;
```

**RESIZE_WINDOW:**
```c
case CORTEX_CMD_RESIZE_WINDOW:
    ManagedWindow *win = window_find_by_client((Window)arg1);
    if (win) {
        window_resize(win, (int)arg2, (int)arg3);
        ipc_set_response("OK:resized");
    }
    break;
```

#### ipc_set_response()

```c
static void ipc_set_response(const char *response)
```

**Implementation:**
```c
XChangeProperty(display, root, atom_cortex_response,
                XA_STRING, 8, PropModeReplace,
                (unsigned char *)response, strlen(response));
XFlush(display);
printf("IPC Response: %s\n", response);
```

### 2.7 Event Handler

#### handle_button_press()

```c
static void handle_button_press(XButtonEvent *ev)
```

**Flow:**

1. **Toolbar Check**
   ```c
   const char *toolbar_action = ui_toolbar_handle_click(ev->x_root, ev->y_root);
   if (toolbar_action) {
       handle_toolbar_action(toolbar_action);
       return;
   }
   ```

2. **Window finden**
   ```c
   ManagedWindow *win = window_find_by_frame(ev->window);
   if (!win) win = window_find_by_client(ev->window);
   if (!win) win = window_at_position(ev->x_root, ev->y_root);
   ```

3. **KRITISCH: Fokus setzen!**
   ```c
   if (win) {
       window_focus(win);  // DAS IST ESSENTIELL!
   ```

4. **Klick-Koordinaten frame-relativ ableiten** (Fix 811a465)
   ```c
   /* ev->x/ev->y wären je nach Fundweg client- oder root-relativ —
      darum immer aus den Root-Koordinaten ableiten: */
   int fx = ev->x_root - win->x;
   int fy = ev->y_root - win->y;
   ```

5. **Close Button Check**
   ```c
   if (ui_titlebar_close_button_hit(win, fx, fy)) {
       window_close(win);
       return;
   }
   ```

6. **Resize Grip Check**
   ```c
   if (ui_resize_grip_hit(win, fx, fy)) {
       resize_active = 1;
       resize_window = win;
       resize_start_x = ev->x_root;
       resize_start_y = ev->y_root;
       resize_original_width = win->width;
       resize_original_height = win->height;
       return;
   }
   ```

7. **Titlebar Drag Check**
   ```c
   if (fy < TITLEBAR_HEIGHT) {
       drag_window = win;
       drag_start_x = ev->x_root;
       drag_start_y = ev->y_root;
       drag_window_x = win->x;
       drag_window_y = win->y;
   }
   ```

8. **Click Durchreichen**
   ```c
   XAllowEvents(display, ReplayPointer, CurrentTime);
   ```

#### handle_motion_notify()

```c
static void handle_motion_notify(XMotionEvent *ev)
```

**Toolbar Hover:**
```c
ui_toolbar_update_hover(ev->x_root, ev->y_root);
```

**Resize:**
```c
if (resize_active && resize_window) {
    int dx = ev->x_root - resize_start_x;
    int dy = ev->y_root - resize_start_y;
    int new_width = resize_original_width + dx;
    int new_height = resize_original_height + dy;
    window_resize(resize_window, new_width, new_height);
    return;
}
```

**Drag:**
```c
if (drag_window) {
    int dx = ev->x_root - drag_start_x;
    int dy = ev->y_root - drag_start_y;
    int new_x = drag_window_x + dx;
    int new_y = drag_window_y + dy;
    window_move(drag_window, new_x, new_y);
}
```

#### handle_toolbar_action()

```c
static void handle_toolbar_action(const char *action)
```

**Actions:**
```c
if (strcmp(action, "mcp") == 0) {
    snprintf(path, sizeof(path), "%s/tools/cmcp", exe_dir);
    spawn(path);
} else if (strcmp(action, "exe") == 0) {
    snprintf(path, sizeof(path), "%s/tools/cexe", exe_dir);
    spawn(path);
} else if (strcmp(action, "info") == 0) {
    printf("INFO button - not implemented\n");
} else if (strcmp(action, "exit") == 0) {
    running = 0;  // Clean shutdown
}
```

**Wichtig:** Pfade relativ zum WM-Binary (`exe_dir`, via /proc/self/exe) — NICHT mehr
hartkodiert.

---

## 3. WINDOW.C - Window Management (406 Zeilen)

### 3.1 Datenstrukturen

#### WindowType Enum

```c
typedef enum {
    WIN_NORMAL,     // Standard window - has resize grip
    WIN_DIALOG,     // Dialog window - no resize, IPC controlled
    WIN_TOOL,       // Tool window - always on top (future)
    WIN_SPLASH      // Splash screen - no decorations (future)
} WindowType;
```

#### ManagedWindow Struct

```c
typedef struct {
    Window client_window;   // Original application window
    Window frame_window;    // Our decorative frame
    int x, y;              // Position
    int width, height;     // Size (including decorations!)
    char title[256];       // Window title (MAX_TITLE_LEN)
    int focused;           // 1 = focused, 0 = unfocused
    WindowType type;       // Window type
} ManagedWindow;
```

### 3.2 Globale Variablen

```c
#define MAX_WINDOWS 100
#define MAX_TITLE_LEN 256

static Display *display = NULL;
static ManagedWindow windows[MAX_WINDOWS];  // Static array!
static int window_count = 0;
static ManagedWindow *focused_window = NULL;
static Atom atom_cortex_window_type = 0;  // _CORTEX_WINDOW_TYPE
```

### 3.3 Window Management Flow

#### window_manage()

```c
void window_manage(Window client)
```

**Vollständiger Ablauf:**

1. **Duplizierungs-Check**
   ```c
   if (window_find_by_client(client)) {
       printf("Window %lu already managed\n", client);
       return;
   }
   ```

2. **Window Attributes holen**
   ```c
   XWindowAttributes attr;
   if (!XGetWindowAttributes(display, client, &attr)) return;
   ```

3. **Override-Redirect Skip** (Popups, Menüs)
   ```c
   if (attr.override_redirect) {
       XMapWindow(display, client);  // Map but don't manage
       return;
   }
   ```

4. **Window-Typ erkennen**
   ```c
   WindowType win_type = detect_window_type(client);
   ```

5. **Frame-Geometrie berechnen**
   ```c
   int frame_x = attr.x;
   int frame_y = attr.y;
   int frame_width = attr.width;
   int frame_height = attr.height + TITLEBAR_HEIGHT + WINDOW_STATUSBAR_HEIGHT;
   ```

6. **Work Area Check** (nicht außerhalb Bildschirm)
   ```c
   int work_x, work_y, work_w, work_h;
   ui_get_work_area(&work_x, &work_y, &work_w, &work_h);

   if (frame_x < work_x) frame_x = work_x;
   if (frame_y < work_y) frame_y = work_y;
   // ... weitere Bounds Checks
   ```

7. **Frame Window erstellen**
   ```c
   Window frame = XCreateSimpleWindow(
       display, root,
       frame_x, frame_y, frame_width, frame_height,
       1,                    // Border width
       BlackPixel(...),      // Border color
       0x2d2d2d             // Background (dark gray)
   );
   ```

8. **Events auf Frame abonnieren**
   ```c
   XSelectInput(display, frame,
       SubstructureRedirectMask |
       SubstructureNotifyMask |
       ButtonPressMask |
       ButtonReleaseMask |
       PointerMotionMask |
       ExposureMask |
       EnterWindowMask
   );
   ```

9. **Client in Frame reparenten**
   ```c
   XReparentWindow(display, client, frame, 0, TITLEBAR_HEIGHT);
   ```

10. **KRITISCH: Button Grab** (für Fokus-Click)
    ```c
    XGrabButton(display, Button1, AnyModifier, client,
                True, ButtonPressMask,
                GrabModeSync, GrabModeAsync, None, None);
    ```
    - `GrabModeSync`: WM intercepted Click
    - `XAllowEvents(ReplayPointer)` gibt Click danach frei

10b. **Titel-Änderungen abonnieren** (neu in 811a465)
    ```c
    XSelectInput(display, client, PropertyChangeMask);
    ```
    - WM_NAME/_NET_WM_NAME-Wechsel → PropertyNotify → `window_update_title()`

11. **Windows mappen**
    ```c
    XMapWindow(display, frame);
    XMapWindow(display, client);
    ```

12. **In Array einfügen**
    ```c
    ManagedWindow *win = &windows[window_count++];
    win->client_window = client;
    win->frame_window = frame;
    win->x = frame_x;
    win->y = frame_y;
    win->width = frame_width;
    win->height = frame_height;
    win->focused = 0;
    win->type = win_type;
    ```

13. **Titel holen**
    ```c
    get_window_title(client, win->title, MAX_TITLE_LEN);
    ```

14. **Dekoration zeichnen**
    ```c
    ui_draw_titlebar(win);
    ui_draw_window_statusbar(win);
    ```

15. **KRITISCH: Fokus setzen!**
    ```c
    window_focus(win);
    ```

#### window_focus() - DER KRITISCHE FIX

```c
void window_focus(ManagedWindow *win)
```

**VOLLSTÄNDIGE IMPLEMENTATION:**

```c
void window_focus(ManagedWindow *win) {
    if (!win) return;

    printf("window_focus() - Focusing '%s'\n", win->title);

    // 1. Altes Window unfocusen
    if (focused_window && focused_window != win) {
        focused_window->focused = 0;
        ui_draw_titlebar(focused_window);  // Gray
    }

    // 2. Neues Window focusen
    win->focused = 1;
    focused_window = win;

    // ============================================
    // *** DIES IST DER KRITISCHE TEIL ***
    // *** OHNE DIESEN AUFRUF KEIN KEYBOARD INPUT! ***
    // ============================================
    XSetInputFocus(display, win->client_window,
                   RevertToPointerRoot, CurrentTime);

    // 3. Visual nach vorne
    XRaiseWindow(display, win->frame_window);

    // 4. Titlebar neu zeichnen (blue)
    ui_draw_titlebar(win);

    // 5. Sofort ausführen
    XFlush(display);

    printf("  -> XSetInputFocus() called on client %lu\n", win->client_window);
}
```

**Warum ist das kritisch?**
- `XRaiseWindow()` alleine bringt Window nur visuell nach vorne
- Keyboard-Events gehen weiterhin an altes Window!
- `XSetInputFocus()` setzt tatsächlichen Input-Fokus
- **Dieser Aufruf fehlt in vielen Tutorials und Beispiel-WMs!**

#### window_close()

```c
void window_close(ManagedWindow *win)
```

**Graceful Shutdown via WM_DELETE_WINDOW:**

```c
// 1. Check ob Application WM_DELETE_WINDOW unterstützt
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

// 2a. Send WM_DELETE_WINDOW wenn supported
if (supports_delete) {
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = win->client_window;
    ev.xclient.message_type = wm_protocols;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = wm_delete;
    ev.xclient.data.l[1] = CurrentTime;
    XSendEvent(display, win->client_window, False, NoEventMask, &ev);
}
// 2b. Force kill wenn nicht supported
else {
    XKillClient(display, win->client_window);
}
```

#### window_unmanage()

```c
void window_unmanage(Window client)
```

**Cleanup:**

1. **Window aus Array finden**
2. **Fokus clearen** (falls focused)
3. **Frame zerstören**
   ```c
   XDestroyWindow(display, win->frame_window);
   ```
   ⚠️ Der Client wird dabei NICHT zurück zu Root reparented — `XDestroyWindow`
   zerstört auch alle Kindfenster. Im DestroyNotify-Fall ist der Client eh schon weg;
   im UnmapNotify-Fall (Client lebt noch) wird er mit zerstört (siehe „Bekannte
   Probleme").
4. **Aus Array entfernen** (via Shifting)
   ```c
   for (int i = found; i < window_count - 1; i++) {
       windows[i] = windows[i + 1];
   }
   window_count--;
   ```
5. **Anderes Window focusen** (falls verfügbar)
   ```c
   if (window_count > 0 && !focused_window) {
       window_focus(&windows[window_count - 1]);
   }
   ```

### 3.4 Helper Functions

#### detect_window_type()

```c
static WindowType detect_window_type(Window client)
```

**Detection Chain:**

1. **Custom Property** `_CORTEX_WINDOW_TYPE` (höchste Priorität)
   ```c
   XGetWindowProperty(display, client, atom_cortex_window_type,
                      0, 1, False, XA_CARDINAL, ...);
   if (success) return (WindowType)(*(long*)data);
   ```

2. **WM_TRANSIENT_FOR** (Standard X11)
   ```c
   Window transient_for;
   if (XGetTransientForHint(display, client, &transient_for)) {
       if (transient_for != None) return WIN_DIALOG;
   }
   ```

3. **Default**
   ```c
   return WIN_NORMAL;
   ```

#### get_window_title()

```c
static void get_window_title(Window win, char *title, int max_len)
```

**Title Extraction:**
```c
XTextProperty text_prop;
if (XGetWMName(display, win, &text_prop) && text_prop.value) {
    strncpy(title, (char*)text_prop.value, max_len - 1);
    title[max_len - 1] = '\0';
    XFree(text_prop.value);
} else {
    strncpy(title, "Untitled", max_len - 1);
}
```

#### window_update_title() (neu in 811a465)

```c
void window_update_title(Window client)
```

Titel neu lesen + Titlebar neu zeichnen — gerufen vom PropertyNotify-Handler in wm.c,
wenn ein Client WM_NAME/_NET_WM_NAME ändert.

---

## 4. UI.C - Cairo Rendering (461 Zeilen)

### 4.1 Layout-Konstanten

```c
#define TOOLBAR_HEIGHT 50           // Top toolbar
#define STATUSBAR_HEIGHT 30         // Bottom statusbar
#define TITLEBAR_HEIGHT 30          // Window titlebar
#define WINDOW_STATUSBAR_HEIGHT 20  // Window statusbar
#define RESIZE_GRIP_SIZE 20         // Resize grip area
```

### 4.2 Farbdefinitionen

```c
// Background
#define COLOR_BG_R 0.11
#define COLOR_BG_G 0.11
#define COLOR_BG_B 0.11

// Toolbar
#define COLOR_TOOLBAR_R 0.16
#define COLOR_TOOLBAR_G 0.16
#define COLOR_TOOLBAR_B 0.16

// Focused titlebar (BLAU!)
#define COLOR_FOCUSED_R 0.2
#define COLOR_FOCUSED_G 0.4
#define COLOR_FOCUSED_B 0.8

// Unfocused titlebar (grau)
#define COLOR_UNFOCUSED_R 0.25
#define COLOR_UNFOCUSED_G 0.25
#define COLOR_UNFOCUSED_B 0.25

// Close button (rot)
#define COLOR_CLOSE_R 0.8
#define COLOR_CLOSE_G 0.2
#define COLOR_CLOSE_B 0.2
```

### 4.3 Toolbar Buttons

**Struktur:**
```c
typedef struct {
    int x, y, width, height;
    char label[8];
    uint32_t color;
    int hovered;
} ToolbarButton;
```

**Instanzen:**
```c
static ToolbarButton btn_mcp;   // Yellow (0xaaaa00)
static ToolbarButton btn_exe;   // Green (0x00aa00)
static ToolbarButton btn_info;  // Cyan (0x00aaaa)
static ToolbarButton btn_exit;  // Red (0xaa0000)
```

**Layout-Berechnung** (in `init_toolbar_buttons()`):
```c
int btn_width = 50;
int btn_height = 30;
int btn_y = 10;
int spacing = 8;

// Rechtsbündig
btn_exit.x = screen_w - 10 - btn_width;
btn_info.x = btn_exit.x - spacing - btn_width;
btn_exe.x = btn_info.x - spacing - btn_width;
btn_mcp.x = btn_exe.x - spacing - btn_width;
```

### 4.4 Cairo Rendering

#### ui_draw_desktop()

```c
void ui_draw_desktop(void)
```

**Rendering-Pipeline:**

1. **Cairo Surface erstellen**
   ```c
   Visual *visual = DefaultVisual(display, visual_screen);
   cairo_surface_t *surface = cairo_xlib_surface_create(
       display, desktop_window, visual,
       screen_width, screen_height
   );
   cairo_t *cr = cairo_create(surface);
   ```

2. **Background füllen**
   ```c
   cairo_set_source_rgb(cr, COLOR_BG_R, COLOR_BG_G, COLOR_BG_B);
   cairo_paint(cr);
   ```

3. **Toolbar zeichnen**
   ```c
   cairo_set_source_rgb(cr, COLOR_TOOLBAR_R, COLOR_TOOLBAR_G, COLOR_TOOLBAR_B);
   cairo_rectangle(cr, 0, 0, screen_width, TOOLBAR_HEIGHT);
   cairo_fill(cr);
   ```

4. **Toolbar Text**
   ```c
   cairo_set_source_rgb(cr, 0.9, 0.9, 0.9);
   cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                          CAIRO_FONT_WEIGHT_BOLD);
   cairo_set_font_size(cr, 16);
   cairo_move_to(cr, 15, 32);
   cairo_show_text(cr, "Cortex WM");
   ```

5. **Toolbar Buttons zeichnen**
   ```c
   draw_toolbar_button(cr, &btn_mcp);
   draw_toolbar_button(cr, &btn_exe);
   draw_toolbar_button(cr, &btn_info);
   draw_toolbar_button(cr, &btn_exit);
   ```

6. **Statusbar** (unten)
   ```c
   int statusbar_y = screen_height - STATUSBAR_HEIGHT;
   cairo_set_source_rgb(cr, COLOR_TOOLBAR_R, COLOR_TOOLBAR_G, COLOR_TOOLBAR_B);
   cairo_rectangle(cr, 0, statusbar_y, screen_width, STATUSBAR_HEIGHT);
   cairo_fill(cr);
   cairo_show_text(cr, "Ready");
   ```

7. **Cleanup**
   ```c
   cairo_destroy(cr);
   cairo_surface_destroy(surface);
   XFlush(display);
   ```

#### ui_draw_titlebar()

```c
void ui_draw_titlebar(ManagedWindow *win)
```

**Titlebar Rendering:**

1. **Cairo Setup** (auf frame_window)
2. **Background** (focused = blau, unfocused = grau)
   ```c
   if (win->focused) {
       cairo_set_source_rgb(cr, COLOR_FOCUSED_R, COLOR_FOCUSED_G, COLOR_FOCUSED_B);
   } else {
       cairo_set_source_rgb(cr, COLOR_UNFOCUSED_R, COLOR_UNFOCUSED_G, COLOR_UNFOCUSED_B);
   }
   cairo_rectangle(cr, 0, 0, win->width, TITLEBAR_HEIGHT);
   cairo_fill(cr);
   ```

3. **Title Text** (truncated zu 60 chars)
   ```c
   char title[64];
   snprintf(title, sizeof(title), "%.60s", win->title);
   cairo_move_to(cr, 10, 20);
   cairo_show_text(cr, title);
   ```

4. **Close Button** (rot, top-right)
   ```c
   int btn_size = 20;
   int btn_x = win->width - btn_size - 5;
   int btn_y = 5;

   // Background
   cairo_set_source_rgb(cr, COLOR_CLOSE_R, COLOR_CLOSE_G, COLOR_CLOSE_B);
   cairo_rectangle(cr, btn_x, btn_y, btn_size, btn_size);
   cairo_fill(cr);

   // X Symbol
   cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
   cairo_set_line_width(cr, 2);
   cairo_move_to(cr, btn_x + 5, btn_y + 5);
   cairo_line_to(cr, btn_x + btn_size - 5, btn_y + btn_size - 5);
   cairo_move_to(cr, btn_x + btn_size - 5, btn_y + 5);
   cairo_line_to(cr, btn_x + 5, btn_y + btn_size - 5);
   cairo_stroke(cr);
   ```

5. **Cleanup + Flush**

#### ui_draw_window_statusbar()

```c
void ui_draw_window_statusbar(ManagedWindow *win)
```

**Statusbar + Resize Grip:**

1. **Statusbar Background**
   ```c
   int statusbar_y = win->height - WINDOW_STATUSBAR_HEIGHT;
   cairo_set_source_rgb(cr, 0.18, 0.18, 0.18);
   cairo_rectangle(cr, 0, statusbar_y, win->width, WINDOW_STATUSBAR_HEIGHT);
   cairo_fill(cr);
   ```

2. **Resize Grip** (nur für WIN_NORMAL!)
   ```c
   if (win->type != WIN_DIALOG) {
       int grip_x = win->width - RESIZE_GRIP_SIZE;
       int grip_y = statusbar_y;

       cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
       cairo_set_line_width(cr, 1);

       // 3 diagonale Linien
       for (int i = 0; i < 3; i++) {
           int offset = 5 + i * 5;
           cairo_move_to(cr, grip_x + RESIZE_GRIP_SIZE - offset,
                         grip_y + WINDOW_STATUSBAR_HEIGHT);
           cairo_line_to(cr, grip_x + RESIZE_GRIP_SIZE,
                         grip_y + WINDOW_STATUSBAR_HEIGHT - offset);
           cairo_stroke(cr);
       }
   }
   ```

### 4.5 Helper Functions

#### ui_get_work_area()

```c
void ui_get_work_area(int *x, int *y, int *width, int *height)
```

**Work Area Berechnung:**
```c
if (x) *x = 0;
if (y) *y = TOOLBAR_HEIGHT;  // Starts below toolbar
if (width) *width = screen_width;
if (height) *height = screen_height - TOOLBAR_HEIGHT - STATUSBAR_HEIGHT;
```

#### ui_titlebar_close_button_hit()

```c
int ui_titlebar_close_button_hit(ManagedWindow *win, int x, int y)
```

**Hit Detection:**
```c
int btn_size = 20;
int btn_x = win->width - btn_size - 5;
int btn_y = 5;

return (x >= btn_x && x <= btn_x + btn_size &&
        y >= btn_y && y <= btn_y + btn_size);
```

#### ui_resize_grip_hit()

```c
int ui_resize_grip_hit(ManagedWindow *win, int x, int y)
```

**Hit Detection:**
```c
if (win->type == WIN_DIALOG) return 0;  // Dialogs haben kein Grip!

int grip_x = win->width - RESIZE_GRIP_SIZE;
int grip_y = win->height - WINDOW_STATUSBAR_HEIGHT;

return (x >= grip_x && x <= win->width &&
        y >= grip_y && y <= win->height);
```

---

## 5. BUILD SYSTEM

### Makefile (Root)

```makefile
CC = gcc
CFLAGS = -Wall -Wextra -O2 -g
LIBS = -lX11 -lcairo

SOURCES = main.c wm.c window.c ui.c
HEADERS = wm.h window.h ui.h
OBJECTS = $(SOURCES:.c=.o)
TARGET = cortex-wm

all: $(TARGET) tools

tools:
    $(MAKE) -C tools

$(TARGET): $(OBJECTS)
    $(CC) $(OBJECTS) $(LIBS) -o $(TARGET)

%.o: %.c $(HEADERS)
    $(CC) $(CFLAGS) -c $< -o $@

clean:
    rm -f $(OBJECTS) $(TARGET)
    $(MAKE) -C tools clean

install: $(TARGET)
    sudo cp $(TARGET) /usr/local/bin/

test: $(TARGET)
    Xephyr -screen 1280x720 :1 &
    @sleep 2
    DISPLAY=:1 ./$(TARGET)
```

### tools/Makefile

```makefile
CC = gcc
CFLAGS = -Wall -Wextra -O2 -g
LIBS_CAIRO = -lX11 -lcairo
LIBS_X11 = -lX11

TOOLS = cexe ccmd cmcp cbashd cbash ctermd cterm

all: $(TOOLS)
    @chmod +x cmcpd          # cmcpd ist ein Python-Skript, wird nicht kompiliert

cexe:   $(CC) $(CFLAGS) cexe.c   $(LIBS_CAIRO) -o cexe
ccmd:   $(CC) $(CFLAGS) ccmd.c   $(LIBS_X11)   -o ccmd
cmcp:   $(CC) $(CFLAGS) cmcp.c   $(LIBS_CAIRO) -o cmcp
cbashd: $(CC) $(CFLAGS) cbashd.c $(LIBS_CAIRO) -o cbashd
cbash:  $(CC) $(CFLAGS) cbash.c  $(LIBS_X11)   -o cbash
ctermd: $(CC) $(CFLAGS) ctermd.c $(LIBS_CAIRO) -lutil -o ctermd
cterm:  $(CC) $(CFLAGS) cterm.c  -o cterm

install: $(TOOLS)
    sudo cp $(TOOLS) cmcpd /usr/local/bin/
```

---

## 6. WICHTIGE DESIGN-ENTSCHEIDUNGEN

### Warum Static Array statt malloc()?

```c
static ManagedWindow windows[MAX_WINDOWS];
```

**Vorteile:**
- Einfacher Code, keine Speicherverwaltung
- Schneller Zugriff (keine Pointer-Indirection)
- Keine Fragmentierung
- Für 100 Windows mehr als ausreichend

**Nachteile:**
- Festes Limit (aber unkritisch für Desktop-WM)
- ~100KB Speicher immer allokiert (ManagedWindow * 100)

### Warum Event Compression?

```c
while (XCheckTypedEvent(display, MotionNotify, &ev));
handle_motion_notify(&ev);
```

**Grund:**
- Bei schnellem Drag: Hunderte MotionNotify Events pro Sekunde
- Verarbeitung jedes Events: Lag
- Compression: Nur letztes Event verarbeiten
- **Massiver Performance-Gewinn!**

### Warum GrabModeSync für Button?

```c
XGrabButton(..., GrabModeSync, GrabModeAsync, ...);
```

**Grund:**
- `GrabModeSync`: Click wird intercepted, Event-Queue frozen
- WM kann erst fokussieren
- `XAllowEvents(ReplayPointer)`: Click wird dann replayed
- **Ohne Sync**: Client bekommt Click bevor Focus gesetzt!

---

## 7. PERFORMANCE-ÜBERLEGUNGEN

### Cairo Surface Caching (nicht implementiert, aber möglich)

**Problem:** Jeder Redraw erstellt neue Surface

**Lösung:**
```c
static cairo_surface_t *titlebar_surfaces[MAX_WINDOWS];

void ui_draw_titlebar(ManagedWindow *win) {
    if (!titlebar_surfaces[win_index]) {
        titlebar_surfaces[win_index] = cairo_xlib_surface_create(...);
    }
    // Reuse surface
}
```

### Event-Loop Throttling (nicht implementiert)

**Problem:** Bei vielen Events kann CPU-Last hoch sein

**Lösung:**
```c
static struct timespec last_redraw;

void handle_motion_notify() {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    // Nur alle 16ms redrawn (60 FPS)
    if ((now.tv_sec - last_redraw.tv_sec) * 1000 +
        (now.tv_nsec - last_redraw.tv_nsec) / 1000000 < 16) {
        return;
    }

    // ... actual redraw
    last_redraw = now;
}
```

---

## 8. SICHERHEITS-ÜBERLEGUNGEN

### Command Injection

**Sicher:** IPC Commands
```c
// Kein Shell-Parsing!
window_move(win, x, y);  // Direkt Xlib-Aufruf
```

**Unsicher:** SPAWN Command
```c
execlp("/bin/sh", "sh", "-c", cmd, NULL);
```
- Shell-Injection möglich!
- **Nur vertrauenswürdige Clients sollten SPAWN verwenden!**

### Buffer Overflow Prevention

**Alle String-Ops mit Bounds:**
```c
snprintf(response, sizeof(response), ...);  // Nie sprintf()!
strncpy(title, src, MAX_TITLE_LEN - 1);
title[MAX_TITLE_LEN - 1] = '\0';  // Null-terminator sicherstellen
```

---

## 9. BEKANNTE PROBLEME (Code-Stand 2026-07-12)

1. **Stale Pointer nach window_unmanage():** Das Fenster-Array wird per Shifting
   kompaktiert; `drag_window`/`resize_window`/`focused_window` (Pointer in die
   Array-Mitte) können danach auf den falschen Eintrag zeigen. Der dafür gebaute Hook
   `wm_on_window_removed()` (wm.c:640) ist **toter Code** — nicht im Header deklariert,
   wird von `window_unmanage()` nie gerufen.
2. **XDestroyWindow ohne Reparent:** `window_unmanage()` zerstört den Frame, ohne den
   Client vorher zurück zu Root zu reparenten. X11 zerstört Kindfenster mit — ein
   Client, der sich nur unmapped hat (nicht geschlossen), wird dadurch gekillt.
3. **cmcpd read_file/write_file:** Der Pfad wird roh in einen Shell-String interpoliert
   (`cat {path}`) — Pfade mit Leerzeichen/Sonderzeichen brechen; in `write_file` wird
   die Variable `escaped` berechnet, aber nie benutzt; Inhalt mit der Zeile `CMCPD_EOF`
   bricht das Heredoc.
4. **cortex.sh:** erwartet `/home/cortex/Cortex-Server` + `cortex-tui` (altes
   Go-System) — existiert nicht mehr; nur die Modi `desktop`/`stop`/`status` sind noch
   sinnvoll.

---

**VOLLSTÄNDIG basierend auf tatsächlichem Code!**

**Zeilen-Statistik (Stand 2026-07-12):**
- main.c: 90
- wm.c: 648
- window.c: 406
- ui.c: 461
- Headers (wm.h/window.h/ui.h): 142
- **Gesamt WM: 1.747 Zeilen**
- Tools (C): 3.162 · cmcpd (Python): 823
