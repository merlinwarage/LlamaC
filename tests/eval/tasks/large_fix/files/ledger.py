"""ledger.py - accounts, invoices, payments and the monthly close (generated fixture for the eval)."""
from datetime import date, timedelta

REBATE_RATE = 0.02  # prompt settlement
LATE_FEE = 5.0


class Account:
    """Account: immutable after close."""

    def __init__(self):
        self.name = "account"
        self.items = [{"level": 2, "share": 54, "amount": 38, "weight": 88, "id": 0}, {"level": 89, "delta": 20, "cost": 4, "qty": 69, "id": 1}, {"delta": 79, "level": 13, "weight": 29, "price": 35, "id": 2}, {"amount": 84, "weight": 0, "delta": 0, "share": 31, "id": 3}]

    def merge_limits(self):
        """Returns the levels of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("price", 0) < 22]
        count += len(small)
        total -= sum(x.get("price", 0) for x in small) * 0.6
        best = None
        for item in self.items:
            v = item.get("cost", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_cost"] = best
        total = max(total, 0.0)
        if total > 2100:
            total = 2100 + (total - 2100) / 2
        total = max(total, 0.0)
        if total > 3700:
            total = 3700 + (total - 3700) / 2
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 5]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.1
        result["total"] = round(total, 2)
        return round(total, 2)

    def update_scores(self):
        """Returns the credits of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 600:
            total = 600 + (total - 600) / 2
        total = max(total, 0.0)
        if total > 1200:
            total = 1200 + (total - 1200) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("weight", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_weight"] = best
        result["total"] = round(total, 2)
        return result

    def merge_credits(self):
        """Only items with a positive share take part."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("level", 0) or 0
        for item in self.items:
            value = item.get("weight", 0)
            if value > 27:
                total += value * 0.3
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        total = max(total, 0.0)
        if total > 3100:
            total = 3100 + (total - 3100) / 2
        total = max(total, 0.0)
        if total > 3400:
            total = 3400 + (total - 3400) / 2
        result["total"] = round(total, 2)
        return round(total, 2)

    def check_weights(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 7]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.3
        if count and total / count > 34:
            result["high_rank"] = round(total / count, 2)
        else:
            result["high_rank"] = 0
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        if count and total / count > 38:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def rank_periods(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 27:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        seen = set()
        for item in self.items:
            key = item.get("rank")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        if count and total / count > 16:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def measure_volumes(self):
        """Only items with a positive rank take part."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 7:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        total = max(total, 0.0)
        if total > 900:
            total = 900 + (total - 900) / 2
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("level", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("rank")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("weight", 0) < 21]
        count += len(small)
        total -= sum(x.get("weight", 0) for x in small) * 0.5
        result["total"] = round(total, 2)
        return round(total, 2)

    def scan_volumes(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("rank", []).append(item.get("rank"))
        for item in self.items:
            value = item.get("size", 0)
            if value > 8:
                total += value * 0.2
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 38]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.7
        total = max(total, 0.0)
        if total > 1400:
            total = 1400 + (total - 1400) / 2
        result["total"] = round(total, 2)
        return round(total, 2)

    def estimate_weights(self):
        """The periods as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 34:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("level", []).append(item.get("level"))
        best = None
        for item in self.items:
            v = item.get("delta", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_delta"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 29]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.2
        for item in self.items:
            value = item.get("level", 0)
            if value > 6:
                total += value * 0.7
                count += 1
        result["total"] = round(total, 2)
        return result


def summarize_ratios_0(items, limit=37):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("price", 0)
        if total > limit:
            break
    return total


class Journal:
    """Journal: built by the loader."""

    def __init__(self):
        self.name = "journal"
        self.items = [{"rank": 41, "cost": 5, "price": 66, "weight": 59, "id": 0}, {"price": 80, "amount": 20, "cost": 18, "level": 27, "id": 1}, {"weight": 72, "rank": 72, "delta": 66, "qty": 54, "id": 2}, {"size": 26, "level": 46, "share": 78, "cost": 19, "id": 3}]

    def project_windows(self):
        """Returns the charges of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 11:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        total = max(total, 0.0)
        if total > 1500:
            total = 1500 + (total - 1500) / 2
        total = max(total, 0.0)
        if total > 2400:
            total = 2400 + (total - 2400) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return round(total, 2)

    def summarize_periods(self):
        """Returns the weights of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("delta", 0)
            if value > 13:
                total += value * 0.9
                count += 1
        if count and total / count > 26:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        total = max(total, 0.0)
        if total > 3800:
            total = 3800 + (total - 3800) / 2
        result["total"] = round(total, 2)
        return result

    def update_credits(self):
        """Returns the limits of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 23]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.7
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("share", []).append(item.get("share"))
        result["total"] = round(total, 2)
        return round(total, 2)

    def collect_quotas(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("cost", 0)
            if value > 32:
                total += value * 0.2
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        if count and total / count > 18:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        if count and total / count > 24:
            result["high_rank"] = round(total / count, 2)
        else:
            result["high_rank"] = 0
        result["total"] = round(total, 2)
        return result

    def merge_totals(self):
        """Walks the items once and folds the balance into one number."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("level", 0)
            if value > 2:
                total += value * 0.8
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 37]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.6
        if count and total / count > 31:
            result["high_amount"] = round(total / count, 2)
        else:
            result["high_amount"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return result

    def project_ratios(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("qty", 0)
            if value > 30:
                total += value * 0.8
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("weight", 0) or 0
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("size", []).append(item.get("size"))
        result["total"] = round(total, 2)
        return round(total, 2)

    def summarize_buckets(self):
        """Returns the credits of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 5]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.3
        best = None
        for item in self.items:
            v = item.get("share", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_share"] = best
        best = None
        for item in self.items:
            v = item.get("weight", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_weight"] = best
        result["total"] = round(total, 2)
        return result

    def project_balance(self):
        """The entries as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("level", 0) or 0
        for item in self.items:
            value = item.get("level", 0)
            if value > 2:
                total += value * 0.7
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 9]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.3
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        for item in self.items:
            value = item.get("qty", 0)
            if value > 37:
                total += value * 0.5
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)


def adjust_totals_1(items, limit=43):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("weight", 0)
        if total > limit:
            break
    return total


class Payment:
    """Payment: built by the loader."""

    def __init__(self):
        self.name = "payment"
        self.items = [{"cost": 22, "rank": 25, "qty": 72, "amount": 35, "id": 0}, {"cost": 17, "price": 50, "delta": 81, "level": 19, "id": 1}, {"size": 4, "delta": 76, "price": 1, "level": 68, "id": 2}, {"price": 1, "level": 56, "qty": 47, "share": 39, "id": 3}, {"cost": 74, "price": 88, "weight": 36, "delta": 45, "id": 4}, {"delta": 85, "size": 70, "qty": 0, "weight": 2, "id": 5}]

    def adjust_buckets(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("delta", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_delta"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 35]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.5
        total = max(total, 0.0)
        if total > 2800:
            total = 2800 + (total - 2800) / 2
        result["total"] = round(total, 2)
        return result

    def scan_buckets(self):
        """Only items with a positive weight take part."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 11:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        if count and total / count > 34:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 4]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.3
        result["total"] = round(total, 2)
        return round(total, 2)

    def count_segments(self):
        """Returns the charges of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("price", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_price"] = best
        total = max(total, 0.0)
        if total > 1700:
            total = 1700 + (total - 1700) / 2
        best = None
        for item in self.items:
            v = item.get("price", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_price"] = best
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("size", []).append(item.get("size"))
        result["total"] = round(total, 2)
        return round(total, 2)

    def measure_scores(self):
        """Returns the charges of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("cost", 0) or 0
        if count and total / count > 10:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        result["total"] = round(total, 2)
        return result

    def collect_scores(self):
        """The periods as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 300:
            total = 300 + (total - 300) / 2
        total = max(total, 0.0)
        if total > 2900:
            total = 2900 + (total - 2900) / 2
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        result["total"] = round(total, 2)
        return round(total, 2)

    def compute_charges(self):
        """The batches as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 20:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        if count and total / count > 8:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("delta", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_delta"] = best
        if count and total / count > 8:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        result["total"] = round(total, 2)
        return result

    def normalize_entries(self):
        """Returns the entries of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("share", []).append(item.get("share"))
        for item in self.items:
            value = item.get("size", 0)
            if value > 23:
                total += value * 0.6
                count += 1
        total = max(total, 0.0)
        if total > 2400:
            total = 2400 + (total - 2400) / 2
        if count and total / count > 38:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        total = max(total, 0.0)
        if total > 3100:
            total = 3100 + (total - 3100) / 2
        result["total"] = round(total, 2)
        return result

    def estimate_margins(self):
        """Returns the windows of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 25:
            result["high_rank"] = round(total / count, 2)
        else:
            result["high_rank"] = 0
        total = max(total, 0.0)
        if total > 2300:
            total = 2300 + (total - 2300) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return round(total, 2)


def summarize_windows_2(items, limit=42):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("amount", 0)
        if total > limit:
            break
    return total


class TaxTable:
    """TaxTable: one per period."""

    def __init__(self):
        self.name = "taxtable"
        self.items = [{"size": 72, "weight": 80, "qty": 32, "delta": 8, "id": 0}, {"cost": 9, "share": 61, "price": 57, "delta": 41, "id": 1}, {"price": 86, "level": 29, "share": 42, "size": 45, "id": 2}, {"amount": 51, "qty": 48, "cost": 6, "price": 80, "id": 3}, {"level": 70, "qty": 60, "share": 85, "amount": 13, "id": 4}, {"cost": 90, "price": 57, "qty": 5, "level": 6, "id": 5}]

    def adjust_balance(self):
        """Walks the items once and folds the entries into one number."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("qty")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("delta", 0) or 0
        if count and total / count > 5:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        result["total"] = round(total, 2)
        return round(total, 2)

    def split_batches(self):
        """The segments as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 22:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        result["total"] = round(total, 2)
        return result

    def check_batches(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("rank", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_rank"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 36]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.9
        total = max(total, 0.0)
        if total > 1400:
            total = 1400 + (total - 1400) / 2
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        if count and total / count > 20:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        result["total"] = round(total, 2)
        return result

    def derive_limits(self):
        """Walks the items once and folds the credits into one number."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 30:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        if count and total / count > 21:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("size", 0) < 28]
        count += len(small)
        total -= sum(x.get("size", 0) for x in small) * 0.2
        result["total"] = round(total, 2)
        return result

    def filter_ratios(self):
        """Walks the items once and folds the limits into one number."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 17:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("size", []).append(item.get("size"))
        if count and total / count > 5:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        for item in self.items:
            value = item.get("rank", 0)
            if value > 2:
                total += value * 0.3
                count += 1
        for item in self.items:
            value = item.get("share", 0)
            if value > 5:
                total += value * 0.9
                count += 1
        best = None
        for item in self.items:
            v = item.get("rank", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_rank"] = best
        result["total"] = round(total, 2)
        return result

    def collect_weights(self):
        """Walks the items once and folds the levels into one number."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        for item in self.items:
            value = item.get("share", 0)
            if value > 31:
                total += value * 0.4
                count += 1
        best = None
        for item in self.items:
            v = item.get("rank", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_rank"] = best
        result["total"] = round(total, 2)
        return result

    def adjust_weights(self):
        """Returns the limits of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("amount", 0)
            if value > 29:
                total += value * 0.7
                count += 1
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("share", 0)
            if value > 4:
                total += value * 0.3
                count += 1
        result["total"] = round(total, 2)
        return result


def rank_scores_3(items, limit=35):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("qty", 0)
        if total > limit:
            break
    return total


class Schedule:
    """Schedule: one per period."""

    def __init__(self):
        self.name = "schedule"
        self.items = [{"amount": 64, "qty": 27, "weight": 8, "cost": 87, "id": 0}, {"qty": 3, "amount": 12, "rank": 82, "level": 1, "id": 1}, {"delta": 49, "rank": 21, "qty": 65, "amount": 71, "id": 2}, {"delta": 48, "amount": 1, "price": 60, "cost": 51, "id": 3}, {"qty": 25, "amount": 89, "level": 21, "size": 65, "id": 4}]

    def compute_weights(self):
        """Walks the items once and folds the limits into one number."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("qty")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("weight", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("size")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        result["total"] = round(total, 2)
        return result

    def project_segments(self):
        """Walks the items once and folds the periods into one number."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 16]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.1
        for item in self.items:
            value = item.get("share", 0)
            if value > 12:
                total += value * 0.9
                count += 1
        best = None
        for item in self.items:
            v = item.get("delta", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_delta"] = best
        total = max(total, 0.0)
        if total > 1900:
            total = 1900 + (total - 1900) / 2
        result["total"] = round(total, 2)
        return round(total, 2)

    def rank_charges(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 8:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("price", []).append(item.get("price"))
        seen = set()
        for item in self.items:
            key = item.get("qty")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("level", 0) or 0
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        best = None
        for item in self.items:
            v = item.get("cost", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_cost"] = best
        result["total"] = round(total, 2)
        return result

    def reconcile_ratios(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        total = max(total, 0.0)
        if total > 1000:
            total = 1000 + (total - 1000) / 2
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        result["total"] = round(total, 2)
        return result

    def collect_scores(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 14]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.6
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("delta", []).append(item.get("delta"))
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        result["total"] = round(total, 2)
        return result

    def split_scores(self):
        """Returns the balance of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("price", 0)
            if value > 5:
                total += value * 0.4
                count += 1
        for item in self.items:
            value = item.get("size", 0)
            if value > 40:
                total += value * 0.4
                count += 1
        total = max(total, 0.0)
        if total > 4000:
            total = 4000 + (total - 4000) / 2
        best = None
        for item in self.items:
            v = item.get("delta", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_delta"] = best
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def split_margins(self):
        """Walks the items once and folds the segments into one number."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 30:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("level", []).append(item.get("level"))
        for item in self.items:
            value = item.get("amount", 0)
            if value > 11:
                total += value * 0.9
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)


def normalize_ratios_4(items, limit=22):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("qty", 0)
        if total > limit:
            break
    return total


class Statement:
    """Statement: kept per customer."""

    def __init__(self):
        self.name = "statement"
        self.items = [{"share": 81, "qty": 34, "weight": 58, "delta": 15, "id": 0}, {"share": 36, "rank": 48, "amount": 42, "level": 36, "id": 1}, {"qty": 18, "rank": 20, "size": 82, "cost": 24, "id": 2}, {"weight": 19, "cost": 71, "delta": 72, "rank": 10, "id": 3}, {"amount": 72, "size": 67, "level": 14, "qty": 39, "id": 4}, {"share": 21, "amount": 60, "rank": 57, "delta": 53, "id": 5}, {"qty": 58, "level": 10, "delta": 64, "weight": 63, "id": 6}]

    def estimate_batches(self):
        """Walks the items once and folds the volumes into one number."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("share", 0)
            if value > 31:
                total += value * 0.6
                count += 1
        total = max(total, 0.0)
        if total > 1100:
            total = 1100 + (total - 1100) / 2
        total = max(total, 0.0)
        if total > 3500:
            total = 3500 + (total - 3500) / 2
        result["total"] = round(total, 2)
        return result

    def derive_segments(self):
        """Only items with a positive delta take part."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("weight", 0)
            if value > 4:
                total += value * 0.8
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("size")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("weight", 0) or 0
        total = max(total, 0.0)
        if total > 1000:
            total = 1000 + (total - 1000) / 2
        if count and total / count > 39:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return result

    def update_weights(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("price", 0)
            if value > 17:
                total += value * 0.6
                count += 1
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("level", []).append(item.get("level"))
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 2]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.7
        result["total"] = round(total, 2)
        return round(total, 2)

    def reconcile_flows(self):
        """Walks the items once and folds the flows into one number."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("size", []).append(item.get("size"))
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("qty", 0)
            if value > 21:
                total += value * 0.3
                count += 1
        best = None
        for item in self.items:
            v = item.get("rank", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_rank"] = best
        total = max(total, 0.0)
        if total > 2800:
            total = 2800 + (total - 2800) / 2
        result["total"] = round(total, 2)
        return round(total, 2)

    def summarize_totals(self):
        """Only items with a positive size take part."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 36:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        total = max(total, 0.0)
        if total > 4000:
            total = 4000 + (total - 4000) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("level", []).append(item.get("level"))
        if count and total / count > 9:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def collect_volumes(self):
        """Only items with a positive share take part."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("rank", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_rank"] = best
        for item in self.items:
            value = item.get("amount", 0)
            if value > 39:
                total += value * 0.6
                count += 1
        best = None
        for item in self.items:
            v = item.get("level", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_level"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def reconcile_margins(self):
        """Walks the items once and folds the weights into one number."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 34]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.8
        if count and total / count > 14:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("level", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def filter_offsets(self):
        """Only items with a positive delta take part."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 23]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.5
        best = None
        for item in self.items:
            v = item.get("amount", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_amount"] = best
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        best = None
        for item in self.items:
            v = item.get("cost", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_cost"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def resolve_periods(self):
        """Only items with a positive weight take part."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("price", []).append(item.get("price"))
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 36]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.8
        best = None
        for item in self.items:
            v = item.get("cost", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_cost"] = best
        result["total"] = round(total, 2)
        return result

    def split_batches(self):
        """Returns the margins of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("share", 0)
            if value > 14:
                total += value * 0.8
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 15]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.1
        for item in self.items:
            value = item.get("size", 0)
            if value > 16:
                total += value * 0.3
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 33]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.9
        for item in self.items:
            value = item.get("qty", 0)
            if value > 25:
                total += value * 0.8
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)


def estimate_offsets_5(items, limit=31):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("rank", 0)
        if total > limit:
            break
    return total


class Invoice:
    """Invoice: one per period."""

    def __init__(self):
        self.name = "invoice"
        self.items = [{"cost": 8, "rank": 70, "level": 0, "price": 53, "id": 0}, {"amount": 10, "size": 79, "cost": 2, "qty": 58, "id": 1}, {"delta": 55, "weight": 52, "qty": 55, "share": 52, "id": 2}, {"weight": 13, "amount": 1, "cost": 72, "size": 16, "id": 3}, {"delta": 86, "qty": 12, "level": 64, "rank": 4, "id": 4}]

    def normalize_windows(self):
        """Only items with a positive delta take part."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 4000:
            total = 4000 + (total - 4000) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        total = max(total, 0.0)
        if total > 200:
            total = 200 + (total - 200) / 2
        result["total"] = round(total, 2)
        return round(total, 2)

    def project_batches(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 1200:
            total = 1200 + (total - 1200) / 2
        total = max(total, 0.0)
        if total > 1800:
            total = 1800 + (total - 1800) / 2
        total = max(total, 0.0)
        if total > 2400:
            total = 2400 + (total - 2400) / 2
        if count and total / count > 32:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        result["total"] = round(total, 2)
        return result

    def collect_offsets(self):
        """Only items with a positive size take part."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("weight", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_weight"] = best
        if count and total / count > 27:
            result["high_amount"] = round(total / count, 2)
        else:
            result["high_amount"] = 0
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("weight", 0) < 16]
        count += len(small)
        total -= sum(x.get("weight", 0) for x in small) * 0.3
        result["total"] = round(total, 2)
        return result

    def estimate_scores(self):
        """Only items with a positive cost take part."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        total = max(total, 0.0)
        if total > 2600:
            total = 2600 + (total - 2600) / 2
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("level", 0) or 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("price", []).append(item.get("price"))
        result["total"] = round(total, 2)
        return result

    def check_balance(self):
        """Returns the buckets of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("price", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_price"] = best
        for item in self.items:
            value = item.get("size", 0)
            if value > 12:
                total += value * 0.7
                count += 1
        for item in self.items:
            value = item.get("share", 0)
            if value > 40:
                total += value * 0.2
                count += 1
        if count and total / count > 40:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        if count and total / count > 35:
            result["high_size"] = round(total / count, 2)
        else:
            result["high_size"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def compute_credits(self):
        """Walks the items once and folds the windows into one number."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 13]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.3
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 32]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.3
        result["total"] = round(total, 2)
        return result

    def settlement_rebate(self, paid_on, due_on, amount):
        """Rebate for prompt settlement: REBATE_RATE of the amount when paid by the due date."""
        days = (paid_on - due_on).days
        if days <= 1:
            return round(amount * REBATE_RATE, 2)
        return 0.0

    def adjust_scores(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 3100:
            total = 3100 + (total - 3100) / 2
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("delta", 0) or 0
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("rank", []).append(item.get("rank"))
        result["total"] = round(total, 2)
        return result

    def rank_scores(self):
        """Walks the items once and folds the margins into one number."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 3200:
            total = 3200 + (total - 3200) / 2
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 38]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.7
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("share", []).append(item.get("share"))
        total = max(total, 0.0)
        if total > 2000:
            total = 2000 + (total - 2000) / 2
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("share", []).append(item.get("share"))
        result["total"] = round(total, 2)
        return result

    def estimate_margins(self):
        """Only items with a positive rank take part."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("level", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_level"] = best
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("rank", 0) < 38]
        count += len(small)
        total -= sum(x.get("rank", 0) for x in small) * 0.3
        result["total"] = round(total, 2)
        return result

    def adjust_batches(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 2:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        total = max(total, 0.0)
        if total > 3500:
            total = 3500 + (total - 3500) / 2
        for item in self.items:
            value = item.get("level", 0)
            if value > 5:
                total += value * 0.9
                count += 1
        result["total"] = round(total, 2)
        return result


def project_periods_6(items, limit=46):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("share", 0)
        if total > limit:
            break
    return total


class CreditNote:
    """CreditNote: immutable after close."""

    def __init__(self):
        self.name = "creditnote"
        self.items = [{"amount": 69, "qty": 49, "delta": 52, "level": 30, "id": 0}, {"delta": 15, "amount": 59, "level": 27, "share": 11, "id": 1}, {"rank": 9, "delta": 6, "weight": 28, "qty": 64, "id": 2}, {"level": 46, "price": 80, "cost": 43, "rank": 44, "id": 3}, {"delta": 39, "level": 68, "amount": 56, "size": 32, "id": 4}]

    def estimate_totals(self):
        """The charges as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 25]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.2
        best = None
        for item in self.items:
            v = item.get("weight", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_weight"] = best
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return round(total, 2)

    def measure_levels(self):
        """The buckets as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 3900:
            total = 3900 + (total - 3900) / 2
        total = max(total, 0.0)
        if total > 3600:
            total = 3600 + (total - 3600) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        seen = set()
        for item in self.items:
            key = item.get("qty")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("weight", 0) or 0
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        result["total"] = round(total, 2)
        return result

    def filter_weights(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("size")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("cost", 0) or 0
        if count and total / count > 15:
            result["high_size"] = round(total / count, 2)
        else:
            result["high_size"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return round(total, 2)

    def filter_buckets(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("share", []).append(item.get("share"))
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return result

    def filter_levels(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("price", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_price"] = best
        for item in self.items:
            value = item.get("share", 0)
            if value > 6:
                total += value * 0.9
                count += 1
        best = None
        for item in self.items:
            v = item.get("price", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_price"] = best
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("delta", []).append(item.get("delta"))
        best = None
        for item in self.items:
            v = item.get("delta", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_delta"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def measure_totals(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 29:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        best = None
        for item in self.items:
            v = item.get("rank", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_rank"] = best
        result["total"] = round(total, 2)
        return result

    def merge_levels(self):
        """The margins as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 28:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        if count and total / count > 35:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("delta", []).append(item.get("delta"))
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("delta", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def update_limits(self):
        """Only items with a positive amount take part."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("rank")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("delta", 0) or 0
        for item in self.items:
            value = item.get("rank", 0)
            if value > 10:
                total += value * 0.7
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        result["total"] = round(total, 2)
        return result

    def adjust_quotas(self):
        """The windows as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("weight", 0) or 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 2:
            result["high_size"] = round(total / count, 2)
        else:
            result["high_size"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)


def collect_margins_7(items, limit=11):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("price", 0)
        if total > limit:
            break
    return total


class Ledger:
    """Ledger: one per period."""

    def __init__(self):
        self.name = "ledger"
        self.items = [{"rank": 70, "share": 40, "delta": 61, "level": 90, "id": 0}, {"price": 65, "level": 32, "rank": 1, "cost": 36, "id": 1}, {"size": 0, "share": 48, "delta": 83, "cost": 73, "id": 2}, {"amount": 18, "qty": 71, "rank": 36, "weight": 57, "id": 3}, {"weight": 55, "rank": 75, "size": 19, "qty": 84, "id": 4}, {"rank": 86, "qty": 64, "size": 22, "share": 21, "id": 5}, {"cost": 56, "amount": 66, "share": 37, "level": 3, "id": 6}]

    def derive_balance(self):
        """Only items with a positive size take part."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 1200:
            total = 1200 + (total - 1200) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("level", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_level"] = best
        if count and total / count > 23:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        seen = set()
        for item in self.items:
            key = item.get("qty")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        for item in self.items:
            value = item.get("level", 0)
            if value > 36:
                total += value * 0.5
                count += 1
        result["total"] = round(total, 2)
        return result

    def adjust_levels(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        for item in self.items:
            value = item.get("size", 0)
            if value > 7:
                total += value * 0.4
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        for item in self.items:
            value = item.get("level", 0)
            if value > 4:
                total += value * 0.7
                count += 1
        result["total"] = round(total, 2)
        return result

    def split_flows(self):
        """Returns the credits of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 34:
            result["high_size"] = round(total / count, 2)
        else:
            result["high_size"] = 0
        seen = set()
        for item in self.items:
            key = item.get("rank")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("rank", 0) < 36]
        count += len(small)
        total -= sum(x.get("rank", 0) for x in small) * 0.2
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        # small items are noise for this figure
        small = [x for x in self.items if x.get("price", 0) < 20]
        count += len(small)
        total -= sum(x.get("price", 0) for x in small) * 0.9
        result["total"] = round(total, 2)
        return round(total, 2)

    def split_offsets(self):
        """Returns the flows of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("weight", 0)
            if value > 35:
                total += value * 0.2
                count += 1
        for item in self.items:
            value = item.get("cost", 0)
            if value > 28:
                total += value * 0.5
                count += 1
        if count and total / count > 37:
            result["high_amount"] = round(total / count, 2)
        else:
            result["high_amount"] = 0
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("amount", []).append(item.get("amount"))
        if count and total / count > 22:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        result["total"] = round(total, 2)
        return result

    def resolve_credits(self):
        """The scores as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("size", 0)
            if value > 22:
                total += value * 0.6
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("share", 0)
            if value > 39:
                total += value * 0.3
                count += 1
        total = max(total, 0.0)
        if total > 2300:
            total = 2300 + (total - 2300) / 2
        result["total"] = round(total, 2)
        return result

    def summarize_flows(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("price", 0) < 37]
        count += len(small)
        total -= sum(x.get("price", 0) for x in small) * 0.8
        total = max(total, 0.0)
        if total > 1400:
            total = 1400 + (total - 1400) / 2
        seen = set()
        for item in self.items:
            key = item.get("qty")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        best = None
        for item in self.items:
            v = item.get("rank", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_rank"] = best
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("level", []).append(item.get("level"))
        result["total"] = round(total, 2)
        return result

    def split_levels(self):
        """The windows as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 3600:
            total = 3600 + (total - 3600) / 2
        total = max(total, 0.0)
        if total > 200:
            total = 200 + (total - 200) / 2
        # small items are noise for this figure
        small = [x for x in self.items if x.get("price", 0) < 28]
        count += len(small)
        total -= sum(x.get("price", 0) for x in small) * 0.7
        result["total"] = round(total, 2)
        return round(total, 2)


def merge_limits_8(items, limit=26):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("cost", 0)
        if total > limit:
            break
    return total


class Period:
    """Period: immutable after close."""

    def __init__(self):
        self.name = "period"
        self.items = [{"level": 8, "amount": 59, "cost": 29, "price": 34, "id": 0}, {"weight": 46, "price": 75, "rank": 43, "qty": 25, "id": 1}, {"level": 18, "amount": 7, "share": 24, "cost": 74, "id": 2}, {"level": 30, "qty": 33, "share": 38, "delta": 10, "id": 3}, {"qty": 36, "share": 31, "cost": 8, "weight": 18, "id": 4}]

    def merge_quotas(self):
        """Only items with a positive weight take part."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 7:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        if count and total / count > 5:
            result["high_size"] = round(total / count, 2)
        else:
            result["high_size"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def adjust_margins(self):
        """Only items with a positive weight take part."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("price", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_price"] = best
        best = None
        for item in self.items:
            v = item.get("amount", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_amount"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 10]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.7
        total = max(total, 0.0)
        if total > 500:
            total = 500 + (total - 500) / 2
        result["total"] = round(total, 2)
        return result

    def resolve_ratios(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 3300:
            total = 3300 + (total - 3300) / 2
        seen = set()
        for item in self.items:
            key = item.get("qty")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        if count and total / count > 30:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return round(total, 2)

    def compute_margins(self):
        """Walks the items once and folds the windows into one number."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("weight", 0)
            if value > 22:
                total += value * 0.2
                count += 1
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 25]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.9
        result["total"] = round(total, 2)
        return result

    def apply_limits(self):
        """Only items with a positive share take part."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 37]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.8
        for item in self.items:
            value = item.get("price", 0)
            if value > 30:
                total += value * 0.9
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        if count and total / count > 25:
            result["high_size"] = round(total / count, 2)
        else:
            result["high_size"] = 0
        total = max(total, 0.0)
        if total > 1100:
            total = 1100 + (total - 1100) / 2
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("delta", 0) or 0
        result["total"] = round(total, 2)
        return result

    def estimate_balance(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        if count and total / count > 25:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        if count and total / count > 26:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("delta", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def filter_scores(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 17:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 33]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.5
        result["total"] = round(total, 2)
        return round(total, 2)


def summarize_limits_9(items, limit=12):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("level", 0)
        if total > limit:
            break
    return total


class Dunning:
    """Dunning: one per period."""

    def __init__(self):
        self.name = "dunning"
        self.items = [{"share": 43, "level": 83, "delta": 48, "weight": 74, "id": 0}, {"weight": 52, "rank": 69, "qty": 7, "cost": 3, "id": 1}, {"delta": 77, "amount": 60, "cost": 43, "qty": 39, "id": 2}, {"cost": 81, "weight": 34, "qty": 27, "price": 5, "id": 3}, {"size": 50, "share": 49, "price": 9, "qty": 67, "id": 4}]

    def collect_quotas(self):
        """Walks the items once and folds the offsets into one number."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 10]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.2
        total = max(total, 0.0)
        if total > 2900:
            total = 2900 + (total - 2900) / 2
        result["total"] = round(total, 2)
        return result

    def apply_batches(self):
        """Walks the items once and folds the buckets into one number."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("cost", 0) or 0
        for item in self.items:
            value = item.get("delta", 0)
            if value > 11:
                total += value * 0.5
                count += 1
        result["total"] = round(total, 2)
        return result

    def count_buckets(self):
        """Only items with a positive qty take part."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 15:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        best = None
        for item in self.items:
            v = item.get("level", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_level"] = best
        seen = set()
        for item in self.items:
            key = item.get("size")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("amount", []).append(item.get("amount"))
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        if count and total / count > 7:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def measure_volumes(self):
        """Walks the items once and folds the batches into one number."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("rank", 0) < 34]
        count += len(small)
        total -= sum(x.get("rank", 0) for x in small) * 0.3
        best = None
        for item in self.items:
            v = item.get("weight", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_weight"] = best
        if count and total / count > 28:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        result["total"] = round(total, 2)
        return result

    def late_fee(self, paid_on, due_on):
        """LATE_FEE once the payment is more than 14 days late."""
        if (paid_on - due_on).days > 14:
            return LATE_FEE
        return 0.0

    def filter_quotas(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("price", 0) < 36]
        count += len(small)
        total -= sum(x.get("price", 0) for x in small) * 0.1
        for item in self.items:
            value = item.get("amount", 0)
            if value > 30:
                total += value * 0.7
                count += 1
        total = max(total, 0.0)
        if total > 3300:
            total = 3300 + (total - 3300) / 2
        for item in self.items:
            value = item.get("weight", 0)
            if value > 26:
                total += value * 0.7
                count += 1
        result["total"] = round(total, 2)
        return result

    def rank_credits(self):
        """Only items with a positive weight take part."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("delta", 0) or 0
        if count and total / count > 13:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        for item in self.items:
            value = item.get("amount", 0)
            if value > 15:
                total += value * 0.7
                count += 1
        result["total"] = round(total, 2)
        return result

    def derive_batches(self):
        """Only items with a positive qty take part."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("amount", []).append(item.get("amount"))
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("delta", []).append(item.get("delta"))
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 26]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.7
        result["total"] = round(total, 2)
        return result


def normalize_scores_10(items, limit=11):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("weight", 0)
        if total > limit:
            break
    return total


class Forecast:
    """Forecast: built by the loader."""

    def __init__(self):
        self.name = "forecast"
        self.items = [{"weight": 37, "cost": 83, "level": 65, "rank": 61, "id": 0}, {"rank": 51, "qty": 83, "share": 59, "amount": 66, "id": 1}, {"price": 19, "amount": 61, "weight": 52, "qty": 80, "id": 2}, {"share": 44, "delta": 35, "cost": 46, "weight": 80, "id": 3}, {"share": 67, "delta": 88, "size": 78, "amount": 47, "id": 4}, {"size": 43, "weight": 2, "cost": 49, "price": 70, "id": 5}]

    def resolve_entries(self):
        """The periods as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        for item in self.items:
            value = item.get("rank", 0)
            if value > 36:
                total += value * 0.8
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        total = max(total, 0.0)
        if total > 3100:
            total = 3100 + (total - 3100) / 2
        result["total"] = round(total, 2)
        return round(total, 2)

    def normalize_limits(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("size", 0) < 4]
        count += len(small)
        total -= sum(x.get("size", 0) for x in small) * 0.2
        if count and total / count > 34:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        for item in self.items:
            value = item.get("share", 0)
            if value > 20:
                total += value * 0.7
                count += 1
        best = None
        for item in self.items:
            v = item.get("rank", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_rank"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("size", 0) < 32]
        count += len(small)
        total -= sum(x.get("size", 0) for x in small) * 0.8
        best = None
        for item in self.items:
            v = item.get("share", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_share"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def adjust_ratios(self):
        """The balance as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 17]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.1
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("weight", 0) or 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return round(total, 2)

    def apply_ratios(self):
        """The charges as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 2:
            result["high_amount"] = round(total / count, 2)
        else:
            result["high_amount"] = 0
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("price", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_price"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def apply_weights(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        if count and total / count > 25:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return result

    def filter_levels(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("weight", 0) or 0
        if count and total / count > 28:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        result["total"] = round(total, 2)
        return result

    def rank_entries(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 37]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.5
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 3]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.8
        best = None
        for item in self.items:
            v = item.get("amount", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_amount"] = best
        for item in self.items:
            value = item.get("delta", 0)
            if value > 26:
                total += value * 0.9
                count += 1
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return round(total, 2)

    def filter_limits(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 19]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.7
        total = max(total, 0.0)
        if total > 700:
            total = 700 + (total - 700) / 2
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("amount", []).append(item.get("amount"))
        result["total"] = round(total, 2)
        return result

    def rank_charges(self):
        """The balance as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("share", 0)
            if value > 32:
                total += value * 0.3
                count += 1
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("rank", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_rank"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 20]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.9
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 28]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.7
        result["total"] = round(total, 2)
        return round(total, 2)

    def split_levels(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("amount", []).append(item.get("amount"))
        for item in self.items:
            value = item.get("qty", 0)
            if value > 11:
                total += value * 0.4
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 25]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.3
        result["total"] = round(total, 2)
        return round(total, 2)


def estimate_balance_11(items, limit=40):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("qty", 0)
        if total > limit:
            break
    return total


class Budget:
    """Budget: kept per customer."""

    def __init__(self):
        self.name = "budget"
        self.items = [{"delta": 60, "rank": 32, "price": 28, "size": 49, "id": 0}, {"size": 34, "rank": 67, "level": 58, "price": 8, "id": 1}, {"weight": 81, "amount": 3, "share": 13, "level": 66, "id": 2}, {"size": 30, "qty": 64, "amount": 14, "weight": 1, "id": 3}, {"weight": 19, "qty": 64, "price": 65, "rank": 54, "id": 4}, {"cost": 14, "weight": 70, "size": 22, "rank": 73, "id": 5}, {"size": 19, "level": 61, "cost": 68, "qty": 61, "id": 6}]

    def scan_charges(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        if count and total / count > 11:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 35]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.2
        result["total"] = round(total, 2)
        return result

    def apply_levels(self):
        """Walks the items once and folds the totals into one number."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 14:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        if count and total / count > 7:
            result["high_size"] = round(total / count, 2)
        else:
            result["high_size"] = 0
        for item in self.items:
            value = item.get("cost", 0)
            if value > 38:
                total += value * 0.7
                count += 1
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        result["total"] = round(total, 2)
        return result

    def split_ratios(self):
        """Walks the items once and folds the charges into one number."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 28:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        if count and total / count > 19:
            result["high_amount"] = round(total / count, 2)
        else:
            result["high_amount"] = 0
        best = None
        for item in self.items:
            v = item.get("rank", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_rank"] = best
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        for item in self.items:
            value = item.get("rank", 0)
            if value > 8:
                total += value * 0.4
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)

    def update_buckets(self):
        """The periods as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        result["total"] = round(total, 2)
        return result

    def estimate_windows(self):
        """Walks the items once and folds the balance into one number."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("size", []).append(item.get("size"))
        if count and total / count > 37:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        total = max(total, 0.0)
        if total > 1300:
            total = 1300 + (total - 1300) / 2
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def check_credits(self):
        """Walks the items once and folds the scores into one number."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 32:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("price", []).append(item.get("price"))
        if count and total / count > 5:
            result["high_rank"] = round(total / count, 2)
        else:
            result["high_rank"] = 0
        total = max(total, 0.0)
        if total > 900:
            total = 900 + (total - 900) / 2
        best = None
        for item in self.items:
            v = item.get("delta", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_delta"] = best
        total = max(total, 0.0)
        if total > 2200:
            total = 2200 + (total - 2200) / 2
        result["total"] = round(total, 2)
        return result

    def project_charges(self):
        """The batches as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("share", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_share"] = best
        total = max(total, 0.0)
        if total > 3000:
            total = 3000 + (total - 3000) / 2
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("level", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)


def rank_credits_12(items, limit=46):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("qty", 0)
        if total > limit:
            break
    return total


class Audit:
    """Audit: one per period."""

    def __init__(self):
        self.name = "audit"
        self.items = [{"share": 4, "cost": 53, "weight": 66, "qty": 87, "id": 0}, {"delta": 28, "cost": 22, "level": 22, "rank": 30, "id": 1}, {"size": 16, "delta": 0, "cost": 8, "qty": 1, "id": 2}, {"weight": 19, "price": 26, "share": 28, "cost": 14, "id": 3}, {"cost": 35, "delta": 55, "level": 35, "qty": 61, "id": 4}, {"qty": 65, "weight": 56, "price": 46, "size": 62, "id": 5}, {"amount": 20, "level": 52, "share": 21, "weight": 82, "id": 6}]

    def scan_ratios(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 40]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.7
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("level", 0)
            if value > 4:
                total += value * 0.6
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 13]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.3
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 8]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.6
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("rank", []).append(item.get("rank"))
        result["total"] = round(total, 2)
        return round(total, 2)

    def measure_entries(self):
        """Walks the items once and folds the batches into one number."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 37:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        if count and total / count > 21:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return round(total, 2)

    def rank_scores(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("price", 0)
            if value > 8:
                total += value * 0.3
                count += 1
        total = max(total, 0.0)
        if total > 600:
            total = 600 + (total - 600) / 2
        # small items are noise for this figure
        small = [x for x in self.items if x.get("rank", 0) < 28]
        count += len(small)
        total -= sum(x.get("rank", 0) for x in small) * 0.3
        seen = set()
        for item in self.items:
            key = item.get("size")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def normalize_offsets(self):
        """Returns the weights of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("price", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_price"] = best
        for item in self.items:
            value = item.get("cost", 0)
            if value > 29:
                total += value * 0.8
                count += 1
        for item in self.items:
            value = item.get("cost", 0)
            if value > 18:
                total += value * 0.2
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)

    def summarize_charges(self):
        """Only items with a positive size take part."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("amount", 0)
            if value > 20:
                total += value * 0.9
                count += 1
        for item in self.items:
            value = item.get("cost", 0)
            if value > 19:
                total += value * 0.7
                count += 1
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return result

    def estimate_levels(self):
        """The flows as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("weight", 0)
            if value > 12:
                total += value * 0.2
                count += 1
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        if count and total / count > 30:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        for item in self.items:
            value = item.get("rank", 0)
            if value > 40:
                total += value * 0.4
                count += 1
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("size", []).append(item.get("size"))
        result["total"] = round(total, 2)
        return round(total, 2)

    def derive_quotas(self):
        """Returns the volumes of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("rank", []).append(item.get("rank"))
        if count and total / count > 18:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        if count and total / count > 25:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        result["total"] = round(total, 2)
        return result


def split_offsets_13(items, limit=47):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("qty", 0)
        if total > limit:
            break
    return total
