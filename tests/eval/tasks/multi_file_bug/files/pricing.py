def apply_discount(total, percent):
    """total minus percent %"""
    return total - total * percent // 100


def with_vat(total, rate=27):
    return round(total * (100 + rate) / 100, 2)
