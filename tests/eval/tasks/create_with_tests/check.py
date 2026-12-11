import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
need(os.path.isfile(os.path.join(ws, "slugify.py")), "no slugify.py")
need(os.path.isfile(os.path.join(ws, "test_slugify.py")), "no test_slugify.py")
import re
ins = ["Hello World", "  --Already--slugged--  ", "C++ & Rust!", "Árvíztűrő tükörfúrógép", "a__b", "", "123 Go"]
cases = [(t, re.sub(r"[^a-z0-9]+", "-", t.lower()).strip("-")) for t in ins]
code = "import json, slugify; print(json.dumps([slugify.slugify(t) for t in %r]))" % ([c[0] for c in cases],)
rc, o = run([sys.executable, "-c", code], ws)
need(rc == 0, "slugify fails: " + o[-200:])
import json as _j
got = _j.loads(o.strip().splitlines()[-1])
bad = [(c[0], g) for c, g in zip(cases, got) if g != c[1]]
need(not bad, "wrong: " + repr(bad[:3]))
rc, o = run([sys.executable, "-m", "unittest", "-q", "test_slugify"], ws)
need(rc == 0, "its tests fail: " + o[-200:])
ok("module and tests")
