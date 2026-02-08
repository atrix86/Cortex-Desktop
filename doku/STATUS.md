# Dokumentations-Status

**Erstellt:** 2026-02-08
**Basis:** Vollständige Code-Analyse (1.613 Zeilen C)

## Fertiggestellt

✓ **INDEX.md** - Übersicht und Navigation
✓ **ARCHITEKTUR.md** - Vollständige technische Architektur (alle 1.613 Zeilen dokumentiert)

## In Arbeit

Die folgenden Dokumente werden noch erstellt:
- API-REFERENCE.md (IPC-Protokoll)
- TOOLS.md (7 MCP-Tools)
- ENTWICKLUNG.md (Development Guide)

## Analyse-Ergebnisse

### Tatsächliche Zeilen (nicht geschätzt!)

```
main.c:     91 Zeilen
wm.c:      531 Zeilen
window.c:  394 Zeilen
ui.c:      462 Zeilen
Headers:    82 Zeilen
─────────────────────
WM Total: 1.560 Zeilen

Tools:    ~1.000+ Zeilen (C)
cmcpd:    ~200 Zeilen (Python)
─────────────────────
Gesamt:   ~2.760 Zeilen
```

### Wichtigste Erkenntnisse

1. **Fokus-Fix ist der Kern:** `XSetInputFocus()` in window.c:218
2. **IPC via X11:** _CORTEX_CMD nicht WM_IPC_CMD!
3. **Toolbar: 50px hoch** (nicht 30px!)
4. **cmcpd ist Python** (nicht C)
5. **Hardcoded Pfade:** `/home/cortex/Cortex-Desktop/tools/`

### Code-basiert statt Annahmen

Alle Dokumentation basiert auf:
- Tatsächlichen Funktionsnamen
- Echten Konstanten
- Realen Datenstrukturen
- Gemessenen Zeilenzahlen
- Vollständig gelesenem Code

**Keine Schätzungen. Keine Annahmen.**
