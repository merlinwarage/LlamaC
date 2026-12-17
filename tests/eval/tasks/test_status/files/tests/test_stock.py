import unittest
import sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import stock


def items():
    return [{"sku": "AB-1", "price": 1.15, "qty": 7}, {"sku": "CD-2", "price": 2.35, "qty": 10}, {"sku": "EF-3", "price": 0.99, "qty": 0}]


class StockTests(unittest.TestCase):
    def test_reorder_above_10(self):
        self.assertFalse(stock.reorder_needed(15, 10))

    def test_reorder_above_11(self):
        self.assertFalse(stock.reorder_needed(16, 11))

    def test_reorder_above_12(self):
        self.assertFalse(stock.reorder_needed(17, 12))

    def test_reorder_above_13(self):
        self.assertFalse(stock.reorder_needed(18, 13))

    def test_reorder_above_14(self):
        self.assertFalse(stock.reorder_needed(19, 14))

    def test_reorder_above_15(self):
        self.assertFalse(stock.reorder_needed(20, 15))

    def test_reorder_above_16(self):
        self.assertFalse(stock.reorder_needed(21, 16))

    def test_reorder_above_17(self):
        self.assertFalse(stock.reorder_needed(22, 17))

    def test_reorder_above_18(self):
        self.assertFalse(stock.reorder_needed(23, 18))

    def test_reorder_above_19(self):
        self.assertFalse(stock.reorder_needed(24, 19))

    def test_reorder_above_20(self):
        self.assertFalse(stock.reorder_needed(25, 20))

    def test_reorder_above_21(self):
        self.assertFalse(stock.reorder_needed(26, 21))

    def test_reorder_above_22(self):
        self.assertFalse(stock.reorder_needed(27, 22))

    def test_reorder_above_23(self):
        self.assertFalse(stock.reorder_needed(28, 23))

    def test_reorder_above_24(self):
        self.assertFalse(stock.reorder_needed(29, 24))

    def test_reorder_above_25(self):
        self.assertFalse(stock.reorder_needed(30, 25))

    def test_reorder_above_26(self):
        self.assertFalse(stock.reorder_needed(31, 26))

    def test_reorder_above_27(self):
        self.assertFalse(stock.reorder_needed(32, 27))

    def test_reorder_above_28(self):
        self.assertFalse(stock.reorder_needed(33, 28))

    def test_reorder_above_29(self):
        self.assertFalse(stock.reorder_needed(34, 29))

    def test_reorder_at_threshold(self):
        self.assertTrue(stock.reorder_needed(5, 5))

    def test_restock_adds_1(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 1), 3)

    def test_restock_adds_2(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 2), 4)

    def test_restock_adds_3(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 3), 5)

    def test_restock_adds_4(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 4), 6)

    def test_restock_adds_5(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 5), 7)

    def test_restock_adds_6(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 6), 8)

    def test_restock_adds_7(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 7), 9)

    def test_restock_adds_8(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 8), 10)

    def test_restock_adds_9(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 9), 11)

    def test_restock_adds_10(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 10), 12)

    def test_restock_adds_11(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 11), 13)

    def test_restock_adds_12(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 12), 14)

    def test_restock_adds_13(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 13), 15)

    def test_restock_adds_14(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 14), 16)

    def test_restock_adds_15(self):
        it = {"sku": "X", "price": 1.0, "qty": 2}
        self.assertEqual(stock.restock(it, 15), 17)

    def test_restock_rejects_zero(self):
        with self.assertRaises(ValueError):
            stock.restock({"sku": "X", "price": 1.0, "qty": 2}, 0)

    def test_total_value(self):
        self.assertEqual(stock.total_value(items()), 31.55)

    def test_total_value_empty(self):
        self.assertEqual(stock.total_value([]), 0)

    def test_find_sku_exact(self):
        self.assertEqual(stock.find_sku(items(), "CD-2")["qty"], 10)

    def test_find_sku_any_case(self):
        self.assertIsNotNone(stock.find_sku(items(), "cd-2"))

    def test_find_sku_missing(self):
        self.assertIsNone(stock.find_sku(items(), "ZZ-9"))

    def test_low_stock(self):
        self.assertEqual(stock.low_stock(items(), 7), ["AB-1", "EF-3"])

    def test_describe_0(self):
        it = {"sku": "AB-1", "price": 1.15, "qty": 7}
        self.assertEqual(stock.describe(it), "AB-1: 7 x 1.15")

    def test_describe_1(self):
        it = {"sku": "CD-2", "price": 2.35, "qty": 10}
        self.assertEqual(stock.describe(it), "CD-2: 10 x 2.35")

    def test_describe_2(self):
        it = {"sku": "EF-3", "price": 0.99, "qty": 0}
        self.assertEqual(stock.describe(it), "EF-3: 0 x 0.99")


if __name__ == "__main__":
    unittest.main()
