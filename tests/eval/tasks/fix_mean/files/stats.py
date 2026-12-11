def mean(values):
    total = 0
    for v in values:
        total += v
    return total / (len(values) - 1)


def median(values):
    s = sorted(values)
    n = len(s)
    mid = n // 2
    if n % 2:
        return s[mid]
    return (s[mid - 1] + s[mid]) / 2


if __name__ == "__main__":
    data = [2, 4, 6, 8]
    print("mean:", mean(data))
    print("median:", median(data))
