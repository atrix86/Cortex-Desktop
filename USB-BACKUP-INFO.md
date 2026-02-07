# Cortex Window Manager (C) - USB Backup

**Backup erstellt**: 07.02.2026 21:07 Uhr
**Original-Pfad**: `/opt/cortex-c/`

## Was ist das?

**Cortex-WM** - Ein X11 Window Manager in C mit Fokus-Management und MCP-Tools.

### Features:
- ✅ X11 Window Manager (C-Implementation)
- ✅ Fokus-Management mit `XSetInputFocus()`
- ✅ Window Reparenting
- ✅ Cairo UI-Rendering (Toolbar, Titlebar)
- ✅ 7 MCP-Tools (cbash, ccmd, cexe, cmcp, cterm)
- ✅ Git-History erhalten

## Inhalt

```
Cortex-Desktop/
├── cortex-wm           # Window Manager Binary (101K)
├── main.c              # Entry point
├── wm.c/h              # WM Core (Event-Loop, WM-Registrierung)
├── window.c/h          # Window Management (Fokus!)
├── ui.c/h              # Cairo UI-Rendering
├── Makefile            # Build-System
├── tools/              # MCP-Tools
│   ├── cbash/cbashd    # Bash-Execution + Daemon
│   ├── ccmd            # Command-Execution
│   ├── cexe            # Executable-Runner
│   ├── cmcp/cmcpd      # MCP-Server + Daemon
│   └── cterm/ctermd    # Terminal + Daemon
└── .git/               # Git-Repository
```

## Build

```bash
cd /media/atrix/USB-Stick-3/Cortex/Cortex-Desktop

# Dependencies installieren
sudo apt install libx11-dev libcairo2-dev

# Window Manager kompilieren
make

# Tools kompilieren
cd tools
make
```

## Run

```bash
# In einem X11 Session oder Xephyr:
./cortex-wm
```

## Das Fokus-Problem (GELÖST!)

**Das war der Bug in allen vorherigen Go-Versionen:**
```go
// FALSCH - Window wird raised aber NICHT fokussiert:
xproto.ConfigureWindow(X, win, ...)
```

**Die Lösung in C** (`window.c`):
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
    XSetInputFocus(display, win->client_window,
                   RevertToPointerRoot, CurrentTime);

    // 4. Window nach vorne
    XRaiseWindow(display, win->frame_window);
}
```

**Diese Funktion wird aufgerufen:**
- Bei jedem Maus-Click auf ein Fenster
- Wenn ein neues Fenster erstellt wird

## MCP-Tools

### cbash / cbashd
```
Purpose: Bash-Command Execution
Port:    8080 (cbashd)
Usage:   curl localhost:8080 -d '{"cmd":"ls -la"}'
```

### ccmd
```
Purpose: Command-Execution Tool
Usage:   ./ccmd "ls -la"
```

### cexe
```
Purpose: Executable-Runner
Usage:   ./cexe /path/to/binary
```

### cmcp / cmcpd
```
Purpose: MCP-Server (Model Context Protocol)
Port:    8083 (cmcpd)
Usage:   Server für Desktop-Tool-Integration
```

### cterm / ctermd
```
Purpose: Terminal Emulation
Port:    8081 (ctermd)
Usage:   Terminal-Interface für Desktop
```

## Unterschied zu Cortex-Server

| Feature | Cortex-Server (Go) | Cortex-Desktop (C) |
|---------|-------------------|-------------------|
| Language | Go | C |
| Purpose | LLM Server | Window Manager |
| Size | 146 MB | 1.8 MB |
| Tools | 28 (Self-Extension) | 7 (MCP-Tools) |
| UI | Terminal (TUI) | X11 Desktop |
| API | WebSocket + REST | MCP-Server |

**Verbindung**: Die MCP-Tools können als externe Tools vom Cortex-Server genutzt werden!

## Struktur-Details

### main.c
- Entry point
- Startet Window Manager
- Initialisiert Display-Connection

### wm.c/h
- WM Core
- Event-Loop
- WM-Registrierung bei X11

### window.c/h
- **WICHTIGSTE DATEI**
- Window-Reparenting
- **Fokus-Management** (XSetInputFocus!)
- Window-Tracking

### ui.c/h
- Cairo-Rendering
- Toolbar/Titlebar-Drawing
- Visual-Feedback

## Referenzen

- **TinyWM**: Minimaler WM (ohne Fokus)
- **dwm (suckless)**: Referenz für `focus()` und `setfocus()`
- **cortex-wm7 (Go)**: Unsere Go-Version mit Fokus-Bug

## Git-History

```bash
cd /media/atrix/USB-Stick-3/Cortex/Cortex-Desktop
git log --oneline
```

Alle Commits sind erhalten!

## Testing

**Mit Xephyr** (nested X-Server):
```bash
# Start Xephyr
Xephyr :2 -screen 1920x1080 &

# In neuem Terminal:
DISPLAY=:2 ./cortex-wm

# In weiterem Terminal (Anwendungen starten):
DISPLAY=:2 xterm &
DISPLAY=:2 firefox &
```

**Direkt** (ersetzt aktuellen WM):
```bash
./cortex-wm
```
⚠️ Vorsicht: Ersetzt deinen aktuellen Window Manager!

## Größe

```
Total: 1.8 MB
├── Binary: 101 KB (cortex-wm)
├── Tools: ~400 KB (7 Binaries)
├── .git: ~1 MB (Repository-History)
└── Source: ~60 KB (.c/.h Files)
```

## Status beim Backup

- ✅ Kompiliert und funktionsfähig
- ✅ Fokus-Management implementiert
- ✅ 7 MCP-Tools kompiliert
- ✅ Git-History erhalten
- ✅ Makefile funktioniert

## Restore

Um das Projekt zu verwenden:

```bash
# Option 1: Direkt vom USB-Stick nutzen
cd /media/atrix/USB-Stick-3/Cortex/Cortex-Desktop
make
./cortex-wm

# Option 2: Nach /opt kopieren (wie Original)
sudo rsync -av /media/atrix/USB-Stick-3/Cortex/Cortex-Desktop/ /opt/cortex-c/
cd /opt/cortex-c
make
./cortex-wm
```

## Dependencies

**Runtime**:
- libx11-dev
- libcairo2-dev

**Build**:
- gcc
- make

## Version Info

```
Build: 06.02.2026 20:18
Compiler: gcc
X11: Xlib
Rendering: Cairo
```

---

**Backup-Zweck**: Vollständige Sicherung des Cortex Window Manager Projekts inklusive Git-History und allen Tools.
