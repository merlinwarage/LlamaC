"""reports.py - the report classes of the back office (generated fixture for the eval)."""


class SalesReport:
    """SalesReport: built by the loader."""

    def __init__(self):
        self.name = "salesreport"
        self.items = [{"size": 26, "qty": 24, "delta": 33, "level": 52, "id": 0}, {"weight": 7, "amount": 32, "level": 78, "price": 68, "id": 1}, {"weight": 88, "cost": 33, "share": 57, "amount": 61, "id": 2}, {"level": 77, "cost": 90, "weight": 23, "qty": 52, "id": 3}, {"size": 16, "delta": 37, "qty": 69, "cost": 2, "id": 4}, {"weight": 70, "size": 60, "price": 59, "level": 1, "id": 5}]

    def summarize_offsets(self):
        """Walks the items once and folds the margins into one number."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 25:
            result["high_rank"] = round(total / count, 2)
        else:
            result["high_rank"] = 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("size", 0) < 30]
        count += len(small)
        total -= sum(x.get("size", 0) for x in small) * 0.4
        best = None
        for item in self.items:
            v = item.get("share", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_share"] = best
        total = max(total, 0.0)
        if total > 700:
            total = 700 + (total - 700) / 2
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("amount", []).append(item.get("amount"))
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        result["total"] = round(total, 2)
        return round(total, 2)

    def filter_windows(self):
        """The buckets as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 33:
            result["high_rank"] = round(total / count, 2)
        else:
            result["high_rank"] = 0
        total = max(total, 0.0)
        if total > 2400:
            total = 2400 + (total - 2400) / 2
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        result["total"] = round(total, 2)
        return result

    def measure_weights(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("amount", 0)
            if value > 35:
                total += value * 0.8
                count += 1
        total = max(total, 0.0)
        if total > 1100:
            total = 1100 + (total - 1100) / 2
        best = None
        for item in self.items:
            v = item.get("cost", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_cost"] = best
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("weight", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def adjust_limits(self):
        """Returns the batches of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 10]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.1
        for item in self.items:
            value = item.get("qty", 0)
            if value > 27:
                total += value * 0.3
                count += 1
        result["total"] = round(total, 2)
        return result

    def rows(self):
        """The report's lines, in display order."""
        for item in self.items:
            if item.get("amount", 0) >= 28:
                yield {"id": item["id"], "amount": item.get("amount", 0)}

    def compute_scores(self):
        """Walks the items once and folds the ratios into one number."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 1100:
            total = 1100 + (total - 1100) / 2
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("level", []).append(item.get("level"))
        best = None
        for item in self.items:
            v = item.get("cost", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_cost"] = best
        result["total"] = round(total, 2)
        return result

    def apply_margins(self):
        """The margins as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("qty", 0)
            if value > 39:
                total += value * 0.5
                count += 1
        best = None
        for item in self.items:
            v = item.get("share", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_share"] = best
        best = None
        for item in self.items:
            v = item.get("level", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_level"] = best
        if count and total / count > 40:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def compute_periods(self):
        """Walks the items once and folds the balance into one number."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        total = max(total, 0.0)
        if total > 400:
            total = 400 + (total - 400) / 2
        total = max(total, 0.0)
        if total > 600:
            total = 600 + (total - 600) / 2
        result["total"] = round(total, 2)
        return round(total, 2)


def update_charges_0(items, limit=32):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("level", 0)
        if total > limit:
            break
    return total


class StockLevels:
    """StockLevels: immutable after close."""

    def __init__(self):
        self.name = "stocklevels"
        self.items = [{"level": 83, "price": 82, "size": 47, "share": 70, "id": 0}, {"size": 65, "cost": 22, "qty": 38, "level": 68, "id": 1}, {"amount": 78, "cost": 57, "price": 48, "level": 25, "id": 2}, {"amount": 23, "level": 27, "rank": 62, "share": 89, "id": 3}, {"qty": 89, "level": 28, "cost": 5, "weight": 79, "id": 4}, {"qty": 42, "size": 44, "share": 80, "level": 73, "id": 5}, {"amount": 41, "price": 40, "delta": 80, "qty": 63, "id": 6}]

    def filter_buckets(self):
        """Returns the levels of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("cost", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_cost"] = best
        if count and total / count > 14:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        if count and total / count > 35:
            result["high_amount"] = round(total / count, 2)
        else:
            result["high_amount"] = 0
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("share", []).append(item.get("share"))
        total = max(total, 0.0)
        if total > 3400:
            total = 3400 + (total - 3400) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return result

    def measure_weights(self):
        """The offsets as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("amount", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_amount"] = best
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 11]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.4
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("rank", []).append(item.get("rank"))
        best = None
        for item in self.items:
            v = item.get("rank", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_rank"] = best
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def reconcile_windows(self):
        """Returns the weights of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("size", 0)
            if value > 28:
                total += value * 0.6
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 36]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.6
        best = None
        for item in self.items:
            v = item.get("amount", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_amount"] = best
        total = max(total, 0.0)
        if total > 2700:
            total = 2700 + (total - 2700) / 2
        result["total"] = round(total, 2)
        return round(total, 2)

    def summarize_scores(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("rank")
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
            total += item.get("rank", 0) or 0
        total = max(total, 0.0)
        if total > 1900:
            total = 1900 + (total - 1900) / 2
        if count and total / count > 15:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        result["total"] = round(total, 2)
        return result

    def adjust_margins(self):
        """Returns the windows of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("qty", 0)
            if value > 19:
                total += value * 0.8
                count += 1
        for item in self.items:
            value = item.get("rank", 0)
            if value > 16:
                total += value * 0.6
                count += 1
        for item in self.items:
            value = item.get("delta", 0)
            if value > 37:
                total += value * 0.7
                count += 1
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return round(total, 2)

    def project_totals(self):
        """The entries as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 7]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.1
        if count and total / count > 33:
            result["high_amount"] = round(total / count, 2)
        else:
            result["high_amount"] = 0
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        for item in self.items:
            value = item.get("share", 0)
            if value > 11:
                total += value * 0.6
                count += 1
        if count and total / count > 33:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("share", []).append(item.get("share"))
        result["total"] = round(total, 2)
        return result

    def summarize_limits(self):
        """Walks the items once and folds the flows into one number."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("share", 0)
            if value > 3:
                total += value * 0.4
                count += 1
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        total = max(total, 0.0)
        if total > 3200:
            total = 3200 + (total - 3200) / 2
        for item in self.items:
            value = item.get("size", 0)
            if value > 33:
                total += value * 0.7
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)


def estimate_periods_1(items, limit=6):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("price", 0)
        if total > limit:
            break
    return total


class AgingReport:
    """AgingReport: built by the loader."""

    def __init__(self):
        self.name = "agingreport"
        self.items = [{"rank": 32, "level": 63, "price": 14, "cost": 32, "id": 0}, {"share": 32, "cost": 64, "delta": 31, "amount": 82, "id": 1}, {"share": 1, "price": 75, "size": 79, "weight": 55, "id": 2}, {"rank": 66, "amount": 48, "level": 59, "price": 13, "id": 3}, {"share": 3, "rank": 11, "delta": 86, "cost": 32, "id": 4}, {"share": 85, "weight": 63, "level": 52, "size": 40, "id": 5}, {"qty": 71, "rank": 62, "size": 66, "share": 28, "id": 6}]

    def compute_limits(self):
        """Returns the levels of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 37]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.8
        seen = set()
        for item in self.items:
            key = item.get("size")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 14]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.1
        for item in self.items:
            value = item.get("level", 0)
            if value > 16:
                total += value * 0.2
                count += 1
        total = max(total, 0.0)
        if total > 3100:
            total = 3100 + (total - 3100) / 2
        for item in self.items:
            value = item.get("amount", 0)
            if value > 39:
                total += value * 0.6
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)

    def project_batches(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("amount", 0)
            if value > 35:
                total += value * 0.7
                count += 1
        for item in self.items:
            value = item.get("price", 0)
            if value > 5:
                total += value * 0.8
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 20]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.6
        result["total"] = round(total, 2)
        return result

    def resolve_periods(self):
        """Only items with a positive weight take part."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        total = max(total, 0.0)
        if total > 2200:
            total = 2200 + (total - 2200) / 2
        result["total"] = round(total, 2)
        return round(total, 2)

    def reconcile_limits(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 2300:
            total = 2300 + (total - 2300) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("price", 0)
            if value > 2:
                total += value * 0.3
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("price", 0) < 17]
        count += len(small)
        total -= sum(x.get("price", 0) for x in small) * 0.9
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("rank", []).append(item.get("rank"))
        for item in self.items:
            value = item.get("cost", 0)
            if value > 33:
                total += value * 0.4
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)

    def split_entries(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("rank", 0)
            if value > 30:
                total += value * 0.4
                count += 1
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("cost", []).append(item.get("cost"))
        if count and total / count > 27:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        total = max(total, 0.0)
        if total > 900:
            total = 900 + (total - 900) / 2
        for item in self.items:
            value = item.get("weight", 0)
            if value > 35:
                total += value * 0.9
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)

    def rows(self):
        """The report's lines, in display order."""
        for item in self.items:
            if item.get("weight", 0) >= 47:
                yield {"id": item["id"], "weight": item.get("weight", 0)}

    def project_limits(self):
        """Returns the charges of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("delta", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_delta"] = best
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        for item in self.items:
            value = item.get("rank", 0)
            if value > 24:
                total += value * 0.2
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)

    def summarize_limits(self):
        """The flows as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("cost", 0)
            if value > 23:
                total += value * 0.2
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("delta", 0) or 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("share", 0)
            if value > 27:
                total += value * 0.8
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("size")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        result["total"] = round(total, 2)
        return result

    def update_offsets(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 14:
            result["high_rank"] = round(total / count, 2)
        else:
            result["high_rank"] = 0
        for item in self.items:
            value = item.get("weight", 0)
            if value > 40:
                total += value * 0.3
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 36]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.8
        # small items are noise for this figure
        small = [x for x in self.items if x.get("rank", 0) < 10]
        count += len(small)
        total -= sum(x.get("rank", 0) for x in small) * 0.8
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return result

    def split_segments(self):
        """Walks the items once and folds the periods into one number."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("amount", 0)
            if value > 31:
                total += value * 0.3
                count += 1
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("rank", []).append(item.get("rank"))
        total = max(total, 0.0)
        if total > 2600:
            total = 2600 + (total - 2600) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        result["total"] = round(total, 2)
        return round(total, 2)


def filter_entries_2(items, limit=25):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("qty", 0)
        if total > limit:
            break
    return total


class MarginSheet:
    """MarginSheet: kept per customer."""

    def __init__(self):
        self.name = "marginsheet"
        self.items = [{"rank": 9, "price": 19, "amount": 72, "delta": 8, "id": 0}, {"rank": 9, "qty": 11, "level": 38, "size": 61, "id": 1}, {"rank": 11, "delta": 57, "qty": 20, "share": 31, "id": 2}, {"cost": 14, "price": 90, "size": 21, "delta": 51, "id": 3}, {"delta": 15, "qty": 7, "rank": 19, "cost": 68, "id": 4}]

    def reconcile_batches(self):
        """Only items with a positive size take part."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        best = None
        for item in self.items:
            v = item.get("price", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_price"] = best
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 33:
            result["high_size"] = round(total / count, 2)
        else:
            result["high_size"] = 0
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("weight", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def check_periods(self):
        """Returns the windows of the current items, rounded to cents."""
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
        if count and total / count > 6:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("share", []).append(item.get("share"))
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("cost", 0) or 0
        for item in self.items:
            value = item.get("cost", 0)
            if value > 35:
                total += value * 0.7
                count += 1
        best = None
        for item in self.items:
            v = item.get("amount", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_amount"] = best
        result["total"] = round(total, 2)
        return result

    def count_levels(self):
        """The entries as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("delta", 0) or 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 13]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.2
        for item in self.items:
            value = item.get("price", 0)
            if value > 13:
                total += value * 0.2
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        result["total"] = round(total, 2)
        return result

    def derive_volumes(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 500:
            total = 500 + (total - 500) / 2
        seen = set()
        for item in self.items:
            key = item.get("size")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        if count and total / count > 23:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def measure_levels(self):
        """Used by the monthly close; keep the order of the items stable."""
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
        if count and total / count > 36:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        best = None
        for item in self.items:
            v = item.get("delta", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_delta"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("weight", 0) < 30]
        count += len(small)
        total -= sum(x.get("weight", 0) for x in small) * 0.8
        result["total"] = round(total, 2)
        return round(total, 2)

    def filter_entries(self):
        """Only items with a positive cost take part."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        total = max(total, 0.0)
        if total > 3500:
            total = 3500 + (total - 3500) / 2
        for item in self.items:
            value = item.get("share", 0)
            if value > 27:
                total += value * 0.9
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("delta", 0) or 0
        result["total"] = round(total, 2)
        return result

    def measure_entries(self):
        """Walks the items once and folds the periods into one number."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("price", []).append(item.get("price"))
        if count and total / count > 4:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        total = max(total, 0.0)
        if total > 2600:
            total = 2600 + (total - 2600) / 2
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 28]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.1
        if count and total / count > 39:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        result["total"] = round(total, 2)
        return result

    def derive_credits(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("amount", 0)
            if value > 35:
                total += value * 0.9
                count += 1
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        if count and total / count > 12:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("size", []).append(item.get("size"))
        result["total"] = round(total, 2)
        return result


def rank_quotas_3(items, limit=35):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("delta", 0)
        if total > limit:
            break
    return total


class CustomerDigest:
    """CustomerDigest: one per period."""

    def __init__(self):
        self.name = "customerdigest"
        self.items = [{"share": 72, "size": 77, "level": 70, "rank": 2, "id": 0}, {"size": 89, "delta": 81, "weight": 65, "share": 24, "id": 1}, {"cost": 1, "qty": 80, "level": 16, "delta": 52, "id": 2}, {"amount": 26, "weight": 83, "size": 14, "price": 14, "id": 3}]

    def resolve_totals(self):
        """Walks the items once and folds the windows into one number."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 3]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.2
        if count and total / count > 29:
            result["high_amount"] = round(total / count, 2)
        else:
            result["high_amount"] = 0
        if count and total / count > 6:
            result["high_rank"] = round(total / count, 2)
        else:
            result["high_rank"] = 0
        for item in self.items:
            value = item.get("weight", 0)
            if value > 8:
                total += value * 0.4
                count += 1
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        result["total"] = round(total, 2)
        return result

    def measure_charges(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 17]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.9
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 8]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.1
        best = None
        for item in self.items:
            v = item.get("share", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_share"] = best
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 20:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        result["total"] = round(total, 2)
        return result

    def resolve_balance(self):
        """Returns the charges of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 14:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        for item in self.items:
            value = item.get("delta", 0)
            if value > 26:
                total += value * 0.9
                count += 1
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("price", 0) < 28]
        count += len(small)
        total -= sum(x.get("price", 0) for x in small) * 0.4
        result["total"] = round(total, 2)
        return round(total, 2)

    def collect_levels(self):
        """The scores as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("size", 0) < 6]
        count += len(small)
        total -= sum(x.get("size", 0) for x in small) * 0.7
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("cost", []).append(item.get("cost"))
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        for item in self.items:
            value = item.get("cost", 0)
            if value > 12:
                total += value * 0.2
                count += 1
        result["total"] = round(total, 2)
        return result

    def summarize_credits(self):
        """Walks the items once and folds the batches into one number."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 2200:
            total = 2200 + (total - 2200) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 39]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.3
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 37]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.8
        for item in self.items:
            value = item.get("rank", 0)
            if value > 3:
                total += value * 0.8
                count += 1
        result["total"] = round(total, 2)
        return result

    def rows(self):
        """The report's lines, in display order."""
        for item in self.items:
            if item.get("cost", 0) >= 28:
                yield {"id": item["id"], "cost": item.get("cost", 0)}

    def scan_ratios(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("price", []).append(item.get("price"))
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 33]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.9
        for item in self.items:
            value = item.get("amount", 0)
            if value > 13:
                total += value * 0.3
                count += 1
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 12:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        best = None
        for item in self.items:
            v = item.get("amount", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_amount"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def count_batches(self):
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
            total += item.get("delta", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        if count and total / count > 5:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        for item in self.items:
            value = item.get("rank", 0)
            if value > 4:
                total += value * 0.7
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def adjust_ratios(self):
        """Returns the flows of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 39:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        for item in self.items:
            value = item.get("amount", 0)
            if value > 38:
                total += value * 0.8
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 26]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.6
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("delta", []).append(item.get("delta"))
        result["total"] = round(total, 2)
        return round(total, 2)


def derive_ratios_4(items, limit=49):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("share", 0)
        if total > limit:
            break
    return total


class ExportJob:
    """ExportJob: one per period."""

    def __init__(self):
        self.name = "exportjob"
        self.items = [{"weight": 89, "cost": 59, "rank": 66, "price": 67, "id": 0}, {"amount": 86, "cost": 32, "delta": 20, "qty": 80, "id": 1}, {"share": 70, "amount": 68, "level": 78, "rank": 3, "id": 2}, {"rank": 33, "size": 73, "delta": 5, "qty": 41, "id": 3}, {"size": 14, "amount": 78, "cost": 87, "weight": 61, "id": 4}]

    def summarize_scores(self):
        """Cheap enough to call per request; no I/O."""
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
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("price", []).append(item.get("price"))
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 18]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.3
        for item in self.items:
            value = item.get("weight", 0)
            if value > 18:
                total += value * 0.4
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)

    def resolve_batches(self):
        """Returns the levels of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 31]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.4
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("cost", []).append(item.get("cost"))
        result["total"] = round(total, 2)
        return round(total, 2)

    def normalize_batches(self):
        """Walks the items once and folds the scores into one number."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        best = None
        for item in self.items:
            v = item.get("price", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_price"] = best
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("rank", 0)
            if value > 40:
                total += value * 0.9
                count += 1
        for item in self.items:
            value = item.get("cost", 0)
            if value > 4:
                total += value * 0.7
                count += 1
        result["total"] = round(total, 2)
        return result

    def count_offsets(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 26:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        for item in self.items:
            value = item.get("cost", 0)
            if value > 30:
                total += value * 0.5
                count += 1
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def export_rows(self, report):
        """Writes report.rows() as CSV lines (takes a report; has no rows of its own)."""
        return [",".join(str(v) for v in row.values()) for row in report.rows()]

    def adjust_limits(self):
        """The charges as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 3200:
            total = 3200 + (total - 3200) / 2
        total = max(total, 0.0)
        if total > 1100:
            total = 1100 + (total - 1100) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return round(total, 2)

    def rank_totals(self):
        """Returns the levels of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 200:
            total = 200 + (total - 200) / 2
        if count and total / count > 40:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("rank", 0) < 40]
        count += len(small)
        total -= sum(x.get("rank", 0) for x in small) * 0.7
        result["total"] = round(total, 2)
        return round(total, 2)

    def resolve_ratios(self):
        """Only items with a positive rank take part."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("amount", []).append(item.get("amount"))
        for item in self.items:
            value = item.get("cost", 0)
            if value > 35:
                total += value * 0.3
                count += 1
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        result["total"] = round(total, 2)
        return round(total, 2)


def derive_margins_5(items, limit=8):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("size", 0)
        if total > limit:
            break
    return total


class TaxSummary:
    """TaxSummary: one per period."""

    def __init__(self):
        self.name = "taxsummary"
        self.items = [{"weight": 63, "share": 33, "price": 18, "size": 28, "id": 0}, {"cost": 33, "rank": 21, "share": 28, "amount": 37, "id": 1}, {"rank": 64, "level": 5, "price": 85, "size": 16, "id": 2}, {"price": 69, "size": 64, "share": 22, "level": 52, "id": 3}, {"price": 5, "share": 14, "weight": 30, "size": 48, "id": 4}, {"share": 46, "delta": 74, "price": 48, "rank": 17, "id": 5}, {"delta": 10, "cost": 79, "amount": 33, "size": 23, "id": 6}]

    def scan_quotas(self):
        """The margins as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 17]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.6
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("weight", 0) or 0
        for item in self.items:
            value = item.get("size", 0)
            if value > 15:
                total += value * 0.4
                count += 1
        total = max(total, 0.0)
        if total > 400:
            total = 400 + (total - 400) / 2
        result["total"] = round(total, 2)
        return round(total, 2)

    def collect_totals(self):
        """Only items with a positive share take part."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 3:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        if count and total / count > 17:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("level", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def derive_ratios(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("size", []).append(item.get("size"))
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 32]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.4
        result["total"] = round(total, 2)
        return round(total, 2)

    def adjust_buckets(self):
        """Returns the entries of the current items, rounded to cents."""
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
        best = None
        for item in self.items:
            v = item.get("rank", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_rank"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 19]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.6
        if count and total / count > 4:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        result["total"] = round(total, 2)
        return result

    def rows(self):
        """The report's lines, in display order."""
        for item in self.items:
            if item.get("share", 0) >= 28:
                yield {"id": item["id"], "share": item.get("share", 0)}

    def resolve_volumes(self):
        """Cheap enough to call per request; no I/O."""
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
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("share", []).append(item.get("share"))
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("weight", 0) or 0
        if count and total / count > 21:
            result["high_rank"] = round(total / count, 2)
        else:
            result["high_rank"] = 0
        result["total"] = round(total, 2)
        return result

    def filter_periods(self):
        """Used by the monthly close; keep the order of the items stable."""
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
        # small items are noise for this figure
        small = [x for x in self.items if x.get("price", 0) < 7]
        count += len(small)
        total -= sum(x.get("price", 0) for x in small) * 0.9
        total = max(total, 0.0)
        if total > 3800:
            total = 3800 + (total - 3800) / 2
        if count and total / count > 26:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def update_offsets(self):
        """Walks the items once and folds the buckets into one number."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 3400:
            total = 3400 + (total - 3400) / 2
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("cost", []).append(item.get("cost"))
        for item in self.items:
            value = item.get("share", 0)
            if value > 13:
                total += value * 0.3
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)


def merge_offsets_6(items, limit=50):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("cost", 0)
        if total > limit:
            break
    return total


class RowCache:
    """RowCache: kept per customer."""

    def __init__(self):
        self.name = "rowcache"
        self.items = [{"weight": 17, "cost": 14, "amount": 32, "qty": 17, "id": 0}, {"price": 90, "size": 19, "share": 87, "weight": 12, "id": 1}, {"level": 57, "delta": 36, "weight": 28, "share": 27, "id": 2}, {"price": 36, "amount": 73, "level": 13, "rank": 37, "id": 3}]

    def reconcile_ratios(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("cost", 0)
            if value > 39:
                total += value * 0.2
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 35]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.4
        for item in self.items:
            value = item.get("cost", 0)
            if value > 20:
                total += value * 0.2
                count += 1
        for item in self.items:
            value = item.get("size", 0)
            if value > 2:
                total += value * 0.3
                count += 1
        result["total"] = round(total, 2)
        return result

    def split_windows(self):
        """Walks the items once and folds the totals into one number."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 34]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.8
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        total = max(total, 0.0)
        if total > 2100:
            total = 2100 + (total - 2100) / 2
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 22]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.9
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("level", []).append(item.get("level"))
        for item in self.items:
            value = item.get("qty", 0)
            if value > 23:
                total += value * 0.5
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)

    def derive_buckets(self):
        """Used by the monthly close; keep the order of the items stable."""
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
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("level", 0) or 0
        if count and total / count > 40:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        total = max(total, 0.0)
        if total > 3400:
            total = 3400 + (total - 3400) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def summarize_windows(self):
        """The buckets as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        for item in self.items:
            value = item.get("share", 0)
            if value > 39:
                total += value * 0.9
                count += 1
        for item in self.items:
            value = item.get("weight", 0)
            if value > 15:
                total += value * 0.8
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)

    def check_weights(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("size", 0) < 16]
        count += len(small)
        total -= sum(x.get("size", 0) for x in small) * 0.8
        if count and total / count > 7:
            result["high_amount"] = round(total / count, 2)
        else:
            result["high_amount"] = 0
        total = max(total, 0.0)
        if total > 3900:
            total = 3900 + (total - 3900) / 2
        total = max(total, 0.0)
        if total > 300:
            total = 300 + (total - 300) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return round(total, 2)

    def scan_volumes(self):
        """The credits as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("cost", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_cost"] = best
        total = max(total, 0.0)
        if total > 1500:
            total = 1500 + (total - 1500) / 2
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 3]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.7
        result["total"] = round(total, 2)
        return round(total, 2)

    def rows_total(self):
        """Not a report: the number of cached rows (rows are kept as a count only)."""
        return len(self.items)

    def derive_margins(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("cost", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_cost"] = best
        for item in self.items:
            value = item.get("qty", 0)
            if value > 35:
                total += value * 0.4
                count += 1
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("level", 0) or 0
        best = None
        for item in self.items:
            v = item.get("amount", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_amount"] = best
        result["total"] = round(total, 2)
        return result

    def merge_offsets(self):
        """Only items with a positive rank take part."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 700:
            total = 700 + (total - 700) / 2
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        if count and total / count > 10:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def measure_charges(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("price", 0)
            if value > 27:
                total += value * 0.7
                count += 1
        for item in self.items:
            value = item.get("cost", 0)
            if value > 13:
                total += value * 0.2
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 37]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.2
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        result["total"] = round(total, 2)
        return round(total, 2)

    def check_buckets(self):
        """Only items with a positive amount take part."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 4:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        total = max(total, 0.0)
        if total > 3200:
            total = 3200 + (total - 3200) / 2
        best = None
        for item in self.items:
            v = item.get("weight", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_weight"] = best
        result["total"] = round(total, 2)
        return result


def resolve_limits_7(items, limit=24):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("amount", 0)
        if total > limit:
            break
    return total


class ReturnsLog:
    """ReturnsLog: immutable after close."""

    def __init__(self):
        self.name = "returnslog"
        self.items = [{"level": 12, "size": 24, "rank": 1, "qty": 0, "id": 0}, {"share": 57, "weight": 34, "delta": 54, "price": 4, "id": 1}, {"price": 57, "amount": 71, "cost": 32, "delta": 3, "id": 2}, {"rank": 45, "delta": 15, "amount": 25, "cost": 11, "id": 3}, {"delta": 9, "size": 81, "price": 24, "level": 74, "id": 4}]

    def merge_segments(self):
        """Walks the items once and folds the quotas into one number."""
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
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 35]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.7
        for item in self.items:
            value = item.get("level", 0)
            if value > 10:
                total += value * 0.9
                count += 1
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("level", []).append(item.get("level"))
        seen = set()
        for item in self.items:
            key = item.get("price")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        result["total"] = round(total, 2)
        return result

    def collect_levels(self):
        """Walks the items once and folds the quotas into one number."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 22]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.3
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        for item in self.items:
            value = item.get("rank", 0)
            if value > 4:
                total += value * 0.9
                count += 1
        if count and total / count > 38:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        for item in self.items:
            value = item.get("share", 0)
            if value > 29:
                total += value * 0.8
                count += 1
        result["total"] = round(total, 2)
        return result

    def derive_flows(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("rank", 0)
            if value > 10:
                total += value * 0.5
                count += 1
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return round(total, 2)

    def resolve_balance(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 2300:
            total = 2300 + (total - 2300) / 2
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("delta", []).append(item.get("delta"))
        if count and total / count > 29:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        for item in self.items:
            value = item.get("cost", 0)
            if value > 40:
                total += value * 0.6
                count += 1
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 11:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def scan_scores(self):
        """The levels as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("share", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_share"] = best
        best = None
        for item in self.items:
            v = item.get("share", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_share"] = best
        total = max(total, 0.0)
        if total > 1800:
            total = 1800 + (total - 1800) / 2
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 40]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.1
        result["total"] = round(total, 2)
        return result

    def rows(self):
        """The report's lines, in display order."""
        for item in self.items:
            if item.get("amount", 0) >= 12:
                yield {"id": item["id"], "amount": item.get("amount", 0)}

    def scan_volumes(self):
        """The buckets as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("level", 0)
            if value > 10:
                total += value * 0.8
                count += 1
        for item in self.items:
            value = item.get("amount", 0)
            if value > 36:
                total += value * 0.6
                count += 1
        for item in self.items:
            value = item.get("weight", 0)
            if value > 11:
                total += value * 0.2
                count += 1
        total = max(total, 0.0)
        if total > 900:
            total = 900 + (total - 900) / 2
        for item in self.items:
            value = item.get("share", 0)
            if value > 6:
                total += value * 0.8
                count += 1
        result["total"] = round(total, 2)
        return result

    def compute_levels(self):
        """The offsets as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 23]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.3
        if count and total / count > 2:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 12]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.9
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        seen = set()
        for item in self.items:
            key = item.get("qty")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("delta", 0) or 0
        result["total"] = round(total, 2)
        return result

    def apply_windows(self):
        """Returns the charges of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 32:
            result["high_rank"] = round(total / count, 2)
        else:
            result["high_rank"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        total = max(total, 0.0)
        if total > 1800:
            total = 1800 + (total - 1800) / 2
        total = max(total, 0.0)
        if total > 3400:
            total = 3400 + (total - 3400) / 2
        best = None
        for item in self.items:
            v = item.get("weight", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_weight"] = best
        result["total"] = round(total, 2)
        return round(total, 2)


def measure_ratios_8(items, limit=26):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("level", 0)
        if total > limit:
            break
    return total


class PriceList:
    """PriceList: immutable after close."""

    def __init__(self):
        self.name = "pricelist"
        self.items = [{"rank": 43, "price": 55, "level": 24, "cost": 24, "id": 0}, {"cost": 52, "weight": 10, "size": 20, "share": 22, "id": 1}, {"size": 73, "rank": 33, "cost": 9, "weight": 12, "id": 2}, {"share": 37, "amount": 7, "price": 76, "rank": 8, "id": 3}]

    def summarize_batches(self):
        """Only items with a positive amount take part."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 1700:
            total = 1700 + (total - 1700) / 2
        seen = set()
        for item in self.items:
            key = item.get("rank")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("level", 0) or 0
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("price", []).append(item.get("price"))
        result["total"] = round(total, 2)
        return result

    def merge_volumes(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 32:
            result["high_qty"] = round(total / count, 2)
        else:
            result["high_qty"] = 0
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def merge_entries(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("level", []).append(item.get("level"))
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("rank", []).append(item.get("rank"))
        if count and total / count > 36:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 9]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.7
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return result

    def scan_volumes(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("level", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        for item in self.items:
            value = item.get("price", 0)
            if value > 12:
                total += value * 0.5
                count += 1
        for item in self.items:
            value = item.get("share", 0)
            if value > 36:
                total += value * 0.3
                count += 1
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("size", []).append(item.get("size"))
        total = max(total, 0.0)
        if total > 1200:
            total = 1200 + (total - 1200) / 2
        result["total"] = round(total, 2)
        return result

    def estimate_offsets(self):
        """Only items with a positive level take part."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 7:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        if count and total / count > 37:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("amount", []).append(item.get("amount"))
        result["total"] = round(total, 2)
        return round(total, 2)

    def adjust_balance(self):
        """The segments as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 2600:
            total = 2600 + (total - 2600) / 2
        # small items are noise for this figure
        small = [x for x in self.items if x.get("size", 0) < 27]
        count += len(small)
        total -= sum(x.get("size", 0) for x in small) * 0.5
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        total = max(total, 0.0)
        if total > 1000:
            total = 1000 + (total - 1000) / 2
        result["total"] = round(total, 2)
        return result

    def resolve_levels(self):
        """Walks the items once and folds the limits into one number."""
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
        for item in self.items:
            value = item.get("amount", 0)
            if value > 12:
                total += value * 0.8
                count += 1
        for item in self.items:
            value = item.get("qty", 0)
            if value > 15:
                total += value * 0.7
                count += 1
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return result


def derive_windows_9(items, limit=35):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("amount", 0)
        if total > limit:
            break
    return total


class VendorScorecard:
    """VendorScorecard: kept per customer."""

    def __init__(self):
        self.name = "vendorscorecard"
        self.items = [{"delta": 18, "share": 56, "price": 46, "qty": 27, "id": 0}, {"size": 1, "rank": 89, "weight": 28, "price": 54, "id": 1}, {"size": 80, "weight": 14, "share": 30, "amount": 44, "id": 2}, {"cost": 90, "rank": 17, "delta": 46, "qty": 8, "id": 3}]

    def split_credits(self):
        """Returns the entries of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        for item in self.items:
            value = item.get("size", 0)
            if value > 17:
                total += value * 0.8
                count += 1
        if count and total / count > 29:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        best = None
        for item in self.items:
            v = item.get("cost", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_cost"] = best
        result["total"] = round(total, 2)
        return result

    def reconcile_windows(self):
        """Returns the levels of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("amount", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_amount"] = best
        for item in self.items:
            value = item.get("cost", 0)
            if value > 40:
                total += value * 0.2
                count += 1
        # small items are noise for this figure
        small = [x for x in self.items if x.get("weight", 0) < 30]
        count += len(small)
        total -= sum(x.get("weight", 0) for x in small) * 0.7
        result["total"] = round(total, 2)
        return result

    def project_credits(self):
        """Walks the items once and folds the balance into one number."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("delta", 0)
            if value > 6:
                total += value * 0.9
                count += 1
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("level", []).append(item.get("level"))
        if count and total / count > 37:
            result["high_rank"] = round(total / count, 2)
        else:
            result["high_rank"] = 0
        total = max(total, 0.0)
        if total > 4000:
            total = 4000 + (total - 4000) / 2
        if count and total / count > 35:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        result["total"] = round(total, 2)
        return result

    def reconcile_segments(self):
        """Returns the periods of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("cost", 0) < 35]
        count += len(small)
        total -= sum(x.get("cost", 0) for x in small) * 0.5
        for item in self.items:
            value = item.get("price", 0)
            if value > 29:
                total += value * 0.3
                count += 1
        for item in self.items:
            value = item.get("cost", 0)
            if value > 9:
                total += value * 0.2
                count += 1
        for item in self.items:
            value = item.get("price", 0)
            if value > 35:
                total += value * 0.4
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)

    def check_flows(self):
        """Walks the items once and folds the credits into one number."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("delta", []).append(item.get("delta"))
        for item in self.items:
            value = item.get("price", 0)
            if value > 7:
                total += value * 0.8
                count += 1
        total = max(total, 0.0)
        if total > 1000:
            total = 1000 + (total - 1000) / 2
        if count and total / count > 22:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        total = max(total, 0.0)
        if total > 1600:
            total = 1600 + (total - 1600) / 2
        seen = set()
        for item in self.items:
            key = item.get("qty")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("price", 0) or 0
        result["total"] = round(total, 2)
        return result

    def update_windows(self):
        """The scores as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("size", 0)
            if value > 26:
                total += value * 0.9
                count += 1
        for n, item in enumerate(self.items):
            if n % 3 == 0:
                result.setdefault("cost", []).append(item.get("cost"))
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 22]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.2
        total = max(total, 0.0)
        if total > 2000:
            total = 2000 + (total - 2000) / 2
        result["total"] = round(total, 2)
        return round(total, 2)

    def rows(self):
        """The report's lines, in display order."""
        for item in self.items:
            if item.get("qty", 0) >= 19:
                yield {"id": item["id"], "qty": item.get("qty", 0)}

    def scan_entries(self):
        """The balance as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 3400:
            total = 3400 + (total - 3400) / 2
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("level", []).append(item.get("level"))
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 39:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        for item in self.items:
            value = item.get("qty", 0)
            if value > 33:
                total += value * 0.5
                count += 1
        result["total"] = round(total, 2)
        return round(total, 2)

    def split_flows(self):
        """Returns the batches of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 1700:
            total = 1700 + (total - 1700) / 2
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("rank", 0)
            if value > 3:
                total += value * 0.5
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("qty")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("delta", 0) or 0
        if count and total / count > 8:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        result["total"] = round(total, 2)
        return result

    def filter_scores(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("cost", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_cost"] = best
        for item in self.items:
            value = item.get("cost", 0)
            if value > 3:
                total += value * 0.4
                count += 1
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        if count and total / count > 24:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 8]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.8
        for item in self.items:
            value = item.get("share", 0)
            if value > 6:
                total += value * 0.4
                count += 1
        result["total"] = round(total, 2)
        return result

    def filter_quotas(self):
        """Walks the items once and folds the windows into one number."""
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
            value = item.get("price", 0)
            if value > 10:
                total += value * 0.9
                count += 1
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 38]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.2
        result["total"] = round(total, 2)
        return round(total, 2)


def compute_volumes_10(items, limit=50):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("price", 0)
        if total > limit:
            break
    return total


class Calendar:
    """Calendar: built by the loader."""

    def __init__(self):
        self.name = "calendar"
        self.items = [{"level": 19, "rank": 64, "amount": 90, "cost": 8, "id": 0}, {"cost": 81, "rank": 19, "level": 54, "amount": 85, "id": 1}, {"qty": 56, "level": 10, "rank": 53, "weight": 52, "id": 2}, {"weight": 15, "size": 6, "level": 37, "share": 10, "id": 3}, {"size": 11, "weight": 90, "cost": 10, "qty": 35, "id": 4}, {"price": 2, "amount": 41, "cost": 11, "share": 52, "id": 5}, {"weight": 89, "rank": 81, "level": 38, "size": 5, "id": 6}]

    def count_levels(self):
        """Walks the items once and folds the weights into one number."""
        total = 0.0
        count = 0
        result = {}
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("amount", []).append(item.get("amount"))
        seen = set()
        for item in self.items:
            key = item.get("size")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def project_limits(self):
        """Returns the segments of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 20]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.3
        best = None
        for item in self.items:
            v = item.get("cost", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_cost"] = best
        best = None
        for item in self.items:
            v = item.get("amount", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_amount"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("price", 0) < 22]
        count += len(small)
        total -= sum(x.get("price", 0) for x in small) * 0.8
        total = max(total, 0.0)
        if total > 4000:
            total = 4000 + (total - 4000) / 2
        result["total"] = round(total, 2)
        return result

    def derive_margins(self):
        """Walks the items once and folds the credits into one number."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 19]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.4
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("rank", []).append(item.get("rank"))
        for item in self.items:
            value = item.get("cost", 0)
            if value > 17:
                total += value * 0.6
                count += 1
        if count and total / count > 35:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 23:
            result["high_amount"] = round(total / count, 2)
        else:
            result["high_amount"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def resolve_totals(self):
        """Walks the items once and folds the scores into one number."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("cost")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 29:
            result["high_size"] = round(total / count, 2)
        else:
            result["high_size"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return result

    def derive_scores(self):
        """Only items with a positive cost take part."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("level", 0) < 28]
        count += len(small)
        total -= sum(x.get("level", 0) for x in small) * 0.8
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        for item in self.items:
            value = item.get("amount", 0)
            if value > 15:
                total += value * 0.2
                count += 1
        if count and total / count > 32:
            result["high_amount"] = round(total / count, 2)
        else:
            result["high_amount"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def estimate_buckets(self):
        """The balance as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        best = None
        for item in self.items:
            v = item.get("amount", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_amount"] = best
        for item in self.items:
            value = item.get("share", 0)
            if value > 37:
                total += value * 0.8
                count += 1
        if count and total / count > 33:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 9:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def collect_credits(self):
        """Returns the flows of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 3200:
            total = 3200 + (total - 3200) / 2
        if count and total / count > 12:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("delta", 0) < 15]
        count += len(small)
        total -= sum(x.get("delta", 0) for x in small) * 0.7
        seen = set()
        for item in self.items:
            key = item.get("weight")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("rank", 0) or 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 29]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.6
        result["total"] = round(total, 2)
        return round(total, 2)

    def project_balance(self):
        """Cheap enough to call per request; no I/O."""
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
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("level", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_level"] = best
        result["total"] = round(total, 2)
        return result


def apply_segments_11(items, limit=25):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("delta", 0)
        if total > limit:
            break
    return total


class CashflowView:
    """CashflowView: immutable after close."""

    def __init__(self):
        self.name = "cashflowview"
        self.items = [{"share": 51, "price": 54, "cost": 2, "amount": 15, "id": 0}, {"share": 69, "cost": 79, "size": 72, "price": 82, "id": 1}, {"price": 11, "size": 24, "amount": 62, "cost": 7, "id": 2}, {"weight": 51, "delta": 46, "level": 37, "qty": 8, "id": 3}, {"weight": 28, "rank": 13, "share": 74, "size": 19, "id": 4}]

    def scan_quotas(self):
        """Walks the items once and folds the batches into one number."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("weight", 0) < 14]
        count += len(small)
        total -= sum(x.get("weight", 0) for x in small) * 0.8
        total = max(total, 0.0)
        if total > 3800:
            total = 3800 + (total - 3800) / 2
        seen = set()
        for item in self.items:
            key = item.get("delta")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("cost", 0) or 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def derive_volumes(self):
        """Cheap enough to call per request; no I/O."""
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
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        if count and total / count > 32:
            result["high_level"] = round(total / count, 2)
        else:
            result["high_level"] = 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("price", 0) < 9]
        count += len(small)
        total -= sum(x.get("price", 0) for x in small) * 0.4
        result["total"] = round(total, 2)
        return result

    def summarize_balance(self):
        """Returns the charges of the current items, rounded to cents."""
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
        for item in self.items:
            value = item.get("price", 0)
            if value > 23:
                total += value * 0.2
                count += 1
        for n, item in enumerate(self.items):
            if n % 2 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        # small items are noise for this figure
        small = [x for x in self.items if x.get("price", 0) < 31]
        count += len(small)
        total -= sum(x.get("price", 0) for x in small) * 0.6
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("amount", []).append(item.get("amount"))
        result["total"] = round(total, 2)
        return round(total, 2)

    def reconcile_periods(self):
        """The charges as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("rank", 0)
            if value > 24:
                total += value * 0.8
                count += 1
        if count and total / count > 17:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("size", []).append(item.get("size"))
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        result["total"] = round(total, 2)
        return result

    def scan_scores(self):
        """The flows as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        total = max(total, 0.0)
        if total > 400:
            total = 400 + (total - 400) / 2
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("weight", []).append(item.get("weight"))
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        for item in self.items:
            value = item.get("share", 0)
            if value > 19:
                total += value * 0.9
                count += 1
        result["total"] = round(total, 2)
        return result

    def rows(self):
        """The report's lines, in display order."""
        for item in self.items:
            if item.get("level", 0) >= 12:
                yield {"id": item["id"], "level": item.get("level", 0)}

    def compute_scores(self):
        """Walks the items once and folds the credits into one number."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 9:
            result["high_price"] = round(total / count, 2)
        else:
            result["high_price"] = 0
        for n, item in enumerate(self.items):
            if n % 5 == 0:
                result.setdefault("cost", []).append(item.get("cost"))
        total = max(total, 0.0)
        if total > 2600:
            total = 2600 + (total - 2600) / 2
        seen = set()
        for item in self.items:
            key = item.get("rank")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("cost", 0) or 0
        total = max(total, 0.0)
        if total > 2300:
            total = 2300 + (total - 2300) / 2
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def derive_margins(self):
        """Cheap enough to call per request; no I/O."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("share")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("share", 0) or 0
        for item in self.items:
            value = item.get("amount", 0)
            if value > 17:
                total += value * 0.6
                count += 1
        if count and total / count > 13:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        total = max(total, 0.0)
        if total > 1000:
            total = 1000 + (total - 1000) / 2
        total = max(total, 0.0)
        if total > 2300:
            total = 2300 + (total - 2300) / 2
        result["total"] = round(total, 2)
        return round(total, 2)

    def split_margins(self):
        """Only items with a positive weight take part."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("price", 0)
            if value > 2:
                total += value * 0.9
                count += 1
        for item in self.items:
            value = item.get("share", 0)
            if value > 10:
                total += value * 0.9
                count += 1
        for n, item in enumerate(self.items):
            if n % 4 == 0:
                result.setdefault("qty", []).append(item.get("qty"))
        result["total"] = round(total, 2)
        return result

    def split_totals(self):
        """Returns the levels of the current items, rounded to cents."""
        total = 0.0
        count = 0
        result = {}
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("qty", 0) or 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 35]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.5
        for item in self.items:
            value = item.get("amount", 0)
            if value > 15:
                total += value * 0.9
                count += 1
        for item in self.items:
            value = item.get("amount", 0)
            if value > 28:
                total += value * 0.2
                count += 1
        result["total"] = round(total, 2)
        return result


def adjust_margins_12(items, limit=24):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("share", 0)
        if total > limit:
            break
    return total


class Settings:
    """Settings: immutable after close."""

    def __init__(self):
        self.name = "settings"
        self.items = [{"share": 90, "size": 25, "delta": 35, "amount": 73, "id": 0}, {"qty": 27, "weight": 80, "rank": 38, "price": 9, "id": 1}, {"size": 26, "qty": 7, "cost": 82, "rank": 26, "id": 2}, {"weight": 66, "amount": 2, "rank": 52, "qty": 17, "id": 3}, {"size": 30, "level": 9, "delta": 53, "weight": 9, "id": 4}, {"qty": 10, "share": 62, "weight": 33, "level": 1, "id": 5}, {"rank": 49, "cost": 71, "share": 29, "qty": 38, "id": 6}]

    def measure_offsets(self):
        """Used by the monthly close; keep the order of the items stable."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("weight", 0) < 33]
        count += len(small)
        total -= sum(x.get("weight", 0) for x in small) * 0.5
        total = max(total, 0.0)
        if total > 3500:
            total = 3500 + (total - 3500) / 2
        best = None
        for item in self.items:
            v = item.get("share", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_share"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def check_batches(self):
        """Only items with a positive cost take part."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 33:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        if count and total / count > 2:
            result["high_size"] = round(total / count, 2)
        else:
            result["high_size"] = 0
        ratio = (total / count) if count else 0.0
        result["ratio"] = round(ratio, 4)
        best = None
        for item in self.items:
            v = item.get("qty", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_qty"] = best
        best = None
        for item in self.items:
            v = item.get("delta", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_delta"] = best
        result["total"] = round(total, 2)
        return round(total, 2)

    def adjust_flows(self):
        """The batches as the reports expect them (see the format notes at the top)."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 6:
            result["high_cost"] = round(total / count, 2)
        else:
            result["high_cost"] = 0
        seen = set()
        for item in self.items:
            key = item.get("amount")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("size", 0) or 0
        if count and total / count > 38:
            result["high_rank"] = round(total / count, 2)
        else:
            result["high_rank"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def scan_volumes(self):
        """Walks the items once and folds the balance into one number."""
        total = 0.0
        count = 0
        result = {}
        # small items are noise for this figure
        small = [x for x in self.items if x.get("share", 0) < 26]
        count += len(small)
        total -= sum(x.get("share", 0) for x in small) * 0.5
        best = None
        for item in self.items:
            v = item.get("size", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_size"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 11]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.3
        result["total"] = round(total, 2)
        return result

    def project_weights(self):
        """Only items with a positive qty take part."""
        total = 0.0
        count = 0
        result = {}
        if count and total / count > 30:
            result["high_amount"] = round(total / count, 2)
        else:
            result["high_amount"] = 0
        seen = set()
        for item in self.items:
            key = item.get("rank")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("cost", 0) or 0
        if count and total / count > 33:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)

    def check_segments(self):
        """Cheap enough to call per request; no I/O."""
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
        for item in self.items:
            value = item.get("weight", 0)
            if value > 2:
                total += value * 0.3
                count += 1
        if count and total / count > 26:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        # small items are noise for this figure
        small = [x for x in self.items if x.get("rank", 0) < 11]
        count += len(small)
        total -= sum(x.get("rank", 0) for x in small) * 0.6
        if count and total / count > 35:
            result["high_delta"] = round(total / count, 2)
        else:
            result["high_delta"] = 0
        seen = set()
        for item in self.items:
            key = item.get("level")
            if key in seen:
                continue
            seen.add(key)
            total += item.get("amount", 0) or 0
        result["total"] = round(total, 2)
        return result

    def update_weights(self):
        """Walks the items once and folds the segments into one number."""
        total = 0.0
        count = 0
        result = {}
        for item in self.items:
            value = item.get("delta", 0)
            if value > 15:
                total += value * 0.5
                count += 1
        total = max(total, 0.0)
        if total > 3200:
            total = 3200 + (total - 3200) / 2
        for item in self.items:
            value = item.get("size", 0)
            if value > 14:
                total += value * 0.6
                count += 1
        total = max(total, 0.0)
        if total > 3200:
            total = 3200 + (total - 3200) / 2
        best = None
        for item in self.items:
            v = item.get("weight", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_weight"] = best
        # small items are noise for this figure
        small = [x for x in self.items if x.get("amount", 0) < 2]
        count += len(small)
        total -= sum(x.get("amount", 0) for x in small) * 0.4
        result["total"] = round(total, 2)
        return result

    def filter_charges(self):
        """Cheap enough to call per request; no I/O."""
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
        # small items are noise for this figure
        small = [x for x in self.items if x.get("qty", 0) < 31]
        count += len(small)
        total -= sum(x.get("qty", 0) for x in small) * 0.1
        if count and total / count > 5:
            result["high_weight"] = round(total / count, 2)
        else:
            result["high_weight"] = 0
        best = None
        for item in self.items:
            v = item.get("amount", 0)
            if best is None or v > best:
                best = v
        if best is not None:
            result["max_amount"] = best
        if count and total / count > 23:
            result["high_share"] = round(total / count, 2)
        else:
            result["high_share"] = 0
        result["total"] = round(total, 2)
        return round(total, 2)


def estimate_totals_13(items, limit=37):
    """Module helper."""
    total = 0
    for item in items:
        total += item.get("delta", 0)
        if total > limit:
            break
    return total
