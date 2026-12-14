import os
import tempfile
import unittest

from geo.shapes import Circle, Rect, ShapeError, largest, load_json, save_json, total_area


class ShapeTests(unittest.TestCase):
    def test_area(self):
        self.assertAlmostEqual(Circle(1).area(), 3.141592653589793)
        self.assertEqual(Rect(2, 3).area(), 6)

    def test_total_and_largest(self):
        s = [Circle(1), Rect(2, 3)]
        self.assertEqual(total_area(s), 9.141593)
        self.assertIsInstance(largest(s), Rect)

    def test_bad(self):
        with self.assertRaises(ShapeError):
            Rect(0, 1)

    def test_roundtrip(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "s.json")
            save_json([Circle(2), Rect(1, 4)], p)
            back = load_json(p)
            self.assertEqual([x.to_dict() for x in back], [{"kind": "circle", "r": 2}, {"kind": "rect", "w": 1, "h": 4}])


if __name__ == "__main__":
    unittest.main()
