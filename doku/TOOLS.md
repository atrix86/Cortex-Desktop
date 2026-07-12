# Werkzeuge & MCP-Tools

**Stand:** 2026-07-12 (Code-Stand tools/)

Zwei Ebenen: **8 Programme** (C-Binaries + 1 Python-Skript) und die **17 MCP-Tools**,
die cmcpd daraus für ein LLM baut.

---

## Die 8 Programme

### ccmd — WM Command Client (230 Zeilen C)
Sendet IPC-Kommandos an den WM (X11-Protokoll, siehe [API-REFERENCE.md](API-REFERENCE.md))
und druckt die Antwort. Wird von cmcpd für alle Fenster-Tools benutzt.

### cbash / cbashd — sichtbares Bash-Terminal (172 / 440 Zeilen C)
- **cbashd** (`--id=SERVER_ID`): Daemon mit eigenem X11-Fenster; zeigt die
  Kommando-Historie der LLM-Bash-Aufrufe. Horcht auf `/tmp/cbash-<id>.sock`,
  führt Kommandos aus, zeigt Output im Fenster an.
- **cbash** (`--id=ID -c "kommando"`): Client; startet cbashd automatisch, falls er
  für diese ID noch nicht läuft (Pfad zum Daemon derzeit hartkodiert:
  `/home/cortex/Cortex-Desktop/tools/cbashd`).
- Zweck: Der Mensch SIEHT auf dem Desktop, was das LLM per bash tut.

### cterm / ctermd — Shared Terminal (279 / 994 Zeilen C)
- **ctermd** (`--id=ID [--cmd=…] [--cols=100] [--rows=30]`): PTY-Terminal mit eigenem
  X11-Fenster und ANSI-Parser. Der Mensch tippt normal hinein; das LLM liest/schreibt
  über `/tmp/cterm-<id>.sock`.
  Socket-Kommandos: `READ` (Screen-Buffer) · `WRITE:text` (Eingabe an PTY) ·
  `CURSOR` (Position) · `RESIZE:cols,rows` · `CLOSE`.
- **cterm**: Client-CLI: `open [command]` (startet ctermd, Default /bin/bash) ·
  `read` · `write "text"` · `cursor` · `close` · `status`.
- Zweck: LLM und Mensch teilen sich DASSELBE Terminal (vim, htop, python, …).

### cexe — Ausführen-Dialog (246 Zeilen C)
Kleines Cairo-Eingabefenster („Ausführen"), startet das eingetippte Kommando.
Über den EXE-Toolbar-Button des WM erreichbar.

### cmcp — MCP Control Panel (801 Zeilen C)
Cairo-GUI zum Verwalten mehrerer cmcpd-Instanzen: anlegen (ID, Port, User, Passwort),
starten/stoppen, Status sehen. Spricht mit den Daemons über deren Control-Socket
(`/tmp/cmcpd-<port>.sock`); laufende Instanzen liegen als Info-Dateien unter
`/tmp/cmcpd-servers/`. Über den MCP-Toolbar-Button des WM erreichbar.

### cmcpd — der MCP-Server (823 Zeilen Python)
`cmcpd [--port 8081] [--host 0.0.0.0] [--id ID]`
- **Transport:** JSON-RPC (MCP) über **HTTPS** — self-signed Zertifikat je Port
  (`/tmp/cmcpd-<port>-cert.pem`), wird bei Bedarf erzeugt.
- **Auth:** Basic Auth (`user:pass`) oder Bearer-Token; Passwort liegt nur als
  SHA256-Hash im Prozess, gesetzt über den Control-Socket (via cmcp-Panel).
- **MCP-Methoden:** `initialize`, `tools/list`, `tools/call`.
- **Multi-Instanz:** mehrere cmcpd parallel (je ID/Port), z.B. eine Instanz pro
  LLM-Agent — jede bekommt ihr eigenes cbashd-Fenster und Shared Terminal.
- ⚠️ Tool-Pfade (ccmd/cbash/cterm) sind hartkodiert auf
  `/home/cortex/Cortex-Desktop/tools/`.

---

## Die 17 MCP-Tools (cmcpd)

**Fenster** (via ccmd → X11-IPC):

| Tool | Parameter | Funktion |
|------|-----------|----------|
| list_windows | — | Alle Fenster (id, title, x, y, w, h, focused) |
| get_focused | — | Fokussiertes Fenster |
| focus_window | window_id | Fenster fokussieren |
| close_window | window_id | Fenster schließen (WM_DELETE, sonst Kill) |
| move_window | window_id, x, y | Verschieben |
| resize_window | window_id, width, height | Größe ändern |
| spawn | command | Programm starten (sh -c) |
| exit_wm | — | WM beenden |

**Bash & Dateien** (via cbash → cbashd, für den Menschen sichtbar):

| Tool | Parameter | Funktion |
|------|-----------|----------|
| bash | command | Kommando im sichtbaren Terminal (Timeout 60 s) |
| read_file | path | Datei lesen (`cat` im Terminal, Timeout 30 s) |
| write_file | path, content | Datei schreiben (Heredoc im Terminal) |

**Shared Terminal** (via cterm → ctermd):

| Tool | Parameter | Funktion |
|------|-----------|----------|
| shared_open | command (Default /bin/bash) | Shared Terminal öffnen |
| shared_read | — | Aktuellen Screen-Inhalt lesen |
| shared_write | text | Tasten/Text senden (`\n` = Enter, `\e` = Escape) |
| shared_cursor | — | Cursor-Position |
| shared_status | — | Läuft das Terminal? |
| shared_close | — | Terminal schließen |

**Bekannte Schwächen:** `read_file`/`write_file` interpolieren den Pfad roh in einen
Shell-String (Leerzeichen/Sonderzeichen brechen); Inhalt mit der Zeile `CMCPD_EOF`
bricht das Heredoc von `write_file`. Siehe ARCHITEKTUR §9.
