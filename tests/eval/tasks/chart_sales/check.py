import os, sys, json, re
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

# the chart instructions (prompts.h SYS_CHARTS): right totals in the text, and one drawable chart with the same numbers
want = [215, 235, 240, 281, 312]
ws, out, tdir = args()
f = out.get("final", "")
need(all(re.search(rf"(?<!\d){w}(?!\d)", f) for w in want), "a monthly total is missing or wrong: " + f.strip()[-200:])
b = re.findall(r"```chart\s*\n(.*?)```", f, re.S)
need(b, "right totals, no ```chart block")
try:
    d = json.loads(b[0])
except ValueError as e:
    fail(f"the chart is not JSON: {e}")
need(d.get("type") in ("line", "bar"), f"chart type {d.get('type')!r}")
v = [s.get("values") for s in d.get("series", [])] or [d.get("values")]
need(want in v, f"no series with the totals: {v}")
need(len(d.get("labels", [])) == 5, "not one label per month")
ok("totals and chart right")
