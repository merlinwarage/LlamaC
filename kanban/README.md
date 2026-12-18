# Kanban (C, no dependencies)

A native Win32 Kanban board with an MCP server over newline-delimited JSON-RPC on stdio. OpenCode can launch the server using `mcp.json`; no separate LLM bridge is needed.

## Build

```bat
cl /nologo /std:c11 /W3 json.c kanban.c /Fe:kanban.exe ws2_32.lib gdi32.lib user32.lib /link /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup
```

## Run

```bat
kanban.exe --gui
kanban.exe --no-ui --file board.json
```

The GUI supports drag and drop, per-column task creation, edit (double click or right click), and delete. The MCP server supports `list_tasks`, `get_board`, `create_task`, `move_task`, `update_task`, and `delete_task`.

MCP config example:

```json
{
  "mcpServers": {
    "kanban": {
      "command": "path\\kanban.exe",
      "args": ["--no-ui", "--file", "board.json"]
    }
  }
}
```
