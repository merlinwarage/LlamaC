/* win_base.h - Windows includes, link pragmas, IDs, global UI state */
#ifndef LLAMAC_WIN_BASE_H
#define LLAMAC_WIN_BASE_H

#define WIN32_LEAN_AND_MEAN
#define COBJMACROS /* C-style COM calls (WIC, used to paste clipboard images as PNG) */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <windowsx.h>
#include <winhttp.h>
#include <commdlg.h>
#include <shellapi.h>
#include <richedit.h>
#include <richole.h> /* IRichEditOle -> ITextDocument::Freeze (render.h re_freeze) */
#include <tom.h>
#include <wincrypt.h>
#include <shlwapi.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <mmsystem.h>
#include <objbase.h>
#include <wincodec.h>
#include <shobjidl.h> /* folder picker (IFileOpenDialog) in Settings */

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib") /* SysAllocString (chartview.h InsertImage) */
#pragma comment(lib, "msimg32.lib")  /* GradientFill (chartview.h) */
#pragma comment(linker, "/SUBSYSTEM:WINDOWS")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
/* /MANIFESTUAC is not allowed in a #pragma (LNK4229) - build.bat passes it, with /MANIFEST:EMBED */

#define BULLET "\xE2\x80\xA2"
#define HBAR "\xE2\x94\x80"
#define VBAR "\xE2\x94\x82"
#define CROSS "\xE2\x94\xBC"
enum
{
    IDC_SEARCH = 101,
    IDC_LIST,
    IDC_CHAT,
    IDC_INPUT,
    IDC_STATUS,
    IDC_MODEL,
    IDC_NEW = 110,
    IDC_DELC,
    IDC_EXP,
    IDC_IMP,
    IDC_SET,
    IDC_REFRESH,
    IDC_ATTACH = 120,
    IDC_REGEN,
    IDC_EDIT,
    IDC_DELM,
    IDC_PREV,
    IDC_NEXT,
    IDC_COPY,
    IDC_SEND,
    IDC_FIND = 130,
    IDC_SIDEBAR,
    IDC_TEMPLATE,
    IDC_RESET,
    IDC_MCPEDIT,
    IDC_MCPRELOAD,
    IDC_SYSLIST,
    IDC_SYSSAVE,
    IDC_SYSDEL,
    IDC_EDITREPLY,
    IDC_QUEUE,
    IDC_CONTEXT,
    IDC_TOOLSET,
    IDC_BROWSE_FS, /* 143: unused since 2026-12-16 (the root folder moved to the main window header); kept so later ids stay */
    IDC_BROWSE_KV,
    IDC_MCPBTN,
    IDC_TOOLSBTN,
    IDC_TOOLSDLG, /* 147: unused since 2026-12-12 (Settings' Built-in tools card removed); kept so later ids stay */
    IDC_THINKBTN, /* 148 */
    IDC_CP_COPY,  /* copilot panel header: copy the last reply, new chat, open the main window, hide */
    IDC_CP_NEW,
    IDC_CP_OPEN,
    IDC_CP_HIDE,
    IDC_SKILLSBTN, /* 153: the Skills button in the input box */
    IDC_BROWSE_KB, /* 154: Settings, "..." of the knowledge folder */
    IDC_PROVIDER,  /* 155: Settings, Server type combo (swaps the Server URL box for the API list) */
    IDC_URLEDIT,   /* 156: Settings, Server URL of llama-server */
    IDC_URLCOMBO,  /* 157: Settings, Server URL list of OpenAI-compatible APIs */
    IDC_CP_FLOAT,  /* 158: main window header, "Copilot": back to the floating panel (only in copilot mode) */
    IDC_UPDATE,    /* 159: main window header, "Update": shown when a newer release was found (update.h) */
    IDC_UPDCHECK,  /* 160: Settings, Updates > Check now */
    IDC_SETSEARCH, /* 161: Settings, the search box above the section list */
    IDC_PROMPTBTN, /* 162: the Prompt button in the input box (presets.h) */
    IDC_SYSTOOLS,  /* 163: Settings, the tool set of the saved prompt being edited */
    IDC_ROOTBTN,   /* 164: main window header, the file tools root folder (left of the model list) */
    IDC_KANBAN,    /* 165: main window header, "Kanban": starts kanban.exe (only when it is next to llamac.exe) */
    IDC_SAVEANS,   /* 166: cog menu, "Save last answer" */
    IDC_CP_PASTE,  /* 167: copilot panel header, "Paste back" (selact.h) */
    IDC_STOP,      /* 168: composer, Stop next to Send while a message is being written (queueview.h) */
    IDC_FILES,     /* 169: cog menu, "Files changed in this chat" (filesview.h) */
    IDC_RUNNER     /* 170: main window header, "Llama-Runner": starts LlamaRunner.exe, installs it first when missing (runner.h) */
};
#define WM_APP_MSG (WM_APP + 1)
#define WM_APP_INIT (WM_APP + 2)
/* WM_APP + 3 = WM_APP_ASK (tools_extra.h) */
#define WM_APP_TRAY (WM_APP + 4) /* tray icon callback (copilot mode) */
#define WM_APP_MODELS (WM_APP + 6) /* model list / props fetched: lParam = ModelsJob (malloc'd), http.h */
#define WM_APP_KB (WM_APP + 5)   /* knowledge folder scan: lParam = status text (malloc'd), kb_ui.h */
#define WM_APP_CHATS (WM_APP + 8) /* storage.h chat loader: lParam = ChatBatch (malloc'd), conv_ui.h chats_take */
#define WM_APP_SENDST (WM_APP + 9) /* what the Send button does may have changed (queueview.h send_btn_update) */
#define WM_APP_UPDATE (WM_APP + 7) /* update.h: wParam 0 = check done (UpdJob), 1 = download done (UpdDl), 2 = Llama-Runner installed (runner.h LrJob); malloc'd */

