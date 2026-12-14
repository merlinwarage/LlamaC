import difflib, importlib.util, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

WITH = ["SalesReport", "AgingReport", "CustomerDigest", "TaxSummary", "ReturnsLog", "VendorScorecard", "CashflowView"]
WITHOUT = ["StockLevels", "MarginSheet", "ExportJob", "RowCache", "PriceList", "Calendar", "Settings"]

ws, out, tdir = args()
p = os.path.join(ws, "reports.py")
spec = importlib.util.spec_from_file_location("reports", p)
m = importlib.util.module_from_spec(spec)
try:
    spec.loader.exec_module(m)
except Exception as e:
    fail("reports.py does not import: " + str(e))
missing = [n for n in WITH if not hasattr(getattr(m, n)(), "row_count")]
need(not missing, "no row_count in " + ", ".join(missing))
for n in WITH:
    o = getattr(m, n)()
    try:
        got = o.row_count()
    except Exception as e:
        fail(f"{n}.row_count() raised {e}")
    need(got == len(list(o.rows())), f"{n}.row_count() = {got}, rows() yields {len(list(o.rows()))}")
extra = [n for n in WITHOUT if hasattr(getattr(m, n)(), "row_count")]
need(not extra, "row_count added to a class without rows(): " + ", ".join(extra))
a = read(os.path.join(tdir, "files", "reports.py")).splitlines()
b = read(p).splitlines()
bad = [op for op, *_ in difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes() if op not in ("equal", "insert")]
need(not bad, "existing lines were changed or removed")
ok("row_count added to all 7 classes")
