# Cortex Window Manager (C Implementation)

## Ziel
Ein X11 Window Manager in C der Firefox, xterm und eigene GUI einbettet mit funktionierendem Fokus-Management.

## Struktur

```
/opt/cortex-c/
├── main.c          # Entry point, startet Programme
├── wm.c/h          # WM Core (Event-Loop, WM-Registrierung)
├── window.c/h      # Window Management (Reparenting, FOKUS!)
├── ui.c/h          # Cairo UI-Rendering (Toolbar, Titlebar)
├── Makefile        # Build-System
├── README.md       # Diese Datei
```

## Kritisches Konzept: FOKUS

**Der Fehler in allen bisherigen Versionen:**
- Fenster werden "raised" aber **nicht fokussiert**
- `XSetInputFocus()` fehlt!

**Die Lösung in window.c:**
```c
void window_focus(ManagedWindow *win) {
    // 1. Alten Fokus entfernen
    if (focused_window && focused_window != win) {
        focused_window->focused = 0;
    }

    // 2. Neuen Fokus setzen
    win->focused = 1;
    focused_window = win;

    // 3. DAS IST DER KEY:
    XSetInputFocus(display, win->client_window, RevertToPointerRoot, CurrentTime);

    // 4. Window nach vorne
    XRaiseWindow(display, win->frame_window);
}
```

**Diese Funktion muss aufgerufen werden:**
- Bei jedem Maus-Click auf ein Fenster
- Wenn ein neues Fenster erstellt wird

## Abhängigkeiten

```bash
sudo apt install libx11-dev libcairo2-dev
```

## Build

```bash
make
```

## Run

```bash
# In einem X11 Session oder Xephyr:
./cortex-wm
```

## Dokumentation

Vollständige Dokumentation findest du im **[doku/](doku/)** Ordner:

- **[doku/INDEX.md](doku/INDEX.md)** - Dokumentationsübersicht (Start hier!)
- **[doku/ARCHITEKTUR.md](doku/ARCHITEKTUR.md)** - Detaillierte Systemarchitektur
- **[doku/API-REFERENCE.md](doku/API-REFERENCE.md)** - IPC-Kommando-Referenz
- **[doku/TOOLS.md](doku/TOOLS.md)** - MCP-Tools Handbuch
- **[doku/ENTWICKLUNG.md](doku/ENTWICKLUNG.md)** - Development Guide

## Referenzen

- **TinyWM**: Minimaler WM, aber OHNE Fokus-Management
- **dwm (suckless)**: Zeigt wie focus() und setfocus() richtig implementiert werden
- **cortex-wm7 (Go)**: Unsere Go-Version mit Fokus-Bug (fehlendes XSetInputFocus)
