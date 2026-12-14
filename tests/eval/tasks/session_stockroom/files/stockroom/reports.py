"""Text reports over an Inventory: low stock, valuation, movements."""


def format_table(headers, rows, right=()):
    """A plain text table. right: indexes of the columns aligned to the right (numbers)."""
    cells = [[str(c) for c in headers]] + [[str(c) for c in r] for r in rows]
    widths = [max(len(r[i]) for r in cells) for i in range(len(headers))]
    lines = []
    for n, r in enumerate(cells):
        parts = [c.rjust(widths[i]) if i in right else c.ljust(widths[i]) for i, c in enumerate(r)]
        lines.append("  ".join(parts).rstrip())
        if n == 0:
            lines.append("  ".join("-" * w for w in widths))
    return "\n".join(lines)


def low_stock(inv):
    """Items at or below their reorder level, the largest shortfall first."""
    items = [i for i in inv if i.needs_reorder()]
    return sorted(items, key=lambda i: (i.qty - i.reorder_level, i.sku))


def low_stock_report(inv):
    items = low_stock(inv)
    if not items:
        return "No items at or below their reorder level."
    rows = [(i.sku, i.name, i.qty, i.reorder_level, i.location or "-") for i in items]
    return format_table(["SKU", "Name", "Qty", "Level", "Location"], rows, right=(2, 3))


def valuation_by_location(inv):
    """(location, item count, units, value) per location, sorted by location."""
    out = []
    for loc, items in sorted(inv.by_location().items()):
        out.append((loc, len(items), sum(i.qty for i in items), round(sum(i.value() for i in items), 2)))
    return out


def valuation_report(inv):
    rows = [(loc, n, units, f"{value:.2f}") for loc, n, units, value in valuation_by_location(inv)]
    rows.append(("TOTAL", len(inv), sum(i.qty for i in inv), f"{inv.total_value():.2f}"))
    return format_table(["Location", "Items", "Units", "Value"], rows, right=(1, 2, 3))


def movement_summary(inv, since=None):
    """Per SKU: units received, shipped and adjusted (net) since a time."""
    out = {}
    for m in inv.movements(since=since):
        s = out.setdefault(m.sku, {"received": 0, "shipped": 0, "adjusted": 0})
        if m.kind == "receive":
            s["received"] += m.delta
        elif m.kind == "ship":
            s["shipped"] -= m.delta
        elif m.kind == "adjust":
            s["adjusted"] += m.delta
    return out


def movement_report(inv, since=None):
    summary = movement_summary(inv, since)
    if not summary:
        return "No stock movements."
    rows = [(sku, s["received"], s["shipped"], s["adjusted"]) for sku, s in sorted(summary.items())]
    return format_table(["SKU", "In", "Out", "Adjusted"], rows, right=(1, 2, 3))


def tag_counts(inv):
    """Number of items per tag (case ignored), the most common first."""
    counts = {}
    for item in inv:
        for t in item.tags:
            counts[t.lower()] = counts.get(t.lower(), 0) + 1
    return sorted(counts.items(), key=lambda kv: (-kv[1], kv[0]))
