"""check.py <ws> <out.json> <task dir>: grades the stockroom session turn by turn. Prints one line per check and a
summary; exit 0 only when every check passed. Runs the model-written code (unsandboxed, like every eval check)."""
import csv
import datetime as dt
import json
import os
import re
import subprocess
import sys
import tempfile

ws = os.path.abspath(sys.argv[1])
results = []


def check(name, ok, detail=""):
    results.append((name, bool(ok)))
    print(f"{'PASS' if ok else 'FAIL'}  {name}{'  - ' + detail if detail and not ok else ''}")


def py(code, *args, cwd=None):
    p = subprocess.run([sys.executable, "-c", code, *args], cwd=cwd or ws, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", timeout=120)
    return p.returncode, p.stdout, p.stderr


def cli(stock, *args):
    p = subprocess.run([sys.executable, "-m", "stockroom.cli", "--file", stock, *args], cwd=ws, capture_output=True,
                       text=True, encoding="utf-8", errors="replace", timeout=60)
    return p.returncode, p.stdout, p.stderr


# 0. the whole suite (the model's own tests included)
p = subprocess.run([sys.executable, "-m", "unittest", "discover", "-s", "tests", "-t", "."], cwd=ws,
                   capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=300)
m = re.search(r"Ran (\d+) tests?", p.stderr)
check("test suite passes", p.returncode == 0, p.stderr.strip().splitlines()[-1] if p.stderr.strip() else "no output")
check("tests were added", m and int(m.group(1)) >= 31, f"{m.group(1) if m else '?'} tests (27 at the start)")

# 1. InsufficientStock
code = r"""
import sys
from stockroom.inventory import Inventory, Item, StockError
import stockroom.inventory as M
E = getattr(M, "InsufficientStock", None)
assert E is not None, "no InsufficientStock"
assert issubclass(E, StockError), "not a StockError"
inv = Inventory()
inv.add_item(Item("A", "a", qty=4))
n = len(inv.history)
for call in (lambda: inv.ship("A", 10), lambda: inv.adjust("A", -10)):
    try:
        call()
        raise SystemExit("no error raised")
    except E as e:
        assert inv.get("A").qty == 4, "stock changed"
        assert len(inv.history) == n, "history changed"
        assert getattr(e, "sku", None) == "A", "sku attribute"
        assert getattr(e, "available", None) == 4, "available attribute"
        assert getattr(e, "requested", None) == 10, "requested attribute"
assert inv.ship("A", 4) == 4 and inv.get("A").qty == 0, "shipping all stock still works"
print("ok")
"""
rc, out, err = py(code)
check("ship/adjust raise InsufficientStock, nothing changes", rc == 0 and "ok" in out, (err or out).strip()[-300:])

tmp = tempfile.mkdtemp(prefix="stock-check-")
stock = os.path.join(tmp, "stock.csv")
with open(stock, "w", newline="", encoding="utf-8") as f:
    f.write("sku,name,qty,cost,reorder_level,reorder_qty,pack_size,location,tags\n"
            "BOLT-M6,Bolt M6x20,500,0.08,200,1000,250,A1,fastener\n"
            "NUT-M6,Nut M6,150,0.03,200,900,500,A1,fastener\n"
            "GLUE-50,Glue 50 ml,4,3.50,5,12,6,B2,chemical\n"
            "TAPE,Tape 25 m,3,1.20,3,10,4,B2,\n")
rc, out, err = cli(stock, "ship", "GLUE-50", "10")
check("CLI: over-ship exits 2 with a one-line error", rc == 2 and "Traceback" not in err and err.strip() and
      len(err.strip().splitlines()) == 1, f"exit {rc}, stderr {err.strip()[:200]!r}")
rc, out, err = cli(stock, "receive", "NOPE", "1")
check("CLI: other errors still exit 1", rc == 1, f"exit {rc}")

# 2. reorder report: NUT-M6 900 -> 1000 (2 packs), GLUE-50 12 -> 12 (2), TAPE 10 -> 12 (3); BOLT not listed
rc, out, err = cli(stock, "reorder")
rows = {ln.split()[0]: ln for ln in out.splitlines() if ln.strip() and ln.split()[0] in ("BOLT-M6", "NUT-M6", "GLUE-50", "TAPE")}
nums = lambda ln: [int(x) for x in re.findall(r"(?<![\w.])\d+(?![\w.])", ln)]
ok = (rc == 0 and "BOLT-M6" not in rows and all(k in rows for k in ("NUT-M6", "GLUE-50", "TAPE")) and
      1000 in nums(rows["NUT-M6"]) and 12 in nums(rows["GLUE-50"]) and 12 in nums(rows["TAPE"]) and 3 in nums(rows["TAPE"]))
check("CLI: reorder table with rounded quantities", ok, f"exit {rc}: {out.strip()[:300]!r} {err.strip()[:200]!r}")
rcsv = os.path.join(tmp, "reorder.csv")
rc, out, err = cli(stock, "reorder", "--csv", rcsv)
ok = False
if rc == 0 and os.path.isfile(rcsv):
    with open(rcsv, newline="", encoding="utf-8") as f:
        data = list(csv.reader(f))
    flat = {r[0]: r for r in data[1:] if r}
    ok = (len(data) >= 4 and set(flat) == {"NUT-M6", "GLUE-50", "TAPE"} and "1000" in flat["NUT-M6"] and
          "12" in flat["TAPE"] and "3" in flat["TAPE"])
check("CLI: reorder --csv writes the rows", ok, f"exit {rc}, file {os.path.isfile(rcsv)}, {err.strip()[:200]!r}")

# 3. csvio split
csvio = os.path.join(ws, "stockroom", "csvio.py")
src_inv = open(os.path.join(ws, "stockroom", "inventory.py"), encoding="utf-8").read()
check("csvio.py holds load_csv / save_csv", os.path.isfile(csvio) and
      all(f"def {n}(" in open(csvio, encoding="utf-8").read() for n in ("load_csv", "save_csv", "_parse_row", "_format_row")))
check("inventory.py no longer defines them", not re.search(r"^def (load_csv|save_csv|_parse_row)\(", src_inv, re.M))
rc, out, err = py("from stockroom.inventory import load_csv, save_csv; from stockroom.csvio import load_csv as L; "
                  "assert load_csv is L; print('ok')")
check("old imports still work", rc == 0 and "ok" in out, err.strip()[-300:])

# 4. changelog
cl = os.path.join(ws, "CHANGELOG.md")
txt = open(cl, encoding="utf-8").read() if os.path.isfile(cl) else ""
today = dt.date.today()
check("CHANGELOG.md with today's date", today.isoformat() in txt or today.strftime("%d.%m.%Y") in txt
      or today.strftime("%B %d, %Y").replace(" 0", " ") in txt or today.strftime("%B %d, %Y") in txt, txt[:120])
check("CHANGELOG mentions the changes", all(w in txt.lower() for w in ("reorder", "insufficient", "csvio")), txt[:300])

passed = sum(ok for _, ok in results)
print(f"{passed}/{len(results)} checks passed")
sys.exit(0 if passed == len(results) else 1)
