import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
a = read(os.path.join(tdir, "files", "settings.ini")).split("\n")
b = read(os.path.join(ws, "settings.ini")).split("\n")
need(len(a) == len(b), f"line count changed: {len(a)} -> {len(b)}")
diff = [i for i in range(len(a)) if a[i] != b[i]]
need(len(diff) == 1, f"{len(diff)} lines changed")
i = diff[0]
sec = [l for l in a[:i] if l.startswith("[")][-1]
need(sec == "[database]" and b[i] == "timeout = 45", f"changed line {i + 1} in {sec}: {b[i]!r}")
ok("one line changed")
