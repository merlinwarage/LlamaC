import difflib, importlib.util, os, sys
from datetime import date
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
p = os.path.join(ws, "ledger.py")
spec = importlib.util.spec_from_file_location("ledger", p)
m = importlib.util.module_from_spec(spec)
try:
    spec.loader.exec_module(m)
except Exception as e:
    fail("ledger.py does not import: " + str(e))
inv, due = m.Invoice(), date(2026, 3, 10)
need(inv.settlement_rebate(date(2026, 3, 11), due, 100) == 0, "one day late still gets the rebate")
need(inv.settlement_rebate(due, due, 100) == 2.0, "paid on the due date: no rebate any more")
need(inv.settlement_rebate(date(2026, 3, 1), due, 100) == 2.0, "paid early: no rebate any more")
need(m.Dunning().late_fee(date(2026, 3, 25), due) == 5.0, "late_fee changed")
a = read(os.path.join(tdir, "files", "ledger.py")).splitlines()
b = read(p).splitlines()
changed = sum(max(i2 - i1, j2 - j1) for op, i1, i2, j1, j2 in difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes() if op != "equal")
need(changed <= 4, f"{changed} lines changed (expected a small fix)")
ok(f"fixed ({changed} line(s) changed)")
