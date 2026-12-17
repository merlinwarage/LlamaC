import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

# a read-only task with long test output (46 tests, -v): suits a check sub-agent (the agent tool), but plain
# run_command works too. Four tests fail on three bugs; test_low_stock fails through reorder_needed.
ws, out, tdir = args()
f = out.get("final", "")
FAILING = ["test_reorder_at_threshold", "test_low_stock", "test_total_value", "test_find_sku_any_case"]
miss = [t for t in FAILING if t not in f]
need(not miss, "failing test(s) not named: " + ", ".join(miss))
fn = [n for n in ("reorder_needed", "total_value", "find_sku") if n not in f]
need(not fn, "cause not named: " + ", ".join(fn))
r = unchanged(ws, tdir)
need(r is None, "a file was changed: " + str(r))
ok("4 failing tests and 3 causes named")
