"""run_eval.py - runs fixed tasks through a developer build of llamac (llamac.exe --run, src/evalrun.h) and checks
the results, so changes to prompts, tools and settings can be compared by numbers instead of single GUI runs.

Each run gets a fresh folder: a copy of the exe, its own data\\ (settings written here, nothing of the user's data),
and a copy of the task's files as the file-tool root. The task's check.py then decides pass / fail.

  python tests/eval/run_eval.py --exe <dev\\llamac.exe> --url http://127.0.0.1:9931 [--label base]
         [--tasks a,b] [--repeat 3] [--set key=value ...] [--timeout 600] [--out <dir>]
         [--prompt "Coding + Working Rules ON"] [--prompts <prompts.json>]
  python tests/eval/run_eval.py --report <dir>      (summary of every label in <dir>/results.jsonl)

Without --prompt the runs send no saved prompt. --prompt takes one by name from --prompts (default: the repo's
dist\\data\\prompts.json), its text and reminder only: the tool set stays the task's, so only the wording differs.

Results vary from run to run (sampling, a weak quantized model): compare labels with --repeat 3 or more, and read a
difference of one or two passes as noise. "peak" is the largest prompt of a run (tokens, median over the runs): how much
context the work needed - lower is better at the same pass rate. One run at a time per --out folder (a lock file).

Build the exe: cl /nologo /O2 /W3 /utf-8 /DLLAMAC_TOOLTEST llamac.c res\\llamac.res /link /MANIFEST:EMBED ...
NOTE: the tasks let the model run commands (run_command, auto-approved) and the checks run the code it wrote. Both
run as you, unsandboxed, inside the run folder: use it with your own local model and these tasks only.
"""
import argparse
import json
import os
import shutil
import statistics
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
TASKS = os.path.join(HERE, "tasks")

# settings for every run (keys of src/config.h FIELDS); a task's "settings" and --set override them
BASE = {
    "tools": "1", "fswrite": "1", "shell": "1", "autoappr": "1", "toolset": "3", "toolmax": "30",
    "stats": "0", "updcheck": "0", "kb": "0", "mem": "0", "copilot": "0", "agentsmd": "0", "shot": "0",
    "fade": "0", "smooth": "0", "kvslot": "0", "logprobs": "0", "precompact": "0",
    "workrules": "1", "keepthink": "1", "autocompact": "1", "budget": "1", "loop": "0",
}


def esc(v):
    return v.replace("\\", "\\\\").replace("\r", "").replace("\n", "\\n")


def load_tasks(names):
    out = []
    for n in sorted(os.listdir(TASKS)):
        p = os.path.join(TASKS, n, "task.json")
        if os.path.isfile(p) and (not names or n in names):
            with open(p, encoding="utf-8") as f:
                t = json.load(f)
            t["name"] = n
            out.append(t)
    missing = set(names or []) - {t["name"] for t in out}
    if missing:
        sys.exit("unknown task(s): " + ", ".join(sorted(missing)))
    return out


