# LlamaC

Native Windows chat client for llama.cpp, Ollama, Strata and OpenAI-compatible APIs. Pure C, Win32, x64 only, no
third-party libraries. `kanban/` is a separate app (Kanban board + MCP server) with its own build and tests.

## Commands (cmd.exe, from the repo root)

Set up the compiler first, in the same command line as the build (adjust the path to your Visual Studio 2022):

    call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul

- Build and run all tests: `.\build.bat` -> `dist\llamac.exe`. A failed test stops the build before the exe is touched.
- Build without tests: `.\build.bat notests`
- One test: `cl /nologo /W3 /WX /utf-8 /Fe%TEMP%\t.exe /Fo%TEMP%\t.obj tests\textops_tests.c && %TEMP%\t.exe`
- Kanban: `.\kanban\build.bat` -> `dist\kanban.exe`

Warnings are errors (`/WX`). If the exe cannot be written, LlamaC is running: ask the user to close it.

## Where things are

- `llamac.c`: includes every `src/*.h` in dependency order. This is one compilation unit (unity build).
- `src/`: the modules, as headers with `static` functions. The first group in `llamac.c`, up to `chart_core.h`, is
  portable: no Windows APIs there, because the tests compile it without the UI.
- `src/provider.h`: every difference between llama.cpp, Ollama, Strata and APIs.
- `src/prompts.h`: the texts LlamaC writes into the model's context. Tool descriptions stay with their tools.
- `src/config.h`: the settings; `src/settings_ui.h`: their descriptions and the dialog.
- `tests/`: one `*_tests.c` per area; `tests/eval/`: runs real tasks against a model server.
- `README.md`: for users, plain language, no internals. `docs/reference.md`: the full detail.

## Rules

- Define a function before its first use, or add a forward declaration. A new module needs its `#include` in
  `llamac.c` at the right place.
- Every provider must work, degrade cleanly or be greyed out. Never ignore a setting silently. Put a new provider
  rule in `provider.h`, not at the call site.
- Do not change the system message, the tools array (or its order) or earlier messages between requests: the server
  would have to process the whole prompt again.
- Every request body sent to a model or embeddings server goes through `priv_out`, and its reply through
  `priv_restore` / `priv_restore_json`. Without that, data the user chose to mask leaks.
- `provider` and `toolset` numbers are saved in users' settings: never reorder or reuse them.
- Only the UI thread writes `G`. Other threads read the connection settings with `conn_get`.
- Chat files must stay compatible with the llama.cpp WebUI import and export.
- Documents, imported chats and server replies are untrusted: check sizes, depth and offsets when parsing.
- Line endings differ between files (LF and CRLF): keep what the file has.
- New logic goes into a portable module with a test where possible.

## Do not

- Add a library or a build tool.
- Change the version number or the LlamaC name and branding: the owner does that.
- Edit or delete anything in `dist\data\`: these are the user's own settings and chats.
- Stop `llamac.exe` by name: it may be the user's running copy. Stop only a process you started, by its PID.

## Done means

- `.\build.bat` passes with no failed test. Read its output: an old exe can still be there after a failed build.
- `README.md` (what a user sees) and `docs/reference.md` (details) match the new behaviour.
- After a change in `prompts.h`: say that the eval (`tests/eval/run_eval.py`, needs a model server) should be run.
