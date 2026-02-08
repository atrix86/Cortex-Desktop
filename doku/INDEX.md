# Cortex-Desktop Dokumentation

**Letzte Aktualisierung:** 2026-02-08
**Basis:** Vollständige Code-Analyse (1.613 Zeilen C-Code)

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

Cortex-Desktop ist ein **minimalistischer X11 Window Manager in C** (1.613 LOC) mit integriertem IPC-System und 7 MCP-Tools für LLM-Integration.

### Kernmerkmale

- ✓ **Korrekter Fokus** via `XSetInputFocus()` (Hauptfeature!)
- ✓ **Reparenting WM** mit Cairo-Dekoration
- ✓ **IPC via X11 Properties** (_CORTEX_CMD, _CORTEX_RESPONSE)
- ✓ **8 MCP-Tools** (ccmd, cbash, cbashd, cterm, ctermd, cexe, cmcp, cmcpd)
- ✓ **4 Toolbar-Buttons** (MCP, EXE, INFO, EXIT)

### Technologie

- **Sprache**: C (WM + Tools), Python (cmcpd)
- **Display**: X11 via Xlib
- **Rendering**: Cairo 2D
- **Build**: GNU Make
- **IPC**: X11 ClientMessage + Unix Sockets

### Statistik

```
Window Manager:   531 Zeilen (main.c + wm.c + window.c + ui.c)
Header Files:     82 Zeilen
Tools:            ~1.000 Zeilen
Gesamt:           1.613 Zeilen C-Code + 1 Python-Script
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

**Alle 8 MCP-Tools:**
- **ccmd**: WM Command Client
- **cbash**: Bash Terminal Client
- **cbashd**: Bash Terminal Daemon (Unix Socket)
- **cterm**: PTY Terminal Client
- **ctermd**: PTY Terminal Daemon (ANSI-Parser)
- **cexe**: Execute Dialog
- **cmcp**: MCP Control Panel (GUI)
- **cmcpd**: MCP HTTP Server (Python)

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
| Entry Point | main.c | 91 | Init, Signal-Handler, Event-Loop Start |
| WM Core | wm.c | 531 | Event-Loop, IPC, Toolbar-Handler |
| Window Mgmt | window.c | 394 | Reparenting, **Fokus-Fix**, Lifecycle |
| UI Rendering | ui.c | 462 | Cairo-Rendering, Toolbar, Decorations |

### MCP-Tools

| Tool | Größe | Typ | Funktion |
|------|-------|-----|----------|
| cortex-wm | ~30KB | Binary | Window Manager |
| ccmd | ~15KB | Binary (C) | IPC Client |
| cbash | ~12KB | Binary (C) | Bash Client |
| cbashd | ~25KB | Binary (C) | Bash Daemon (GUI) |
| cterm | ~10KB | Binary (C) | Terminal Client |
| ctermd | ~45KB | Binary (C) | PTY Terminal Daemon |
| cexe | ~18KB | Binary (C) | Execute Dialog |
| cmcp | ~22KB | Binary (C) | MCP Control Panel |
| cmcpd | ~10KB | Script (Python) | MCP HTTP Server |

---

## Integration mit Cortex-Server

Cortex-Desktop kann von Cortex-Server (Go LLM Server) genutzt werden:

```
Cortex-Server (LLM)
  ├─ Tool: bash → ccmd list
  ├─ Tool: bash → cbash --id=server1 -c "ls"
  └─ MCP Bridge → http://localhost:8081 (cmcpd)
       └─ Desktop Tools (list_windows, focus_window, ...)
```

**Details:** Siehe [../Cortex-Server/doku/INTEGRATION.md](../../Cortex-Server/doku/INTEGRATION.md)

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
- **Cairo Caching**: Surfaces werden wiederverwendet
- **Max Windows**: 100 (hardcoded, static array)

### Sicherheit

- **Command Injection**: Nicht möglich (kein Shell-Parsing in IPC)
- **cbashd**: ACHTUNG - führt beliebigen Code aus! Nur in vertrauenswürdiger Umgebung
- **Authentication**: cmcpd hat Basic Auth + Bearer Token

### Erweiterbarkeit

- **Neue IPC-Kommandos**: In wm.c hinzufügen
- **Neue Window-Typen**: WindowType enum erweitern
- **Neue Tools**: Via create_tool oder manuell in tools/

---

## Vergleich mit anderen WMs

| Feature | Cortex | dwm | i3 | awesome |
|---------|--------|-----|----|----|
| Sprache | C | C | C | C + Lua |
| LOC | 1.613 | ~2.000 | ~10.000 | ~30.000 |
| Tiling | Nein | Ja | Ja | Ja |
| Config | Runtime | Recompile | Text | Lua |
| IPC | X11 Props | Keine | i3-msg | awesome-client |
| MCP Tools | Ja (7) | Nein | Nein | Nein |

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
