# Privacy policy

This policy covers LlamaC (`llamac.exe`) and Kanban (`kanban.exe`), which are released together. Last changed: 31 December 2026.

**In short:** the developer receives no data from you. There are no accounts, no usage statistics, no advertising and no crash reports. Your chats are stored on your computer and sent only to the AI server you choose. A few functions contact other services; all of them are listed here, with how to turn them off.

## What is stored on your computer

Chats, settings, saved memories, statistics about your models and earlier versions of files the tools changed are stored in the `data` folder next to `llamac.exe`. If that folder is not writable, LlamaC uses `%APPDATA%\llamac`, and `%TEMP%\llamac` as a last resort.

- API keys in the settings are encrypted for your Windows account. Everything else is stored unencrypted, including keys you write into `mcp.json`.
- Kanban keeps its board in `kanban.json` next to `kanban.exe`, unless you choose another file, and its window position in the Windows registry under `HKEY_CURRENT_USER\Software\LlamaC\Kanban`.

## What is sent to the server you choose

LlamaC sends your chat to the server set under **Settings > Connection**. Depending on what you use, this includes your messages, attachments, saved memories, passages from your knowledge folder, the contents of files the tools read, the results of tools, and screenshots you approved.

- **Your own server** (llama.cpp, Ollama, Strata): the data goes to that computer. Ollama can also offer cloud models; those run on Ollama's servers.
- **A cloud API** (for example OpenAI, Google, Anthropic or OpenRouter): the data goes to that company, and its privacy policy applies.
- **Search by meaning** (off until you set it up) sends the text of your knowledge folder to the embeddings server you enter.

Before data goes to a server on the internet, LlamaC looks for common identifiers and secrets and can mask them. This is an aid, not a guarantee.

## What is sent to other services

| Service | When | What it receives | How to turn it off |
| --- | --- | --- | --- |
| **GitHub** (update check) | At every start, and when you check for updates or install one | Your IP address and the LlamaC version | **Settings > Updates > Check for updates at start** |
| **GitHub** (Llama-Runner) | Only when you click the Llama-Runner button and the program is not installed yet | Your IP address and the LlamaC version | Don't use the button |
| **Exa** (web search) | Only when the `exa` server is switched on (see below), Node.js is installed and tools are on: it then connects at every start. A search runs only when the model asks for one | Your IP address, and the search text the model writes, which can contain parts of your chat | Switch `exa` off with the **MCP** button in the input box, or remove it from `mcp.json` |
| **npm** (part of the Exa connection) | Under the same conditions, at every start, to download or update the helper program `mcp-remote` | Your IP address and technical details of your Node.js installation | As for Exa |

**Is Exa switched on?** In new installations it is off until you switch it on with the **MCP** button. Up to version 5.9.5 it was on by default, and updating LlamaC does not change your setting. If you started with one of those versions, check the **MCP** button.

**MCP servers you add** and **commands the model runs** are separate programs. What they send is up to them, and LlamaC does not check or mask it. Servers that are switched on start together with LlamaC. LlamaC asks before the model uses one of their tools or runs a command, unless you allowed that without asking.

Privacy policies: [GitHub](https://docs.github.com/en/site-policy/privacy-policies/github-privacy-statement), [Exa](https://exa.ai/privacy-policy), [npm](https://docs.npmjs.com/policies/privacy). Llama-Runner is a separate program with its own downloads.

## Kanban

Kanban sends nothing over the internet. Started with `--port`, it accepts connections from programs on the same computer only.

## Deleting your data

Deleting a chat in LlamaC also deletes its saved file versions. To remove LlamaC completely:

1. Close LlamaC and Kanban.
2. Delete the folder you unpacked them into. **This includes your chats, and your files in `project-root` and `data\knowledge`,** so copy what you want to keep first.
3. Delete `%APPDATA%\llamac` and `%TEMP%\llamac` if they exist.
4. If you used Kanban, delete the registry key `HKEY_CURRENT_USER\Software\LlamaC\Kanban`.

Data you sent to a cloud API or another service has to be deleted there.

## Changes and contact

Changes to this policy are visible in this file's history on GitHub. For questions, open an [issue](https://github.com/merlinwarage/LlamaC/issues). Issues are public, so don't include personal data.
