#!/bin/bash
# Cortex Unified Starter
# Usage: ./cortex.sh [desktop|tui]

CORTEX_HOME="/home/cortex"
DESKTOP_DIR="$CORTEX_HOME/Cortex-Desktop"
SERVER_DIR="$CORTEX_HOME/Cortex-Server"
TOOLS_DIR="$DESKTOP_DIR/tools"

GREEN="\033[0;32m"
RED="\033[0;31m"
NC="\033[0m"

log() { echo -e "${GREEN}[CORTEX]${NC} $1"; }
err() { echo -e "${RED}[ERROR]${NC} $1"; }

# Start MCP + Server (background)
start_backend() {
    log "Starting backend..."

    # cbashd
    if ! pgrep -f "cbashd.*main" > /dev/null; then
        cd "$TOOLS_DIR"
        ./cbashd --id=main &
        sleep 0.5
    fi

    # cmcpd
    if ! pgrep -f "cmcpd" > /dev/null; then
        cd "$TOOLS_DIR"
        python3 ./cmcpd --port 8081 --id=main &
        sleep 1
    fi

    # cortex-server
    if ! pgrep -f "cortex-server" > /dev/null; then
        cd "$SERVER_DIR"
        ./cortex-server -c ./local/config/config.yaml &
        for i in {1..10}; do
            nc -z localhost 9190 2>/dev/null && break
            sleep 1
        done
    fi

    log "Backend ready"
}

case "${1:-}" in
    desktop)
        # Startet X11 mit Cortex Desktop (ohne Server/MCP)
        log "Starting Desktop..."
        exec startx "$DESKTOP_DIR/cortex-wm"
        ;;
    tui)
        # Startet Backend + TUI direkt im Terminal
        start_backend
        log "Starting TUI..."
        cd "$SERVER_DIR"
        exec ./cortex-tui
        ;;
    tui-x)
        # Startet Backend + TUI auf X11 (in xterm)
        start_backend
        log "Starting TUI on X11..."
        exec startx /usr/bin/xterm -fa monospace -fs 14 -e "$SERVER_DIR/cortex-tui"
        ;;
    stop)
        log "Stopping all..."
        pkill -f "cortex-server" 2>/dev/null || true
        pkill -f "cmcpd" 2>/dev/null || true
        pkill -f "cbashd" 2>/dev/null || true
        pkill -f "ctermd" 2>/dev/null || true
        pkill -f "cortex-wm" 2>/dev/null || true
        pkill -f "cortex-tui" 2>/dev/null || true
        log "Done"
        ;;
    status)
        echo "=== Cortex Status ==="
        pgrep -f "cortex-server" > /dev/null && echo -e "Server:  ${GREEN}OK${NC}" || echo -e "Server:  ${RED}--${NC}"
        pgrep -f "cmcpd" > /dev/null && echo -e "cmcpd:   ${GREEN}OK${NC}" || echo -e "cmcpd:   ${RED}--${NC}"
        pgrep -f "cortex-wm" > /dev/null && echo -e "Desktop: ${GREEN}OK${NC}" || echo -e "Desktop: ${RED}--${NC}"
        pgrep -f "cortex-tui" > /dev/null && echo -e "TUI:     ${GREEN}OK${NC}" || echo -e "TUI:     ${RED}--${NC}"
        ;;
    *)
        echo "Usage: $0 [desktop|tui|tui-x|stop|status]"
        echo ""
        echo "  desktop  - X11 + Cortex Desktop (ohne Server)"
        echo "  tui      - Backend + TUI (direkt im Terminal)"
        echo "  tui-x    - Backend + TUI auf X11 (startet X)"
        echo "  stop     - Alles stoppen"
        echo "  status   - Status anzeigen"
        ;;
esac
