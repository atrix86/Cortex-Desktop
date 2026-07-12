# Cortex-Desktop Dokumentation

**Letzte Aktualisierung:** 2026-07-12
**Basis:** Vollständige Code-Analyse (WM 1.747 Zeilen C · Tools 3.162 Zeilen C · cmcpd 823 Zeilen Python)

---

## Schnellstart

**Für neue Nutzer:**

1. **[ARCHITEKTUR.md](ARCHITEKTUR.md)** - Technische Systemarchitektur
2. **[API-REFERENCE.md](API-REFERENCE.md)** - IPC-Protokoll Referenz
3. **[TOOLS.md](TOOLS.md)** - MCP-Tools Dokumentation (7 Tools)
4. **[ENTWICKLUNG.md](ENTWICKLUNG.md)** - Development Guide

**Projektübersicht:** [../README.md](../README.md)

---

## Was ist Cortex-Desktop?

Cortex-Desktop ist ein **minimalistischer X11 Window Manager in C** mit integriertem
IPC-System, einer Werkzeug-Suite (8 Programme) und einem MCP-Server mit **17 MCP-Tools**
für LLM-Integration.

### Kernmerkmale

- ✓ **Korrekter Fokus** via `XSetInputFocus()` (Hauptfeature!)
- ✓ **Reparenting WM** mit Cairo-Dekoration (Titel-Updates live via PropertyNotify)
- ✓ **IPC via X11 Properties** (_CORTEX_CMD, _CORTEX_RESPONSE, _CORTEX_SPAWN)
- ✓ **8 Werkzeuge** (ccmd, cbash, cbashd, cterm, ctermd, cexe, cmcp, cmcpd)
- ✓ **17 MCP-Tools** in cmcpd (Fenster, bash, Dateien, Shared Terminal)
- ✓ **4 Toolbar-Buttons** (MCP, EXE, INFO, EXIT)

### Technologie

- **Sprache**: C (WM + Tools), Python (cmcpd)
- **Display**: X11 via Xlib
- **Rendering**: Cairo 2D
- **Build**: GNU Make
- **IPC**: X11 ClientMessage + Unix Sockets
- **MCP**: JSON-RPC über HTTPS (self-signed, Basic Auth/Bearer)

### Statistik (Stand 2026-07-12)

```
Window Manager:   1.605 Zeilen (main.c 90 + wm.c 648 + window.c 406 + ui.c 461)
Header Files:       142 Zeilen
Tools (C):        3.162 Zeilen
cmcpd (Python):     823 Zeilen
```

---

## Dokumentationsstruktur

### 1. ARCHITEKTUR.md

**Vollständige technische Architektur:**
- Module (main, wm, window, ui)
- Datenstrukturen (ManagedWindow, ToolbarButton)
- Event-Loop & IPC
- Fokus-Management (der kritische Fix!)
- Cairo-Rendering
- Drag & Resize

### 2. API-REFERENCE.md

**IPC-Protokoll Spezifikation:**
- 8 IPC-Kommandos (EXIT, LIST_WINDOWS, FOCUS_WINDOW, ...)
- X11 Property-Protokoll
- Request/Response Format
- Fehlerbehandlung
- Client-Implementation (ccmd)

### 3. TOOLS.md

**Alle 8 Werkzeuge + die 17 MCP-Tools:**
- **ccmd**: WM Command Client
- **cbash**: Bash Terminal Client
- **cbashd**: Bash Terminal Daemon (Unix Socket)
- **cterm**: PTY Terminal Client
- **ctermd**: PTY Terminal Daemon (ANSI-Parser)
- **cexe**: Execute Dialog
- **cmcp**: MCP Control Panel (GUI)
- **cmcpd**: MCP Server über HTTPS (Python) — stellt die 17 MCP-Tools bereit

### 4. ENTWICKLUNG.md

**Development Guide:**
- Setup & Build
- Code-Konventionen
- Neue Features hinzufügen
- Debugging (GDB, Valgrind, Xephyr)
- Testing
- Git Workflow

---

## Komponenten-Übersicht

### Window Manager Core

| Modul | Datei | Zeilen | Funktion |
|-------|-------|--------|----------|
| Entry Point | main.c | 90 | Init, Signal-Handler, Event-Loop Start |
| WM Core | wm.c | 648 | Event-Loop, IPC, ConfigureRequest, Toolbar-Handler |
| Window Mgmt | window.c | 406 | Reparenting, **Fokus-Fix**, Lifecycle, Titel-Updates |
| UI Rendering | ui.c | 461 | Cairo-Rendering, Toolbar, Decorations |

### Werkzeuge

| Tool | Zeilen | Typ | Funktion |
|------|--------|-----|----------|
| cortex-wm | 1.747 | Binary (C) | Window Manager |
| ccmd | 230 | Binary (C) | IPC Client |
| cbash | 172 | Binary (C) | Bash Client |
| cbashd | 440 | Binary (C) | Bash Daemon (GUI) |
| cterm | 279 | Binary (C) | Terminal Client |
| ctermd | 994 | Binary (C) | PTY Terminal Daemon |
| cexe | 246 | Binary (C) | Execute Dialog |
| cmcp | 801 | Binary (C) | MCP Control Panel |
| cmcpd | 823 | Script (Python) | MCP Server (HTTPS, 17 Tools) |

