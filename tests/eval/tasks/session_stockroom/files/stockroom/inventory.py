"""Stock records for a small stockroom: items, stock movements and CSV storage."""
import csv
import datetime as _dt
import os
import tempfile
from dataclasses import dataclass, field


class StockError(Exception):
    """Base class of the errors raised for invalid stock operations."""


class UnknownItem(StockError):
    def __init__(self, sku):
        super().__init__(f"unknown item: {sku}")
        self.sku = sku


class DuplicateItem(StockError):
    def __init__(self, sku):
        super().__init__(f"item already exists: {sku}")
        self.sku = sku


class CsvFormatError(StockError):
    def __init__(self, line, message):
        super().__init__(f"line {line}: {message}")
        self.line = line


@dataclass
class Item:
    sku: str
    name: str
    qty: int = 0
    cost: float = 0.0
    reorder_level: int = 0
    reorder_qty: int = 0
    pack_size: int = 1
    location: str = ""
    tags: list = field(default_factory=list)

    def value(self):
        """Stock value of this item (quantity times unit cost), rounded to cents."""
        return round(self.qty * self.cost, 2)

    def needs_reorder(self):
        return self.qty <= self.reorder_level

    def has_tag(self, tag):
        tag = tag.lower()
        return any(t.lower() == tag for t in self.tags)

    def validate(self):
        """Raises ValueError when a field is out of range."""
        if not self.sku or any(c.isspace() for c in self.sku):
            raise ValueError(f"invalid sku: {self.sku!r}")
        if not self.name.strip():
            raise ValueError(f"{self.sku}: name is empty")
        if self.qty < 0:
            raise ValueError(f"{self.sku}: negative quantity")
        if self.cost < 0:
            raise ValueError(f"{self.sku}: negative cost")
        if self.reorder_level < 0 or self.reorder_qty < 0:
            raise ValueError(f"{self.sku}: negative reorder settings")
        if self.pack_size < 1:
            raise ValueError(f"{self.sku}: pack size must be at least 1")


@dataclass
class Movement:
    when: _dt.datetime
    sku: str
    kind: str  # "receive", "ship", "adjust" or "move"
    delta: int
    note: str = ""


class Inventory:
    """The items of one stockroom, by SKU, with a log of every stock movement."""

    def __init__(self, clock=None):
        self._items = {}
        self.history = []
        self._clock = clock or _dt.datetime.now

    def __len__(self):
        return len(self._items)

    def __iter__(self):
        return iter(sorted(self._items.values(), key=lambda i: i.sku))

    def __contains__(self, sku):
        return sku in self._items

    # ----- items -----

    def add_item(self, item):
        item.validate()
        if item.sku in self._items:
            raise DuplicateItem(item.sku)
        self._items[item.sku] = item
        if item.qty:
            self._log(item.sku, "receive", item.qty, "initial stock")
        return item

    def remove_item(self, sku, force=False):
        """Removes an item; refused while it still has stock unless force is set."""
        item = self.get(sku)
        if item.qty and not force:
            raise StockError(f"{sku} still has {item.qty} in stock")
        del self._items[sku]
        return item

    def get(self, sku):
        try:
            return self._items[sku]
        except KeyError:
            raise UnknownItem(sku) from None

    # ----- stock movements -----

    def _log(self, sku, kind, delta, note=""):
        self.history.append(Movement(self._clock(), sku, kind, delta, note))

    def receive(self, sku, qty, note=""):
        """Adds qty units from a delivery. Returns the new quantity."""
        if qty <= 0:
            raise ValueError("received quantity must be positive")
        item = self.get(sku)
        item.qty += qty
        self._log(sku, "receive", qty, note)
        return item.qty

    def ship(self, sku, qty, note=""):
        """Takes qty units out for an order. Returns the number of units shipped."""
        if qty <= 0:
            raise ValueError("shipped quantity must be positive")
        item = self.get(sku)
        taken = min(qty, item.qty)
        item.qty -= taken
        self._log(sku, "ship", -taken, note)
        return taken

    def adjust(self, sku, delta, note=""):
        """Corrects the stock after a count (delta may be negative). Returns the new quantity."""
        item = self.get(sku)
        new = item.qty + delta
        if new < 0:
            new = 0
        self._log(sku, "adjust", new - item.qty, note)
        item.qty = new
        return item.qty

    def move(self, sku, location, note=""):
        item = self.get(sku)
        old = item.location
        item.location = location
        self._log(sku, "move", 0, note or f"{old or '-'} -> {location}")
        return old

    def bulk_receive(self, lines):
        """Receives a delivery note: one "SKU QTY" per line, '#' starts a comment. Returns units received."""
        total = 0
        for n, line in enumerate(lines, 1):
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            parts = line.split()
            if len(parts) != 2 or not parts[1].isdigit():
                raise ValueError(f"delivery line {n}: expected 'SKU QTY', got {line!r}")
            total += int(parts[1])
            self.receive(parts[0], int(parts[1]), note=f"delivery line {n}")
        return total

    # ----- queries -----

    def search(self, text):
        """Items whose SKU, name or a tag contains text (case ignored)."""
        text = text.lower()
        return [i for i in self if text in i.sku.lower() or text in i.name.lower()
                or any(text in t.lower() for t in i.tags)]

    def by_location(self):
        out = {}
        for item in self:
            out.setdefault(item.location or "(none)", []).append(item)
        return out

    def total_value(self):
        return round(sum(i.value() for i in self), 2)

    def movements(self, sku=None, since=None):
        return [m for m in self.history
                if (sku is None or m.sku == sku) and (since is None or m.when >= since)]


