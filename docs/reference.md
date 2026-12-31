# LlamaC reference

The complete description of how LlamaC works: every setting, the exact behaviour of compression, the LlamaC Loop and the tools, what is sent to the server, measurements, the project layout and the tests. For an introduction, see the [README](../README.md).

## Features

### Chat experience

- **Streaming chat** over llama-server's OpenAI-compatible API, with live token streaming and generation speed stats. Other OpenAI-compatible APIs (OpenAI, Gemini, Claude, vLLM, LM Studio) work too, without the llama-server-only features. Ollama and Strata have their own **Provider** setting.
- **Smooth output.** Text appears a whole word at a time and fades in (the reasoning in the Thinking block too), and the view glides down as lines are added instead of jumping a line at a time. The fade-in and the gliding can be switched off under **Settings > Display**.
- **Model per reply.** Each answer's header names the model that wrote it (for a llama-server model, its `.gguf` file name), so a chat that switched models shows which reply came from which. It is saved with the chat.
- **Branching conversations.** Regenerate or edit a message and flip between alternatives (`‹ 1 / 2 ›`).
- **Edit a reply and continue.** Correct the model's answer and let it go on from your text, as a new branch. This also continues a reply that hit the token limit.
- **Message queue.** Write a message while the model is working and the Stop button becomes **Queue** (**Answer** when the model has asked you a question), with a separate red **Stop** to its left; with an empty box and nothing attached it is Stop again. Queue or Enter puts the message in the **Queued** card above the input box: up to 8 messages, with their attachments; a ninth stays in the box. Four rows are shown and the mouse wheel scrolls the rest. **Edit** (or a click on the row, or Up in an empty input box for the newest) takes a message back into the box, **✕** removes it. In a low window the card is hidden when there is no room for it; the messages still wait.
  - Messages go out one at a time, in order. While the model is running tools, the next one joins the task after the current tool round: it appears as "You (while it worked)" after the tool results, and the model reads it in its next step. Otherwise it is sent when the reply is complete. A reply that is still being written is not interrupted, and a draft in the box is kept.
  - A message belongs to the chat it was written in. If you open another chat meanwhile, the card shows the chat's name before the text, and LlamaC goes back to that chat to send it.
  - **Stop** and a failed request put all queued messages back into the box, before anything you have typed since. The queue is not saved: it is lost when LlamaC closes.
  - The task goes on with the same reasoning (Send reasoning back counts the queued message as part of the running task), so the server's prompt cache stays valid.
