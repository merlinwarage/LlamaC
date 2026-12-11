"""evalcheck.py - helpers for the tasks' check.py: python check.py <workspace> <out.json> <task dir>.
Exit 0 = pass. The last printed line is the reason shown in the report."""
import json
import os
import re
import subprocess
import sys


def args():
    ws, outp, tdir = sys.argv[1], sys.argv[2], sys.argv[3]
    with open(outp, encoding="utf-8") as f:
        out = json.load(f)
    return ws, out, tdir


def ok(msg="ok"):
    print(msg)
    sys.exit(0)


def fail(msg):
    print("FAIL: " + msg)
    sys.exit(1)


def need(cond, msg):
    if not cond:
        fail(msg)


def run(cmd, cwd, timeout=60):
    """runs a command in the workspace; returns (exit code, stdout + stderr)"""
    try:
        p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=timeout)
        return p.returncode, p.stdout + p.stderr
    except subprocess.TimeoutExpired:
        return -1, "timeout"


def read(path):
    with open(path, encoding="utf-8", newline="") as f:
        return f.read()


def files(root, exts=None):
    for d, _, fs in os.walk(root):
        if "__pycache__" in d:
            continue
        for f in fs:
            if not exts or os.path.splitext(f)[1] in exts:
                yield os.path.join(d, f)


def unchanged(ws, tdir):
    """the workspace still holds exactly the task's files (a read-only task)"""
    src = os.path.join(tdir, "files")
    for p in files(src):
        rel = os.path.relpath(p, src)
        q = os.path.join(ws, rel)
        if not os.path.isfile(q) or read(p) != read(q):
            return rel
    for q in files(ws):
        if not os.path.isfile(os.path.join(src, os.path.relpath(q, ws))):
            return os.path.relpath(q, ws)
    return None


def numbers(text):
    return [int(x) for x in re.findall(r"(?<![\d.])\d+(?![\d.])", text or "")]
