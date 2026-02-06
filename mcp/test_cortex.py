#!/usr/bin/env python3
"""
Test script for Cortex MCP tools (without MCP protocol).
Run this directly to test the IPC connection.
"""

import sys
sys.path.insert(0, '/opt/cortex-c/mcp')

from cortex_mcp import (
    list_windows,
    get_focused,
    focus_window,
    move_window,
    resize_window
)

def main():
    print("=== Cortex WM IPC Test ===\n")

    # List all windows
    print("1. Listing windows:")
    result = list_windows()
    if result["success"]:
        windows = result.get("data", [])
        if windows:
            for w in windows:
                focus = "*" if w.get("focused") else " "
                print(f"   {focus} [{w['id']}] {w['title']} @ {w['x']},{w['y']} ({w['w']}x{w['h']})")
        else:
            print("   No windows open")
    else:
        print(f"   Error: {result.get('error')}")

    print()

    # Get focused window
    print("2. Focused window:")
    result = get_focused()
    if result["success"]:
        w = result.get("data")
        if w:
            print(f"   [{w['id']}] {w['title']}")
        else:
            print("   None")
    else:
        print(f"   Error: {result.get('error')}")

    print()
    print("=== Test complete ===")


if __name__ == "__main__":
    main()
