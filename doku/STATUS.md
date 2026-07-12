# Dokumentations-Status

**Aktualisiert:** 2026-07-12 (vorher 2026-02-08)
**Basis:** Vollständige Code-Analyse (WM 1.747 Zeilen C · Tools 3.162 Zeilen C · cmcpd 823 Zeilen Python)

## Stand

✓ **INDEX.md** — Übersicht und Navigation
✓ **ARCHITEKTUR.md** — Technische Architektur, auf Code-Stand 2026-07-12 gebracht
  (json_escape_string, frame-relative Klick-Koordinaten, ConfigureRequest-Semantik,
  PropertyNotify/Titel-Updates, exe_dir statt hartkodierter Pfade, §9 Bekannte Probleme)
✓ **API-REFERENCE.md** — IPC-Protokoll (neu erstellt 2026-07-12)
✓ **TOOLS.md** — 8 Programme + 17 MCP-Tools (neu erstellt 2026-07-12)
✓ **ENTWICKLUNG.md** — Development Guide (neu erstellt 2026-07-12)

## Zeilen (gemessen, nicht geschätzt)

```
main.c:      90
wm.c:       648
window.c:   406
ui.c:       461
Headers:    142
─────────────────────
WM Total: 1.747 Zeilen

Tools (C): 3.162 Zeilen
cmcpd:       823 Zeilen (Python)
```

## Wichtigste Erkenntnisse

1. **Fokus-Fix ist der Kern:** `XSetInputFocus()` in window.c (`window_focus()`)
2. **IPC via X11:** `_CORTEX_CMD` / `_CORTEX_RESPONSE` / `_CORTEX_SPAWN`
3. **Toolbar: 50px hoch** (nicht 30px!)
4. **cmcpd ist Python** und spricht MCP über **HTTPS mit Auth**
5. **Pfade:** WM relozierbar (exe_dir); hartkodiert nur noch in cbash.c/cterm.c
   (Daemon-Start), cmcpd (Tool-Pfade) und cortex.sh

## Projekt-Kontext

- Ursprüngliche LLM-Gegenstelle war der alte **Cortex-Server (Go)** — stillgelegt.
  Anbindung an das neue cortex-os (Python, ws-cortex) ist offen.
- Derzeit auf keiner Maschine deployt; Entwicklung/Quelle: ProArt
  `~/Projekte/Cortex-Desktop`, GitHub `atrix86/Cortex-Desktop` (öffentlich).
- Offene Code-Baustellen: siehe ARCHITEKTUR.md §9.
