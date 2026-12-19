# Kanban

A small native Windows Kanban board. It is also an MCP server, so LlamaC (or any MCP client) can read and change the
board while you watch it in the window. Clients start it themselves from their `mcp.json`; no separate bridge is needed.

## Run

```bat
kanban.exe                         the board window
kanban.exe --file D:\work\board.json   use another board file (default: kanban.json next to kanban.exe)
kanban.exe --no-ui                 MCP server on stdin/stdout, no window (this is what an MCP client starts)
kanban.exe --port 7070             also serve MCP on 127.0.0.1:7070
```

The window and any number of MCP servers can use the same board file at the same time. Changes made by one show up in
the others right away, and nothing is lost when two of them save at once. If the board cannot be saved (the file is
read-only, for example), the change is reported as failed and undone.

The `--port` connection takes one JSON-RPC message per line and closes at the first line that is not one, so a web page
in your browser cannot use it. Anything on your computer can still connect to the port: use it only on a machine you
trust.

## Using the board

- **Projects** are listed on the left. Click one to open its board. Right-click or double-click a project to edit or
  delete it. A project can only be deleted when it has no tasks.
- **Add a task** with *New task*, the **+** in a column header, double-clicking empty space in a column, or Ctrl+N.
- **Move a task** by dragging its card. You can drop it in another column or anywhere within the same column. Moving a
  task to *In progress*, *Blocked* or *Done* records the date.
- **Edit a task** by double-clicking its card. There you can set the title, description, priority, column and blocked
  reason. Ctrl+Enter saves and Esc cancels.
- **Right-click a card** to move it, change its priority, move it to another project or delete it.
- Hover over a card to show its **×** delete button. Deleting always asks first.
- Scroll a column with the mouse wheel. Scroll the board sideways with Shift+wheel or the bar at the bottom.
- F5 reloads the board file.

*Done* is always sorted newest first. The window follows Windows' light or dark app mode and remembers its size and
position.

## Use with LlamaC

Add it to `data\mcp.json`:

```json
{
  "mcpServers": {
    "kanban": {
      "command": ".\\kanban.exe",
      "args": ["--no-ui"]
    }
  }
}
```

Add `"--file", "path\\board.json"` to `args` to point it at a particular board.

## MCP tools

| Tool | What it does |
| --- | --- |
| `list_projects` | Projects with their task counts; marks the active one |
| `create_project`, `update_project`, `delete_project` | Manage projects (only empty projects can be deleted) |
| `set_active_project` | Choose the project the other tools use by default |
| `get_board` | One project's tasks grouped by column (default: the active project) |
| `list_tasks` | Tasks across projects; optional `projectId` and `column` filters |
| `create_task` | New task (default: backlog of the active project); `priority` is `none`, `low`, `medium` or `high` |
| `move_task` | Move a task to the end of a column (`backlog`, `in_progress`, `blocked`, `done`) |
| `update_task` | Change the title, description, priority, blocked reason, project or dates |
| `delete_task` | Delete a task |

Results are compact JSON, and fields that are empty are left out.

## If something goes wrong

- **"The board file is not valid JSON"**: the file was damaged or edited by hand. Kanban will not overwrite it. Fix the
  file or move it away; a new empty board starts when no file exists.
- **Changes do not save**: check that the board file and its folder are not read-only.

## Build

From an x64 Native Tools prompt (or after `vcvars64.bat`), run `build.bat` in this folder. It builds and runs the tests
first, then writes `..\dist\kanban.exe`. `build.bat notests` skips the tests.
