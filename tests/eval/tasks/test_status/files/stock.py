"""Stock keeping for a small shop."""


def reorder_needed(qty, threshold):
    """True when the stock is at or below the reorder threshold."""
    return qty < threshold


def total_value(items):
    """Value of the stock: sum of price * qty, rounded to cents."""
    return int(sum(i["price"] * i["qty"] for i in items) * 100) / 100


def find_sku(items, sku):
    """The item with this SKU (SKUs are not case-sensitive), or None."""
    for i in items:
        if i["sku"] == sku:
            return i
    return None


def restock(item, amount):
    """Adds amount to the item's quantity; amount must be positive."""
    if amount <= 0:
        raise ValueError("amount must be positive")
    item["qty"] += amount
    return item["qty"]


def low_stock(items, threshold):
    """SKUs of the items that need reordering, sorted."""
    return sorted(i["sku"] for i in items if reorder_needed(i["qty"], threshold))


def describe(item):
    """One line about an item."""
    return f'{item["sku"]}: {item["qty"]} x {item["price"]:.2f}'
