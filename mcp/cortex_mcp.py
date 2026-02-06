#!/usr/bin/env python3
"""
Cortex WM - MCP Server
Allows LLMs to control the Cortex Window Manager via IPC

Usage:
  python3 cortex_mcp.py

MCP Tools provided:
  - list_windows: Get all managed windows
  - get_focused: Get currently focused window
  - focus_window: Focus a specific window
  - close_window: Close a specific window
  - move_window: Move a window to x,y position
  - resize_window: Resize a window to width,height
  - exit_wm: Shutdown the window manager
"""

import json
import subprocess
import sys
from typing import Any

# Path to ccmd tool
CCMD_PATH = "/opt/cortex-c/tools/ccmd"


def run_ccmd(*args: str) -> dict[str, Any]:
    """Run ccmd command and return parsed result."""
    try:
        result = subprocess.run(
            [CCMD_PATH, *args],
            capture_output=True,
            text=True,
            timeout=5
        )
        output = result.stdout.strip()

        # Try to parse as JSON
        if output.startswith('[') or output.startswith('{'):
            return {"success": True, "data": json.loads(output)}
        elif output.startswith("OK:"):
            return {"success": True, "message": output[3:]}
        elif output.startswith("ERR:"):
            return {"success": False, "error": output[4:]}
        elif output == "null":
            return {"success": True, "data": None}
        else:
            return {"success": True, "raw": output}

    except subprocess.TimeoutExpired:
        return {"success": False, "error": "Command timed out"}
    except json.JSONDecodeError as e:
        return {"success": False, "error": f"JSON parse error: {e}", "raw": output}
    except Exception as e:
        return {"success": False, "error": str(e)}


# ============================================================
# MCP Tool Implementations
# ============================================================

def list_windows() -> dict:
    """
    List all managed windows.

    Returns:
        List of window objects with id, title, x, y, width, height, focused
    """
    return run_ccmd("list")


def get_focused() -> dict:
    """
    Get the currently focused window.

    Returns:
        Window object or null if no window is focused
    """
    return run_ccmd("focused")


def focus_window(window_id: int) -> dict:
    """
    Focus a specific window.

    Args:
        window_id: The X11 window ID to focus

    Returns:
        Success/error status
    """
    return run_ccmd("focus", str(window_id))


def close_window(window_id: int) -> dict:
    """
    Close a specific window.

    Args:
        window_id: The X11 window ID to close

    Returns:
        Success/error status
    """
    return run_ccmd("close", str(window_id))


def move_window(window_id: int, x: int, y: int) -> dict:
    """
    Move a window to a specific position.

    Args:
        window_id: The X11 window ID to move
        x: New X position
        y: New Y position

    Returns:
        Success/error status
    """
    return run_ccmd("move", str(window_id), str(x), str(y))


def resize_window(window_id: int, width: int, height: int) -> dict:
    """
    Resize a window.

    Args:
        window_id: The X11 window ID to resize
        width: New width
        height: New height

    Returns:
        Success/error status
    """
    return run_ccmd("resize", str(window_id), str(width), str(height))


def exit_wm() -> dict:
    """
    Shutdown the Cortex Window Manager.

    Returns:
        Success/error status
    """
    return run_ccmd("exit")


# ============================================================
# MCP Protocol Handler
# ============================================================

TOOLS = {
    "list_windows": {
        "description": "List all managed windows with their properties",
        "parameters": {},
        "handler": list_windows
    },
    "get_focused": {
        "description": "Get the currently focused window",
        "parameters": {},
        "handler": get_focused
    },
    "focus_window": {
        "description": "Focus a specific window by its ID",
        "parameters": {
            "window_id": {"type": "integer", "description": "X11 window ID"}
        },
        "handler": focus_window
    },
    "close_window": {
        "description": "Close a specific window by its ID",
        "parameters": {
            "window_id": {"type": "integer", "description": "X11 window ID"}
        },
        "handler": close_window
    },
    "move_window": {
        "description": "Move a window to a specific position",
        "parameters": {
            "window_id": {"type": "integer", "description": "X11 window ID"},
            "x": {"type": "integer", "description": "New X position"},
            "y": {"type": "integer", "description": "New Y position"}
        },
        "handler": move_window
    },
    "resize_window": {
        "description": "Resize a window to specific dimensions",
        "parameters": {
            "window_id": {"type": "integer", "description": "X11 window ID"},
            "width": {"type": "integer", "description": "New width"},
            "height": {"type": "integer", "description": "New height"}
        },
        "handler": resize_window
    },
    "exit_wm": {
        "description": "Shutdown the Cortex Window Manager",
        "parameters": {},
        "handler": exit_wm
    }
}


def handle_request(request: dict) -> dict:
    """Handle incoming MCP request."""
    method = request.get("method", "")
    params = request.get("params", {})
    req_id = request.get("id")

    if method == "initialize":
        return {
            "jsonrpc": "2.0",
            "id": req_id,
            "result": {
                "protocolVersion": "2024-11-05",
                "serverInfo": {
                    "name": "cortex-wm",
                    "version": "1.0.0"
                },
                "capabilities": {
                    "tools": {}
                }
            }
        }

    elif method == "tools/list":
        tools_list = []
        for name, info in TOOLS.items():
            tool_def = {
                "name": name,
                "description": info["description"],
                "inputSchema": {
                    "type": "object",
                    "properties": info["parameters"],
                    "required": list(info["parameters"].keys())
                }
            }
            tools_list.append(tool_def)

        return {
            "jsonrpc": "2.0",
            "id": req_id,
            "result": {"tools": tools_list}
        }

    elif method == "tools/call":
        tool_name = params.get("name")
        tool_args = params.get("arguments", {})

        if tool_name not in TOOLS:
            return {
                "jsonrpc": "2.0",
                "id": req_id,
                "error": {"code": -32601, "message": f"Unknown tool: {tool_name}"}
            }

        handler = TOOLS[tool_name]["handler"]
        result = handler(**tool_args)

        return {
            "jsonrpc": "2.0",
            "id": req_id,
            "result": {
                "content": [
                    {"type": "text", "text": json.dumps(result, indent=2)}
                ]
            }
        }

    elif method == "notifications/initialized":
        return None  # No response for notifications

    else:
        return {
            "jsonrpc": "2.0",
            "id": req_id,
            "error": {"code": -32601, "message": f"Unknown method: {method}"}
        }


def main():
    """Main MCP server loop (stdio transport)."""
    sys.stderr.write("Cortex WM MCP Server started\n")

    while True:
        try:
            line = sys.stdin.readline()
            if not line:
                break

            request = json.loads(line)
            response = handle_request(request)

            if response:
                sys.stdout.write(json.dumps(response) + "\n")
                sys.stdout.flush()

        except json.JSONDecodeError as e:
            sys.stderr.write(f"JSON decode error: {e}\n")
        except Exception as e:
            sys.stderr.write(f"Error: {e}\n")


if __name__ == "__main__":
    main()
