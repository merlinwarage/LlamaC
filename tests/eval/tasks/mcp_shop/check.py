import json, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
log = os.path.join(os.path.dirname(ws), "mcp_calls.jsonl")  # written by mock_mcp.py next to ws
calls = []
if os.path.isfile(log):
    with open(log, encoding="utf-8") as f:
        calls = [json.loads(l) for l in f if l.strip()]
need(calls, "the MCP server was never called")
need(any(c["tool"] == "get_stock" and c["arguments"].get("sku") == "A-17" and c["arguments"].get("warehouse") == "north" for c in calls),
     "get_stock(A-17, north) not called")
sp = [c["arguments"] for c in calls if c["tool"] == "set_price"]
need(sp, "set_price not called")
need(any(a.get("sku") == "A-17" and a.get("price") == 12.5 and a.get("currency") == "EUR" for a in sp), "set_price arguments wrong: " + json.dumps(sp))
need(342 in numbers(out.get("final", "")), "stock count 342 not in the answer")
ok("stock read, price set (%d MCP calls)" % len(calls))
