# API-Referenz: IPC-Protokoll

**Stand:** 2026-07-12 (Code-Stand wm.c/ccmd.c)

Der WM wird über **X11-Properties + ClientMessage** ferngesteuert — keine Sockets,
keine Dateien. Funktioniert überall, wo `DISPLAY` hinzeigt (auch über SSH-X-Forwarding).

## Ablauf

1. Client schreibt ggf. Daten in eine Property am Root-Window (nur bei SPAWN)
2. Client sendet ein `ClientMessage` (Typ `_CORTEX_CMD`, format 32) an das Root-Window
   - `data.l[0]` = Kommando-ID, `data.l[1..3]` = Argumente
3. WM verarbeitet das Event im Event-Loop (`handle_client_message`)
4. WM schreibt die Antwort als String in die Property `_CORTEX_RESPONSE` am Root-Window
5. Client liest `_CORTEX_RESPONSE`

## Atoms

| Atom | Zweck |
|------|-------|
| `_CORTEX_CMD` | ClientMessage-Typ für Kommandos |
| `_CORTEX_RESPONSE` | Antwort-String des WM (am Root-Window) |
| `_CORTEX_SPAWN` | Kommando-String für SPAWN (am Root-Window, wird beim Lesen gelöscht) |
| `_CORTEX_WINDOW_TYPE` | Optional am Client-Fenster: erzwingt WindowType (0=normal, 1=dialog, …) |

## Kommandos

| ID | Name | Argumente | Antwort |
|----|------|-----------|---------|
| 1 | EXIT | — | `OK:exit` (Event-Loop endet) |
| 2 | LIST_WINDOWS | — | JSON-Array `[{id,title,x,y,w,h,focused},…]` |
| 3 | FOCUS_WINDOW | l[1]=window_id | `OK:focused` / `ERR:window not found` |
| 4 | CLOSE_WINDOW | l[1]=window_id | `OK:closed` / `ERR:window not found` |
| 5 | SPAWN | Kommando vorher in `_CORTEX_SPAWN` schreiben | `OK:spawned` / `ERR:no command in _CORTEX_SPAWN` |
| 6 | GET_FOCUSED | — | JSON-Objekt `{id,title,x,y,w,h}` oder `null` |
| 7 | MOVE_WINDOW | l[1]=id, l[2]=x, l[3]=y | `OK:moved` / `ERR:…` |
| 8 | RESIZE_WINDOW | l[1]=id, l[2]=w, l[3]=h | `OK:resized` / `ERR:…` |

Unbekannte ID → `ERR:unknown command <id>`.

## Antwort-Format

- `OK:<detail>` — Erfolg
- `ERR:<grund>` — Fehler
- JSON (`[`/`{` als erstes Zeichen) — Daten-Antworten (LIST_WINDOWS, GET_FOCUSED)
- `null` — GET_FOCUSED ohne fokussiertes Fenster

Fenstertitel in JSON-Antworten werden escaped (`"`, `\`, `\n`, `\r`, `\t`;
andere Control-Zeichen entfernt) — `json_escape_string()` in wm.c.

## Eigenheiten / Grenzen

- **Keine Request-IDs:** `_CORTEX_RESPONSE` ist ein einzelner Slot am Root-Window.
  Zwei gleichzeitige Clients können sich die Antwort überschreiben — das Protokoll ist
  für EINEN steuernden Client gedacht (cmcpd serialisiert das über ccmd-Aufrufe).
- **SPAWN ist Shell:** das Kommando läuft über `sh -c` — Shell-Syntax erlaubt,
  entsprechend nur vertrauenswürdige Aufrufer.
- **window_id** ist die X11-ID des CLIENT-Fensters (nicht des Frames).
- LIST_WINDOWS-Antwort ist auf 1024 Bytes gedeckelt — bei vielen Fenstern wird die
  Liste abgeschnitten (Einträge brauchen je ~100 Bytes).

## Referenz-Client: ccmd

```
ccmd exit                    # WM beenden
ccmd list                    # Fenster als JSON
ccmd focus <window_id>       # Fokussieren
ccmd close <window_id>       # Schließen
ccmd focused                 # Fokussiertes Fenster (JSON)
ccmd move <id> <x> <y>       # Verschieben
ccmd resize <id> <w> <h>     # Größe ändern
ccmd spawn <command>         # Programm starten
```

Implementierung: `tools/ccmd.c` (230 Zeilen) — schreibt `_CORTEX_SPAWN`, sendet das
ClientMessage, pollt `_CORTEX_RESPONSE` und druckt sie auf stdout.
