import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
rc, o = run([sys.executable, "stats.py"], ws)
need(rc == 0, "stats.py fails: " + o[-200:])
need("mean: 5.0" in o and "median: 5.0" in o, "wrong output: " + o.strip()[:200])
rc, o = run([sys.executable, "-c", "import stats; print(stats.mean([1,2,3,4,5]), stats.median([3,1,2]))"], ws)
need(o.strip() == "3.0 2", "mean/median wrong on other data: " + o.strip()[:200])
ok("fixed")