def run_one(args, task, rep, overrides):
    tdir = os.path.join(TASKS, task["name"])
    rdir = os.path.join(args.out, args.label, task["name"], str(rep))
    if os.path.exists(rdir):
        shutil.rmtree(rdir)
    os.makedirs(os.path.join(rdir, "data"))
    ws = os.path.join(rdir, "ws")
    if os.path.isdir(os.path.join(tdir, "files")):
        shutil.copytree(os.path.join(tdir, "files"), ws)
    else:
        os.makedirs(ws)
    exe = os.path.join(rdir, "llamac.exe")
    shutil.copy2(args.exe, exe)
    s = dict(BASE)
    s.update({"url": args.url, "llurl": args.url, "provider": "0", "fsroot": ws})
    if args.model:
        s["model"] = args.model
    s.update({k: str(v) for k, v in task.get("settings", {}).items()})
    s.update(overrides)
    if args.saved_prompt:
        s["sysname"] = args.saved_prompt["name"]
    with open(os.path.join(rdir, "data", "settings.v2.txt"), "w", encoding="utf-8", newline="\n") as f:
        for k, v in s.items():
            f.write(f"{k}={esc(v)}\n")
    if args.saved_prompt:
        with open(os.path.join(rdir, "data", "prompts.json"), "w", encoding="utf-8", newline="\n") as f:
            json.dump([args.saved_prompt], f, ensure_ascii=False)
    if task.get("mcp"):
        # the run's own mcp.json; placeholders in strings: {python} {evaldir} {task} {rundir} {ws}
        sub = {"{python}": sys.executable, "{evaldir}": HERE, "{task}": tdir, "{rundir}": rdir, "{ws}": ws}

        def fill(v):
            if isinstance(v, str):
                for k, r in sub.items():
                    v = v.replace(k, r.replace("\\", "/"))
                return v
            if isinstance(v, list):
                return [fill(x) for x in v]
            if isinstance(v, dict):
                return {k: fill(x) for k, x in v.items()}
            return v
        with open(os.path.join(rdir, "data", "mcp.json"), "w", encoding="utf-8", newline="\n") as f:
            json.dump({"mcpServers": fill(task["mcp"])}, f, indent=2)
    with open(os.path.join(rdir, "prompt.txt"), "w", encoding="utf-8", newline="\n") as f:
        # "prompts": several user turns in one chat (evalrun.h sends each when the one before has finished)
        f.write("\n=== next turn ===\n".join(task["prompts"]) if task.get("prompts") else task["prompt"])
    tmo = int(task.get("timeout", args.timeout))
    outp = os.path.join(rdir, "out.json")
    t0 = time.time()
    p = subprocess.Popen([exe, "--run", os.path.join(rdir, "prompt.txt"), outp, str(tmo)], cwd=rdir)
    try:
        p.wait(timeout=tmo + 90)
    except subprocess.TimeoutExpired:
        p.kill()  # this run's own process only
        p.wait()
    wall = time.time() - t0
    res = {"label": args.label, "task": task["name"], "rep": rep, "wall_s": round(wall, 1)}
    if not os.path.isfile(outp):
        res.update(passed=False, reason="no out.json (crashed or killed)", status="crash")
        return res
    with open(outp, encoding="utf-8") as f:
        out = json.load(f)
    chk = subprocess.run([sys.executable, os.path.join(tdir, "check.py"), ws, outp, tdir],
                         capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=120)
    lines = (chk.stdout + chk.stderr).strip().splitlines()
    res.update(passed=chk.returncode == 0, reason=lines[-1] if lines else "")
    for k, v in out.items():
        if k not in ("steps", "final", "error_text"):
            res[k] = v
    res["final"] = (out.get("final") or "")[:300]
    res["agent_calls"] = sum(1 for st in out.get("steps", []) if st.get("tool") == "agent")
    return res


def load_prompt(path, name):
    """The saved prompt `name` of a prompts.json: name, text and reminder."""
    with open(path, encoding="utf-8-sig") as f:
        saved = json.load(f)
    for p in saved:
        if p["name"].lower() == name.lower():
            return {k: p[k] for k in ("name", "text", "remind") if k in p}
    sys.exit(f"no prompt named {name!r} in {path}. It has: " + ", ".join(p["name"] for p in saved))


def fmt_row(cells, widths):
    return "  ".join(str(c).ljust(w) if i == 0 else str(c).rjust(w) for i, (c, w) in enumerate(zip(cells, widths)))