- **Tool calls as status lines.** Each call is one line: a status glyph, the verb in a small pill (Read, Edit, Write, Grep, Run, Plan, ...), the target in the code font (path, pattern, command) and a dim detail (line range, folder, number of edits). MCP tools show the tool name and "on <server>". While the call runs, the glyph spins (the Thinking header's star frames), a highlight sweeps over the target and the running time counts up; the line then shows ✓ done, ✗ error, ⊘ denied or – (never ran: stopped), and the time when it took 50 ms or more. Times are not saved: after a restart the line shows only the result. The runner reports each call's start and end as they happen; the results themselves still arrive when the whole round has finished.
- **Diffs of file changes.** `write_file`, `edit_file`, `multi_edit`, `copy_lines` and `delete_file` record the file before and after the call (text files up to 2 MB; binary or larger files get no diff), so the diff shows what really changed, including fuzzy matches, line endings and appends, not the call's arguments. Shown under the tool result as a card: file name, "new file" / "deleted", +added -removed; then hunks with 3 lines of context, line numbers, the line syntax-highlighted by the file extension on a green or red row, and the changed words of a replaced line on a stronger tint. More than 60 lines: the first 40 are shown, the rest behind **Show N more lines**. Saved with the chat (`llamacDiff` on the tool result, up to 32 KB; the counts stay exact when it is cut); never sent to the model. Shown with **Show reasoning blocks** off too. The approval card still shows its own text preview.
- **Plan card.** The latest `update_plan` checklist of the chat (else the plan carried in a LlamaC Loop note or a compression summary) is pinned above the input box: a progress bar, "3 / 7", and one row per step (a ring for pending, a spinning arc on the step in progress while the chat works, a green check that pops in with a short green flash of the row when a step gets done). Up to 6 rows; more scroll with the wheel, and the step in progress is scrolled into view. Click the header to fold it to one line (the current step); **x** hides it until the plan changes. It is shown while the plan has open steps or was written in the current turn. Not shown in the copilot panel or in a window too low for it.
- **Approval and question card.** Tool approvals and `ask_user` questions no longer open Windows dialogs. A card in the plan card's style appears right above the input box (under the plan card), with a border that pulses while it waits; the taskbar button flashes when LlamaC is not in front, and in copilot mode the panel opens and hosts the card between the chat and the input box. Approval: a title ("Run this command?", "Edit src/app.c?", "Run <tool>?"), the tool and a warning line (commands run as you, not sandboxed; a screenshot is sent to the model; a checkpoint is kept), then a code box with the command, the diff preview (removed / added lines on red / green rows) or the arguments (up to 8,000 characters). Long text scrolls with the wheel; lines wrap, so a long command is never cut. Buttons **Allow once** (`Alt+Y`), **Always allow** (`Alt+A`: this tool until LlamaC restarts), **Deny** (`Alt+N`, or `Esc` in the input box or the chat view). Question: the question, up to 8 answers as numbered rows (click, `Alt+1`...`Alt+8`, or Up / Down in an empty input box and `Enter`); text typed in the input box and `Enter` is sent as the answer; `Esc` closes it without an answer. **Stop** ends the wait (a pending approval counts as denied). The card belongs to the working chat; when another chat is shown it says which one. In a `--run` test, approvals are denied and questions answered "not available".
- **End of a long run.** When a run (your message with all its tool rounds and Loop sessions) took 15 s or more and ends, or fails, while no llamac window is in front, the taskbar button flashes three times and stays lit. With the main window and the panel both hidden (Copilot mode), a notification appears at the tray icon instead; it holds no chat text, and a click opens the panel. Not after **Stop**. Windows' own notification settings apply.
- **Header.** The root folder button (see [File tools](#file-tools)), the model list, the refresh button (reads `/v1/models` and `/props` again) and a cog with a menu: **Settings...**, **Export this chat...**, **Import chats...** and **Prompt template** (llama-server only). The **Copilot**, **Update** and **Kanban** buttons appear between them when they apply; **Kanban** (next to refresh, an icon button like the cog showing kanban.exe's own icon) shows when `kanban.exe` is in the exe's folder (checked at start and on each click) and starts it with the board window. The **Llama-Runner** button next to it is always there, see [Llama-Runner](#llama-runner). A model id that is a file path (llama-server lists the `.gguf` it loaded) shows in the list as its file name without `.gguf`, the full id in the tooltip; other ids (`openai/gpt-4o`, `qwen3:8b`) show whole. Requests and the saved setting use the full id.
- **Server watch (llama-server).** The server can be restarted with another model or context size at any time, so a send first reads `/v1/models` and `/props` again when the last check is older than 15 s (a few ms on a LAN; the connect timeout is 1.5 s). Send shows Stop meanwhile and the text stays in the input box until the answer: when nothing changed, nothing is rebuilt or shown; when something changed, the model list, the context size, the vision / slot / template information are applied and the status line names the change ("The server changed: model a.gguf -> b.gguf, n_ctx 8192 -> 32768"), so compression and fitting use the real context size from this message on. Activating the window after more than 60 s and a failed request check the same way. Compared: the model ids, `n_ctx`, slots, `model_path`, the chat template and the modalities (not the bodies: `/v1/models` carries the request time). When the server cannot be reached (connection error, timeout or HTTP 5xx such as "Loading model"), LlamaC asks again after 3, 6, 12, 24 and then every 30 s until it answers, keeping the model list it had; a message sent meanwhile is not sent and stays in the box. A 4xx answer (wrong key or path) is not retried. With an OpenAI-compatible API only the retry applies: its model list is long and does not change under a chat. Queued messages and messages sent between tool rounds never wait for a check.
- **Reasoning support.** Collapsible "Thinking" blocks for `reasoning_content` and inline `<think>` tags. Tool results are collapsible blocks too; turning off **Show reasoning blocks** hides both.
- **Reasoning sent back.** During tool calls the model gets its own earlier reasoning back (`reasoning_content`), so it keeps its plan from one tool round to the next. **Settings > Reasoning back**: 1 = auto (default): every reply when llama-server's `/props` reports that the chat template keeps old reasoning (`supports_preserve_reasoning`, e.g. Qwen4), otherwise the current turn only. With such a template, reasoning left out later changes the prompt and the server reprocesses the whole previous turn (measured on Qwen4: 4257 tokens / 13 s vs 28 tokens). 2 = every reply always, 0 = never. Old reasoning uses more context and is left out first when a request would not fit. llama-server only; the chat template decides what it uses.
- **Copilot mode.** LlamaC can live in the tray: a global hotkey opens a small floating panel with the input box that shows the latest exchange. See [Copilot mode](#copilot-mode).
- **Token confidence.** Words the model was unsure about are shaded. Click one to see the alternatives and continue from another choice.
- **Search** across chat titles and contents. Case and accents don't matter: a plain letter typed in the box also matches its accented forms, a typed accented letter matches only itself. Clicking a chat in the results selects the first hit in the chat view and scrolls to it.
- **Office-friendly output.** **Copy** puts the reply on the clipboard as Markdown text and as HTML, so Word and Outlook keep headings, lists and tables. The cog menu's **Save last answer...** writes `.docx` or `.md`; **Export this chat...** offers WebUI JSON, `.docx` or `.md` (only JSON can be imported again). The `.docx` writer is built in; Office is not needed.
- **WebUI-compatible import/export** of chats as JSON.
- **Chat list scrolling.** The wheel and the scroll bar arrows move the list at once (by the system's wheel lines, summed for touchpads) instead of Windows' list box animation, which blocked the window for 150-310 ms per notch (measured with 300 chats; painting the visible rows takes ~1 ms). The list stays where you scrolled when it updates after a reply or tool round; it follows the open chat only when you open another one, or when the open chat was on screen and moves (it goes to the top after a reply).
- **Opening big chats.** The chat view is built with its display frozen and laid out once at the end: a 0.9 MB chat with 241 messages opens in ~1.8 s instead of 8-10 s, with the same look.
- **Status line.** When a reply ends, a leftover progress text ("Generating...", "Thinking...", "Running tool: ...") becomes "Done" (or "Stopped"); error messages and the speed line stay.
- **Start-up.** The window opens after reading only the most recently saved chat; the other chats are read in the background and appear in the list within moments (measured with 191 chats, 32 MB: window after 0.2 s instead of 0.6 s warm; a cold start had taken 13.7 s). Deleting chats waits until the list is complete, because deleting a LlamaC Loop session relinks its neighbours. The chat shown first is the most recently saved one (usually the one open when LlamaC was closed), so it is not always at the top of the list. A chat file that cannot be loaded is reported when loading ends, once there has been no keyboard or mouse input for 1.5 s (so the box cannot swallow a key typed into the message box); a copied chat file (same chat id as another file) is reported the same way and not shown. While the list is still filling, Delete and the Loop's "Open session" links say "Still loading the chat list" instead of acting on an incomplete list.
- **Switching chats.** Choosing a chat in the list changes the title and the selection at once. A long chat is built in short steps between other input: the chat area shows "Loading chat…" with a progress bar until it is ready (the bar appears only if loading takes longer than about 0.15 s). Any command, sending included, first finishes the loading; choosing another chat drops it. The copilot panel, a chat that is streaming a reply and automatic test runs are rendered at once as before. Measured with 191 chats: the window stays blocked for at most about 0.1 s per switch (before: up to 0.5 s, growing with chat length); one very large message, such as a long file-change diff, cannot be split and still takes its full time, but by then the loading overlay is already on screen.
- **Chat usage in the list.** The open chat's row is taller (it grows and shrinks over 160 ms; at once when Windows animations are off) and shows a second line: work time, tokens in, tokens out. Work time is how long the chat's requests ran (sending to the end of the reply, tool runs not included), counted every second while a reply runs. Tokens in are the prompt tokens of every request (each request sends the chat again, so this is what a paid API bills; the cached part is in the tooltip), tokens out the generated ones; regenerated branches count too. When the open chat is a session of a LlamaC Loop task, the task's row shows the sum of all its sessions. Hovering another chat (or task) for half a second shows a tooltip: created, last message, time span, work time, tokens in (cached), tokens out, the first model that replied, and for a task the session count. The counts are saved with each reply as `llamacTokens` (`in` with the cached part, `cache`, `out`), the time as `llamacWorkMs`; chats imported from the WebUI (and LlamaC chats saved before 2026-12-20) are read from their `timings` (`prompt_n` + `cache_n`, `predicted_n`; time = `prompt_ms` + `predicted_ms`). Older LlamaC chats show "No usage recorded yet". Compression summaries and sub-agents are not counted. All providers report the counts (llama.cpp `timings`, Ollama and APIs `usage`); an API that sends no usage shows the work time only.
- **Chat list menu.** Right-click a chat (or press Shift+F10) to **Rename** it, **Copy original prompt** (the first message's text plus any long paste that became `pasted-text.txt`), select it or delete it.
- **LlamaC Loop tasks in the list.** The sessions of one loop task are one row with a chevron and the number of sessions. Click the chevron (or double-click the row, or press Right / Left) to show or hide them as `[1] Session 1`, `[2] Session 2`, ... Clicking the row opens the latest session. When an earlier session is open and the task is closed, the row says which one. **Rename task** in its menu renames every session.
- **Deleting chats.** Hover over a chat and click its **x**, press **Delete** in the list, or use **Delete chat** (Ctrl+Shift+D). To delete several: **Ctrl+click** chats to select them (the first Ctrl+click also selects the open chat), **Shift+click** for a range, **Ctrl+A** for all, **Ctrl+Space** for the highlighted one; then press **Delete** or the button, which now says "Delete 3 chats". **Esc** or a plain click clears the selection. Selecting or deleting a task row covers all its sessions. Deleting asks first; a chat the model is working on is kept. Deleting one session of a loop task links its neighbours, so the task stays one group.

### Tools, memory, and context

- **Tool calling.** Built-in file tools and MCP servers (stdio and HTTP), with a per-call approval card. See [Tools](#tools-file-access-and-mcp).
- **Long-term memory.** Facts the model saves are stored locally and injected into every chat. See [Memory](#long-term-memory).
- **Knowledge folder.** Point LlamaC at a folder of documents; passages that match your message are attached to it automatically. Works with any model; an embedding model is optional, for search by meaning. See [Knowledge folder](#knowledge-folder).
- **Context management for small models.** Old tool results are shortened before anything is summarized, every request is fitted into the context, and a gauge shows how full it is. See [Context compression](#context-compression) and [Getting the most from small models](#getting-the-most-from-small-models).
- **LlamaC Loop.** Tasks far larger than the context window: near the limit the model writes handoff notes and the work continues in a new chat with an empty context. Your messages, the plan, the files touched and the recent commands are carried over exactly. See [LlamaC Loop](#llamac-loop-long-tasks-in-fresh-sessions).
- **File checkpoints.** Files changed by tools are saved first. Going back to an earlier message can restore them, and the **Files changed in this chat** window undoes single files or all of them.
- **Tool and MCP switches.** The **Tools** and **MCP** buttons in the input box switch single built-in tools and whole MCP servers on or off, with the token cost of each tool shown.
- **Guides** let you keep longer instructions in separate Markdown files and load them only when needed.
- **Skills** in the Agent Skills format (`SKILL.md` folders) from the project and from `%USERPROFILE%\.agents\skills`: tick the ones the model may use, or type `/name` to use one once. See [Skills](#skills).
- **AGENTS.md** from the root folder and from `%USERPROFILE%\.agents` is added to the system prompt when it exists. See [AGENTS.md](#agentsmd).
- **Check before sending** to a server on the internet: identifiers and secrets are found by pattern and can be masked. See [Check before sending](#check-before-sending).

### Rendering and attachments

- **Rich rendering** in a native RichEdit control: Markdown (headings, lists, quotes, tables, inline code), syntax-highlighted code blocks with small **Copy** and **Download** links on the line under the block (no scrolling back up after a long one), styled like the ones under a chart. Long code lines wrap inside the block.
- **Charts.** A ` ```chart ` block in a reply is drawn as a bar, line or pie chart (in the theme's colours; a theme switch redraws it). The setting **Charts in replies** (on by default) adds a short section to the system prompt that describes the format, so the model uses it when numbers call for one; off, the section is not sent, but charts the model writes anyway are still drawn. Under the chart: **Copy data** (the JSON) and **Save image** (a PNG at twice the size). JSON the chart cannot use stays a code block with the reason under it (`Chart not drawn: 2 labels but 3 values`). A block that is still being written stays code until its closing fence arrives. The format:

  ```chart
  {"type": "bar", "title": "Sales by quarter", "subtitle": "optional", "labels": ["Q1", "Q2", "Q3"],
   "series": [{"name": "2025", "values": [12, 15, 9]}, {"name": "2026", "values": [14, 18, 11]}],
   "unit": "%", "stacked": false, "x_label": "optional", "y_label": "optional"}
  ```

  `type` is `bar` (also `column`, `stacked_bar`), `line` (also `area`) or `pie` (also `donut`); without it, `bar`. Each series has one value per label (`null` is a gap in a line), at most 8 series (one palette colour each, never repeated) and 500 labels; a pie takes one series of values that are not negative, and more than 8 slices fold into "Other". A short `unit` (4 bytes at most, e.g. `%`, `EUR`, `h`) follows the values; a longer one becomes the axis title. Also accepted, because models write them: one top-level `values` array, `[{"label": "A", "value": 30}, ...]`, and the Chart.js shape (`data.labels`, `data.datasets[].label / data`, `options.plugins.title.text`). Numbers written as strings (`"12.5"`) count.
- **Clickable links.** `[text](url)` links and bare `http(s)://` URLs open in your default browser. Only `http`, `https` and `mailto` links are opened.
- **Attachments.** Images, audio (`.mp3`, `.wav`), text files and **PDF / DOCX / XLSX** (attached as their text), via the button, drag and drop onto the window, the input box or the chat view, a long paste that becomes an attachment, or **Ctrl+V of a screenshot or of files copied in Explorer**. While attachments are waiting, the **+** button lists them, so you can remove one or all before sending.
- **Documents.** PDF, DOCX and XLSX are read as text, by the file tools and as attachments, with no other software installed. Scanned PDFs are recognised with Windows OCR. See [Scanned PDFs](#scanned-pdfs).

### Configuration and portability

- **Prompts per chat.** Saved prompts (`data\prompts.json`) are written in Settings and picked per chat with the **P** button in the input box. See [Prompts](#prompts).
- **Server-default aware settings.** Sampling parameters left empty are _not sent_, so llama-server's own values apply. Settings are read from `GET /props`.
- **Full sampling control:** temperature, top-k, top-p, min-p, repeat/presence/frequency penalty, DRY, max tokens, seed, stop strings.
- **Advanced:** Jinja `chat_template_kwargs`, `reasoning_format`, extra request JSON, and a **Jinja template viewer** (`POST /apply-template`).
- **KV cache per chat.** With llama-server's `--slot-save-path`, switching back to a long chat restores its cache instead of processing it again.
- **Dark and light themes** with a Windows 11 style frame (DWM).
- **Searchable settings.** Type in the search box above the section list (`Ctrl+F`) and only the settings whose name, description or tooltip match stay on the page.
- **Updates from GitHub.** At start LlamaC checks for a newer release in the background; **Update** downloads it, checks its SHA-256 and replaces only `llamac.exe` and `README.md`.
- **Portable.** Data is stored in a `data\\` folder next to the exe. If that isn't writable, it falls back to `%APPDATA%\\llamac`, then `%TEMP%\\llamac`.

## Quick start

1. Start a llama.cpp server. Add `--jinja` if you want tools or memory, because the server needs it to parse tool calls:
    ```bat
    llama-server -m model.gguf --port 9931 --jinja
    ```
2. Run `llamac.exe`. Set the server URL, and optionally an API key, under **Settings**.

To use a cloud API instead of llama-server, see the next section.

## OpenAI-compatible APIs (OpenAI, Gemini, Claude)

Under **Settings > Connection**, set **Provider** to **OpenAI-compatible API**. Then enter the provider's base URL, **including its version path**, and your API key. In this mode **Server URL** is a list you can also type into: it offers the addresses below, and an address you save with **OK** moves to the top. The list is the `urls=` line in `data\settings.v2.txt` (addresses separated by `|`); edit that line to remove one.

**Switching between servers.** The llama.cpp, Ollama and Strata addresses are each kept while you use another provider, so switching **Provider** back brings them back. **API keys are kept per address:** picking another address, or switching Provider, shows the key saved for that address, or an empty box if there is none. A key is never sent to an address it was not entered for. All keys are stored encrypted for your Windows account (DPAPI). To forget a key, clear the box for that address and press **OK**. When the key or the address changes and the address is not `https://` (no scheme counts as `http://`) and its host is not this PC or a private network (loopback, 10.x, 172.16-31.x, 192.168.x, 169.254.x, 100.64-127.x, IPv6 `::1` / `fe80::` / `fc00::/7`, a name without a dot, `.local`, `.lan`, `.internal`, `.home.arpa`), OK asks before saving: the key would be readable on the way. This applies to every provider.

| Provider                                 | Server URL                                                | API key from           |
| ---------------------------------------- | --------------------------------------------------------- | ---------------------- |
| OpenAI                                   | `https://api.openai.com/v1`                               | the OpenAI platform    |
| Google Gemini                            | `https://generativelanguage.googleapis.com/v1beta/openai` | Google AI Studio       |
| Anthropic Claude                         | `https://api.anthropic.com/v1`                            | the Claude Console     |
| vLLM, LM Studio, llama-server and others | the server's base URL ending in `/v1`                     | as the server requires |

- **Requests** go to `<URL>/chat/completions`, and the model list comes from `<URL>/models`. The key is sent as `Authorization: Bearer <key>`.
- **Model:** pick the model in the list at the top of the main window. If the provider does not list its models, type the name in **Settings > Model**. A model you chose is kept even when it is missing from the list, so LlamaC never switches a paid API to another model by itself.
- **Context limit:** cloud APIs do not report their context size. With **Context limit** 0, LlamaC works with 470,000 tokens (compression starts at about 400,000). When an API refuses a prompt as too long, LlamaC takes the size from the error message (or 90% of the refused prompt when the message names none), keeps it for that model in `data\model_stats.json` (`ctxlim`, shown in the context view), compresses the chat and sends it once more. A second refusal is shown as an error. A **Context limit** you set always wins; then a refusal is only reported.
- **Proxy:** in this mode LlamaC uses the Windows proxy settings, as a browser does. llama-server is always reached directly.
- The status bar names the host the chat goes to, for example `Connected to api.openai.com (OpenAI-compatible API)`.

**What is sent.** Only standard OpenAI Chat Completions fields, because cloud APIs reject fields they don't know:

- The messages, the model, the tools and `stream_options` (for the token counts).
- Temperature, Top P, presence and frequency penalty and Seed, when you set them.
- Max tokens, sent as `max_completion_tokens`.
- Extra request JSON.

**What is off in this mode,** because these are llama-server features:

- Top K, Min P, repeat penalty, DRY and the think budget. They stay visible in Settings but are not sent.
- Template kwargs, Reasoning format, and **Off** in the **Think** menu. Its effort levels (low, medium, high) are sent as `reasoning_effort`; a model without reasoning may reject it (not tested against a cloud API).
- Token confidence shading, KV cache per chat, and the **Template** viewer.
- The context window counts tokens by an estimate, not with the server's tokenizer.

**Provider notes:**

- **Claude:** Anthropic describes its OpenAI-compatible endpoint as meant for testing and comparing models, not as a long-term production solution. Through it, Claude's thinking is not returned. Current Claude models reject a Temperature below 1 and any Top P, so leave both empty. **Edit reply** (continue from your text) fails on current models, because they do not accept a final assistant message.
- **Gemini:** Google lists its OpenAI compatibility as beta. Max tokens and tool calls while streaming were not tested against it.
- **Any provider:** if a request fails with an error about a parameter, clear that sampling field; providers differ in what each model accepts.

**Your data goes to the provider.** With a cloud API, everything in the chat is sent to that company:

- your messages and attachments;
- knowledge folder passages;
- what the file tools read, including your files' contents;
- tool results and screenshots.

Use a cloud API only for content you are allowed to share with that provider.

### Check before sending

**Settings > Connection > Check data sent to internet servers** (`pcheck`, on by default) applies when the Server URL's host is on the internet (not this PC or a private network, as defined under *Switching between servers* above), and to Ollama models whose name ends in `-cloud` or `:cloud`. It works with every provider.

**What is recognised:**

- Hungarian TAJ numbers (check digit verified) and tax ID numbers (check digit verified), ID card numbers.
- IBANs and payment card numbers (check digits verified).
- E-mail addresses (`example.*` and `users.noreply` addresses are skipped).
- Phone numbers written internationally (`+...`) or in the Hungarian `06` form.
- Private key blocks, API keys and tokens of known shapes, `Bearer` tokens, and passwords, passphrases, keys and tokens written as `password=...`, `"api_key": "..."` or similar. What looks like source code, a path, a label or a type name (`"token": "string"`) is left alone.

**How it works:**

- Before a message is sent, the branch of the chat (messages, reasoning, tool calls and text attachments) is scanned. Values not yet decided are listed, and you choose **Mask and send**, **Send unchanged** or **Cancel**. The choice applies to that value until LlamaC exits.
- Every request body is masked again as it goes out, except for values you chose to send unchanged. This covers what arrives without a send: tool results, the system prompt, memory, compression, `summarize_file`, sub-agents and embeddings. The status line says how many values were masked.
- The server gets placeholders such as `[PRIVATE_EMAIL_1]`. Replies and tool-call arguments are restored before they are shown, saved or run, so the chat file holds the real values. While a reply streams, the placeholders are visible until it ends. A placeholder the model wrote without its brackets or with escaped ones is restored too; for keys and passwords the brackets are needed, because `PRIVATE_KEY_1` is also a likely variable name.
- In tool-call arguments a masked bare number becomes a string, so the arguments stay valid JSON.

**Limits:** it finds patterns, not meaning. Names, addresses, health details and other free-text personal data are not found. Images and audio are not checked, and neither is anything sent by MCP servers, commands or web requests made by tools. It does not replace deciding what may go to a provider.

## Settings

**Connection** has the **Provider** (llama.cpp, OpenAI-compatible API, Ollama, or Strata), the server URL, the API key (stored encrypted for your Windows account) and the **Model**, which is normally picked from the list in the main window.

Settings is one scrolling page of sections: **Connection**, **Prompts**, **Sampling**, **Request & template**, **Context & compression**, **Knowledge folder**, **Scanned documents**, **Tools & memory**, **LlamaC Loop**, **Display**, **Copilot** and **Updates**. The list on the left highlights the section in view; click one to glide there (Up / Down / Home / End work when the list has the focus). Each setting is a card with a short description; hover the card or its control for the full explanation of what it does and what an empty value or `0` means. On/off settings are switches, and a click anywhere on the card flips them. Folder fields (KV slot folder, knowledge folder) have a **Browse...** button that opens a folder picker. Nothing is applied until **OK**.

**Search**: the box above the section list (`Ctrl+F` anywhere in Settings) filters the page as you type. A setting stays when every word you type occurs in its name, description, tooltip or settings-file key, or in the name of its section (so `sampling` keeps the whole Sampling section). The list then shows only the sections that still have settings. `Enter` moves to the first setting found, `Esc` clears the search (a second `Esc` closes Settings).

Sampling fields left empty are not sent, so llama-server's own values apply. With Ollama or an OpenAI-compatible API only Temperature, Top P, Presence / Frequency penalty, Max tokens and Seed are sent; Settings greys out the other sampling fields and the llama.cpp-only settings (reasoning format, template kwargs, reasoning replay, KV cache per chat, summary budget, parallel tool calls, token shading) while that provider is selected. With Strata only DRY, reasoning format, parallel tool calls and token shading are greyed out. Their values are kept and apply again with llama.cpp. The grey hint in each box shows the server value. **Reset** (at the end of Sampling) clears all sampling overrides.

### Prompts

Saved prompts live in `data\prompts.json`. **Settings only edits them**; the **P** button in the input box picks the one a chat uses.

- **Editing (Settings, Prompts):** pick a prompt by name, or type a new name; change its text (any length: all of it is sent, and it takes context in every request), its **Tool set** (or "the global setting") and its **Reminder** (empty: the Global reminder; up to 1023 bytes are sent); **Save** stores it, and **OK** stores unsaved edits too (text or a reminder without a name stops OK and asks for one). **Delete** removes it; chats that used it then send no system prompt until another is picked (the P button's tooltip says so). Picking a prompt in Settings applies nothing.
- **Picking (P button):** the menu lists the saved prompts, **No prompt** and **Edit prompts in Settings ...**. The choice is saved with the chat (`llamacPrompt`); new chats start with the prompt picked last (`sysname` in the settings). The button shows the first word of the name; the tooltip shows the whole name and the tool set. Not while a reply is being worked on. Switching in a chat that has messages changes its system message, so a local server reprocesses the chat once (the status line says so).
- **What a chat sends:** its prompt's text as the system message; each value the prompt stores with a non-empty value (tool set, reminder, and if present in the file: temperature, top-k, top-p, min-p, think budget, template kwargs); for everything else the global value from Settings, never a value left from the prompt of another chat. Tools switched off and skills: the global list plus the prompt's (a prompt can switch tools off and add skills, never undo the global choice).
- **Tools button in such a chat:** when the chat's prompt sets a tool set, picking another set from the Tools menu, or ticking tools in **Choose tools ...**, changes only that chat (saved with it as `llamacToolset` / `llamacToolsOff`). Otherwise they change the global setting. Picking another prompt clears the chat's own choices. A LlamaC Loop session passes the prompt and these choices to the next session.
- **Upgrading** from a version with one global system prompt: its text becomes a saved prompt "My prompt" (unless a saved prompt already has the same text; the old list is copied to `prompts.json.bak` first) and every existing chat keeps it, so nothing changes until you pick another. If `prompts.json` cannot be read (not valid JSON), LlamaC says so at start and never overwrites it; the old prompt stays in the settings until the file is fixed.

## Updates

With **Check for updates at start** on (Settings > Updates, on by default), LlamaC asks GitHub for the latest release of [merlinwarage/LlamaC](https://github.com/merlinwarage/LlamaC/releases) in the background. Only a generic `LlamaC/<version>` user agent is sent; the request goes through the Windows proxy settings. When the release is newer, an **Update** button appears at the top of the main window and the status line says so. **Check now** asks at once and also tells you when you already have the latest version.

The update dialog shows what is new and offers:

- **Update now**: downloads the release's Windows zip, checks its size and the SHA-256 checksum GitHub lists for it, and takes **only `llamac.exe` and `README.md`** out of it. The running `llamac.exe` is renamed to `llamac.exe.old`, the new one put in its place, `README.md` next to it replaced, and LlamaC restarts. The new LlamaC waits until the old one has saved your chats and settings, then deletes `llamac.exe.old`. Your chats, settings and MCP list are never touched (the sample `data` folder in the zip is not used).
- **Saved prompts** get the new versions of the shipped prompts when a new LlamaC first starts (also when you replace `llamac.exe` by hand; the list is inside the exe):
  - A shipped prompt you did not change is replaced, and new ones are added at the end of the list.
  - One you changed (its text, tool set or reminder) stays as it is. The new version is added after it as `[v5.10.0] Name`, only when it differs from what was shipped before.
  - Your own prompts are never changed, and a shipped prompt you deleted does not come back after later updates. The first version with this feature cannot know what you deleted earlier, so it adds missing ones once.
  - The list as it was is kept as `data\prompts.before-<version>.json`, and the status line says what was done. `data\prompts.shipped.json` remembers what was shipped; without a `prompts.json` nothing is created. A chat that uses a replaced prompt sends the new text from its next message.
- **Open the release page**, to download it yourself.
- **Skip this version**: no reminder at start until a newer one comes out (**Check now** still offers it).

If the program folder is write-protected (for example under `C:\Program Files`), the update stops before downloading and offers the release page; nothing is changed. If a download or check fails, nothing is changed either. The title bar says `updated from <old> to <new>` after the restart.

## Llama-Runner

The **Llama-Runner** button in the header (its icon is built into `llamac.exe`) starts `LlamaRunner.exe` from the folder of `llamac.exe`. If the file is not there, a click installs it first, without asking:

- The latest release of [merlinwarage/Llama-Runner](https://github.com/merlinwarage/Llama-Runner/releases) is downloaded from GitHub (about 12 MB; the status line shows the progress) and checked like an app update: size and SHA-256.
- The zip is unpacked next to `llamac.exe` without its top folder `Llama-Runner`. Files that already exist are **kept**, so LlamaC's own `README.md` and an earlier Llama-Runner configuration in `config` stay as they are. When Llama-Runner's file differs, it is saved next to the existing one with `-LRUNNER` before the extension: `README-LRUNNER.md`, `config\models-LRUNNER.ini` (an older `-LRUNNER` file is replaced). A folder that is already there with other content, such as `docs`, is left alone too, and Llama-Runner's goes to `docs-LRUNNER`. The folders `config`, `llama-server` and `runtime` keep their names, because Llama-Runner looks for them. Only the `runtime` folder's files are replaced, because they must match the program.
- `LlamaRunner.exe` is written last, then started. If anything fails before that, a message says why and offers the release page, and the next click installs again.

LlamaC does not update an installed Llama-Runner; it has its own update check. On its first start Llama-Runner downloads llama.cpp by itself.

## Copilot mode

Turn on **Copilot mode** under **Settings > Copilot** to keep LlamaC in the tray and ask it something from any program.

- The **hotkey** (default `Ctrl+Shift+Space`, set it under **Settings > Copilot**) or a click on the tray icon shows a small floating panel with the full input box: attachments, Think, Tools, MCP, Send/Stop and the message queue work as in the main window.
- The panel shows only the latest exchange and grows with the answer. **New** clears it, **Copy** copies the last reply, **Open app** brings back the main window with the whole conversation, **Hide** (or `Esc`) hides it.
- Drag the panel by its header and resize its width at the left or right edge. In the lower half of the screen it grows upwards, in the upper half downwards. Its position is remembered.
- Turning **Copilot mode** on and pressing **OK** switches to the panel at once. After **Open app**, the **Copilot** button in the main window's header (shown only in copilot mode) brings the panel back, as the hotkey does.
- Closing or minimizing the main window keeps LlamaC in the tray. To quit, use **Exit** in the tray icon's menu (right-click).
- Hotkey format: modifiers `Ctrl`, `Alt`, `Shift`, `Win` plus a key (`A`-`Z`, `0`-`9`, `F1`-`F24`, `Space`, `Insert`, `Home`, `End`, `PageUp`, `PageDown`, `Pause`), for example `Win+Alt+L` or `F9`. If another program already uses it, the status line says so. Avoid `Ctrl+Alt` combinations on keyboards with AltGr.

### Actions on selected text

With Copilot mode on, a second hotkey (**Selected-text hotkey**, `selhk`, default `Win+Alt+E`; empty = off) works on the text selected in another program.

- LlamaC waits for the hotkey's modifier keys to be released, sends `Ctrl+Insert` to the program (not `Ctrl+C`, which would interrupt a running program in a terminal), reads the text and puts the previous clipboard contents back. Windows clipboard history, when on, keeps its own copy. Programs running as administrator do not accept the keystroke. At most 200,000 characters are taken.
- A menu appears at the mouse pointer: **Fix spelling and grammar**, **Translate...**, **Summarize**, **Explain**, **Make it formal**, **Draft a reply**, **With a saved prompt**, **Ask about it...**.
- Each action starts a new chat and shows it in the panel. The ready-made actions send a fixed instruction and the text, with tools set to None and without a saved prompt, saved memories, reminder or knowledge passages. That holds for the action's answer, also when you regenerate or continue it; from your next message on the chat is an ordinary one with the saved prompt you picked last, its or your tool set, memories, reminder and knowledge folder, so a local server reads the chat once more. A tool set picked with the Tools button in such a chat before that counts for that chat only, and brings the prompt and memories back. A saved prompt brings its own tool set. **Ask about it...** attaches the text and waits for your question. What you had typed or attached stays in the input box, also when you cancel the check before sending. Selected text that starts with `/` is sent as text, not run as a command. While a LlamaC dialog is open the hotkey does nothing.
- **Translate...** makes the model ask "Translate to which language?"; your next message names it and the translation follows. Another language typed after that translates the text again. Until the translation is there, this chat runs without a saved prompt, tools and memories, and the message that names the language gets no reminder and no knowledge passages; after it, the chat is an ordinary one too. While the last answer is still that question, **Paste back** pastes nothing and says so.
- **Paste back** (panel header) puts the last answer on the clipboard, brings the program forward and sends `Ctrl+V`. Into a terminal window nothing is pasted (pasted lines would run): paste it yourself. The answer is pasted as the model wrote it, Markdown included, and stays on the clipboard.
- The check before sending applies to these chats too.

## Tools: file access and MCP

Tools are sent to the model in the `tools` field of each chat request, so you don't need to mention them in the system prompt. The model decides when to call one. Every call shows an approval card above the input box (**Allow once**, **Always allow this tool (until restart)**, **Deny**; see "Approval and question card" under Features) unless the tool is read-only or auto-approved. The exception is `screenshot`, which always asks. Up to **Max tool rounds** (default 25) calls are chained per message.

Turn everything on or off with **Enable tools** in Settings. The model must support tool calling and the server must run with `--jinja`.

When a call goes wrong, the model gets a reason it can act on, instead of a bare "error":

- **Arguments that are not valid JSON:** the error gives the position, the cause and the text around it. Examples: "a double quote inside the string that is not escaped", "the text ends inside a string (the call was probably cut off)", "a comma before '}'". Nothing is run. Mistakes that can mean only one thing are repaired, and the call runs: a backslash that starts no JSON escape (`"\d+"` in a regex), a trailing comma, Python's `True` / `False` / `None`, and the whole object sent as a JSON string. Cut-off text, unescaped quotes and single quotes are not repaired, because what was meant is not certain.
- **Unknown tool name:** a name written differently (`Read_File`, `functions.read_file`) runs the tool. Otherwise the error names the tool the model probably meant: `bash` -> `run_command`, `str_replace` -> `edit_file`, a misspelling or a part of the name. It also lists the tools the model can call. Nothing is run under another name, because the parameters differ.
- **The same call again:** the third time a call with the same arguments returns exactly the same result within one task, a short note is added to the result. It says that calling again will not change anything, and suggests other arguments, another approach, or telling you what blocks it.
- **Several calls in one reply:** the model may call several tools in one reply. Calls that only read run at the same time. **Several tool calls per reply** (Settings > Tools, off by default) also sends `parallel_tool_calls`, when the server's chat template supports it. With Qwen4 on llama-server b13145, the model already made several calls per reply without it, and the test tasks showed no difference. It needs no extra server slots (`--parallel`): llamac runs the tools, not the server.
- **A tool call written as text:** some models now and then write the call into the answer (`<tool_call>...`) instead of making it, and the server leaves it as text. When the reply ends with such calls, they are taken as real calls and removed from the text. This needs well-formed calls of tools the request offered, with nothing after them, and not inside a code block.
- **Thinking without an answer:** when a reply has thinking but no answer text and no tool call, and was not cut, stopped or failed, the status line says the model ended its turn inside its thinking (regenerate, or send "continue"). Calls written inside the thinking are not run: they are often incomplete (one model wrote only the arguments, without the tool name), and the thinking is not the answer.

### Date and time

`get_datetime` returns the current local date, weekday, time and UTC offset from your computer, so the model never has to guess the date. It is read-only (no approval) and available whenever **Enable tools** is on, with or without a root folder.

### File tools

File tools work only inside the **root folder**, chosen with the folder button left of the model list in the main window header. The button shows the folder's name (its full path in the tooltip); its menu has **Choose folder...**, **Open in Explorer** and **No root folder** (file tools off). Choosing and removing wait until a reply has finished. A change is saved at once, registers the tools again and restarts MCP servers that run in the root folder. A relative root such as `.\` is taken from the folder of `llamac.exe`, however LlamaC was started. The model is told the root's full path in the system message, and it is asked to use paths relative to the root and to save new files there. A path outside the root is refused with an error that names the root, so the model can correct itself. Each message you send keeps the root folder it was sent with (saved in the chat file as `llamacRoot`). When you change the root in the middle of a chat that already has tool results, your next message carries a short note for the model: the new root, the old one, and that files read earlier may come from the old folder, so it should read them again. Earlier messages stay as they were (the prompt cache stays valid), and the note stays with that one message. A message sent without file tools does not count as a change; chats saved by an older version have no saved roots, so their first switch brings no note.

| Tool               | Purpose                                                                                                                                 | Asks first |
| ------------------ | --------------------------------------------------------------------------------------------------------------------------------------- | ---------- |
| `list_directory`   | List files and folders                                                                                                                  | no         |
| `read_file`        | Read a text file, optionally a line range                                                                                               | no         |
| `search_files`     | Find files by wildcard and search their text                                                                                            | no         |
| `grep`             | Regular-expression search in file contents, in a folder with its subfolders or in one file                                              | no         |
| `glob`             | Find files by path pattern (`src/**/*.h`)                                                                                               | no         |
| `write_file`       | Create, overwrite or append to a file                                                                                                   | yes        |
| `edit_file`        | Replace an exact piece of text (once, or all)                                                                                           | yes        |
| `create_directory` | Create a folder and missing parents                                                                                                     | yes        |
| `move_path`        | Move or rename a file or folder                                                                                                         | yes        |
| `delete_file`      | Delete one file                                                                                                                         | yes        |
| `run_command`      | Run a `cmd.exe` command, return its output                                                                                              | yes        |
| `multi_edit`       | Several replacements in one file, all or nothing                                                                                        | yes        |
| `copy_lines`       | Copy a line range into another file, byte for byte; with `move`, also remove it from the source (cut and paste)                        | yes        |
| `compare_lines`    | Check that a copy is exact: a line range against a file, a block of it, or several files in order; finds a block when no range is given | no         |
| `find_symbol`      | Where a function, class, type or macro is defined; without a name, an outline of a file or folder with line ranges                      | no         |
| `summarize_file`   | Summarize a long file in a separate model call                                                                                          | no         |
| `agent`            | A sub-agent researches, reviews a change or runs a check in its own context and returns a short report                                  | no         |

- The tools are limited to the **root folder** (the folder button in the header). Paths are resolved to their real location, so links and junctions cannot escape the root. A path that starts with `/` (`/tmp/x.py`) is read inside the root (`tmp\x.py`), and the result says so. With no root folder there are no file tools.
- Write, move and delete tools only exist when **Allow file write / edit tools** is ticked.
- `run_command` only exists when **Allow shell command tool** is ticked. It starts in the root folder, but the command itself can reach anything your Windows account can. It is not sandboxed. A command must be one line: `cmd.exe /c` runs only the first line and drops the rest without an error, so a command with a line break followed by more text is refused before the approval card, with a note to put it on one line or run it from a file. LlamaC is Windows only, so a command written for bash / Linux is refused before it runs (and before the approval card): `rm`, `ls`, `cat`, `grep`, `head`, `sed` and similar as a command, `mkdir -p`, `find . -name`, `;` between commands (with a blank before or after it: `set PATH=C:\a;C:\b` is a list, not two commands), `/tmp`, `$?`, `/dev/null`, and `bash` / `sh` / `wsl` calls. The error names the Windows replacement for each (`rm` -> `del` / `rmdir /s /q`, `cat` -> `type`, `;` -> `&&` ...). PowerShell commands (`powershell -Command "..."`) are not checked.
- `read_file` without `offset`/`limit` returns the first 400 lines and says how many the file has.
- `edit_file` first looks for an exact match. If there is none, it matches line by line ignoring indentation, trailing spaces and the width of inner whitespace, and re-indents the new text to the file. The result says when this happened. When nothing matches, the error shows the file's actual lines near the best guess.
- The approval card of `edit_file`, `write_file` and `delete_file` shows a **diff** of what would change instead of raw JSON.
- Before a write, edit, move or delete, the file's previous content is saved in `data\checkpoints\<chat>\`. When you use **Edit last** to go back before those tool calls, llamac asks whether to restore the files. Files over 20 MB are not saved, and the approval card warns that the change cannot be undone. A restore that fails (for example because the file is open in another program) keeps its saved copy, so you can try again. Each file is restored in one step: it either goes back completely or stays as it is. Some servers use the same tool call ids in every reply; then only the changes made since the edited message are restored.
  - **The question before a restore** lists the files (at most 12, the changed ones first). **CHANGED SINCE** = the file is not as the model left it, or was changed between two of the model's changes: by you, a formatter, the verify command or another program. **may have changed since** = llamac cannot tell (a checkpoint made by an older version, or a file it cannot read now). With either, **No** is the default button.
  - **Copies first:** each version a restore replaces is copied to `data\checkpoints\<chat>\before-restore-<time>\` (`files.txt` there lists the original paths), also a version of yours that a later change of the model overwrote. A file whose copy cannot be made is not touched and counts as failed. The copies are deleted with the chat.
- **Files changed in this chat** (the **N files changed** button left of the context gauge, or the cog menu) lists every file with a checkpoint in the shown chat, on any branch. The window follows the shown chat and is updated after each tool round; **Refresh** reads the files again.
  - **The diff** compares the file before the chat's first change with the file now, so it includes changes made by others since then (**changed since**, amber). Text files up to 2 MB. **as before** / **created and removed again**: the file is in its old state, there is nothing to undo.
  - **Undo this file...** / **Undo all...** use the same question, marks and copies as a restore with **Edit last**. Files that one call changed together (`move_path`, `copy_lines` with `move`) are undone together. Undo is refused while a reply runs, and nothing is undone when the chat goes on while the question is open.
  - **The model is told** with your next message: a short note after its text names the files. It stays with that message, so the cached prompt does not change. It is not sent when you regenerate a reply instead; a file the model changes again before your next message is left out of it. When you go back before a message that carried the note (**Edit last**, **Delete message**), your next message carries it again. A compression summary is told about it too.
  - **Open** uses the program for documents (PDF, Word, Excel, text) and Notepad for everything else, so that a script is never run.
  - **Not listed:** changes by `run_command` and MCP tools, moved folders, files over 20 MB. The button is not shown in the copilot panel.
  - **LlamaC Loop:** all sessions of a task share one list, whichever session is open. The diff starts before the first session's change, and undo goes back to there. Every session is told about it with the next message sent in it, a new session through its handoff note, and the note's list of touched files leaves out what was undone. Deleting a session deletes its saved versions, so the list then starts with the next one. While the chat list is still loading, undo waits. **Edit last** restores only the changes of the session it is used in.
- **Working rules** (Settings, on by default): while file tools are on, a short "How to work" section follows the root folder note in the system message: read before changing, find code instead of guessing, explain without changing files when that is all you want, leave changes you made yourself alone, check changes with the build or tests, keep a plan, delegate long research, reviews and test runs to `agent` (when it exists), keep going until done, end with a report of what changed and what was checked (without write tools: the answer first, then what it is based on). It has lines only for the tools that are on, and names no others. Turn it off if your own system prompt covers this.
- **Verify command** (Settings): runs after every tool round that changed files, for example `build.bat` or `npm test`. Its output is added to the tool result, so the model sees build errors straight away. Long output keeps its end and the first failing line (like `run_command`), and the change's own result is shortened first, so the errors survive a nearly full context. When it passes (exit code 0), only its status line and its last 5 lines are added (short output whole): a passing test run needs no more. It runs in the root folder without asking, because it is your own command.
- Read-only tools called together in one round run in parallel.
- Tool results are capped at 60,000 characters, and at about 40% of the free context (shared by the calls of one round). Command output keeps its end, where errors are; other output keeps its beginning. A `read_file` result is cut at a line end and says which lines it shows and the `offset` to continue with. ANSI colours, progress redraws and repeated warning lines are removed from command output.
- **Tool set** (the **Tools** button in the input box, Settings, or the chat's prompt): which tools the model gets.

    | Set        | Built-in tools                                                                                                                                                                                                                        |
    | ---------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
    | _All_      | every available tool                                                                                                                                                                                                                  |
    | _General_  | `list_directory`, `read_file`, `search_files`, `grep`, `glob`, `summarize_file`, `write_file`, `edit_file`, `agent`, `get_datetime`, memory, guides, skills, `ask_user`, `update_plan`. No shell, nothing that moves or deletes files |
    | _Coding_   | `list_directory`, `read_file`, `grep`, `glob`, `find_symbol`, `edit_file`, `multi_edit`, `write_file`, `copy_lines`, `compare_lines`, `run_command`, `update_plan`, `ask_user`, `agent`, guides, skills                               |
    | _Research_ | `list_directory`, `read_file`, `search_files`, `grep`, `glob`, `find_symbol`, `summarize_file`, `agent`, `get_datetime`, memory, guides, skills, `ask_user`, `update_plan`. Nothing that changes files                                |
    | _Writing_  | `list_directory`, `read_file`, `search_files`, `glob`, `summarize_file`, `write_file`, `edit_file`, `get_datetime`, guides, skills, `ask_user`, `update_plan`. No shell                                                               |
    | _Chat_     | `get_datetime`, memory, guides, skills, `ask_user`                                                                                                                                                                                    |
    | _None_     | none                                                                                                                                                                                                                                  |

    MCP tools are in every set but _None_ (switch servers with the **MCP** button). While LlamaC Loop is on, every set also has `update_plan`, `save_note` and `read_note`. A tool unticked in the Tools list stays off in every set; after a switch, the status line names the tools of the set that are unticked. A tool also needs its setting (root folder, file writes, shell). The working rules list only the tools in the set.

- `read_file`, `summarize_file` and attachments read **PDF, DOCX and XLSX** as text, using a built-in decompressor and parsers (no other software needed):
    - **PDF:** text per page (`--- page N ---`). Handles compressed streams, object streams and ToUnicode font maps.
    - **Word:** paragraphs, with headings as `#`, list items as `-`, and table cells separated by `|`.
    - **Excel:** every sheet, one line per row (`12: A12 | B12 | ...`).

    Scanned PDFs are recognised with [Windows OCR](#scanned-pdfs) when it is on. Not supported: encrypted PDFs, and the old `.doc` / `.xls` formats.

- `write_file` with `append` writes the new lines with the file's own line breaks (CRLF or LF, taken from its start), and the result says when it converted them. When the file does not end with a line break and the content does not start with one, the text continues the file's last line (nothing is inserted: a file written in parts may be split mid-line) and the result says so. `edit_file` and `multi_edit` write `new_text` with the line break used where `old_text` matched (a one-line `old_text` replaced by several lines no longer puts LF lines into a CRLF file). `read_file` with `line_numbers` shows CRLF lines without the `\r`.
- `multi_edit` applies all its edits in memory first. If one does not match, nothing is written and the error names that edit. The approval card shows the diff of all edits together.
- `find_symbol` finds definitions, not uses, in C/C++, C#, Java, JS/TS, Python, Go, Rust and similar languages. It recognises functions, methods, classes, structs, typedefs, `#define`s and `const`/`let` assignments. Declarations (C prototypes) are marked. `path` may be a file or a folder.
- `include` of `grep` and `find_symbol`: a pattern without a folder (`*.py`) matches file names at any depth; one with a folder (`src/*.c`, `**/tests/*.py`) matches the path from the root folder, with any folders allowed in front (so it also works relative to the searched folder). `grep` does not search files over 2 MB in a folder (give the file itself as `path`) and stops after 50,000 files; the result says when either happened. In `edit_file`'s whitespace-tolerant match, an empty `new_text` removes the matched lines with their line break, as an exact match does.
- `find_symbol` without `name` returns an outline: every definition of the file (or of the source files in the folder) as `L<first>-<last>: <line>`, members indented under their class, so the model reads just that range with `read_file` `offset`/`limit`. No parser: the same patterns with any name, nesting and range ends taken from indentation (a closing `}` or `end` line belongs to its block); comments, multi-line strings and `\` continuations are skipped; Python files use `def`/`class` only. Definitions inside function bodies are left out. Ranges are approximate and the result says so. Limits: 600 entries for a file; a folder outlines source extensions only (unless `include` is set), at most 400 entries, stopping after the file that passes 24 KB. Known gaps: a C++ namespace whose body is not indented shows as one line; Kotlin classes with constructor parameters do not list their members.
- Scope labels: in source files (by extension), `grep` hits read `path:LINE [Class.method]: text`, `edit_file` and `multi_edit` results name the definition each change landed in and show the changed lines (with their line in the final file), and a `read_file` page that starts mid-file says which definition it starts in. Taken from the same outline; files over 4 MB get no labels.
- `summarize_file` sends the file, or for long files up to 12 parts followed by a merge step, to the model in separate requests. Only the summary enters the conversation. **Summary budget** caps the model's thinking. With 2 or more server slots it runs in slot 1, so the chat's slot keeps its cache; with one slot and **Keep KV cache per chat**, the slot is saved and restored around the summary.
- `agent` hands a task to a **sub-agent**: the same server and model, with its own conversation. Only its report enters the chat, headed by the list of calls the sub-agent made, so the files and command output it read do not fill the chat's context. No kind changes files, and a report is a summary, not exact text: the tool description tells the model to make changes itself and to read code it will edit itself (small models asked `research` for the text to edit, or to change files, in the 2026-12-17 eval). It works for up to 16 tool rounds, then writes the report. While it works, its call line in the chat shows the current step and tool (for example "step 3: grep(parse_args)"), and so does the status line; **Stop** stops it. It uses the chat's sampling and Think setting. Three kinds (`kind`, default research):
  - **research**: answers a question ("how does X work", "what uses Y"). Tools: `list_directory`, `read_file`, `search_files`, `grep`, `glob`, `find_symbol`, `get_datetime`, `memory_search`, `memory_list`, `read_guide` and the MCP tools of the current set. Report: the answer, `path:line` (or URL) evidence with short quotes, and what it could not verify. Example run (Qwen4-35B-A3B, this repository's `src` folder): 4-5 rounds, 7-8 calls, 60-80 s, a 4.6 KB report with correct line references.
  - **review**: a second look at a change the model made. Tools: the file reading tools, `compare_lines`, and `run_command` when the chat has it (to run a build or tests the task names). Report: defects with `path:line` and a case where each goes wrong, or "No defects found". It changes no file.
  - **check**: runs the build or test commands in the task. Tools: `run_command` (required: not available when the chat's tool set or Tools list has no `run_command`) and the file reading tools. Report: passed or failed, each failure with its error. Before the report, llamac puts each command it ran with its exit code and its failure lines, copied from the output (at most 12 lines per command), so the report cannot claim a pass the output does not show.
  - `run_command` asks for approval as usual. Tools switched off in **Choose tools ...** are not given to the sub-agent.
  - **Where it exists:** tools on, a root folder set or MCP tools loaded, and: with llama.cpp and Strata, once llamac has read the server's slot count from `/props` (one slot is enough); with Ollama and OpenAI-compatible APIs, always. Without a root folder only `research` works, with the MCP tools; `review` and `check` answer with an error that says a root folder is needed.
  - **Starting it yourself:** (typing `/` lists `agent` after the skills, and `/agent ` offers the three kinds; one that cannot run in this chat is greyed out with the reason) a message `/agent research|review|check <task>` runs the sub-agent at once, without the model deciding: the call is added to the chat as if the model had made it, and the model then answers from the report. Without a kind word the task is `research`. If you have a skill called `agent`, `/agent ...` is that skill, and the command needs the kind word. When the tool is not available in the chat (tools off, switched off in the Tools list, not in the tool set, no slot count yet, nothing to work with), the status line says why and the message stays in the box.
  - **Slots and the prompt cache:** the chat waits while the sub-agent works, so no second slot is needed. With **one slot**, the sub-agent's prompt replaces the chat's in that slot, and llama-server's RAM prompt cache (`--cache-ram`, on by default with 8192 MiB in current builds) brings the chat's prompt back on its next request. Measured (Nemotron-3.5-Bolt-E4B, `-c 65536 -np 1`): a 55,000-token chat came back with 2 tokens processed, in 0.3 s. A larger model needs more memory per token; when the cache cannot hold the chat, the server processes the whole prompt again, and the stats line under the chat says "sub-agent replaced the cache: N tokens again (raise llama-server --cache-ram)". With **Keep KV cache per chat** and one slot, the slot is saved before the sub-agent and restored after it, as for `summarize_file`. With **2 or more slots** the chat is pinned to slot 0 and the sub-agent (and `summarize_file`, and the compression summary) to slot 1, also without **Keep KV cache per chat**, so neither replaces the other's cache; a request pinned to a slot that another client is using waits for it. llama-server divides its context size between the slots (`-c 65536 -np 2` gives every slot, the chat's too, 32768) unless the cache is unified (`--kv-unified`, `-kvu`): then every slot reports the whole size, and `/props` does not say which of the two it is. Measured with Nemotron-3.5-Bolt-E4B (`-c 65536 -np 2 -kvu`): both slots held 65,000-token prompts at the same time and kept their caches; not tested with other models. Do not set `--kv-unified-per-slot` to a small number: it is a per-slot limit in tokens (`1` gave every slot a context of 1). A sub-agent's system message and tools are the same in every call of its kind, so that part is reused from the cache. Sub-agents run one at a time. Ollama and APIs get no slot field.
  - **When it fails** (server error, context full, Stop), the chat gets an error result that tells the model to do the work itself; commands a review or check sub-agent ran before the failure are still listed with their exit codes. With one slot and **Keep KV cache per chat**, when the slot could not be saved before the sub-agent or restored after it, llamac no longer treats the slot as the chat's: it does not save the sub-agent's cache under the chat's name, and it restores the chat's saved cache before the chat's next request. `summarize_file` does the same.
  - Older versions called the tool `research`; a `research` entry in a saved list of switched-off tools now switches off `agent`, and calls the model makes to `research`, `task` or `subagent` reach `agent`.
- **Self-check answers** (setting `critique`, Settings > Tools & memory, off by default): when a reply ends with an answer and no tool call, llamac adds one `agent` call of the internal kind **critique** to that reply (call id `call_crit_...`; the kind is not in the tool's schema, and a call the model makes with it is refused). The critic gets the user's message (text attachments included; images by name), the list of tools the assistant called for it, and the answer without its thinking, cut to about 35% of the context. With a root folder it has the review tools (file reading, `compare_lines`, `run_command` when the chat has it); without one it has no tools and only reasons. Its report gives a verdict (OK or PROBLEMS), then each real problem with what is right instead. The call kept in the chat (and sent with later requests) carries only a short task, "Check the answer above against the user's message."; the full task goes to the critic alone, so later requests do not repeat the message and the answer. When the report is longer than a tool result may be (nearly full context), the report is cut and its closing note kept.
  - **When the turn changed files** (a file tool's result in this turn has a diff, and a root folder is set), the kind is **code_review** instead: the helper reviews the changes, not only the answer. On top of the message, the tool list and the answer it gets the list of changed files and the diff of every change, oldest first (up to half of the task's size, shared between the changes; a deleted file is only named). It reads the changed code and what depends on it, and with `run_command` in the chat it runs a build or test command it finds named. Same report and same rules as below, except that the closing note tells the model to check each problem, **fix** the ones that hold, and then write its answer again. Changes without a diff do not start a review: moved files, binary files or files over 2 MB, and anything `run_command` or an MCP tool wrote. With LlamaC Loop, only the changes since the session's start (or your last message in it) are reviewed. The fixes are normal tool rounds: they ask for approval as usual and count toward **Max tool rounds**, so when the limit is already used up the review's problems are shown but not fixed.
  - **Verdict OK and no problems listed:** the turn ends there. The model is not asked again, the answer stays as it was, and the status line says "Self-check: no problems found". (Tested on Qwen4-35B: after an OK verdict the model rewrote its answer in full in 3 of 9 runs anyway, although nothing had changed.)
  - **Otherwise:** the report ends with a note that tells the model to check what the critique claims, then write the corrected answer in full, or reply exactly "Checked: no changes.". The model's next reply follows as after any tool round.
  - The checked answer (the draft) is folded under "Draft answer, before the self-check" once a revision follows it; after "Checked: no changes." it stays open. Click the header to open or close it.
  - Once per user message: the reply after a self-check is never checked again; a message you send while the model works, and the LlamaC Loop's own messages ("continue", handoff), belong to the same turn. Not run for a reply that was stopped, cut at **Max tokens**, empty, after the tool round limit, or while a message of yours waits in the queue. With **LlamaC Loop** on, only the reply that ends the task is checked: not one the loop continues (open plan items) or hands off to a new session, and never the handoff notes.
  - It runs under its own setting: the Tools list, the tool set and approvals do not apply to the self-check call itself (`run_command` inside it still asks). It does not count toward **Max tool rounds**. It needs tools on, a tool set other than None (None sends no tools, and some APIs refuse tool calls in the history without them), and with llama.cpp the slot count from `/props`, like the `agent` tool; when one is missing, the status line says "Self-check skipped: ..." and the answer stays as it is. When the critic fails (server error, Stop), no revision follows, the draft stays the answer and the status line says why.
  - Cost: the critic's requests (one per tool round it uses), plus one chat request when a revision is asked for. Messages are only appended, so the server's cached prompt is reused. The eval output (`tests/eval`) reports the critic's requests and tokens separately (`critic_*` in out.json, `chk.*` columns).

### Other built-in tools

| Tool          | Purpose                                                                                                             | Asks first                         |
| ------------- | ------------------------------------------------------------------------------------------------------------------- | ---------------------------------- |
| `system_info` | Windows version, CPU, RAM, GPU, drives, locale and the developer tools found on PATH (no user or computer names)    | no                                 |
| `ask_user`    | The model asks you a question, with up to 8 answers to click or your own text, instead of guessing                  | no (it is a question to you)       |
| `update_plan` | The model keeps a checklist for a multi-step task. The chat shows it under the call with ✔ done, ▶ current and ○ pending; the plan card above the input box shows the latest one | no                                 |
| `save_note`   | Only while LlamaC Loop is on: the model saves a finding, carried word for word into every later session             | no                                 |
| `read_note`   | Only while LlamaC Loop is on: the full text of saved notes from earlier sessions, by number (older ones are shown by their first line) | no                                 |
| `screenshot`  | The model sees the screen or one window (by title). Only for vision models; the image is downscaled to 1280 px wide | **always**, even with auto-approve |

`screenshot` exists only when **Allow screenshot tool** is ticked (off by default). The screen can show anything, including personal or confidential data, so every capture asks first. The image is saved in the chat with the tool result. It is sent to the model as a user message right after the tool results, because tool results can only carry text.

- **Choosing a window:** the window is chosen by text in its title (LlamaC's own window included).
- **No match:** the model is told only that nothing matched. The titles of your other open windows are never listed to it, because they can name documents, sites or customers.
- **Tested** with a vision model (LFM3-VL 2B): it listed the buttons of the captured window correctly. That request used about 1,400 prompt tokens.

### Switching built-in tools on and off

The **Tools 18/21** button in the input box (**Choose tools ...** in its menu) opens a list of the built-in tools available with the current settings. Each row shows a checkbox, the tool's purpose and its approximate cost in tokens per request, and a total at the bottom. Hover the name or the shortened purpose to see the full description.

- **Unticked tools** are not sent to the model. If the model still calls one, for example because it saw it earlier in the chat, the call is refused. The same goes for a tool outside the current **Tool set**: in _Research_, a `write_file` call is refused even when write tools are allowed.
- **Saved** in the settings. In a chat whose prompt sets a tool set (or that had one picked with the Tools button), the ticks are saved with that chat instead and replace the global list there: for example a prompt with tool set _All_ and a few tools ticked per chat. Picking another prompt for the chat clears them.
- **The estimate** uses the model's measured characters per token. For a model not used yet it is rough until the first reply.
- **Tested:** unticking `list_directory`, `read_file` and `search_files` lowered the tool definitions from 2,070 to 1,727 tokens (server tokenizer).

MCP tools are switched per server with the **MCP** button. **Tool set** still applies on top: with any set but _All_, fewer built-in tools are sent, whatever is ticked, and _None_ sends no tools at all.

Every built-in tool definition costs tokens in every request. In a new chat with Tool set _All_, the prompt grew by roughly 700 tokens with these tools; that figure comes from prompt sizes and includes two small test MCP servers. Use a smaller tool set (_General_, _Coding_, _Research_, _Writing_, _Chat_) or _None_ when you do not need them all.

### Guides

Put Markdown files in `data\guides\` (for example `coding-rules.md`). The first line of each file is its description. When guides exist, the model gets a `read_guide` tool. Only the names and descriptions are sent with each request; the model reads a guide when the task needs it. Long rules that otherwise sit in the system prompt then cost tokens only when they are used.

### Skills

Skills use the Agent Skills format: each skill is a folder with a `SKILL.md`. The file starts with YAML front matter that has `name` and `description`, followed by the instructions. The folder can also hold other files the instructions refer to, such as `references/api.md`. LlamaC looks in two places:

- **Project:** `<file tools root folder>\.agents\skills\<name>\SKILL.md`
- **User:** `%USERPROFILE%\.agents\skills\<name>\SKILL.md`, where tools such as `npx skills` install them

If both places have a skill with the same name, the project's skill is used.

The **S 3/13** button in the input box opens the **Skills** list. It works like the [Tools list](#switching-built-in-tools-on-and-off): a checkbox per skill, its description (marked _(project)_ for project skills), its token cost and a total. Hover a row to see the full description and the folder. Skills are **off until you tick them**, so new skills cost no tokens. A project you clone cannot send its skills to the model either, until you tick them.

- **Ticked skills** are listed, with name and description only, in a `use_skill` tool. The model calls `use_skill` with a skill's name to load its instructions and the list of its other files, and with `file` to read one of those files. Reads stay inside the skill's folder (no `..`, no absolute paths, no links that lead out). `use_skill` is read-only and runs without asking. It is part of Tool set _Chat_, and Tool set _None_ sends no skills.
- **Suggestions while you type:** a `/` at the start of the input opens a list of skills above the input box. Names that start with what you typed come first, then names that contain it. Ticked skills are listed first and marked with a dot. **Up/Down** choose, **Tab** or **Enter** insert `/name` and a space, **Esc** closes the list, and a click inserts too. With more than 8 matches the list says how many more there are; keep typing to narrow it.
- **`/name` at the start of a message**, for example `/tdd add tests for the parser`, attaches that skill's `SKILL.md` to your message. This works for any skill found, ticked or not, and even with tools off. For the rest of the session `use_skill` can also read that skill's other files.
- **Saved** in the settings. A saved prompt can add skills (its `skillon` in `prompts.json`), never remove them.
- The list is read again when you open the Skills list, apply Settings, or send a `/name` message. Changing the selection changes the tool definitions, so the server reprocesses the prompt once.

### AGENTS.md

[AGENTS.md](https://agents.md) is a README for coding agents: a project's build and test commands, conventions and things to avoid. Many coding tools read it automatically. When **AGENTS.md** is on (Settings > Tools & memory; on by default), LlamaC adds these files to the system message if they exist:

1. `%USERPROFILE%\.agents\AGENTS.md`: your own rules for every project.
2. `<file tools root folder>\AGENTS.md`: the project's rules. It comes second and is marked as taking priority.

- Both are read again before every request, so an edit applies to the next message. The text sent changes only when a file changes, so the server's prompt cache stays valid.
- Each file is cut at 20,000 characters. Its tokens are spent in every request: click the context gauge to see the **AGENTS.md** line.
- Only the root folder's AGENTS.md is read. Files in subfolders are not read.

### MCP servers

Click **Edit servers...** (Settings > Tools & memory > MCP servers) to open the built-in `mcp.json` editor (JSON is validated on save). Click **Reload** to connect, and the result appears in the status bar. Both transports are implemented with no third-party code.

```json
{
    "mcpServers": {
        "files": {
            "command": "npx",
            "args": ["-y", "@modelcontextprotocol/server-filesystem", "C:\MCP"],
            "env": {},
            "autoApprove": ["read_file"],
            "timeout": 60
        },
        "remote": {
            "url": "http://127.0.0.1:3000/mcp",
            "headers": { "Authorization": "Bearer TOKEN" }
        },
        "off": { "command": "x", "disabled": true }
    }
}
```

| Key           | Meaning                                                                   |
| ------------- | ------------------------------------------------------------------------- |
| `command`     | Start a stdio server (`.cmd` launchers such as `npx` are run through cmd) |
| `args`, `env` | Arguments, and extra environment variables                                |
| `cwd`         | Working directory for the child process. Without it: the root folder when one is set (so files a server names, such as Playwright's `.playwright-mcp\` logs, are reachable by the file tools; changing the root folder restarts such servers), else llamac's folder |
| `url`         | Use the Streamable HTTP transport (JSON and SSE replies)                  |
| `headers`     | Extra HTTP headers, for example authorization                             |
| `autoApprove` | `true`, or a list of tool names that run without asking                   |
| `timeout`     | Seconds per request (default 60)                                          |
| `disabled`    | Skip this server                                                          |
| `onDemand`    | `true` / `false`: always / never load this server on demand (see below)   |

MCP tools appear to the model as `servername__toolname`.

**Servers loaded on demand** (setting **Load large MCP servers on demand**, `mcplazy`, default on). Tool definitions are sent with every request; a browser server alone can take 5,000 tokens (measured: `@playwright/mcp`, 25 tools, 21 KB of definitions, about 5,400 tokens in a Qwen chat template). A server is loaded on demand when its definitions are over 8 KB; then, while all MCP definitions together would be over about 10% of the context (the budget in bytes is 0.35 times the context size in tokens: 10% at about 3.5 bytes per token), the largest of the remaining servers, as long as they are at least 2 KB. `"onDemand": true` / `false` in `mcp.json` overrides this per server. The decision depends only on the servers, their sizes, the setting and the context size, so the tools sent stay the same from request to request and the server keeps reusing its cached prompt.

For those servers the model gets two tools instead of their definitions:

- `mcp_tools` (read-only, no approval): its description lists each such server with the first line of the server's own instructions and its tool names. Called with `server` and optionally `tools` (names) or `query` (words), it returns the definitions: description and JSON schema per tool. Without a selection it returns all of them when they come to at most about 4,000 characters (a small server); otherwise a list of names and one-line summaries with the advice to ask for the tools needed.
- `mcp_call` (`server`, `tool`, `arguments`): checks the arguments against the tool's schema first (required parameters, types, allowed values, unknown names where the schema forbids them) and answers a mismatch with the reasons and the schema, without running anything. Values written as text that clearly mean a number, a boolean, an array or an object are converted. Then it asks for approval exactly like a direct call of that MCP tool (`autoApprove` and auto-approve apply) and runs it.

Imported definitions lose what only costs tokens: the `$schema` URL and `title`s generated from a name ("query" -> "Query", "browser_click" -> "browser_clickArguments"); a title that says more is kept (measured: `@playwright/mcp` definitions 9% smaller, about 350 tokens). The full names (`server__tool`) still work when a model calls them directly. The MCP button's menu shows "on demand" next to such servers. The research sub-agent (`agent`, kind research) gets the same two tools. The tools array is never changed in the middle of a chat to add the definitions: the server would then have to process the whole prompt again. Cost: one extra model step the first time a server is used in a chat. Measured on a mock shop server (36 tools, 22 KB) with Ternary-Bonsai 27B, 3 runs each, all passed: on demand 3 requests with about 1,000-1,600 prompt tokens each, sent in full 2 requests with about 8,600 each.

**Switching servers on and off:** the **MCP 2/3** button in the input box lists the servers in `mcp.json` with a check mark (and their tool count, or the error if one failed to start). Clicking a server stops it - its process ends and its tools are no longer sent - or starts it again; the menu stays open so several can be switched. The choice is kept in llamac's settings across restarts, `mcp.json` is not changed. Servers with `"disabled": true` in `mcp.json` are shown greyed. The menu also has **Reload all servers** and **Edit mcp.json**. Servers cannot be switched while a reply is being generated. Stdio servers run inside a Windows job object, so the whole process tree is killed when llamac closes.

## Long-term memory

llamac keeps a small local memory so the model remembers you across chats.

- Facts are stored in `memory.json` in the data folder (up to 500; the oldest unpinned entry is dropped when full).
- A digest is added to the system message of every request: pinned facts first, then the facts most relevant to the chat's first message (BM25 keyword ranking), then the newest. It is chosen once per chat, so the server's prompt cache stays valid. The model does not need to call a tool to recall them.
- Tools: `memory_save` (also updates duplicates), `memory_search`, `memory_list`, `memory_delete`. Save, search and list run without asking, and delete asks first.
- Toggle it with **Long-term memory** in Settings. You can review or edit `memory.json` in any editor.

## Knowledge folder

Set a folder under **Settings > Knowledge folder** (**Use the knowledge folder** is on by default). When you send a message, llamac searches the folder's documents for passages that match it and attaches the best ones to the message, shown as `knowledge: file, line` under it. By default no embedding model or second server is needed, so it works with any model, also one without tool support.

- **What is read:** PDF, DOCX and XLSX (as text, like attachments) and any other non-binary file, in all subfolders. Hidden files, folders starting with a dot, `node_modules`, Office lock files (`~$...`), files over 50 MB and files beyond the first 20,000 are skipped.
- **Indexing** runs in the background: at start, after **OK** in Settings, and at most once a minute when you send (files added since then count from the next message on). The extracted text is cached in `data\kb\`, so only new and changed files are read again. The status bar shows the progress and the result.
- **Matching** is by words, with no model: both sides are lower-cased and Latin accents removed, and words are compared by their three-letter pieces, so other word forms (Hungarian suffixes), missing accents and small typos still match. A passage is attached only when it contains enough of the message's words that occur in the folder, including at least one that is not common there; question words that are in no document ("how many", "hány") do not count against it. Common English and Hungarian words are ignored. Nothing is attached when nothing matches well.
- **Follow-ups:** a short message that refers back ("what if that fails?", "és ha nem megy?": up to 12 words, one of them a word such as _it, that, this, then, and, ez, az, akkor, és, még_) and finds nothing by itself is searched again together with your previous message. Passages already attached earlier in the conversation are not attached again.
- **Passages per message** (default 4, at most 12): each is about 1200 characters, roughly 300 tokens, cut at paragraphs and headings; the heading above a passage is included.
- **Source:** a click on `knowledge: file, line` opens a menu: **Show the passage** (the text as it was sent), **Open the document**, **Show it in Explorer**. Only PDF, DOCX, XLSX, TXT, MD, CSV and LOG files are opened directly, because opening a script would run it. The document is looked up in the current knowledge folder; the line is a line of the extracted text, not a page.
- Passages are stored with the message, so a regenerate sends the same text and the server's prompt cache stays valid. Messages starting with `/` (skills) are not searched.
- Indexing also builds a word index in memory (about a quarter of the text size; built in about 8 ms per MB of text, in the background). A search with it takes about 1 ms per MB of text on one core (measured: 105 MB in 84-122 ms, 12 MB in 9 ms), without it (a folder of mostly unique tokens such as hex or base64) about 3.5 ms per MB. The hits are the same either way.
- The word search matches words, not meaning: "vacation" does not find a document that only says "annual leave". Search by meaning, below, does.

### Search by meaning

**Search by meaning too** (`kbemb`, off by default) compares passages with the message through an embedding model, in addition to the word search.

- **Server:** **Embeddings server** (`kbemburl`), empty = the chat server. The request goes to `<URL>/embeddings` for a base URL with a version path, else `<URL>/v1/embeddings`, with the API key saved for that address. **Embedding model** (`kbembmodel`) is required by Ollama and APIs; llama-server serves the model it was started with (start it with `--embeddings`).
- **Indexing:** every passage (at most 6,000 bytes of each) is embedded in the background, 16 per request; a refused batch is retried one by one with shorter cuts. A passage refused at every length is left to the word search; three in a row stop the indexing. After a failure the next try comes in 2 minutes at the earliest, then the wait doubles up to 30 minutes; **OK** in Settings tries at once. The vectors are cached in `data\kb\vec-*.bin`, so only new or changed passages are sent again. When the server returns vectors of another length, everything is embedded again; another model with the same length cannot be noticed, so change **Embedding model** too, or delete the `vec-*.bin` files.
- **Search:** the message is embedded (8 s timeout). Passages whose cosine similarity is at least **Least similarity** (`kbsim`, default 50%) and within 10 points of the best are merged with the word search hits by reciprocal rank fusion. The status line shows the best similarity. When the server fails, the word search alone is used and the status line says why; it is not asked again for a minute, so messages are not held up.
- **Privacy:** the whole folder's text goes to the embeddings server. When that server is on the internet, Settings asks on **OK** before this starts, and the values found by [Check before sending](#check-before-sending) are masked.
- The right threshold depends on the embedding model. Tested against a mock embeddings server only, not a real llama-server, Ollama or cloud embedding model.

### Scanned PDFs

A PDF with almost no text is taken to be scanned and is recognised with the PDF renderer and OCR engine built into Windows 10 and later (**Settings > Scanned documents**: `ocr`, on by default; `ocrlang`, e.g. `hu` or `en-US`, empty = the Windows user languages). No third-party code, and nothing leaves the PC. It applies to attachments, the file tools and the knowledge folder.

- At most 50 pages; a note says when there were more. About half a second a page (one test on one machine).
- The OCR language needs the Windows language feature with optical character recognition; without it the Windows user languages are used and the text says so.
- The last 4 results are kept in memory, so reading a long scanned PDF in parts does not repeat the recognition.
- A PDF that has text pages and scanned pages is read as text only.
- Recognition makes mistakes, also with accented letters: verify names and numbers against the original.

## Context compression

With **Auto-compress when context is low** ticked, llamac keeps long chats within the server's context window.

- **When:** before each request, llamac estimates the prompt size: the last measured token count, plus anything added since (such as a large tool result) at the model's measured characters per token. Compression starts when the estimate passes the threshold. It is also checked after every reply. On **Regenerate**, the estimate is the prompt count measured for the reply being replaced (without that reply), so the check also runs before a reply is generated again.
- **Threshold:** **Compress at %** of the context. `0` = auto, which keeps `max(15%, 4096 tokens)` free for the reply, or more when the model's recent replies (thinking included) were longer: the longest of the last 8 plus 1/8, at most half the context. The last 8 reply lengths are saved per model in `data\model_stats.json` ("pred"), so they survive a restart and a model switch. Values are limited to 30-95%.
- **A reply that runs out of context:** the server ends it the same way as a reply cut at **Max tokens** (`finish_reason` "length"). When the prompt and the reply together reached the context size (within 1/64 of it, at least 256 tokens) and Max tokens was not reached, llamac treats it as out of context. That reply counts as half again as long for the reply room, and compression is checked with the larger room. The status line then says the reply ran out of context, whether the model was thinking or writing its answer, whether compression started (or why not), and how much room is now kept for replies. It recommends **Regenerate**, because Continue would run out of context again at once. If **Compress at %** leaves less room than that, it says so. Such replies are counted separately in the model statistics.
- **Skipped compression is reported:** a summary needs at least 8 messages and a place to cut before the recent ones. After a failed summary, the same chat waits a few more messages. In each case the status line says why nothing was summarized. A request that still doesn't fit is shortened by fitting (below).
- **Context size:** the server's `n_ctx` from `/props`, or **Context limit** if you set one (for example to compress earlier than the server requires). With an OpenAI-compatible API there is no `/props`: 470,000 tokens, or the smaller size learned from the API's own "too long" error for that model. Without usage counts from the API, the context use is estimated from characters and the gauge marks it with `~`.
- **Step 1, instant:** in requests, these are replaced by a one-line stub, and no model call is needed:
    - tool results from before your latest message ("Earlier result of read_file(...) removed to save context: 412 lines ... call the tool again if you still need it"). A `run_command` result of 2,000 characters or more keeps its status line and, when it failed, up to 3 failure lines (or its last 2 lines) in the stub, at most about 520 characters ("Kept from it: exit code: 1 ..."), so the model still knows what a build or test run said;
    - a result of a read-only built-in tool (`read_file`, `grep`, `list_directory`, ...) whose same call, with the same arguments, was made again later, also within the current task ("... the same call was made again later, its newer result follows below"). MCP tools are not included;
    - knowledge passages of earlier messages. A passage is attached again when a later message matches it.

    The chat keeps the full text, and the view marks those results as shortened. In agent work this step is often enough.
- **Step 2, summary:** only if step 1 did not free enough, the model summarizes the oldest ~70% of the messages. With llama-server, and when the context has room for it, the summary is asked for inside the chat: the same request as the last one plus one message asking for the summary, with tools disabled for that reply. The server reuses its cached prompt, so only that message and the summary are processed (measured: 8418 of 10503 prompt tokens from cache), and the model sees every message and tool result in full. Otherwise, or if that request fails, a transcript of those messages is sent in a separate request. The summary uses fixed sections (goal, current state, decisions and constraints, facts and identifiers, open questions) and merges an earlier summary. It replaces those messages at the top of the chat ("Summary of earlier messages") and is added to the system message of later requests. The original messages stay available: the previous branch (`‹`) on the summary shows them. The chat's first prompt is kept with the summary and sent to the model along with it. It is not shown in the chat, but **Copy original prompt** in the chat list menu still copies it, together with any long paste that became `pasted-text.txt` (that full copy is kept only for the menu and never sent).
- **Exact record:** llamac appends to each summary, word for word from the tool log, the latest `update_plan` checklist, the files touched (read, written, edited, moved), the last 8 commands and saved notes of the summarized part. File names and commands therefore survive however the model summarizes. The next summary carries the record on.
- **Long transcripts:** when the messages to summarize exceed half the context, tool results are cut first, only as far as needed, then the other messages. The summary is still one request.
- **Summary reasoning budget:** reasoning models think before they write the summary. **Summary budget** (default 1024 tokens) caps that thinking with llama-server's `reasoning_budget_tokens`, which recent llama-server builds support. Without a cap, a 27B Qwen3 model needed about 3 minutes for an 8k-token transcript. The status bar shows the progress while the summary streams.
- **Early, while idle:** with **Prepare compression early** ticked, the work starts after a reply once the context is above 85% of the threshold, while you read. A message you send that still fits cancels it.
- **Waiting:** a message sent, or a tool round started, while a needed compression runs waits for it, so the request is built from the compressed chat. **Stop** cancels the wait and the compression, and closing the request stops the server generating.
- **If it fails,** the status bar shows the reason (server unreachable, timeout, HTTP error, empty reply). The same chat is not retried until it has grown by a few more messages.
- **Fitting:** with **Fit requests into the context** ticked, a request that would still not fit is adjusted when it is sent, without changing the chat. In order, llamac:
    1. shortens old tool results;
    2. shortens the current turn's tool results except the newest two;
    3. clips what is still too large (keeping its beginning and end; for command output the end and the first error line in the middle);
    4. as a last resort, leaves out whole early turns.

    A single huge tool result therefore no longer causes a server error. To keep the server's prompt cache valid, the next request reuses these decisions while it is near the limit. A shortened result is sent in full again only when there is room for it plus 10% of the budget. Clip sizes are rounded to steps of 2048 characters.

- **What is in the context:** click the gauge right of the status bar. It shows token counts from the server's tokenizer for the system prompt, memory, summary, tool definitions, messages, tool results and attachments, the largest tool results, and the model's statistics. It also shows how much of the last prompt, and of this chat's prompts since start, the server reused from its cache. A low share means the start of the prompt keeps changing. It has buttons to shorten old tool results or compress now.

## LlamaC Loop: long tasks in fresh sessions

**LlamaC Loop** (Settings > LlamaC Loop) is for agent tasks far larger than the context window, for example a refactoring that reads and edits hundreds of files with a 32k-64k model. Compression keeps one chat going by summarizing it again and again, so details drift. The loop instead starts each stretch of work in a new chat with an empty context, and carries over the parts that must not drift unchanged.

- **When:** before a generation, when the prompt passes **Handoff at %** of the context (default 70) and the session has done at least two tool rounds. A message you just sent is answered first; the handoff comes after its tool rounds.
- **Handoff notes:** a message from the loop asks the model, in the same context, for handoff notes with fixed sections (status, what is already used, findings, decisions, next steps). Each finding carries a tag ([VERIFIED: how], [UNCHECKED] or [HYPOTHESIS]) so a guess does not turn into a fact over several sessions, and each decision is one line with its reason ("do not X because Y"); earlier decisions that still hold are kept. The notes do not repeat what is carried anyway (saved notes, checklist, files, commands); status and next steps come first. The server's prompt cache stays valid, so only the notes are generated. The remaining 30% is room for them. The request asks for no tool call (`tool_choice: none`; the tools stay in the prompt, so the cache still applies), and tool calls in that reply are not run.
- **How the model is told:** while the loop is on, a short note in the system message gives the context size and about how many lines to read at once (context / 80), and explains that only the notes, your messages, the checklist and the file list reach the next session, so the model should save each result right after the reading it needs, and keep an `update_plan` checklist.
- **Reading is capped, saving is checked:** while the loop is on, one `read_file` call returns at most that many lines. When a lot has been read since the last save (a write, `copy_lines`, `save_note`, ...), the tool result ends with a reminder to save first. Past about 1.6 times that amount, reading tools (`read_file`, `grep`, `search_files`, `find_symbol`, `summarize_file` and MCP tools) answer "save first" instead of running, until the model saves something; a save in the same tool round counts. Models in the tests ignored the advice in the system message and the reminder, so the gate is what makes them save.
- **Research and other tasks without files:** `save_note` is what such a task saves instead of a file; it counts as progress. It exists only while the loop is on, and also in the Chat tool set (with `update_plan`).
- **Splitting and moving code:** `copy_lines` copies a line range from one file to another byte for byte, so the model does not have to read and retype the code. With `move` it also removes the range from the source (keeping its BOM and line endings) and shows the lines around the place it left; the diff card shows the destination, and the checkpoint keeps both files. It is a write tool: it needs **Allow file write / edit tools** and asks first unless auto-approve is on.
- **Checking a copy:** `compare_lines` compares a source line range with the copy - one file, a block of it, or all parts of a split in order - and answers IDENTICAL, or lists each missing, extra, changed or moved line with its file and line number. Without a source range it finds where a file came from ("the copy is exactly source lines 1159-1174"). One call replaces dozens of small verifying reads: in a split test, verifying took 6 of 11 sessions, and the defects it found (a duplicated line that kept the game from starting, a missing `</body>`) are what `compare_lines` reports in one call of about 50 ms. The file list carried to the next session records the copied ranges (`js/a.js: written (copied from game.html lines 283-320)`), so the next session knows what to compare.
- **New session:** a new chat named "_task_ - part _N_" starts with one note in the system message and a "continue" message. The model is told to check the real state of the files first. The new chat links to the previous session, and the previous one ends with a link to the next.
- **Carried over exactly** (from the chat and the tool log, not from the model's handoff notes):
    - your messages, verbatim, including text attachments (knowledge passages are left out: they are found again by search). Above 12,000 characters, the first message and the latest ones are kept;
    - the latest `update_plan` checklist, with its done / in progress / pending marks;
    - the files read, written, edited, moved or deleted (the last 60), with the line ranges copied into them by `copy_lines`;
    - the last 8 commands run with `run_command`.
    - the notes the model saved with `save_note` (findings, sources, conclusions), oldest first and numbered. The newest are shown in full, up to about 3% of the context (always the newest one); older ones by their first line, and `read_note` with their numbers returns their full text. Nothing is dropped: every note is kept in full with the session, and notes are only ever added (the model is asked to make a note's first line the finding or rule itself, so the short view still says what matters). When the first lines alone get long, the oldest are listed by number only.
- **Keeping it going:** when the model stops without a tool call while its checklist still has open items, the loop tells it to continue with the next one. After 3 such stops in a row without a tool call, the loop stops and waits for you. Without a checklist, a reply without tool calls ends the task as usual. A session that fills its context by reading and saves nothing (no file changed, no note saved, no plan item done) makes the next session start with a warning to read smaller parts; after two such sessions in a row the loop stops.
- **Limits:** **Max sessions** (default 20) caps the chats one task may use; then the loop stops. **Max tool rounds** counts per session: reaching it starts the next session. **Stop** ends the loop at any time.
- **Fallbacks:** if the handoff request fails or the notes come back empty, the chat goes on in place with the normal compression, and the loop tries the handoff again after 3 more tool rounds. If the system prompt, tool definitions and note alone are over the mark, the status bar says so and the chat goes on without a handoff.
- **Needs:** tools on (Tool set not None) and a known context size (the server's `n_ctx`, or **Context limit** with an OpenAI-compatible API). The KV cache of a finished session is not saved (KV cache per chat).
- **Cost and data:** with a cloud API, every session sends the task again, and the whole conversation goes to the provider as usual.

## Getting the most from small models

Small (9B-35B) models lose track of instructions in long contexts, choose wrong tools when they have many, and often get whitespace wrong when editing. These settings address that:

- **Tool set** that fits the task: _General_ for everyday documents and research, _Coding_ (11-14 built-in tools instead of about 25), _Research_ or _Writing_, and _Chat_ or _None_ for conversations that need no files. With every built-in tool on, the tool definitions take about 2k tokens per request. The **Tools** button switches the set; its **Choose tools ...** shows the cost of each tool and switches single tools off.
- **`agent`** keeps long investigations, reviews and test runs out of the chat's context: the model gets a short report instead of every file and log it would have read.
- **Reminder** (Settings: **Global reminder**, or a saved prompt's own **Reminder**, which replaces the global one in chats that use the prompt; it is not added to it): a line such as "Answer in Hungarian. Keep it short." is appended to your message when it is sent. It is not shown. It stays with each message it was sent with, so the start of the prompt does not change when you send the next one and the prompt cache stays valid; this costs a few tokens per message.
- **Guides** instead of a long system prompt (see [Guides](#guides)).
- The **Think** button (input box) opens a menu, and its badge shows the choice:
    - **Off** sends `enable_thinking: false`. For models whose template also takes `reasoning_effort` and accepts `off` (Qwen4), it sends `reasoning_effort: "off"` as well: llama-server fills in a missing setting with its default, and the template rejects two that disagree.
    - **On** sends nothing: the model's default effort.
    - **Effort** levels. The levels are the ones llama-server's `/props` lists for the chat template (`reasoning_effort_levels`; Qwen4: low, high, xhigh). When `/props` lists none but the template takes `reasoning_effort`, they are read from the template's comparisons (`reasoning_effort == 'low'`, `not in ('xhigh', 'medium', 'low')`; Ternary-Bonsai: low, medium, xhigh); otherwise low, medium and high. If the server still rejects a level and its error names the accepted ones ("Supported types are ..."), the menu switches to those for that model and the error line says so. When the template takes `reasoning_effort`, the level goes into the template kwargs together with `enable_thinking: true`. When it does not (for example Qwen3), the level becomes a thinking budget (`reasoning_budget_tokens`: low 1,024, medium 4,096, high 16,384 tokens), unless **Think budget** is set in Settings. With an OpenAI-compatible API, the level is sent as `reasoning_effort` (low, medium, high). A level the current model does not offer is not sent; the tooltip says so.
- **Think budget** (sampling) and **Summary budget** limit reasoning tokens (`reasoning_budget_tokens`, recent llama-server builds).
- **Prompts per chat:** see [Prompts](#prompts).
- **Edit reply:** correct the one wrong step of an answer and let the model continue from there (llama-server continues a final assistant message), instead of regenerating everything.
- **Token confidence** (Display): needs requests without tools (Tool set _None_), because llama-server does not stream token probabilities together with tools. Words below 50% are shaded, and strongly below 20%. Clicking one lists the alternatives and their probabilities. Picking one keeps the answer up to that word and continues from the alternative, as a new branch.
- **Per-model statistics** (`data\model_stats.json`, shown in the context window): replies cut at max tokens, replies that ran out of context, the last 8 reply lengths (the reply room of auto compression), invalid and repaired tool arguments, unknown tool names, tools outside the set, repeated calls, calls recovered from the reply text, `edit_file` misses and whitespace-tolerant matches. The measured characters per token make the context estimates and the fitting accurate for each model.

### KV cache per chat

With **Keep KV cache per chat**, llamac saves the server's KV cache (slot 0) under the chat's id when you switch to another chat, and restores it when you come back. A long chat then does not have to be processed again. Measured with a 27B Qwen model: going back to a 7.3k-token chat took 0.6 s to restore and 3.6 s to answer, instead of about 10 s of prompt processing. This needs `llama-server --slot-save-path <folder>`, and requests are then pinned to slot 0. Only chats saved before are restored (their ids are listed in `data\kvslots.txt`).

The saved files are large: with that model 0.5-1 GB per chat, even for a short chat. llama-server has no API to delete them. When llama-server runs on the same PC, set **KV slot folder** to its `--slot-save-path`: a full path, or one relative to the folder of `llamac.exe` such as `llama-server\slot-save`. The **...** button opens a folder picker, and quotes from Explorer's "Copy as path" are removed. llamac then checks that a chat's file exists before restoring it, deletes the file together with the chat, and deletes the oldest files when they use more than **KV folder limit** (default 10 GB). Only files named `llamac-*.bin` are deleted.

Recent llama-server builds also keep a prompt cache in RAM across chats. While a chat is still in that cache it is reused even without this option. The saved files help when a chat has dropped out of it, and after a server restart.

## Build

Requirements: Visual Studio 2022 (MSVC) on x64 Windows; the VS 2019 Build Tools work too. No third-party libraries.

Open **x64 Native Tools Command Prompt for VS 2022** (or the 2019 Build Tools' x64 prompt) and run `build.bat` in the repository folder. It first compiles and runs the portable tests (`tests\*_tests.c`, built in `%TEMP%\llamac-tests`); a test that fails or does not compile stops the build before `dist\llamac.exe` is touched. `docs_tests` runs only when Python can generate its fixture files. `build.bat notests` builds without the tests.

Link libraries are pulled in through `#pragma comment`. `build.bat` compiles the app icon and the version details (`res\llamac.rc`) with `rc.exe` and embeds the application manifest (`/MANIFEST:EMBED`), which enables Common Controls v6. Without the manifest, tooltips, grey hint text and themed controls do not appear. If you build by hand, keep those steps:

```bat
rc /d LLAMAC_VER_NUM=5,9,4,0 /d LLAMAC_VER_STR=\"5.9.4\" /fo res\llamac.res res\llamac.rc
cl /O2 /W3 /utf-8 llamac.c res\llamac.res /link /MANIFEST:EMBED "/MANIFESTUAC:level='asInvoker' uiAccess='false'"
```

The icon is drawn by `res\make_icon.py` (Python standard library only). Change its colours or shapes and run `python res\make_icon.py` to write a new `res\llamac.ico`; `--preview <folder>` also writes PNG previews.

The version string is `LLAMAC_VERSION` at the top of `llamac.c`, in the form `L"1.2.3"`. `build.bat` reads it from there for the version details of the exe (Explorer: Properties > Details), so it is changed in one place only.

### Release build

The GitHub workflow `.github/workflows/build.yml` builds both programs from a clean checkout, runs all tests and offers the release zip as an artifact of the run. It runs on every push to `main`, on pull requests and by hand (**Actions > build > Run workflow**). Except for pull requests it also records the zip's provenance, which `gh attestation verify <zip> --repo merlinwarage/LlamaC` checks. It publishes nothing.

`.github/workflows/release.yml` prepares a release: it takes the zip the build workflow made from the current `main` commit, checks its provenance and makes a **draft** release with it and a list of the commits. It builds nothing itself. Nobody else sees a draft, and the updater doesn't offer it. To make a release:

1. Change `LLAMAC_VERSION` in `llamac.c`, commit and push. Wait until the build workflow has finished.
2. Start **Actions > release > Run workflow** on `main`. It stops if that version has a tag or a draft already.
3. Scan the draft's zip. Every build is a new file, so an earlier scan doesn't count:

    ```bat
    gh release download v1.2.3 -D release\1.2.3
    powershell -ExecutionPolicy Bypass -File tools\scan.ps1 release\1.2.3\llamac-v1.2.3_w32_64.zip
    ```

    It scans the zip and its programs with Microsoft Defender and removes nothing. If something is flagged, don't publish; report the program to Microsoft first.
4. Open the draft on the Releases page, edit the notes and click **Publish release**. This makes the tag on the commit that was built.

`tools\package.ps1` makes the same kind of zip from a local build (`build.bat` and `kanban\build.bat` first). The default settings in the zip are `tools\settings.v2.txt`.

### File tools fail with "Win32 error 5"

If write_file reports `Win32 error 5` and the diagnostic shows `integrity=0x1000`,
llamac is running at Low integrity, usually because the exe or its folder has a Low
mandatory label (some sandboxing tools leave one behind). Check with
`icacls llamac.exe` and look for `Mandatory Label\Low Mandatory Level`, then
relabel the folder from an elevated prompt:

    icacls "<project folder>" /setintegritylevel "(OI)(CI)M" /T /C

Then rebuild.

## Keyboard shortcuts

| Shortcut                      | Action                                                                                                          |
| ----------------------------- | --------------------------------------------------------------------------------------------------------------- |
| `Ctrl+Shift+N`                | New chat                                                                                                        |
| `Ctrl+Shift+D`                | Delete chat (the selected chats, when some are selected)                                                        |
| `Ctrl+click`, `Shift+click`   | In the chat list: select several chats (`Ctrl+A` all, `Esc` none)                                               |
| `Delete`                      | In the chat list: delete the selected chats, else the highlighted one                                           |
| `Ctrl+K`                      | Search chats                                                                                                    |
| `Ctrl+B`                      | Toggle sidebar                                                                                                  |
| `Enter` while the model works | Queue the message: added after the current tool round, else sent after the reply (Stop puts it back in the box) |
| `Up` in an empty input box    | Take the newest queued message back into the box                                                                |
| `Ctrl+V`                      | Paste text, a screenshot (attached as PNG) or files copied in Explorer                                          |
| `Shift+F10`                   | Menu for the selected chat in the list (right-click works too)                                                  |
| `Ctrl+Shift+Space` (default)  | Copilot mode: show / hide the floating panel (set under Settings)                                               |
| `Esc` in the copilot panel    | Hide the panel                                                                                                  |
| `Win+Alt+E` (default)         | Copilot mode: actions on the text selected in another program                                                   |
| `Ctrl+F` in Settings          | Search settings (`Enter`: first match, `Esc`: clear the search)                                                 |

## Project layout

The project is a unity build: `llamac.c` includes the modules in `src/` in dependency order, so everything compiles as one translation unit. **Order matters**: a function must be defined before it is used, otherwise MSVC assumes an `int` return type and reports redefinition errors.

```text
llamac.c            entry point, includes all modules
build.bat
res/
  llamac.ico        app icon (written by make_icon.py)
  llamac.rc         resource script: icons and version details
  make_icon.py      draws the icon (Python standard library only)
src/
  util.h            string builder, allocation helpers
  json.h            tiny JSON DOM parser
  provider.h        what differs between llama.cpp, OpenAI-compatible APIs, Ollama and Strata
  config.h          settings struct, field table, serialisation
  privacy.h         finds identifiers and secrets by pattern, masks and restores them (portable)
  prompts.h         texts llamac writes into the model's context (summary, system parts, loop, sub-agents)
  chat_tree.h       conversation tree, attachments
  regex.h           linear-time regex and glob matcher (grep, glob, find_symbol)
  textops.h         text helpers: edits, diff, log folding, BM25, symbol patterns
  inflate.h         DEFLATE decoder for ZIP and PDF streams
  docs.h            text from PDF, DOCX and XLSX
  kb.h              knowledge folder: chunking, trigram search, follow-up detection
  kb_vec.h          knowledge folder: embedding cache, similarity, merging with the word search (portable)
  tools_core.h      JSON dump, streamed tool_calls accumulator, UTF-8 sanitiser, tool-call repair and diagnostics
  request.h         request body and /apply-template builders
  chat_io.h         WebUI-compatible import/export
  win_base.h        Windows includes, control IDs, global state
  win_util.h        UTF-8/16, file I/O, base64
  privacy_ui.h      when the privacy check applies, the question before a send
  pdfocr.h          Windows PDF rendering and OCR, called from C
  theme.h           colours, DWM frame, owner-drawn controls
  richtext.h        RichEdit output primitives, scroll keeping, smooth follow (glide)
  highlight.h       syntax highlighter
  codeblocks.h      code blocks, Copy/Download links (the line under the block)
  chartview.h       ```chart blocks drawn as pictures (GDI, WIC PNG, ITextRange2::InsertImage), Copy data / Save image
  markdown.h        Markdown renderer
  toolview.h        tool call lines (label, live status animation) and the diff card of file changes
  render.h          thinking and tool-result blocks, streaming (word reveal, fade), render_all, render_switch
  storage.h         data directory, persistence
  conv_list.h       sidebar list and search, loop task groups, row drawing
  attachments.h     attachment loading, the + button's attachment menu
  http.h            WinHTTP helpers
  worker.h          streaming worker thread
  text_window.h     read-only text window
  actions.h         send, regenerate, edit, delete, branch
  tools.h           tool registry, approval request (AskCard, ak_wait), executor, runner thread
  memory.h          long-term memory store, tools, system-prompt digest
  mcp.h             MCP client core, mcp.json loading, built-in editor
  mcp_stdio.h       MCP over stdio (pipes, job object)
  mcp_http.h        MCP over Streamable HTTP (WinHTTP, SSE)
  tools_fs.h        sandboxed file tools, multi_edit, find_symbol, summarize_file
  tools_extra.h     system_info, update_plan, ask_user, screenshot
  research.h        agent tool: sub-agents (research, review, check) with their own context
  tools_dlg.h       Built-in tools dialog (shared check-list window)
  skills.h          Agent Skills: discovery, use_skill tool, Skills dialog, /name
  ocr_ui.h          OCR of scanned PDFs: hook into docs.h, waiting
  kb_ui.h           knowledge folder: indexing thread, text cache, passages attached on send
  presets.h         saved prompts, the prompt of each chat (P button), global values
  settings_ui.h     settings dialog, its search, and the prompt editor
  askview.h         the approval / question card above the input box (tool approvals, ask_user)
  queueview.h       the card of queued messages above the input box, what the Send button does (Send / Stop / Queue / Answer)
  copilot.h         copilot mode: tray icon, global hotkey, floating panel
  selact.h          actions on text selected in another program, paste back
  update.h          app update: check at start, download, swap llamac.exe, restart
  runner.h          the Llama-Runner button: start it, download and unpack it when missing
  conv_ui.h         chat list mouse and keys, selecting several chats, deleting, list menu
  planview.h        the plan card above the input box (latest update_plan checklist)
  evalrun.h         --run test mode for the task runner (developer builds only)
  main_window.h     window procedure, layout, context gauge, WinMain
  compact.h         chat compression (tool-result stubs, streaming summary)
  loop.h            LlamaC Loop, portable: handoff note, plan / files / commands from the tool log
  update_core.h     app update, portable: version compare, release JSON, SHA-256, zip checks; what goes where in Llama-Runner's zip
  md_doc.h          Markdown to HTML (clipboard) and .docx (portable)
  chart_core.h      charts, portable: ```chart JSON -> layout (ticks, labels, bars, lines, donut) as drawing ops
  loop_ui.h         LlamaC Loop: handoff trigger, new session, plan nudges
  ctxview.h         "What is in the context" window
  checkpoint.h      file checkpoints for rewinding a chat and undoing single files
  filesview.h       "Files changed in this chat" window and its button
  modelstats.h      per-model statistics and characters-per-token calibration
tests/
  textops_tests.c   whitespace-tolerant edit, log folding, diff (approval preview and the chat's diff card), BM25, compare_lines
  request_tests.c   request building: stubs, reminder, root folder note, fitting, logprobs, prefill, tool images, OpenAI-compatible mode
  docs_tests.c      inflate, PDF / DOCX / XLSX text (fixtures from make_doc_fixtures.py)
  skills_tests.c    SKILL.md front matter
  kb_tests.c        knowledge folder: folding, chunking, search, follow-ups (optional timing run over files)
  loop_tests.c      LlamaC Loop: what is carried over, plan, note round trip, copied ranges, chat file fields
  update_tests.c    app update: versions, release JSON, SHA-256, CRC-32, zip and program checks, Llama-Runner's zip paths
  chart_tests.c     charts: spec shapes and errors, ticks, number labels, layout inside the picture
  privacy_tests.c   what is recognised and what is not, masking and restoring, JSON bodies
  mddoc_tests.c     HTML and .docx output
  kbvec_tests.c     embedding replies, cache file, ranking and merging
  checkpoint_tests.c restoring files: changes by others, copies first, undo by file, moved files (Windows, real files)
  toolcall_tests.c  tool calls: JSON error position, argument repair, name suggestions, calls in text, repeated calls,
                    MCP servers on demand (which ones, tool query, arguments checked against the schema)
  eval/             fixed tasks run through the real app (run_eval.py, see "Measuring changes")
  make_doc_fixtures.py  writes the test documents (Python standard library only)
```

The portable modules (`util`, `json`, `config`, `chat_tree`, `regex`, `textops`, `inflate`, `docs`, `kb`, `tools_core`, `request`, `chat_io`, `loop`, `update_core`, `chart_core`, `privacy`, `md_doc`, `kb_vec`) use no Windows APIs. The tests build with `cl /nologo /W3 /utf-8 tests\textops_tests.c` (likewise `request_tests.c`, `docs_tests.c`, `skills_tests.c`, `kb_tests.c`, `loop_tests.c`, `update_tests.c`, `chart_tests.c`, `privacy_tests.c`, `mddoc_tests.c`, `kbvec_tests.c` and `toolcall_tests.c`) and need no Windows UI. `kb_tests.exe file...` also times a search over the given files. `docs_tests` needs `python tests\make_doc_fixtures.py <folder>` first. It also checks `<folder>\browser.pdf` if present, a page printed with `msedge --headless --print-to-pdf`.

For developers: building with `/DLLAMAC_TOOLTEST` adds `llamac.exe --tool <name> <args.json> <out.txt>`. It runs one built-in tool with the saved settings, without approval dialogs, and writes the result to a file. Release builds do not contain it.

### Measuring changes

The same build adds `llamac.exe --run <prompt.txt> <out.json> [seconds]`: with the window hidden, it sends the prompt in a new chat, waits until the task is finished (no reply streaming, no tool round, no compression a send waits for), writes what happened as JSON, and exits. That JSON lists the tool calls with their results, the requests, the prompt and cached tokens, the errors and the final answer. The whole normal path runs: request building, fitting, compression, LlamaC Loop and tool rounds. `ask_user` is answered "not available".

`tests\eval\run_eval.py` uses it to run fixed tasks against your server and check the results:

```bat
cl /nologo /O2 /W3 /utf-8 /DLLAMAC_TOOLTEST llamac.c res\llamac.res /Fe<folder>\llamac.exe /link /MANIFEST:EMBED
python tests\eval\run_eval.py --exe <folder>\llamac.exe --url http://127.0.0.1:8080 --label base
python tests\eval\run_eval.py --exe <folder>\llamac.exe --label ptc --set ptc=1 --repeat 3
python tests\eval\run_eval.py --exe <folder>\llamac.exe --label coding --prompt "Coding + Working Rules ON" --repeat 3
python tests\eval\run_eval.py --report %TEMP%\llamac-eval
```

Each run gets its own folder (under `%TEMP%\llamac-eval` unless `--out` is given): a copy of the exe, its own `data\` with settings written by the runner, and a copy of the task's files as the root folder. None of your own settings, chats or memory are used. A task is a folder in `tests\eval\tasks` holding `task.json` (the prompt, plus optional settings and a timeout), `files\` and `check.py`. `task.json` may also hold `"mcp"`: the run's own `mcp.json` servers, with `{python}`, `{evaldir}`, `{task}`, `{rundir}` and `{ws}` replaced in strings (task `mcp_shop` uses `tests\eval\mock_mcp.py`, a 36-tool shop server that logs its calls); the prompt is sent when the servers have started. Instead of `"prompt"`, `"prompts"` lists several user turns: each is sent in the same chat when the one before has finished, and `out.json` then has `turn_ms` (time per turn) and a `turn` number on every tool call (task `session_stockroom`: a 5-turn session on a 680-line Python project). Task `move_block` (moving a 32-line section into a new module, a few minutes) is the quick check after a change to the file tools. The checks run the program the model changed, then compare its output with the expected output. The report lists for each task: passed runs, time, requests, tool calls, tool errors, and how often each of the safeguards below was used (repaired arguments, unknown tool names, tools outside the set, repeated calls, calls recovered from text, `edit_file` misses), plus `agent` calls, the median largest prompt of a run (`peak`, tokens: how much context the work needed; `out.json` also has `peak_prompt` and `turn_peak`, the largest prompt of each turn) and the share of prompt tokens taken from the server's cache. Task `test_status` (run 46 unit tests, name the 4 failures and their 3 causes, change nothing) has long command output: it shows whether delegating to a `check` sub-agent keeps the context smaller. Run each configuration several times (`--repeat 3` or more): a single run of a sampled model says little, and a difference of one or two passes is noise. One run at a time per `--out` folder: a second one stops with a message (`eval.lock` in that folder; delete it only when no run is going).

**Caution:** the tasks let the model run commands without asking (auto-approve, as in the settings the runner writes), and the checks run the code the model wrote. Both run under your Windows account, without a sandbox, in the run folder. Use the runner only with your own server and these tasks.

## How it talks to the server

| Endpoint                                | Purpose                                                                                                                           |
| --------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------- |
| `POST /v1/chat/completions`             | Streaming chat (`stream: true`, `timings_per_token: true`, `return_progress: true`), the compression summary and `summarize_file` |
| `GET /v1/models`                        | The model list                                                                                                                    |
| `GET /props`                            | Server default sampling values, context size, vision support and slot count                                                       |
| `POST /apply-template`                  | Renders the chat template without running inference                                                                               |
| `POST /tokenize`                        | Token counts in the context window                                                                                                |
| `POST /slots/0?action=save` / `restore` | KV cache per chat (optional, needs `--slot-save-path`)                                                                            |
| `POST /v1/embeddings`                   | Search by meaning in the knowledge folder (optional; may be another server, any provider)                                         |

Only parameters you set in the client are included in the request. When tools are enabled, the request also carries the `tools` array, and tool results are sent back as `tool` messages.

With **Provider** set to **OpenAI-compatible API**, the URL is the API base including its version path, and only two endpoints are used:

| Endpoint                      | Purpose                                                                                                                  |
| ----------------------------- | ------------------------------------------------------------------------------------------------------------------------ |
| `POST <URL>/chat/completions` | Streaming chat (`stream: true`, `stream_options: {"include_usage": true}`), the compression summary and `summarize_file` |
| `GET <URL>/models`            | The model list (optional: a model typed in Settings is used when it fails)                                               |

**Ollama** (Provider **Ollama**, checked with 0.40.6): the URL is the server address (`http://127.0.0.1:11434`; a `/v1` typed at the end is removed), no key. Requests go to `/v1/chat/completions` and `/v1/models` with the OpenAI-style fields, plus `max_tokens` (Ollama ignores `max_completion_tokens`). The context size comes from `/api/ps` (the size the running model was loaded with), else from `num_ctx` in the model's parameters (`/api/show`, which also tells whether it understands images). When neither is known, a send first loads the model (`/api/generate` with no prompt) and reads `/api/ps` again; picking another model in the list asks again. Like llama.cpp, the server is checked before a send when the last check is older than 15 seconds. Stats take the totals and the cached part from the `usage` chunk (Ollama's `timings.prompt_n` is the whole prompt) and the speeds from `timings`.

**Strata** (Provider **Strata**, settings `provider=3`, `sturl`; written against the server source of 0.2.44): Strata is its own engine, not a llama.cpp build, but its server speaks most of llama-server's dialect. The URL is the server address (a `/v1` typed at the end is removed). Used as with llama.cpp: `/props` (context size, slot count, sampling defaults, chat template), `/tokenize`, `return_progress`, `chat_template_kwargs`, `reasoning_budget_tokens`, reasoning replay, and saving / restoring slot 0 (needs Strata's `--slot-save-path`; not available with parallel requests). Different: `timings_per_token` is not sent, since Strata sends `timings` and `usage` once, in the last chunk, so the status line shows an estimate from the streamed characters until then; the Think levels go as the top-level `reasoning_effort` (low / medium / high; Strata maps them to the model's own); no `id_slot`; a reply that starts with a given text sends `continue_final_message`; the Template window shows the chat template only (there is no `/apply-template`). Not sent: DRY, `reasoning_format`, `parallel_tool_calls`, and logprobs, which most Strata engines refuse with an error. Strata removes the tools from the prompt when a request says `tool_choice: none`, so the in-chat compression summary reads the prompt again. When a server under the llama.cpp provider names Strata as the owner of its model, the status line suggests switching.

**Silent drops.** Ollama, and possibly other servers, fit a long chat into the context by leaving out older messages without an error. LlamaC compares what the server reports with what it sent: when the request grew by at least 300 tokens but the reported prompt grew by less than 40% of that, or (after 3 calibrated replies) the server read less than 75% of the expected tokens, the status line says so, that reply does not calibrate the characters per token, the reported size plus the reply is learned as the model's context size (`ctxlim`, only ever lowered by this), and the chat is compressed.

Token counts come from the `usage` chunk at the end of the stream, instead of llama-server's per-token timings. Speed is the generated tokens divided by the time since the first streamed token. While the reply streams, and at the end when an API sends no `usage` chunk, the status line shows an estimate marked with `~`: streamed characters divided by the calibrated characters per token, updated about once a second. The estimate is shown only; compression and calibration use reported counts alone. The gauge measures against the context size described under [Context compression](#context-compression).

## Security notes

- Tool calls are executed with your Windows account's permissions. Keep approval prompts on for write tools and for MCP servers you do not fully trust.
- MCP servers are programs you start. Only add servers you trust.
- The shipped `mcp.json` lists `exa` (web search: `npx -y mcp-remote https://mcp.exa.ai/mcp`) and `kanban`. Both are switched off in the shipped settings (`mcpoff=|exa|kanban|`). Up to 5.9.5 `exa` was on, and an update keeps the setting.
- `Auto-approve ALL tool calls` skips every prompt, including writes, deletes and shell commands. Combined with the shell tool, the model can run any command without asking.
- A project's AGENTS.md comes with the repository and goes into the system prompt when that folder is the root folder. Read it first, or switch **Load AGENTS.md** off, for repositories you do not trust.
- Skills are instructions written by someone else. A project's `.agents\skills` comes with the repository, so read a skill before you tick it. Skills are never offered to the model unless you tick them or type `/name`.
- Links in model output are only opened when you click them, and only `http`, `https` and `mailto` links.
- `screenshot` is off by default and asks before every capture, even with auto-approve. The image is kept in the chat file.
- The **Verify command** runs without asking after file changes, because you typed it yourself. Choose it with care.
- With a **KV slot folder** set, llamac deletes files in that folder, but only ones named `llamac-*.bin`.
- File checkpoints (`data\checkpoints\`) keep earlier versions of changed files. So do the copies made before a restore. Delete a chat to remove both.
- With a **knowledge folder**, passages of its documents are sent to the server with your messages and saved in the chat files, and their extracted text is cached in `data\kb\`. Choose a folder whose contents may go to that server. With **Search by meaning too**, the whole folder's text goes to the embeddings server.
- **Check before sending** is pattern matching. It reduces accidents; it does not make a server on the internet safe for personal or confidential data.
- **Actions on selected text** read the selection of another program only when you press the hotkey.
- The update check contacts `api.github.com` at every start unless **Check for updates at start** is off. An update is checked against the SHA-256 that GitHub lists for the file, over HTTPS; the exe is not code-signed, so this trusts GitHub and the repository owner. The same holds for the **Llama-Runner** button, which downloads a program and starts it.
- With **Provider** set to a cloud API, everything in a chat leaves your computer: messages, attachments, knowledge passages, file contents read by tools, tool results and screenshots. The API key is stored encrypted with Windows DPAPI for your account, but it is shown in plain text in the Settings dialog.

## Limitations

- Windows only (Win32, WinHTTP, RichEdit, DWM).
- Tools need a model with tool-calling support and `llama-server --jinja`.
- MCP support covers tools only (no resources, prompts or sampling), and server-initiated requests other than `ping` are declined.
- PDF, DOCX and XLSX are read as text only (scanned PDFs through OCR, at most 50 pages): no images, no layout beyond lines, paragraphs, table cells and rows. Encrypted PDFs and the old `.doc` / `.xls` formats are not supported.
- Token confidence works only in requests without tools (a llama-server restriction).
- Attachments are limited to 100 MB per file and 16 per message (the 17th is not added; the status line says so). Text attachments are read as UTF-8; a UTF-16 file (with BOM) or a file that is not valid UTF-8 is converted (the latter from the Windows code page), a file with NUL bytes is treated as binary. A chat file (attachments are stored in it as base64) is loaded up to 1 GB (`CHAT_MAX_BYTES`, storage.h); a larger one is still saved, with a status warning, but not loaded. Chat files that cannot be loaded (too large, damaged JSON) are listed in a warning at start-up and left unchanged.
- Markdown rendering is a lightweight subset, not a full CommonMark implementation. Code fences follow CommonMark: backticks or tildes, closed only by the same character at least as often, with nothing after it. Their indentation is not checked.
- Without **Search by meaning too** the knowledge folder matches words, not meaning. It recognises a follow-up only by words such as _it_ or _that_; a follow-up without one ("Part-timers?") is searched on its own.
- OpenAI-compatible APIs get only the standard Chat Completions fields; llama-server features (token shading, KV cache per chat, Template viewer, Think off, extra samplers) are off there. Anthropic's native Messages API is not supported, only its OpenAI-compatible endpoint, which does not return Claude's thinking.
