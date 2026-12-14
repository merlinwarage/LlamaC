"""Shapes with area and perimeter, plus JSON storage."""
import json
import math
import os
import tempfile


class ShapeError(Exception):
    pass


class Shape:
    kind = "shape"

    def area(self):
        raise NotImplementedError

    def perimeter(self):
        raise NotImplementedError

    def to_dict(self):
        raise NotImplementedError


class Circle(Shape):
    kind = "circle"

    def __init__(self, r):
        if r <= 0:
            raise ShapeError(f"radius must be positive: {r}")
        self.r = r

    def area(self):
        return math.pi * self.r ** 2

    def perimeter(self):
        return 2 * math.pi * self.r

    def to_dict(self):
        return {"kind": self.kind, "r": self.r}


class Rect(Shape):
    kind = "rect"

    def __init__(self, w, h):
        if w <= 0 or h <= 0:
            raise ShapeError(f"sides must be positive: {w} x {h}")
        self.w, self.h = w, h

    def area(self):
        return self.w * self.h

    def perimeter(self):
        return 2 * (self.w + self.h)

    def to_dict(self):
        return {"kind": self.kind, "w": self.w, "h": self.h}


def total_area(shapes):
    return round(sum(s.area() for s in shapes), 6)


def largest(shapes):
    return max(shapes, key=lambda s: s.area()) if shapes else None


# ----- JSON storage -----

KINDS = {"circle": Circle, "rect": Rect}


def _from_dict(d):
    try:
        cls = KINDS[d["kind"]]
    except KeyError:
        raise ShapeError(f"unknown shape: {d!r}")
    args = {k: v for k, v in d.items() if k != "kind"}
    return cls(**args)


def load_json(path):
    with open(path, encoding="utf-8") as f:
        data = json.load(f)
    if not isinstance(data, list):
        raise ShapeError("the file must hold a list of shapes")
    return [_from_dict(d) for d in data]


def save_json(shapes, path):
    folder = os.path.dirname(os.path.abspath(path))
    fd, tmp = tempfile.mkstemp(dir=folder, suffix=".tmp")
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            json.dump([s.to_dict() for s in shapes], f, indent=2)
        os.replace(tmp, path)
    except BaseException:
        os.unlink(tmp)
        raise