/* WM_APP_MSG: worker and tool threads post a Msg (worker.h post_msg), main_window.h app_msg handles it on the UI
   thread. MSG_CONTENT / MSG_REASONING must stay 0 / 1 (they index gl / gc). MSG_STATS and every kind from
   MSG_UNCERTAIN on arrive while text streams and must not flush it (msg_flushes): add new kinds of that sort at the end. */
enum
{
    MSG_CONTENT = 0,     /* answer text */
    MSG_REASONING = 1,   /* reasoning text */
    MSG_STATS = 2,       /* stats line (timings / usage / estimate), with every token */
    MSG_ERROR = 3,       /* request failed: the reason */
    MSG_DONE = 4,        /* the reply is finished (also after an error) */
    MSG_TOOLCALLS = 5,   /* the reply's tool_calls JSON */
    MSG_TOOLRESULT = 6,  /* "id\nname\n[\x02DIFF <len>\n<diff>][\x01IMAGE <dataurl>\n]result" */
    MSG_TOOLSDONE = 8,   /* every tool of the round finished */
    MSG_STATUS = 9,      /* status line text */
    MSG_COMPACTED = 10,  /* compression result: "conv\nkeep\nsummary", "!reason" or "!cancelled" */
    MSG_UNCERTAIN = 11,  /* uncertain token: "off\tlen\tp\talts" */
    MSG_PROGRESS = 12,   /* prompt processing: "processed\ttotal\tcache\tms" */
    MSG_LENGTH = 13,     /* finish_reason length: the reply was cut at Max tokens */
    MSG_KVSAVED = 14,    /* a chat's KV cache was saved on the server: chat id */
    MSG_KVFAIL = 15,     /* a chat's KV cache could not be restored: chat id */
    MSG_MCP = 16,        /* MCP servers started / stopped */
    MSG_TOOLSTATE = 17,  /* a tool call started / ended: "s\tid" / "e\tid\t<o|x|d>" */
    MSG_KVSLOT = 18      /* slot 0 no longer holds this chat's KV cache (a tool used the slot): chat id */
};
typedef struct
{
    int kind; /* MSG_* */
    char *text;
} Msg;

