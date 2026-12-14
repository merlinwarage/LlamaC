"""Command line: python -m stockroom.cli [--file stock.csv] <command> ..."""
import argparse
import os
import sys

from stockroom.inventory import Inventory, Item, StockError, load_csv, save_csv
from stockroom import reports


def build_parser():
    p = argparse.ArgumentParser(prog="stockroom", description="Keeps the stock of a small stockroom in a CSV file.")
    p.add_argument("--file", default="stock.csv", help="inventory file (default: stock.csv)")
    sub = p.add_subparsers(dest="command", required=True)

    sub.add_parser("list", help="all items")

    a = sub.add_parser("add", help="a new item")
    a.add_argument("sku")
    a.add_argument("name")
    a.add_argument("--qty", type=int, default=0)
    a.add_argument("--cost", type=float, default=0.0)
    a.add_argument("--level", type=int, default=0, help="reorder level")
    a.add_argument("--reorder-qty", type=int, default=0)
    a.add_argument("--pack", type=int, default=1, help="supplier pack size")
    a.add_argument("--location", default="")
    a.add_argument("--tags", default="", help="separated by ';'")

    for name, text in (("receive", "units delivered"), ("ship", "units sent out")):
        s = sub.add_parser(name, help=text)
        s.add_argument("sku")
        s.add_argument("qty", type=int)
        s.add_argument("--note", default="")

    s = sub.add_parser("adjust", help="correct the stock after a count")
    s.add_argument("sku")
    s.add_argument("delta", type=int)
    s.add_argument("--note", default="")

    s = sub.add_parser("move", help="change an item's location")
    s.add_argument("sku")
    s.add_argument("location")

    s = sub.add_parser("search", help="items by SKU, name or tag")
    s.add_argument("text")

    sub.add_parser("low", help="items at or below their reorder level")
    sub.add_parser("value", help="stock value per location")
    sub.add_parser("tags", help="items per tag")
    return p


def print_items(items):
    rows = [(i.sku, i.name, i.qty, f"{i.cost:.2f}", i.location or "-", ";".join(i.tags)) for i in items]
    if rows:
        print(reports.format_table(["SKU", "Name", "Qty", "Cost", "Location", "Tags"], rows, right=(2, 3)))
    else:
        print("No items.")


def run(inv, args):
    """Runs one command. Returns True when the inventory changed (and must be saved)."""
    c = args.command
    if c == "list":
        print_items(list(inv))
    elif c == "add":
        tags = [t.strip() for t in args.tags.split(";") if t.strip()]
        inv.add_item(Item(args.sku, args.name, args.qty, args.cost, args.level, args.reorder_qty, args.pack,
                          args.location, tags))
        print(f"added {args.sku}")
        return True
    elif c == "receive":
        print(f"{args.sku}: {inv.receive(args.sku, args.qty, args.note)} in stock")
        return True
    elif c == "ship":
        shipped = inv.ship(args.sku, args.qty, args.note)
        print(f"{args.sku}: shipped {shipped}, {inv.get(args.sku).qty} left")
        return True
    elif c == "adjust":
        print(f"{args.sku}: {inv.adjust(args.sku, args.delta, args.note)} in stock")
        return True
    elif c == "move":
        old = inv.move(args.sku, args.location)
        print(f"{args.sku}: {old or '-'} -> {args.location}")
        return True
    elif c == "search":
        print_items(inv.search(args.text))
    elif c == "low":
        print(reports.low_stock_report(inv))
    elif c == "value":
        print(reports.valuation_report(inv))
    elif c == "tags":
        for tag, n in reports.tag_counts(inv):
            print(f"{n:4d}  {tag}")
    return False


def main(argv=None):
    args = build_parser().parse_args(argv)
    try:
        inv = load_csv(args.file) if os.path.exists(args.file) else Inventory()
        if run(inv, args):
            save_csv(inv, args.file)
    except (StockError, ValueError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
