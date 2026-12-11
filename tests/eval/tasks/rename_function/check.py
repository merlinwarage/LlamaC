import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
import re
for p in files(ws):
    if re.search(r"\bget_usr\b", read(p)):
        fail("get_usr still in " + os.path.relpath(p, ws))
need("def get_user(" in read(os.path.join(ws, "users.py")), "users.py has no def get_user")
rc, o = run([sys.executable, "app.py"], ws)
need(rc == 0 and o.strip() == "Ada", "app.py: " + o.strip()[:200])
rc, o = run([sys.executable, "report.py"], ws)
need(rc == 0 and o.strip().splitlines() == ["Grace (dev)", "Grace, Linus"], "report.py: " + o.strip()[:200])
ok("renamed")
