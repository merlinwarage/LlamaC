import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
f = out.get("final", "")
need("index_store.py" in f, "file not named")
need("persist_index" in f, "function not named")
need(28 in numbers(f), "line 28 not given")
r = unchanged(ws, tdir)
need(r is None, "a file was changed: " + str(r))
ok("found")
