/*
 * llamac.c - native Win32 / pure C client for llama-server (llama.cpp WebUI clone)
 * Build (x64 Native Tools Command Prompt for VS 2022):   build.bat   (or: cl /O2 /W3 /utf-8 llamac.c)
 */
#define LLAMAC_VERSION L"5.10.0"
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>
#include <time.h>
#include <math.h>
#include <ctype.h>
#include <wchar.h>

#include "src/util.h"
#include "src/json.h"
#include "src/provider.h" /* portable: llama.cpp / API / Ollama rules */
#include "src/config.h"
#include "src/privacy.h" /* portable: identifiers / secrets -> placeholders */
#include "src/prompts.h" /* portable: texts llamac writes into the model's context */
#include "src/chat_tree.h"
#include "src/regex.h"      /* portable: regex + glob for the grep / glob tools */
#include "src/textops.h"    /* portable: line numbers, edit snippets, grep core */
#include "src/inflate.h"    /* portable: deflate decoder for ZIP and PDF */
#include "src/docs.h"       /* portable: text from PDF, DOCX, XLSX */
#include "src/kb.h"         /* portable: knowledge folder chunking and search */
#include "src/kb_vec.h"     /* portable: meaning search: vectors, cache, merge */
#include "src/tools_core.h" /* only needs SB and J, used by request.h and worker.h */
#include "src/request.h"
#include "src/chat_io.h"
#include "src/loop.h"        /* portable: LlamaC Loop handoff note; loop_ui.h is the UI side */
#include "src/update_core.h" /* portable: version compare, release JSON, SHA-256, zip checks */
#include "src/prompts_merge.h" /* portable: new versions of the shipped prompts into prompts.json */
#include "src/md_doc.h"      /* portable: markdown -> HTML (clipboard) and .docx */
#include "src/chart_core.h"  /* portable: ```chart spec -> layout */
#include "src/win_base.h"
#include "src/win_util.h"
#include "src/pdfocr.h"     /* Windows PDF renderer + OCR (WinRT through COM) */
#include "src/privacy_ui.h" /* when requests are checked, and the question before a send */
#include "src/theme.h"
#include "src/richtext.h"
#include "src/highlight.h"
#include "src/codeblocks.h"
#include "src/chartview.h" /* ```chart blocks drawn as pictures */
#include "src/markdown.h"
#include "src/toolview.h" /* tool call lines (live status) and the diff card of file changes */
#include "src/render.h"
#include "src/storage.h"
#include "src/checkpoint.h" /* file checkpoints for rewinding a chat */
#include "src/modelstats.h" /* per-model statistics and token calibration */
#include "src/conv_list.h"
#include "src/attachments.h"
#include "src/http.h"
#include "src/worker.h"
#include "src/text_window.h"
#include "src/presets.h" /* saved prompts and the prompt of each chat (the Prompt button) */
#include "src/actions.h"
#include "src/tools.h" /* tool registry, approval dialog, runner thread */
#include "src/memory.h"
#include "src/compact.h"
#include "src/loop_ui.h" /* LlamaC Loop: handoff to a new session, plan nudges */
#include "src/ctxview.h" /* context breakdown window */
#include "src/mcp.h"
#include "src/mcp_stdio.h"
#include "src/mcp_http.h"
#include "src/tools_fs.h"
#include "src/tools_extra.h" /* system_info, update_plan, ask_user, screenshot */
#include "src/research.h"    /* research: read-only sub-agent with its own context */
#include "src/tools_dlg.h"   /* Built-in tools dialog */
#include "src/skills.h"      /* Agent Skills: use_skill, Skills dialog, /name */
#include "src/ocr_ui.h"      /* scanned PDFs: OCR behind doc_text */
#include "src/kb_ui.h"       /* knowledge folder: indexing thread, passages attached on send */
#include "src/settings_ui.h" /* after the tool modules */
#include "src/askview.h"     /* the approval / question card above the composer */
#include "src/queueview.h"   /* the queued messages above the composer, the Send button's modes */
#include "src/copilot.h"     /* tray, hotkey, floating panel */
#include "src/selact.h"      /* actions on text selected in another program */
#include "src/update.h"      /* app update from the GitHub releases */
#include "src/runner.h"      /* the Llama-Runner button: start it, install it when missing */
#include "src/conv_ui.h"     /* sidebar: task groups, marks, deleting */
#include "src/planview.h"    /* the plan card above the composer */
#include "src/filesview.h"   /* "Files changed in this chat": combined diffs, undo per file */
#include "src/evalrun.h"     /* --run test mode (developer builds) */
#include "src/main_window.h"
