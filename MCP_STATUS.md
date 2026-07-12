# MCP Refactoring Status

> **Historisch (Feb 2026):** Momentaufnahme des MCP-Umbaus. Die Gegenstelle
> „cortex-server (Go)" existiert nicht mehr. Aktueller Stand: doku/STATUS.md,
> Tool-Übersicht: doku/TOOLS.md.

## Gebaut / Geändert

| Komponente | Änderung |
|------------|----------|
| **cmcpd** | + read_file, write_file Tools |
| **cmcpd** | + HTTPS (self-signed certs) |
| **cmcpd** | + Password Hashing (SHA256) |
| **cmcpd** | + Per-Port Zertifikate |
| **cmcpd** | + read/write sichtbar auf Desktop |
| **cortex-server** | - bash, read_file, write_file entfernt (jetzt via MCP) |
| **cortex-server** | + TLS config für self-signed certs |
| **config.yaml** | http:// → https:// |

## Getestet & Funktioniert

| Tool | Status |
|------|--------|
| bash | sichtbar |
| read_file | sichtbar |
| write_file | sichtbar |
| list_windows | OK |
| spawn | OK |
| close_window | OK |
| shared_open | OK |
| shared_read | OK |
| shared_write | OK |
| shared_cursor | OK |
| shared_status | OK |
| shared_close | OK |
| Auth (user:pass) | OK |
| HTTPS | OK |

## Commits

- `a88b1ee` feat: Add read_file and write_file tools to cmcpd
- `2c9e712` security: Add HTTPS and password hashing to cmcpd
- `bc4d45b` fix: Per-port SSL certificates to avoid permission issues
- `2d8cd7e` feat: Make read_file and write_file visible on desktop

## Architektur

```
┌─────────────────┐     HTTPS/Auth      ┌─────────────┐
│  cortex-server  │ ◄─────────────────► │    cmcpd    │
│    (Go API)     │                     │  (Python)   │
└─────────────────┘                     └─────────────┘
                                              │
                                              ▼
                                        ┌─────────────┐
                                        │   cbash     │
                                        │   ccmd      │
                                        │   cterm     │
                                        └─────────────┘
                                              │
                                              ▼
                                        ┌─────────────┐
                                        │  Desktop    │
                                        │  (sichtbar) │
                                        └─────────────┘
```

## Sicherheit

- Passwörter werden als SHA256-Hash gespeichert (nie Plaintext)
- HTTPS zwischen cortex-server und cmcpd
- Self-signed Zertifikate pro Port (multi-user support)
- Basic Auth oder Bearer Token unterstützt
