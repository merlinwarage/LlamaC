/* main.c - command line.

   kanban.exe                          the board window (GUI)
   kanban.exe --no-ui                  MCP server on stdin/stdout (what an MCP client launches); --no-gui is the same
   kanban.exe --file board.json        board file (default: kanban.json next to the exe)
   kanban.exe --port 7070              also serve MCP on 127.0.0.1:7070 (with or without the window) */
#include "util.h"
#include "store.h"
#include "mcp.h"
#include "gui.h"
#include <shellapi.h>

int wmain(void)
{
    int argc, i, gui = 1, port = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc), *file = NULL, def[MAX_PATH * 2];
    for (i = 1; argv && i < argc; i++) {
        if (!wcscmp(argv[i], L"--no-ui") || !wcscmp(argv[i], L"--no-gui")) gui = 0;
        else if (!wcscmp(argv[i], L"--gui")) gui = 1;
        else if (!wcscmp(argv[i], L"--file") && i + 1 < argc) file = argv[++i];
        else if (!wcscmp(argv[i], L"--port") && i + 1 < argc) port = _wtoi(argv[++i]);
    }
    if (!file) {
        DWORD n = GetModuleFileNameW(NULL, def, MAX_PATH * 2 - 16);
        wchar_t *slash = n ? wcsrchr(def, L'\\') : NULL;
        if (slash) wcscpy(slash + 1, L"kanban.json");
        else wcscpy(def, L"kanban.json");
        file = def;
    }
    store_open(file); /* an unreadable file is reported by every tool call and by the window */
    if (port && !mcp_listen_tcp(port) && !gui) return 2;
    if (gui) return gui_run();
    mcp_serve_stdio();
    return 0;
}
