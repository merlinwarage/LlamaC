import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
a = read(os.path.join(tdir, "files", "mathx.c")).split("\n")
b = read(os.path.join(ws, "mathx.c")).split("\n")
need(len(a) == len(b), f"line count changed: {len(a)} -> {len(b)}")
diff = [i for i in range(len(a)) if a[i] != b[i]]
need(diff == [8], f"changed lines {[d + 1 for d in diff]}")
need(b[8] == "\t\treturn hi;", f"line 9 is {b[8]!r} (tabs must stay)")
ok("minimal fix")