---

## Integration mit einem LLM-System

Ein LLM-System spricht cmcpd per MCP (JSON-RPC über HTTPS, Basic Auth/Bearer):

```
LLM-System (MCP-Client)
  └─ MCP → https://localhost:8081 (cmcpd)
       ├─ Fenster: list_windows, focus_window, spawn, …  (via ccmd → X11-IPC)
       ├─ bash / read_file / write_file                   (via cbash → cbashd, sichtbar)
       └─ Shared Terminal: shared_open/read/write/…       (via cterm → ctermd, PTY)
```

**Historisch:** Die ursprüngliche Gegenstelle war der alte Cortex-Server (Go) — der
existiert nicht mehr (heute: cortex-os, Python). `cortex.sh` stammt aus dieser Ära;
die Anbindung an cortex-os ist offen.

---

## Wichtige Konzepte

### Der Fokus-Fix

**Problem:** Viele minimale WMs rufen nur `XRaiseWindow()` auf → Fenster visuell vorne, aber kein Keyboard-Input!

**Lösung in window.c:218:**
```c
XSetInputFocus(display, win->client_window, RevertToPointerRoot, CurrentTime);
```

Dieser Aufruf ist **essentiell** und fehlt in vielen Tutorials/Beispielen.

### Reparenting Architektur

```
Frame Window (Dekoration)
├─ Titlebar (0, 0) → (width, 30)
│  └─ Close Button [X]
├─ Client Window (0, 30) → (width, height-20)
└─ Statusbar (0, height-20) → (width, height)
   └─ Resize Grip (nur WIN_NORMAL)
```

### IPC via X11

**Warum X11 Properties?**
- Natürliche Integration mit Event-Loop
- Keine Datei-Abhängigkeiten
- Funktioniert über Netzwerk (DISPLAY)

**Protokoll:**
1. Client schreibt Command in `_CORTEX_CMD` Property
2. Client sendet ClientMessage an root
3. WM empfängt Event, parst Command
4. WM schreibt Response in `_CORTEX_RESPONSE`
5. Client liest Response

### Socket-basierte Tools

**Warum Unix Sockets für Tools?**
- Persistent Daemon Processes
- Stream I/O für Terminal
- Standard Unix IPC Pattern

**Socket-Pfade:**
- cbashd: `/tmp/cbash-{SERVER_ID}.sock`
- ctermd: `/tmp/cterm-{SERVER_ID}.sock`
- cmcpd control: `/tmp/cmcpd-{PORT}.sock`

---

## Build & Installation

### Dependencies

```bash
sudo apt install libx11-dev libcairo2-dev python3 build-essential
```

### Build

```bash
# Window Manager
make

# Alle Tools
make -C tools

# Alles
make all
```

### Installation

```bash
sudo make install
# Installiert nach /usr/local/bin/
```

### Test (Xephyr)

```bash
make test
# Startet WM in nested X Server auf :1
```

---

## Weiterführende Themen

### Performance

- **Event Compression**: MotionNotify Events werden komprimiert
- **Cairo Surfaces**: werden pro Redraw neu erstellt (Caching wäre möglich, ist aber
  nicht implementiert — siehe ARCHITEKTUR §7)
- **Max Windows**: 100 (hardcoded, static array)

### Sicherheit

- **Fenster-IPC** (focus/move/resize/close): kein Shell-Parsing, direkte Xlib-Aufrufe
- **SPAWN + bash-Tool**: laufen durch `sh -c` — führen by design beliebigen Code aus!
  Nur in vertrauenswürdiger Umgebung betreiben
- **cbashd/ctermd**: ACHTUNG - führen beliebigen Code aus! Unix-Sockets sind lokal,
  aber unauthentifiziert
- **Authentication**: cmcpd hat HTTPS (self-signed, per Port) + Basic Auth/Bearer
  (SHA256-Passwort-Hash)

### Erweiterbarkeit

- **Neue IPC-Kommandos**: In wm.c hinzufügen (+ ccmd + ggf. cmcpd-Tool)
- **Neue Window-Typen**: WindowType enum erweitern
- **Neue Tools**: eigenes .c unter tools/ + Target in tools/Makefile

---

## Vergleich mit anderen WMs

| Feature | Cortex | dwm | i3 | awesome |
|---------|--------|-----|----|----|
| Sprache | C | C | C | C + Lua |
| LOC | 1.747 (WM) | ~2.000 | ~10.000 | ~30.000 |
| Tiling | Nein | Ja | Ja | Ja |
| Config | Runtime | Recompile | Text | Lua |
| IPC | X11 Props | Keine | i3-msg | awesome-client |
| MCP Tools | Ja (17) | Nein | Nein | Nein |

---

## Lizenz & Credits

**Lizenz:** [Siehe ../LICENSE](../LICENSE)

**Inspiriert von:**
- TinyWM (Minimale Architektur)
- dwm (Fokus-Management)
- i3 (IPC-Konzept)

**Entwickelt für:** LLM-Integration via Model Context Protocol

---

**Nächste Schritte:**
- [ARCHITEKTUR.md](ARCHITEKTUR.md) - Tiefer Eintauchen
- [API-REFERENCE.md](API-REFERENCE.md) - IPC nutzen
- [TOOLS.md](TOOLS.md) - Tools verwenden
