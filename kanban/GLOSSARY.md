# Glossary

- **Project**: A named workspace that groups related tasks and has its own Kanban board.
- **Task**: A work item belonging to one project and occupying one board column.
- **Column**: One of `backlog`, `in_progress`, `blocked`, `done`. A task's order inside its column is kept; done tasks are
  ordered by completion date, newest first.
- **Active project**: The project currently selected in the GUI and used as the default project by MCP board and task
  creation tools. It is stored in the board file, so the window and the MCP servers share it.
- **Board file**: The JSON file holding all projects and tasks (`kanban.json` next to the exe unless `--file` is given).
  Several processes may open it; every change reloads it first and saves it with an atomic replace.
- **Lifecycle dates**: `createdAt`, `startedAt` (first move to in_progress), `blockedAt` (last move to blocked), `doneAt`
  (last move to done).
