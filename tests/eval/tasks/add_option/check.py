import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
import collections, re
text = read(os.path.join(ws, "sample.txt"))
def ref(n):
    ws_ = [x for x in re.findall(r"[a-z]+", text.lower()) if len(x) >= n]
    return [f"{a} {b}" for a, b in collections.Counter(ws_).most_common(3)]
rc, o = run([sys.executable, "wordfreq.py", "sample.txt"], ws)
need(rc == 0 and o.strip().splitlines() == ref(1), "default output changed: " + o.strip()[:200])
for n in (4, 6):
    rc, o = run([sys.executable, "wordfreq.py", "sample.txt", "--min-length", str(n)], ws)
    need(rc == 0 and o.strip().splitlines() == ref(n), f"--min-length {n}: " + o.strip()[:200])
ok("option works")
