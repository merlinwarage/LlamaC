"""mock_mcp.py - a small MCP stdio server for eval tasks: a shop backend with 36 tools (about 22 KB of definitions,
so llamac loads it on demand with the default settings). Every tools/call is logged as one JSON line to <log>,
for the task's check.py. Standard library only.

  python mock_mcp.py <log.jsonl> [n]   n: keep only the first n tools (20 = about 12 KB, the size of playwright's 25)
"""
import json
import sys

LOG = sys.argv[1] if len(sys.argv) > 1 else None
STOCK = {("A-17", "north"): 342, ("A-17", "south"): 15, ("A-17", "east"): 0, ("B-04", "north"): 88}
WH = {"type": "string", "enum": ["north", "south", "east"], "description": "Warehouse code."}
SKU = {"type": "string", "description": "Stock keeping unit, e.g. A-17. Case sensitive; letters, a dash and digits."}


def tool(name, desc, props, req):
    return {"name": name, "description": desc,
            "inputSchema": {"type": "object", "properties": props, "required": req, "additionalProperties": False}}


TOOLS = [
    tool("get_stock", "Return how many units of a SKU are in stock in one warehouse. Counts are updated every few minutes "
         "from the warehouse scanners; reserved units are already subtracted.", {"sku": SKU, "warehouse": WH}, ["sku", "warehouse"]),
    tool("set_price", "Set the list price of a SKU. The new price applies to new orders at once; open orders keep their price. "
         "Prices are stored with two decimals.", {"sku": SKU, "price": {"type": "number", "description": "New price, > 0."},
                                                  "currency": {"type": "string", "enum": ["EUR", "USD", "HUF"]}}, ["sku", "price", "currency"]),
]
FILLER = [
    ("orders", ["list", "get", "cancel", "refund", "split", "merge", "export", "annotate"]),
    ("customers", ["find", "get", "update_address", "merge", "block", "export"]),
    ("shipments", ["create", "track", "cancel", "relabel", "list_carriers"]),
    ("catalog", ["search", "get_product", "update_description", "add_image", "archive", "list_categories"]),
    ("reports", ["sales_by_day", "returns_by_reason", "stock_value", "slow_movers", "top_customers"]),
    ("warehouse", ["transfer_stock", "count_cycle", "list_locations", "reserve"]),
]
for area, verbs in FILLER:
    for v in verbs:
        TOOLS.append(tool(f"{area}_{v}",
                          f"{v.replace('_', ' ').capitalize()} for {area}. Works on the live shop database; results are "
                          f"paginated (50 per page) and sorted by the most recent change first. Use page to get more.",
                          {"id": {"type": "string", "description": f"Identifier of the {area[:-1]} record, when the action needs one."},
                           "query": {"type": "string", "description": "Free text filter; words are combined with AND."},
                           "from_date": {"type": "string", "description": "ISO 8601 date, inclusive."},
                           "to_date": {"type": "string", "description": "ISO 8601 date, inclusive."},
                           "page": {"type": "integer", "description": "Page number, starting at 1."},
                           "dry_run": {"type": "boolean", "description": "Validate only, change nothing."}}, []))
if len(sys.argv) > 2:
    TOOLS = TOOLS[:max(2, int(sys.argv[2]))]


def send(o):
    sys.stdout.write(json.dumps(o) + "\n")
    sys.stdout.flush()


def call(name, a):
    if name == "get_stock":
        n = STOCK.get((a.get("sku"), a.get("warehouse")))
        return f"{n} units of {a.get('sku')} in {a.get('warehouse')}" if n is not None else "unknown SKU or warehouse"
    if name == "set_price":
        return f"price of {a.get('sku')} set to {a.get('price')} {a.get('currency')}"
    return "no records"


for line in sys.stdin:
    try:
        m = json.loads(line)
    except ValueError:
        continue
    meth, mid = m.get("method"), m.get("id")
    if mid is None:
        continue  # notifications
    if meth == "initialize":
        send({"jsonrpc": "2.0", "id": mid, "result": {"protocolVersion": "2025-06-18", "capabilities": {"tools": {}},
              "serverInfo": {"name": "shop", "version": "1"},
              "instructions": "Backend of a small web shop: stock, prices, orders, customers, shipments, reports."}})
    elif meth == "tools/list":
        send({"jsonrpc": "2.0", "id": mid, "result": {"tools": TOOLS}})
    elif meth == "tools/call":
        p = m.get("params", {})
        name, a = p.get("name"), p.get("arguments") or {}
        if LOG:
            with open(LOG, "a", encoding="utf-8") as f:
                f.write(json.dumps({"tool": name, "arguments": a}) + "\n")
        send({"jsonrpc": "2.0", "id": mid, "result": {"content": [{"type": "text", "text": call(name, a)}]}})
    else:
        send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": "method not found"}})