# ----- CSV storage -----

FIELDS = ["sku", "name", "qty", "cost", "reorder_level", "reorder_qty", "pack_size", "location", "tags"]


def _parse_int(text, name, line):
    try:
        return int(text.strip() or "0")
    except ValueError:
        raise CsvFormatError(line, f"{name} is not a whole number: {text!r}") from None


def _parse_row(row, line):
    missing = [f for f in ("sku", "name") if not (row.get(f) or "").strip()]
    if missing:
        raise CsvFormatError(line, "missing " + ", ".join(missing))
    try:
        cost = float((row.get("cost") or "0").strip() or "0")
    except ValueError:
        raise CsvFormatError(line, f"cost is not a number: {row.get('cost')!r}") from None
    item = Item(
        sku=row["sku"].strip(),
        name=row["name"].strip(),
        qty=_parse_int(row.get("qty") or "", "qty", line),
        cost=cost,
        reorder_level=_parse_int(row.get("reorder_level") or "", "reorder_level", line),
        reorder_qty=_parse_int(row.get("reorder_qty") or "", "reorder_qty", line),
        pack_size=_parse_int(row.get("pack_size") or "1", "pack_size", line),
        location=(row.get("location") or "").strip(),
        tags=[t.strip() for t in (row.get("tags") or "").split(";") if t.strip()],
    )
    try:
        item.validate()
    except ValueError as e:
        raise CsvFormatError(line, str(e)) from None
    return item


def _format_row(item):
    return {
        "sku": item.sku,
        "name": item.name,
        "qty": str(item.qty),
        "cost": f"{item.cost:.2f}",
        "reorder_level": str(item.reorder_level),
        "reorder_qty": str(item.reorder_qty),
        "pack_size": str(item.pack_size),
        "location": item.location,
        "tags": ";".join(item.tags),
    }


def load_csv(path, clock=None):
    """Reads an inventory file written by save_csv (or by hand: unknown columns are ignored)."""
    inv = Inventory(clock=clock)
    with open(path, newline="", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        if not reader.fieldnames or "sku" not in reader.fieldnames:
            raise CsvFormatError(1, "no 'sku' column in the header")
        for n, row in enumerate(reader, 2):
            item = _parse_row(row, n)
            if item.sku in inv:
                raise CsvFormatError(n, f"duplicate sku {item.sku}")
            inv._items[item.sku] = item  # loading is not a stock movement: no history entry
    return inv


def save_csv(inv, path):
    """Writes the inventory atomically (a temporary file renamed over the old one)."""
    folder = os.path.dirname(os.path.abspath(path))
    fd, tmp = tempfile.mkstemp(prefix=".stock-", suffix=".csv", dir=folder)
    try:
        with os.fdopen(fd, "w", newline="", encoding="utf-8") as f:
            w = csv.DictWriter(f, fieldnames=FIELDS)
            w.writeheader()
            for item in inv:
                w.writerow(_format_row(item))
        os.replace(tmp, path)
    except BaseException:
        if os.path.exists(tmp):
            os.remove(tmp)
        raise