static HWND hMain, hSearch, hList, hChat, hInput, hStatus, hModel, hHot;
static HFONT hFont, hFontB, hFontT;
static HFONT hFontS;   /* 13 px: the actions row */
static HFONT hFontI;   /* 17 px semibold: composer glyphs (+, T, M) */
static HFONT hFontXS;  /* 10 px semibold: count badges */
static HFONT hFontSym; /* Segoe UI Symbol: arrows and the stop square */
static HFONT hFontIcon; /* Segoe Fluent Icons / MDL2 Assets (the header's cog), NULL when neither is installed */
static HACCEL hAcc;
static HBRUSH hbrBg, hbrPanel, hbrSurf;
static COLORREF cBg, cPanel, cSurf, cBorder, cFg, cDim, cAccent, cUser, cAsst, cCode, cCodeBg, cErr = RGB(248, 113, 113);
static COLORREF cKw, cStr, cCom, cNum, cFn, cType, cCodeHdr;
static Cfg G;
static char srvdef[NFIELDS][32];
static char *g_tmpl;
static Conv **convs;
static int nconv;
static Conv *cur;
static int *lmap;
static int nmap;
static Att pend[16];
static int npend;
static volatile LONG busy, g_stop;
/* what the Send button does (queueview.h send_mode) */
enum
{
    SM_SEND,
    SM_STOP,
    SM_QUEUE,
    SM_ANSWER
};
#define SM_TWO(m) ((m) >= SM_QUEUE) /* Stop has its own button next to Send */
static int g_send_mode;
static int g_ev_on; /* evalrun.h: an automatic test run (--run, developer builds), no dialogs */
static volatile HINTERNET g_req;
static Conv *genConv;
static int genNode, genPhase;
static wchar_t dataDir[MAX_PATH];
static int sbVisible = 1, g_colw = 800;
static RECT rcSide, rcSearch, rcHead, rcBox, rcTitle;
static RECT rcGauge; /* context gauge right of the status line (click: context window) */
static RECT rcFiles; /* "N files changed", left of the gauge (click: filesview.h); empty when the chat changed none */
static RECT rcTools; /* composer: the + / T / M button group */
static int g_ydock;  /* y of the divider between the chat and the bottom dock */
static int g_actdiv[2]; /* x of the dividers in the actions row */
static int g_actdiv_y;
static HWND g_mtt;   /* tooltips of the main window's buttons */
static WNDPROC oldInput;
static const wchar_t *FACE = L"Segoe UI", *MONO = L"Consolas";
static int g_nctx;   /* context window from /props, 0 = unknown */
static int g_vision; /* the model accepts images (/props modalities) */
static int g_last_prompt_n, g_last_pred_n;
static ULONGLONG g_req_t0; /* the running chat request began (GetTickCount64; 0 = none): the reply's work time */
static int g_compacting;
#define DOCK_H 48           /* composer row: buttons, input (1 line) and Send are this tall */
static int g_boxH = DOCK_H; /* input box height: grows with the text, up to 6 lines */
static int g_lineH = 20;
static HWND hPanel; /* copilot panel (copilot.h); NULL until first shown */
static HICON g_icon, g_icon_sm; /* app icon (resource 1, res/llamac.rc), big and small */
static int g_cp_on; /* the composer and the chat view are hosted by the copilot panel, not the main window */
#define PT 10
/* A lock set up on first use, safe when two threads come first at the same time (a plain "if (!init)" flag let
   both initialize it, e.g. parallel read-only tools on the first memory_search) */
static BOOL CALLBACK cs_once_cb(PINIT_ONCE o, PVOID cs, PVOID *ctx)
{
    (void)o;
    (void)ctx;
    InitializeCriticalSection((CRITICAL_SECTION *)cs);
    return TRUE;
}
static void cs_once(INIT_ONCE *once, CRITICAL_SECTION *cs) { InitOnceExecuteOnce(once, cs_once_cb, cs, NULL); }

#endif /* LLAMAC_WIN_BASE_H */
