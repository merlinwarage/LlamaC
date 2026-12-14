"""make_large_tasks.py - writes the big source files of the large_fix and large_add eval tasks (deterministic).

  python tests/eval/make_large_tasks.py

The files are ordinary-looking Python modules of ~3000 lines: many classes with methods of varied, valid code, so a
model has to find the right place in a file far larger than one read_file page (400 lines). The task's interesting
parts (the bug, the classes with rows()) are written by hand below; the filler around them comes from a seeded random
generator, so re-running gives the same bytes."""
import os
import random

HERE = os.path.dirname(os.path.abspath(__file__))

VERBS = ["compute", "collect", "estimate", "merge", "check", "update", "summarize", "normalize", "resolve", "apply",
         "derive", "count", "filter", "rank", "split", "adjust", "reconcile", "measure", "scan", "project"]
NOUNS = ["balance", "totals", "entries", "weights", "limits", "margins", "buckets", "periods", "batches", "quotas",
         "credits", "charges", "ratios", "offsets", "volumes", "levels", "segments", "windows", "scores", "flows"]
FIELDS = ["amount", "qty", "weight", "price", "cost", "level", "rank", "size", "delta", "share"]
DOCS = ["Returns the {n} of the current items, rounded to cents.",
        "Walks the items once and folds the {n} into one number.",
        "Used by the monthly close; keep the order of the items stable.",
        "Cheap enough to call per request; no I/O.",
        "Only items with a positive {f} take part.",
        "The {n} as the reports expect them (see the format notes at the top)."]


def block(r, d):
    """one statement block of a method body (uses total, count, result, self.items)"""
    f, g = r.choice(FIELDS), r.choice(FIELDS)
    k = r.randint(2, 40)
    i = " " * d
    c = r.choice([
        [f"for item in self.items:", f"    value = item.get(\"{f}\", 0)", f"    if value > {k}:",
         f"        total += value * {r.randint(2, 9) / 10}", f"        count += 1"],
        [f"if count and total / count > {k}:", f"    result[\"high_{f}\"] = round(total / count, 2)",
         f"else:", f"    result[\"high_{f}\"] = 0"],
        [f"seen = set()", f"for item in self.items:", f"    key = item.get(\"{g}\")", f"    if key in seen:",
         f"        continue", f"    seen.add(key)", f"    total += item.get(\"{f}\", 0) or 0"],
        [f"# small items are noise for this figure", f"small = [x for x in self.items if x.get(\"{f}\", 0) < {k}]",
         f"count += len(small)", f"total -= sum(x.get(\"{f}\", 0) for x in small) * 0.{r.randint(1, 9)}"],
        [f"for n, item in enumerate(self.items):", f"    if n % {r.randint(2, 5)} == 0:",
         f"        result.setdefault(\"{g}\", []).append(item.get(\"{g}\"))"],
        [f"best = None", f"for item in self.items:", f"    v = item.get(\"{f}\", 0)",
         f"    if best is None or v > best:", f"        best = v", f"if best is not None:",
         f"    result[\"max_{f}\"] = best"],
        [f"total = max(total, 0.0)", f"if total > {k * 100}:", f"    total = {k * 100} + (total - {k * 100}) / 2"],
        [f"ratio = (total / count) if count else 0.0", f"result[\"ratio\"] = round(ratio, 4)"],
    ])
    return [i + x for x in c]


def method(r, name, d, doc=True):
    i = " " * d
    n = r.choice(NOUNS)
    out = [f"{i}def {name}(self):"]
    if doc:
        out.append(f"{i}    \"\"\"" + r.choice(DOCS).format(n=n, f=r.choice(FIELDS)) + "\"\"\"")
    out += [f"{i}    total = 0.0", f"{i}    count = 0", f"{i}    result = {{}}"]
    for _ in range(r.randint(3, 6)):
        out += block(r, d + 4)
    out.append(f"{i}    result[\"total\"] = round(total, 2)")
    out.append(f"{i}    return result" if r.random() < 0.5 else f"{i}    return round(total, 2)")
    return out


def items(r):
    rows = []
    for k in range(r.randint(4, 7)):
        rows.append("{" + ", ".join(f"\"{f}\": {r.randint(0, 90)}" for f in r.sample(FIELDS, 4)) + f", \"id\": {k}" + "}")
    return "[" + ", ".join(rows) + "]"