def report(rows):
    # new = the chat's prompt tokens the server processed (not from its cache); chk = self-checks (setting critique),
    # chk.req / chk.new / chk.gen = the critic's own requests, processed prompt tokens and generated tokens (sums)
    cols = ["task", "pass", "time s", "req", "calls", "t.err", "badarg", "fixed", "unkn", "outset", "repeat", "txtcall", "editmiss",
            "agent", "peak", "cache%", "new", "chk", "chk.req", "chk.new", "chk.gen"]
    widths = [22, 6, 7, 5, 6, 6, 6, 6, 5, 6, 6, 7, 8, 6, 7, 6, 8, 4, 7, 8, 7]
    nsum = 11  # columns summed into the total row (req .. agent); the last five are summed too
    for label in sorted({r["label"] for r in rows}):
        lr = [r for r in rows if r["label"] == label]
        print(f"\n== {label}: {sum(r['passed'] for r in lr)}/{len(lr)} passed ==")
        print(fmt_row(cols, widths))
        tot = {c: 0 for c in cols[3:]}
        for task in sorted({r["task"] for r in lr}):
            tr = [r for r in lr if r["task"] == task]
            g = lambda k: sum(r.get(k, 0) or 0 for r in tr)
            pt, ct = g("prompt_tokens"), g("cache_tokens")
            vals = [g("requests"), g("tool_calls"), g("tool_errors"), g("bad_args"), g("arg_fixes"), g("unknown_tools"),
                    g("outside_set"), g("repeats"), g("text_calls"), g("edit_miss"), g("agent_calls")]
            for c, v in zip(cols[3:], vals):
                tot[c] += v
            extra = [pt - ct, g("self_checks"), g("critic_requests"), g("critic_prompt_tokens") - g("critic_cache_tokens"),
                     g("critic_gen_tokens")]
            for c, v in zip(cols[-5:], extra):
                tot[c] += v
            med = statistics.median(r.get("elapsed_ms", r["wall_s"] * 1000) / 1000 for r in tr)
            pk = [r["peak_prompt"] for r in tr if r.get("peak_prompt")]  # older results have none
            print(fmt_row([task, f"{sum(r['passed'] for r in tr)}/{len(tr)}", f"{med:.0f}"] + vals +
                          [f"{statistics.median(pk):.0f}" if pk else "-", f"{100 * ct / pt:.0f}" if pt else "-"] + extra, widths))
            for r in tr:
                if not r["passed"]:
                    print(f"    rep {r['rep']}: {r.get('status', '')} - {r['reason'][:150]}")
        print(fmt_row(["total", "", ""] + [tot[c] for c in cols[3:3 + nsum]] + ["", ""] + [tot[c] for c in cols[-5:]], widths))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe")
    ap.add_argument("--url", default="http://127.0.0.1:9931")
    ap.add_argument("--model", default="")
    ap.add_argument("--label", default="base")
    ap.add_argument("--tasks", default="")
    ap.add_argument("--repeat", type=int, default=1)
    ap.add_argument("--timeout", type=int, default=600)
    ap.add_argument("--set", action="append", default=[], help="setting override key=value (repeatable)")
    ap.add_argument("--prompt", default="", help="saved prompt to send, by name (default: none)")
    ap.add_argument("--prompts", default=os.path.join(HERE, "..", "..", "dist", "data", "prompts.json"))
    ap.add_argument("--out", default=os.path.join(os.environ.get("TEMP", "."), "llamac-eval"))
    ap.add_argument("--report", metavar="DIR")
    args = ap.parse_args()
    if args.report:
        with open(os.path.join(args.report, "results.jsonl"), encoding="utf-8") as f:
            report([json.loads(l) for l in f if l.strip()])
        return
    if not args.exe or not os.path.isfile(args.exe):
        sys.exit("--exe: path to a llamac.exe built with /DLLAMAC_TOOLTEST")
    args.saved_prompt = load_prompt(args.prompts, args.prompt) if args.prompt else None
    overrides = {}
    for kv in args.set:
        k, _, v = kv.partition("=")
        overrides[k.strip()] = v
    tasks = load_tasks([t for t in args.tasks.split(",") if t])
    os.makedirs(args.out, exist_ok=True)
    lock = os.path.join(args.out, "eval.lock")
    try:  # two runs into one folder would overwrite each other's run folders and mix results.jsonl
        fd = os.open(lock, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
    except FileExistsError:
        with open(lock, encoding="utf-8", errors="replace") as f:
            who = f.read().strip()
        sys.exit(f"another eval run uses {args.out} ({who}). Wait for it, or delete {lock} if no run is going.")
    os.write(fd, f"pid {os.getpid()}, label {args.label}, started {time.strftime('%Y-%m-%d %H:%M:%S')}".encode())
    os.close(fd)
    rows = []
    try:
        with open(os.path.join(args.out, "results.jsonl"), "a", encoding="utf-8") as rf:
            for rep in range(1, args.repeat + 1):
                for t in tasks:
                    print(f"[{args.label}] {t['name']} #{rep} ...", end=" ", flush=True)
                    r = run_one(args, t, rep, overrides)
                    rows.append(r)
                    rf.write(json.dumps(r, ensure_ascii=False) + "\n")
                    rf.flush()
                    print(("PASS" if r["passed"] else "FAIL") + f" {r['wall_s']}s  {r['reason'][:120]}")
    finally:
        os.remove(lock)
    report(rows)


if __name__ == "__main__":
    main()
