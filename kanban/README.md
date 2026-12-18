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

The GUI supports a project list with add, edit, and delete actions. Selecting a project shows its task board; projects with tasks cannot be deleted. Existing board files are migrated into a default project on load. The JSON file stores `projects`, `active_project_id`, and tasks with `projectId` ownership.

The GUI also supports drag and drop, horizontal board scrolling, per-column card scrolling with the mouse wheel, per-column task creation, edit (double click or right click), and delete. Columns are `backlog`, `in_progress`, `blocked`, and `done`. Tasks expose `blockedReason`, `createdAt`, `startedAt`, `blockedAt`, and `doneAt`; moving a task sets the relevant lifecycle date, and done tasks are ordered by completion date descending.

MCP tools include `list_projects`, `create_project`, `update_project`, `delete_project`, and `set_active_project`. `list_tasks` returns tasks with their project IDs and accepts an optional `projectId` filter. `get_board` returns one project's columns (defaults to the active project); task creation defaults to that project and accepts an explicit `projectId`. Task updates can move tasks between projects.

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
