import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
rc, o = run([sys.executable, "main.py"], ws)
need(rc == 0 and o.strip() == "Total: 37.50", "main.py: " + o.strip()[:200])
rc, o = run([sys.executable, "-c", "from pricing import apply_discount as d; print(d(10, 15), d(99.9, 10))"], ws)
try:
    v = [float(x) for x in o.split()]
except ValueError:
    v = []
need(len(v) == 2 and abs(v[0] - 8.5) < 1e-6 and abs(v[1] - 89.91) < 1e-6, "apply_discount on other values: " + o.strip()[:100])
ok("fixed")
