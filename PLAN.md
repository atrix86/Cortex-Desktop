# Implementierungs-Plan für Cortex-C

## Status: SKELETON ERSTELLT ✓

Die Datei-Struktur mit TODOs ist fertig. Jetzt muss implementiert werden.

## Implementierungs-Reihenfolge

### Phase 1: Basis (WM Core)
1. **wm.c: wm_init()**
   - XOpenDisplay()
   - Screen-Info holen
   - Root Window speichern

2. **wm.c: wm_become_wm()**
   - XSelectInput() auf root mit SubstructureRedirectMask
   - Error-Handler für "another WM is running"

3. **wm.c: wm_event_loop()**
   - XNextEvent() Loop
   - Event-Dispatcher (switch case)

### Phase 2: Window Management (DAS WICHTIGSTE!)
4. **window.c: window_init()**
   - Display speichern
   - Arrays initialisieren

5. **window.c: window_manage()**
   - XGetWindowAttributes() für Geometry
   - XCreateWindow() für Frame
   - XReparentWindow() - Client ins Frame
   - XSelectInput() für Events
   - XMapWindow() beide
   - In Array speichern

6. **window.c: window_focus()** ← **KRITISCH!**
   ```c
   void window_focus(ManagedWindow *win) {
       // Unfocus old
       if (focused_window && focused_window != win) {
           focused_window->focused = 0;
       }

       // Focus new
       win->focused = 1;
       focused_window = win;

       // DAS IST DER KEY:
       XSetInputFocus(display, win->client_window, RevertToPointerRoot, CurrentTime);

       // Raise
       XRaiseWindow(display, win->frame_window);
   }
   ```

7. **window.c: window_find_by_* und window_at_position()**
   - Suche in windows Array
   - Geometry-Checks

8. **window.c: window_unmanage()**
   - Frame zerstören
   - Aus Array entfernen

### Phase 3: Event-Handling
9. **wm.c: handle_map_request()**
   - window_manage(ev->window) aufrufen

10. **wm.c: handle_button_press()**
    ```c
    ManagedWindow *win = window_at_position(ev->x_root, ev->y_root);
    if (win) {
        window_focus(win); // ← DAS MUSS HIER PASSIEREN!

        // Check for titlebar drag
        // Check for close button
    }
    ```

11. **wm.c: handle_unmap_notify()**
    - window_unmanage() aufrufen

12. **wm.c: handle_motion_notify()**
    - Fenster-Drag implementieren

### Phase 4: UI (Cairo)
13. **ui.c: ui_init()**
    - Desktop-Window erstellen

14. **ui.c: ui_draw_desktop()**
    - Cairo Surface erstellen
    - Toolbar zeichnen
    - Statusbar zeichnen
    - Background

15. **ui.c: ui_draw_titlebar()**
    - Titlebar-Background (focused/unfocused color)
    - Title-Text
    - Close-Button (X)

### Phase 5: Main & Integration
16. **main.c: main()**
    - wm_init()
    - wm_become_wm()
    - window_init()
    - ui_init()
    - spawn() Programme
    - wm_event_loop()

### Phase 6: Testing & Bugfixes
17. Testen in Xephyr
18. Fokus-Verhalten testen (Klick zwischen Fenstern)
19. Firefox + xterm gleichzeitig
20. Bugfixes

## Kritische Stellen - NICHT VERGESSEN!

### ❗ XSetInputFocus() MUSS aufgerufen werden:
- In `window_focus()` - IMMER
- Bei jedem ButtonPress auf ein Fenster
- Bei jedem neuen Fenster (in window_manage)

### ❗ Event-Handling Flow:
```
MapRequest → window_manage() → window_focus() → XSetInputFocus()
ButtonPress → window_at_position() → window_focus() → XSetInputFocus()
```

### ❗ Fehler vermeiden:
- NICHT nur XRaiseWindow() - das reicht nicht!
- NICHT vergessen: RevertToPointerRoot als Fallback
- NICHT focused_window = NULL vergessen bei unmanage

## Was wir von dwm gelernt haben:
```c
// dwm macht es so:
void focus(Client *c) {
    if (selmon->sel && selmon->sel != c)
        unfocus(selmon->sel, 0);    // Alt entfernen
    if (c) {
        setfocus(c);                 // Neu setzen
    } else {
        XSetInputFocus(dpy, root, RevertToPointerRoot, CurrentTime);
    }
}

void setfocus(Client *c) {
    if (!c->neverfocus) {
        XSetInputFocus(dpy, c->win, RevertToPointerRoot, CurrentTime); // ← KEY!
    }
    sendevent(c, wmatom[WMTakeFocus]);
}
```

Wir machen das gleiche in `window_focus()`!

## Nächste Session:
Beginne mit Phase 1 und arbeite dich durch. Teste nach jeder Phase ob es kompiliert.