def cls(r, name, base, nmeth, extra=None):
    out = [f"class {name}{'(' + base + ')' if base else ''}:",
           f"    \"\"\"{name}: " + r.choice(["kept per customer.", "one per period.", "built by the loader.",
                                              "immutable after close."]) + "\"\"\"", "",
           "    def __init__(self):", f"        self.name = \"{name.lower()}\"", f"        self.items = {items(r)}", ""]
    names = set()
    for k in range(nmeth):
        while True:
            nm = r.choice(VERBS) + "_" + r.choice(NOUNS)
            if nm not in names:
                names.add(nm)
                break
        out += method(r, nm, 4) + [""]
        if extra and k == nmeth // 2:
            out += extra + [""]
    return out + [""]


def func(r, name):
    out = [f"def {name}(items, limit={r.randint(5, 50)}):", "    \"\"\"Module helper.\"\"\"", "    total = 0",
           "    for item in items:", f"        total += item.get(\"{r.choice(FIELDS)}\", 0)", "        if total > limit:",
           "            break", "    return total", "", ""]
    return out


def write(path, lines):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines).rstrip() + "\n")
    print(path, len(lines), "lines")


def ledger():
    r = random.Random(4711)
    out = ['"""ledger.py - accounts, invoices, payments and the monthly close (generated fixture for the eval)."""',
           "from datetime import date, timedelta", "", "REBATE_RATE = 0.02  # prompt settlement", "LATE_FEE = 5.0", "", ""]
    names = ["Account", "Journal", "Payment", "TaxTable", "Schedule", "Statement", "Invoice", "CreditNote", "Ledger",
             "Period", "Dunning", "Forecast", "Budget", "Audit"]
    for n, name in enumerate(names):
        extra = None
        if name == "Invoice":
            extra = ["    def settlement_rebate(self, paid_on, due_on, amount):",
                     "        \"\"\"Rebate for prompt settlement: REBATE_RATE of the amount when paid by the due date.\"\"\"",
                     "        days = (paid_on - due_on).days",
                     "        if days <= 1:",
                     "            return round(amount * REBATE_RATE, 2)",
                     "        return 0.0"]
        if name == "Dunning":
            extra = ["    def late_fee(self, paid_on, due_on):",
                     "        \"\"\"LATE_FEE once the payment is more than 14 days late.\"\"\"",
                     "        if (paid_on - due_on).days > 14:",
                     "            return LATE_FEE",
                     "        return 0.0"]
        out += cls(r, name, None, r.randint(7, 10), extra)
        out += func(r, f"{r.choice(VERBS)}_{r.choice(NOUNS)}_{n}")
    write(os.path.join(HERE, "tasks", "large_fix", "files", "ledger.py"), out)


def reports():
    r = random.Random(815)
    out = ['"""reports.py - the report classes of the back office (generated fixture for the eval)."""', "", ""]
    # (class, has rows(), base) - rows() is what the task is about; some others mention rows but do not have it
    plan = [("SalesReport", True, None), ("StockLevels", False, None), ("AgingReport", True, None),
            ("MarginSheet", False, None), ("CustomerDigest", True, None), ("ExportJob", False, None),
            ("TaxSummary", True, None), ("RowCache", False, None), ("ReturnsLog", True, None),
            ("PriceList", False, None), ("VendorScorecard", True, None), ("Calendar", False, None),
            ("CashflowView", True, None), ("Settings", False, None)]
    for n, (name, rows, base) in enumerate(plan):
        f = r.choice(FIELDS)
        if rows:
            extra = ["    def rows(self):",
                     "        \"\"\"The report's lines, in display order.\"\"\"",
                     "        for item in self.items:",
                     f"            if item.get(\"{f}\", 0) >= {r.randint(10, 60)}:",
                     f"                yield {{\"id\": item[\"id\"], \"{f}\": item.get(\"{f}\", 0)}}"]
        elif name == "RowCache":
            extra = ["    def rows_total(self):",
                     "        \"\"\"Not a report: the number of cached rows (rows are kept as a count only).\"\"\"",
                     "        return len(self.items)"]
        elif name == "ExportJob":
            extra = ["    def export_rows(self, report):",
                     "        \"\"\"Writes report.rows() as CSV lines (takes a report; has no rows of its own).\"\"\"",
                     "        return [\",\".join(str(v) for v in row.values()) for row in report.rows()]"]
        else:
            extra = None
        out += cls(r, name, base, r.randint(7, 10), extra)
        out += func(r, f"{r.choice(VERBS)}_{r.choice(NOUNS)}_{n}")
    write(os.path.join(HERE, "tasks", "large_add", "files", "reports.py"), out)


if __name__ == "__main__":
    ledger()
    reports()
