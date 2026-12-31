# LlamaC

**A small, fast Windows chat app for local AI models, written in pure C.**

LlamaC is one portable `.exe`: no installer, no runtime, no built-in browser, and about 4 MB of memory. It is made for [llama.cpp](https://github.com/ggml-org/llama.cpp)'s `llama-server`, and it also works with Ollama, Strata and OpenAI-compatible cloud APIs such as OpenAI, Gemini and Claude.

![Language: C](https://img.shields.io/badge/language-C-blue)
![Platform: Windows 10/11](https://img.shields.io/badge/platform-Windows%2010%2F11-0078D6)
![Dependencies: none](https://img.shields.io/badge/dependencies-none-brightgreen)

<p align="center">
  <img src="docs/kanban.png" alt="LlamaC chat window" width="98%"> 
  <img src="docs/settings.png" alt="LlamaC settings" width="49%"> <img src="docs/tools.png" alt="LlamaC tools list" width="49%"> <img src="docs/bar.png" alt="LlamaC skills list" width="49%"> <img src="docs/line.png" alt="LlamaC skills list" width="49%">
</p>
<p align="center">
  <img src="docs/comparison.png" alt="Comparsion" width="100%">
</p>

## Contents

- [LlamaC](#llamac)
    - [Contents](#contents)
    - [What it can do](#what-it-can-do)
        - [Chat](#chat)
        - [Agent work](#agent-work)
        - [Memory and knowledge](#memory-and-knowledge)
        - [Made for small local models](#made-for-small-local-models)
        - [Everyday use](#everyday-use)
    - [Quick start](#quick-start)
    - [Using Ollama](#using-ollama)
    - [Using Strata](#using-strata)
    - [Using a cloud API](#using-a-cloud-api)
    - [Tools: letting the model work with files](#tools-letting-the-model-work-with-files)
    - [Skills, guides and AGENTS.md](#skills-guides-and-agentsmd)
    - [MCP servers](#mcp-servers)
    - [Memory and your documents](#memory-and-your-documents)
    - [Long chats and long tasks](#long-chats-and-long-tasks)
    - [Tips for small models](#tips-for-small-models)
    - [Copilot mode](#copilot-mode)
    - [Settings](#settings)
    - [Updates](#updates)
    - [Keyboard shortcuts](#keyboard-shortcuts)
    - [Privacy and safety](#privacy-and-safety)
    - [Code signing policy](#code-signing-policy)
    - [Troubleshooting](#troubleshooting)
    - [Limitations](#limitations)
    - [Building from source](#building-from-source)
    - [Contributing](#contributing)
    - [License](#license)

## What it can do

### Chat

- Answers stream in smoothly, and reasoning models show their thinking in a block you can fold.
- Regenerate or edit any message, then flip between the versions (`‹ 1 / 2 ›`).
- Correct the model's answer and let it continue from your text.
- Keep writing while the model works. As soon as you type, the button changes from **Stop** to **Queue**, and a separate red Stop button appears next to it. Queued messages wait in a card at the bottom of the chat, where you can edit or remove them. They go out one at a time: after the model's current step, or when its reply is complete. **Stop** puts them back into the input box.
- Attach images, audio, text files, PDF, Word and Excel documents by drag and drop, by pasting, or with the **+** button.
- Code blocks are syntax-highlighted, with **Copy** and **Download** links under them.
- When an answer compares numbers, shows a trend or splits a whole into parts, the model can draw a **bar, line or pie chart** right in the reply, in light or dark to match the theme. Under each chart, **Copy data** and **Save image** (PNG). You can also ask for one: "show this as a chart". Turn it off in Settings (Display, **Charts in replies**).
- Search your chats. Accents and upper or lower case don't matter (`arajanlat` finds `Árajánlat`), and clicking a chat in the results jumps to the match.
- Paste an answer into Word or Outlook with **Copy**: headings, lists and tables stay. You can also save an answer or a whole chat as a Word (`.docx`) or Markdown file (cog menu at the top right).
- Import and export chats in the llama.cpp WebUI format (same menu).
- Optionally shade the words the model was unsure about, and continue from one of its alternatives.

### Agent work

- The model can read, search, edit and create files in a folder you choose, and run commands. Every change asks you first, unless you allow it.
- Files are backed up before each change. **Files changed in this chat** lists them all, shows what changed in each one, and undoes a single file or everything.
- MCP servers, Agent Skills, guides and AGENTS.md are supported.
- Helper agents work on their own and hand back a short report: they research a question, review a change, or run the build and tests. Their line in the chat shows what they are doing. You can start one yourself (type `/` and pick **agent**): `/agent review the change in src/app.c`, `/agent check run npm test`, or `/agent research` followed by a question.
- **Self-check answers** (Settings > Tools & memory, off by default): after each answer, a helper agent checks it for real errors. When it finds none, the answer stands and the status line says "Self-check: no problems found". When it finds a problem, the model corrects its answer or keeps it ("Checked: no changes."); a corrected answer replaces the first one, which stays in the chat as a folded draft you can open. When the model changed files for your message, the helper reviews those changes instead, and the model fixes the problems it confirms before it answers again. It makes each answer slower (the helper's requests, and one more for a correction) and needs tools on, with a tool set other than None.
- You see the work as it happens: each tool call is one short line ("Read src/app.c", "Run npm test") with a spinner and a timer while it runs, then a check mark or a cross. Every file change shows as a colored diff, and the model's task plan stays pinned above the input box.
- **LlamaC Loop** carries tasks that are far bigger than the model's context window.

### Memory and knowledge

- Long-term memory keeps facts about you across chats.
- Point LlamaC at a folder of documents, and passages that match your message are attached to it. This works with any model and needs no extra setup. With an embedding model it can also search by meaning.
- Scanned PDFs are read with the text recognition built into Windows, on your PC.

### Made for small local models

- Long chats are kept inside the context window automatically, and a gauge shows how full it is.
- Tool sets give the model only the tools a task needs.
- When the model makes a tool call that cannot be run, it is told exactly what went wrong, so it can fix it.

### Everyday use

- **Copilot mode:** a hotkey opens a small chat panel over any program.
- **Actions on selected text:** select text in any program, press a hotkey, and translate, correct, summarize or answer it.
- **Check before sending:** when a message holds something like a TAJ number, an e-mail address or a password and goes to a server on the internet, LlamaC asks first and can mask it.
- Dark and light themes, searchable settings, and saved prompts you pick per chat (for example Coding, Code review, Translator).
- Portable: your chats and settings are stored next to the exe.
- Usage at a glance: the open chat's row in the chat list shows how long the model has worked on it and the tokens sent and generated (a LlamaC Loop task: all its sessions together); the time counts up while a reply runs. Hover another chat to see when it was created, its last message, its work time, tokens and the first model used. Chats made with earlier versions have no counts.
- When a task of 15 seconds or more ends while you work in another program, the taskbar button flashes. In Copilot mode with the window closed, a Windows notification appears instead (without any chat text).
- It tells you when a new version is out and can update itself.
- If `kanban.exe` is in the same folder as `llamac.exe`, a button with the Kanban icon, next to the refresh button at the top, opens the task board.
- The Llama-Runner button at the top starts [Llama-Runner](https://github.com/merlinwarage/Llama-Runner), the companion app that runs `llama-server` for you. If it is not in the same folder as `llamac.exe`, the button first downloads the latest version from GitHub and unpacks it there. Files you already have, such as `README.md` or an earlier Llama-Runner configuration, are kept; Llama-Runner's version is then saved next to them, for example as `README-LRUNNER.md`, or in a `docs-LRUNNER` folder.

## Quick start

1. Download the latest release from the [Releases page](https://github.com/merlinwarage/LlamaC/releases) and unpack it into any folder. What LlamaC sends, and to whom, is in the [privacy policy](https://github.com/merlinwarage/LlamaC/blob/main/PRIVACY.md). Or use LlamaC companion app: [LLama-Runner](https://github.com/merlinwarage/Llama-Runner)
2. Start `llama-server`. Add `--jinja` so the model can use tools:
    ```bat
    llama-server -m model.gguf --port 8080 --jinja
    ```
3. Run `llamac.exe`, open **Settings** (the cog at the top right), and enter the server address, for example `http://127.0.0.1:8080`.
4. Pick the model in the list at the top of the window, and start chatting.

## Using Ollama

In **Settings > Connection**, set **Provider** to **Ollama** and **Server URL** to Ollama's address (`http://127.0.0.1:11434` by default; no API key). LlamaC lists the models Ollama has, and asks Ollama for each model's context size. If the model isn't loaded yet and has no size set, the first message waits while Ollama loads it. The features that need llama.cpp are off, as with a cloud API.

## Using Strata

In **Settings > Connection**, set **Provider** to **Strata** and **Server URL** to the address and port you started Strata with, for example `http://127.0.0.1:8080`. LlamaC reads the model and its context size from the server. Almost everything works as with llama.cpp, including turning thinking off. DRY, Reasoning format, Parallel tool calls and token shading are off, and Settings greys them out.

While a reply runs, the status line shows an estimated speed (marked `~`), because Strata reports its exact numbers only at the end of the reply. Then the exact figures replace the estimate.

If you used Strata with the **llama.cpp** provider before, switch to **Strata** and enter the same address.

## Using a cloud API

In **Settings > Connection**, set **Provider** to **OpenAI-compatible API**. Then enter the provider's address and your API key:

| Provider                          | Server URL                                                |
| --------------------------------- | --------------------------------------------------------- |
| OpenAI                            | `https://api.openai.com/v1`                               |
| Google Gemini                     | `https://generativelanguage.googleapis.com/v1beta/openai` |
| Anthropic Claude                  | `https://api.anthropic.com/v1`                            |
| OpenRouter                        | `https://openrouter.ai/api/v1`                            |
| vLLM, LM Studio and other servers | the server's address ending in `/v1`                      |

- **Your llama.cpp, Ollama and Strata addresses are kept.** Switch **Provider** back to return to them.
- **API keys are saved per address**, encrypted for your Windows account. A key is only ever sent to the address you entered it for. If the address starts with `http://` (or has no `http`/`https` at all) and isn't on this PC or your local network, Settings warns you before saving, because the key would travel unencrypted. Use `https://`.
- **Pick the model** in the list at the top of the window. LlamaC never switches a paid API to another model by itself.
- **Long chats are compressed at about 400k tokens.** Cloud APIs don't report their context size, so LlamaC assumes a large one. If a model's limit is smaller, the first message that doesn't fit is compressed and sent again by itself, and LlamaC remembers that model's size. To compress earlier, or to save costs, set **Context limit** (Settings > Context & compression).
- **If the server silently leaves out older messages** (some do, instead of reporting an error), LlamaC notices, says so in the status line, remembers a smaller size for that model and compresses the chat from then on.
- **Some features need llama.cpp** and are off with a cloud API or Ollama: token shading, the KV cache per chat, the template viewer, turning thinking off, and the extra sampling settings (Top K, Min P, Repeat penalty, DRY, Thinking budget). Settings greys these out for the provider you pick.
- **Claude:** leave **Temperature** and **Top P** empty, since current Claude models reject most values. Claude's thinking is not shown through this connection.
- **A parameter error from the provider:** clear that sampling field. Providers differ in what each model accepts.

> **Your data goes to the provider.** With a cloud API, everything in the chat is sent to that company: your messages and attachments, document passages, the contents of files the tools read, and screenshots. Use a cloud API only for content you are allowed to share with it.

**Check before sending** (on by default). Before a message goes to a server on the internet, or to one of Ollama's cloud models, LlamaC looks for TAJ and tax ID numbers, ID card numbers, bank account numbers (IBAN), payment cards, e-mail addresses, phone numbers, private keys, API keys and passwords. If it finds any, you choose:

- **Mask and send:** the server gets placeholders such as `[PRIVATE_EMAIL_1]`. Your chat keeps the real values, and they are put back into the reply.
- **Send unchanged**, or **Cancel**: the message stays in the input box.

Your choice for a value lasts until LlamaC closes. Values that arrive later, for example from a file a tool reads, are masked without asking. **This is an aid, not a guarantee.** It recognises patterns only: names, addresses and health details are not found, images and audio are not checked, and neither is what MCP servers or commands send. Turn it off with **Check data sent to internet servers** in Settings > Connection.

More: [OpenAI-compatible APIs in the reference](docs/reference.md#openai-compatible-apis-openai-gemini-claude).

## Tools: letting the model work with files

With tools on, the model decides by itself when to read a file, search, make a change or run a command. You stay in control:

- **Reading tools** run without asking.
- **Changing tools** (write, edit, move, delete) and **commands** ask first. A card above the input box shows the command or a colored preview of the change: **Allow once** (`Alt+Y`), **Always allow** this tool until LlamaC restarts (`Alt+A`), or **Deny** (`Alt+N` or `Esc`). **Stop** also denies.
- **Questions from the model** (`ask_user`) appear in the same place. Click an answer (or press `Alt+1`...), or type your own in the input box and press `Enter`. `Esc` closes the question without an answer.
- **Screenshots** always ask, even with auto-approve.

**To set it up:**

1. Turn on **Enable tools** (Settings > Tools & memory). Your server must run with `--jinja`, and the model must support tool calling.
2. Choose the **root folder** with the folder button left of the model list, at the top of the window. The file tools can only reach files inside it. The same button opens the folder in Explorer, or removes it (no file tools). If you switch folders in the middle of a chat, LlamaC tells the model with your next message, so it reads files again instead of trusting what it read in the old folder.
3. In Settings, turn on **Write tools** if the model may change files, and **Shell commands** if it may run commands. Commands are not sandboxed: they can do anything your Windows account can.

**Tool sets** decide which tools the model gets. Fewer tools means a shorter prompt and fewer wrong choices, which matters most for small models. Switch them with the **Tools** button in the input box.

| Set      | For                                                                              |
| -------- | -------------------------------------------------------------------------------- |
| All      | everything available                                                             |
| General  | everyday work: reading, searching and writing documents, helper agents, memory   |
| Coding   | finding, reading and editing code, running commands, planning, helper agents     |
| Research | reading and searching files and documents, helper agents. Nothing can be changed |
| Writing  | reading and writing documents, without commands                                  |
| Chat     | date, memory, guides and MCP servers                                             |
| None     | no tools                                                                         |

**Choose tools...** in the same menu switches single tools off and shows what each one costs per message. A tool outside the current set, or switched off, is refused even if the model asks for it.

**Seeing what the model does:**

- **Tool calls** appear as short lines such as **Read** `calc.py` · lines 1-400 or **Run** `npm test`. While a call runs it shows a spinner and a timer; then it shows ✓ (done), ✗ (error) or ⊘ (you denied it), and how long it took.
- **File changes** appear as a diff: the file name with the number of added and removed lines, then the changed lines in red and green with line numbers. The words that changed inside a line are highlighted more strongly. A long diff shows its first 40 lines; click **Show N more lines** for the rest. Diffs stay visible when **Show reasoning blocks** is off, and they are saved with the chat. The model never sees them, so they cost no context.
- **The plan:** when the model keeps a checklist (`update_plan`), it is pinned above the input box with a progress bar. The step in progress is highlighted, and finished steps are checked off. Click the header to fold the card, or **x** to hide it until the plan changes. A finished plan from an earlier task goes away by itself.

**Useful extras:**

- **Files changed in this chat:** once the model has changed a file, a button such as **3 files changed** appears next to the context gauge at the bottom right (also in the cog menu). It opens a list of the files, each with one diff from before the chat to now, however many edits it took.
    - **Undo this file...** puts one file back to how it was before this chat, **Undo all...** does it for every file. A file the model created is deleted. If a file was moved, both places are undone together.
    - You are asked first, files you changed yourself are marked, and the current versions are copied before anything is replaced. Your next message tells the model what you undid. Undo waits until the model has finished working.
    - Not listed: what commands and MCP tools changed, moved folders, and files over 20 MB.
    - A LlamaC Loop task has one list for all its sessions, whichever session you have open. Undo takes a file back to how it was before the task.
- **Going back:** before a file is changed, its old version is saved. When you go back to an earlier message with **Edit last**, LlamaC lists the files and offers to restore them. Files that you or another program changed after the model are marked, and the current versions are copied first, so nothing is lost. The copies are in the data folder, under `checkpoints`, until you delete the chat.
- **Verify command:** for example `build.bat` or `npm test`. It runs after each change, and the model sees the result, including build errors.
- **Working rules** (on by default) give the model short instructions for careful file work: read first, check changes, keep a plan, report at the end.
- **Documents:** PDF, Word and Excel files are read as text, with no other software needed. Scanned PDFs are read with [text recognition](#memory-and-your-documents).

The full list of tools and how each one behaves: [Tools in the reference](docs/reference.md#tools-file-access-and-mcp).

## Skills, guides and AGENTS.md

These let you give the model longer instructions without putting them all in the system prompt.

- **Skills** use the Agent Skills folder format (a folder with a `SKILL.md`). LlamaC finds them in `<root folder>\.agents\skills` and in `%USERPROFILE%\.agents\skills`. Tick the ones the model may use in the **Skills** list, or type `/name` at the start of a message to use one once. Skills are off until you tick them.
- **Guides** are Markdown files in `data\guides\`. The first line of each file is its description. The model sees only the list, and reads a guide when it needs it.
- **AGENTS.md** in your root folder (the project's rules) and in `%USERPROFILE%\.agents` (your own rules) is added to the system prompt when it exists. Switch it off in Settings for projects you don't trust.

## MCP servers

MCP servers give the model more tools, for example for databases, browsers or web services. Open **Settings > Tools & memory > MCP servers > Edit servers...** and add them in the usual `mcp.json` format:

```json
{
    "mcpServers": {
        "files": {
            "command": "npx",
            "args": [
                "-y",
                "@modelcontextprotocol/server-filesystem",
                "C:\\MCP"
            ],
            "autoApprove": ["read_file"]
        },
        "remote": {
            "url": "http://127.0.0.1:3000/mcp",
            "headers": { "Authorization": "Bearer TOKEN" }
        }
    }
}
```

| Key           | Meaning                                                      |
| ------------- | ------------------------------------------------------------ |
| `command`     | the program that runs a local server, with `args` and `env`  |
| `cwd`         | the folder it starts in (default: your root folder, if set)  |
| `url`         | the address of an HTTP server, with optional `headers`       |
| `autoApprove` | `true`, or a list of tool names that run without asking      |
| `timeout`     | seconds per request (default 60)                             |
| `disabled`    | `true` to skip the server                                    |
| `onDemand`    | `true` or `false`: always or never load it on demand (below) |

**Large servers are loaded on demand.** A server with many or long tool descriptions (a browser server, for example) would take thousands of tokens of every request. With **Settings > Tools & memory > Load large MCP servers on demand** on (the default), the model sees only the server's name and its tool names, and asks for the full description of the tools it actually needs. This keeps the context free for your work; the price is one extra step the first time the server is used in a chat. Small servers are always sent in full.

The **MCP** button in the input box starts and stops single servers, and shows their tool count or the error if one failed to start. Only add servers you trust: they are programs that run on your computer.

Two servers are already in the list, both switched off in a new installation:

- **exa** gives the model web search. It needs [Node.js](https://nodejs.org). While it is on, LlamaC downloads its helper program from npm and connects to Exa, an outside company, at every start. Exa receives the search text the model writes.
- **kanban** lets the model work with the board of the Kanban app that comes with LlamaC. It runs only on your computer.

Up to version 5.9.5, **exa** was switched on by default, and updating keeps your setting. If you don't want it, switch it off with the **MCP** button.

## Memory and your documents

**Long-term memory** (Settings > Tools & memory): the model can save facts about you, such as your name, your projects or how you like answers. The most relevant ones are given to it in every chat. They are stored in `data\memory.json`, which you can read and edit.

**Knowledge folder** (Settings > Knowledge folder): choose a folder of documents (PDF, Word, Excel, text). When you send a message, LlamaC searches the folder and attaches the best matching passages to it, shown as `knowledge: file, line` under your message. Click that line to read the passage, open the document, or show it in Explorer. A short follow-up such as "and what if that fails?" is searched together with your previous message.

- It indexes in the background and re-reads only files that changed.
- On its own it matches words: "vacation" doesn't find a document that only says "annual leave". Search by meaning (below) does.
- It works with any model, also one without tool support.

**Search by meaning** (optional, off by default) also finds passages that say the same thing in other words or in another language. Turn on **Search by meaning too** in Settings > Knowledge folder, and give it an embedding model:

- **llama.cpp:** start a second `llama-server` with an embedding model and `--embeddings`, and enter its address as **Embeddings server**.
- **Ollama:** pull an embedding model (for example `ollama pull bge-m3`) and enter its name as **Embedding model**.
- **Cloud API:** enter a model such as `text-embedding-3-small`. If your provider has no embedding models (Anthropic has none), enter another server as **Embeddings server**.

Every passage of the folder is sent to the embeddings server. If that server is on the internet, your documents leave your network: LlamaC asks you to confirm this in Settings. The status line shows the best similarity of each search; raise **Least similarity** if unrelated passages appear, lower it if expected ones are missing.

**Scanned PDFs** (pages that are pictures) are read with the text recognition built into Windows, for attachments, the file tools and the knowledge folder. It runs on your PC and reads at most the first 50 pages. Check names and numbers against the original, because recognition makes mistakes. Set **OCR language** in Settings > Scanned documents (for example `hu`); Windows must have that language with optical character recognition installed, otherwise your Windows languages are used and the text says so. A PDF that mixes text pages and scanned pages is read as text only.

## Long chats and long tasks

**The context gauge** right of the status bar shows how full the model's context is. Click it to see what takes the space, and to shorten or compress the chat by hand.

**Auto-compress** (on by default) keeps a long chat inside the context window:

1. First, old tool results are replaced by a one-line note. This is instant, and in agent work it is often enough.
2. If that isn't enough, the model summarizes the older part of the chat. The original messages stay available as a branch.

LlamaC keeps room free for the model's reply. It learns how much from the model's recent replies, thinking included, and remembers it for each model. If a reply still runs out of context, the status line says so (not "Max tokens"), and LlamaC keeps more room from then on.

**LlamaC Loop** (Settings > LlamaC Loop, off by default) is for agent tasks much bigger than the context window, such as reworking hundreds of files with a model that has 32k of context. When the context gets full, the model writes handoff notes, and the work continues in a fresh chat. Your messages, the model's checklist, the list of files it touched and its recent commands are carried over word for word. The sessions of one task appear as one group in the chat list. **Max sessions** limits how many it may use, and **Stop** ends it at any time.

**Keep KV cache per chat** (Settings, llama-server only): when you switch back to a long chat, the server restores it from disk instead of reading the whole chat again. It needs `llama-server --slot-save-path <folder>`, and the files are large (0.5-1 GB per chat with a 27B model). Set **KV slot folder** so LlamaC can delete old ones.

How all of this works in detail: [Context compression](docs/reference.md#context-compression) and [LlamaC Loop](docs/reference.md#llamac-loop-long-tasks-in-fresh-sessions) in the reference.

## Tips for small models

Models of 9B-35B lose track in long contexts, pick wrong tools when they have many, and get whitespace wrong when editing. These help:

- **Use the smallest tool set that fits the task:** Coding, Research, Writing, or Chat.
- **Let the `agent` tool do the long parts:** it researches, reviews a change or runs the tests in its own context and hands back only a short report, so your chat stays small. With llama.cpp it works with one slot: llama-server keeps your chat in its RAM prompt cache while the helper runs (`--cache-ram`, on by default with 8 GB). If the line under the chat says "sub-agent replaced the cache", the chat did not fit in that cache: start llama-server with a larger `--cache-ram`.
- **Use the Think button** to turn thinking off or choose an effort level. Low effort is often enough and much faster.
- **Add a reminder** (Settings): a line such as "Answer in Hungarian. Keep it short." is added to every message you send, so the model doesn't forget it. **Global reminder** applies to every chat; a saved prompt can have its own **Reminder**, which replaces the global one in chats that use that prompt.
- **Use guides** for long rules instead of a long system prompt.
- **Set the sampling values the model's makers recommend** in Settings (Sampling).
- **Pick a prompt per chat** with the **P** button: a coding chat and a translation chat can each keep their own prompt and tool set.
- **Edit a wrong step** of an answer and let the model continue, instead of regenerating everything.

## Copilot mode

Turn on **Copilot mode** (Settings > Copilot) to keep LlamaC in the tray and ask it something from any program.

- Press the hotkey (default `Ctrl+Shift+Space`) or click the tray icon to open a small floating panel with the full input box.
- The panel shows the latest exchange. **New** starts over, **Copy** copies the answer, **Open app** shows the main window, and `Esc` hides the panel.
- Drag it by its header, and resize it at its left or right edge. It remembers where you left it.
- Closing the main window keeps LlamaC in the tray. To quit, right-click the tray icon and choose **Exit**.

**Actions on selected text.** With Copilot mode on, select text in any program and press `Win+Alt+E`. Choose **Fix spelling and grammar**, **Translate...**, **Summarize**, **Explain**, **Make it formal**, **Draft a reply**, one of your saved prompts, or **Ask about it...** to type your own question.

- **Translate...** asks which language you want: type it in the panel (for example `German`) and the translation follows.
- The answer appears in the panel. **Paste back** puts it in place of the selection. In a terminal window it only goes to the clipboard, so you paste it yourself.
- LlamaC copies the selection through the clipboard and then puts your clipboard back. Windows clipboard history, if it is on, still keeps a copy. **Paste back** leaves the answer on the clipboard.
- It does not work with programs that run as administrator.
- The ready-made actions use no tools, saved prompt, saved memories, reminder or knowledge folder. When the answer is there, the chat is an ordinary one: your next message uses your prompt and tools again. With **Translate...** that is after the translation.
- Change the hotkey in Settings > Copilot, or empty it to turn this off.

## Settings

Settings is one scrolling page. The list on the left jumps to a section, and the search box (`Ctrl+F`) filters the page as you type. Hover any setting to see a full explanation of what it does.

- **Sampling fields left empty use the server's own values.** The grey hint in each box shows that value.
- **Prompts:** Settings is where you write and edit saved prompts: pick one by name (or type a new name), change its text, its tool set or its reminder, and press **Save** (OK saves too). Which prompt a chat uses is picked with the **P** button in the input box. Each chat remembers its own; new chats start with the one you picked last. Switching the prompt in a chat that already has messages makes a local server read the whole chat again once.
- **Nothing changes until you press OK.** Number fields must hold a whole number; a value outside the allowed range is set to the nearest allowed one, and Settings tells you which.

## Updates

LlamaC checks GitHub for a new release when it starts (you can turn this off in **Settings > Updates**). When there is one, an **Update** button appears. Updating downloads the release, checks it, replaces only `llamac.exe` and `README.md`, and restarts. Your chats and settings are never touched. The prompts that come with LlamaC are updated too: one you changed stays yours, and the new version appears next to it as `[v5.10.0] Name`. Your own prompts are not touched. If the folder is write-protected, for example under `C:\Program Files`, LlamaC offers the release page instead.

## Keyboard shortcuts

| Shortcut                      | Action                                                       |
| ----------------------------- | ------------------------------------------------------------ |
| `Ctrl+Shift+N`                | New chat                                                     |
| `Ctrl+Shift+D`                | Delete the chat (or the selected chats)                      |
| `Ctrl+K`                      | Search chats                                                 |
| `Ctrl+B`                      | Show or hide the sidebar                                     |
| `Ctrl+click`, `Shift+click`   | Select several chats in the list (`Ctrl+A` all, `Esc` none)  |
| `Delete`                      | Delete the selected chats in the list                        |
| `Shift+F10`                   | Menu of the chat in the list (right-click works too)         |
| `Enter` while the model works | Queue your message: the model reads it at its next step      |
| `Up` in an empty input box    | Take the last queued message back to edit it                 |
| `Ctrl+V`                      | Paste text, a screenshot, or files copied in Explorer        |
| `Ctrl+Shift+Space`            | Copilot mode: show or hide the panel (change it in Settings) |
| `Win+Alt+E`                   | Copilot mode: actions on the selected text                   |
| `Ctrl+F` in Settings          | Search settings                                              |
| `Alt+Y` / `Alt+A` / `Alt+N`   | Approval card: allow once / always allow / deny (`Esc` too)  |
| `Alt+1` ... `Alt+8`           | Question card: pick that answer                              |

## Privacy and safety

- **Local by default.** With llama-server, your chats stay between LlamaC and your server. They are stored in the `data` folder next to `llamac.exe` (or in `%APPDATA%\llamac` if that folder is not writable).
- **Tools act as you.** They run with your Windows account's permissions. Keep approvals on for changing tools and for MCP servers you don't fully trust.
- **Auto-approve** skips every question, including deletes and commands. Combined with shell commands, the model can run anything without asking.
- **Commands are not sandboxed.** The root folder limits the file tools, but not what a command can do.
- **Other people's instructions:** a project's AGENTS.md and skills come with the project. Read them before you trust them.
- **Screenshots** are off by default and ask every time.
- **Cloud APIs** receive everything in the chat (see [Using a cloud API](#using-a-cloud-api)). API keys are stored encrypted for your Windows account.
- **The check before sending** catches common identifiers and secrets, not everything. Don't rely on it for data you are not allowed to share.
- **Search by meaning** sends the whole knowledge folder to the embeddings server.
- **Web search (Exa)** sends the model's search text to an outside company, when you switch it on. See [MCP servers](#mcp-servers).
- **The update check** contacts GitHub at every start, unless you turn it off.
- **The Llama-Runner button** downloads and starts a program from GitHub when it is not there yet. The download is checked against the checksum GitHub lists; the program is not code-signed.

The full list of what is stored and sent, and how to remove LlamaC with all its data, is in the [privacy policy](https://github.com/merlinwarage/LlamaC/blob/main/PRIVACY.md).

## Code signing policy

LlamaC releases are not signed yet, so Windows may warn you about an unknown publisher. Signing is planned through [SignPath.io](https://about.signpath.io/), with a certificate by [SignPath Foundation](https://signpath.org/). Who approves releases and how they are made is described in the [code signing policy](https://github.com/merlinwarage/LlamaC/blob/main/CODE_SIGNING.md).

## Troubleshooting

- **"Server not reachable":** LlamaC keeps trying again by itself (after 3, 6, 12, 24 s, then every 30 s) and connects as soon as the server answers. A message you send meanwhile stays in the input box. If the server was restarted with another model or context size, LlamaC notices before your next message and uses the new values.
- **"Meaning search failed":** the word search was used instead. Check the embeddings server address and the model name; `llama-server` needs `--embeddings`.
- **The selected-text hotkey does nothing:** turn on Copilot mode. If the status line says the hotkey is taken, choose another in Settings > Copilot.
- **A scanned PDF gives no text:** add the document's language in Windows (Settings > Time & language), including optical character recognition.
- **The model never uses tools:** start llama-server with `--jinja`, and use a model that supports tool calling.
- **"The reply ran out of context":** the model thought or wrote for longer than the free context allowed. LlamaC compresses the chat if it can and keeps more room for this model's replies. Press **Regenerate**. If you set **Compress at %**, a lower value (or 0, auto) leaves more room. A lower thinking effort also helps.
- **The reply stops after the thinking, with no answer:** the model ended its turn while still thinking. Sometimes it writes the tool call it meant to make into its thinking, where it does nothing. The status line says so. Regenerate the reply, or send "continue". If it happens often, try a lower thinking effort or another model.
- **A cloud API says the prompt is too long:** LlamaC compresses the chat and sends it once more by itself. If the error comes back, set a lower **Context limit** in Settings > Context & compression.
- **A cloud API rejects a parameter:** clear that sampling field in Settings.
- **LlamaC says your chats are kept in the temporary folder:** it could not write next to `llamac.exe` or in `%APPDATA%`. Windows may clean the temporary folder, so move `llamac.exe` to a folder you can write to.
- **An update stopped half way and there is no `llamac.exe`:** LlamaC tells you when this happens. Rename `llamac.exe.old` (the previous version) or `llamac.exe.new` (the new one) to `llamac.exe`.
- **File tools fail with "Win32 error 5"** and the message shows `integrity=0x1000`: the folder has a "Low" security label, which some sandboxing tools leave behind. From an administrator prompt, run `icacls "<folder>" /setintegritylevel "(OI)(CI)M" /T /C`.

## Limitations

- Windows 10 and 11 only.
- Tools need a model with tool-calling support, and `llama-server --jinja`.
- MCP support covers tools only.
- Documents are read as text: no encrypted PDFs, and no old `.doc` or `.xls` files. Text recognition of scanned PDFs covers at most 50 pages.
- A message can have up to 16 attachments, each up to 100 MB. A chat with all its attachments can be up to 1 GB; LlamaC warns you when a chat gets bigger, and at start-up it names any chat file it could not load.
- Markdown support covers what models usually write, not every detail of the standard.
- Claude works only through Anthropic's OpenAI-compatible endpoint, which doesn't return Claude's thinking.

## Building from source

You need Visual Studio 2022 (or the 2019 Build Tools) on 64-bit Windows; there are no other dependencies. Open the **x64 Native Tools Command Prompt** and run `build.bat`. The program is written to `dist\llamac.exe`.

The project layout, the tests, the task runner for measuring changes, and how LlamaC talks to the server are described in the [reference](docs/reference.md#build).

## Contributing

Issues and pull requests are welcome. Keep the code free of dependencies, and make sure it builds without warnings at `/W3`.

## License

MIT
