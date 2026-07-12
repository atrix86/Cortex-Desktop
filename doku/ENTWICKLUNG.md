# Development Guide

**Stand:** 2026-07-12

## Setup & Build

```bash
sudo apt install libx11-dev libcairo2-dev python3 build-essential

make            # WM + alle Tools
make -C tools   # nur Tools
make clean
```

Artefakte: `./cortex-wm` + `tools/{ccmd,cbash,cbashd,cterm,ctermd,cexe,cmcp}` (Binaries,
eingecheckt — bei Änderungen neu bauen). `tools/cmcpd` ist ein Python-Skript.

## Testen

```bash
make test       # startet Xephyr :1 (1280x720) und den WM darin
```

Manuell:
```bash
Xephyr -screen 1280x720 :1 &
DISPLAY=:1 ./cortex-wm
DISPLAY=:1 xterm &              # Testfenster
DISPLAY=:1 tools/ccmd list      # IPC prüfen
```

MCP-Smoke-Test:
```bash
tools/cmcpd --port 8081 --id=test &
curl -sk https://localhost:8081 -d '{"jsonrpc":"2.0","id":1,"method":"tools/list"}'
```
(Auth ist erst aktiv, wenn per Control-Socket/cmcp User+Passwort gesetzt wurden.)

## Debugging

- **WM-Logs:** der WM printf-t jedes Event/IPC-Kommando auf stdout.
- **GDB:** `DISPLAY=:1 gdb ./cortex-wm` — WM nie auf dem eigenen Display debuggen
  (Deadlock beim Grab), immer in Xephyr.
- **Valgrind:** `DISPLAY=:1 valgrind --leak-check=full ./cortex-wm`
- **X-Fehler:** `on_x_error()` in wm.c schluckt BadWindow (Fenster verschwinden
  asynchron); alles andere wird geloggt.

## Code-Konventionen

- Ein Modul = eine .c/.h; Verdrahtung über die Header, keine globalen Querimporte.
- Alle String-Ops mit Bounds (`snprintf`, nie `sprintf`).
- Antworten des WM immer über `ipc_set_response()` (eine Stelle).
- Tool-Pfade im WM über `exe_dir` (readlink /proc/self/exe) — nichts hartkodieren.

## Neue Features hinzufügen

- **Neues IPC-Kommando:** Konstante in wm.c + Case in `handle_client_message()` +
  Subcommand in ccmd.c + (optional) MCP-Tool in cmcpd (`TOOLS`-Dict + Handler) +
  Doku in API-REFERENCE.md/TOOLS.md.
- **Neuer Fenster-Typ:** `WindowType`-Enum (window.h) + `detect_window_type()` +
  Verhalten in ui.c (z.B. Resize-Grip) dokumentieren.
- **Neues Tool:** eigenes .c unter tools/ + Target in tools/Makefile.

## Git-Workflow

- Kleine, thematische Commits (`fix(wm): …`, `feat(cmcp): …`).
- Vor dem Push: `make` muss durchlaufen, Xephyr-Smoke-Test.

## Bekannte Baustellen

Siehe [ARCHITEKTUR.md §9](ARCHITEKTUR.md) — Stale-Pointer nach unmanage
(`wm_on_window_removed` toter Code), fehlendes Reparent vor `XDestroyWindow`,
Pfad-Interpolation in cmcpd `read_file`/`write_file`, hartkodierte Daemon-Pfade in
cbash.c/cterm.c/cmcpd, historisches `cortex.sh`.
