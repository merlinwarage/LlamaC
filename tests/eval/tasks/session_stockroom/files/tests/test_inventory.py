import datetime as dt
import os
import tempfile
import unittest

from stockroom.inventory import (CsvFormatError, DuplicateItem, Inventory, Item, StockError, UnknownItem,
                                 load_csv, save_csv)


def fixed_clock():
    t = [dt.datetime(2026, 1, 1, 9, 0)]

    def now():
        t[0] += dt.timedelta(minutes=1)
        return t[0]
    return now


def sample():
    inv = Inventory(clock=fixed_clock())
    inv.add_item(Item("BOLT-M6", "Bolt M6x20", qty=500, cost=0.08, reorder_level=200, reorder_qty=1000,
                      pack_size=250, location="A1", tags=["fastener", "steel"]))
    inv.add_item(Item("NUT-M6", "Nut M6", qty=150, cost=0.03, reorder_level=200, reorder_qty=900,
                      pack_size=500, location="A1", tags=["fastener"]))
    inv.add_item(Item("GLUE-50", "Glue 50 ml", qty=4, cost=3.5, reorder_level=5, reorder_qty=12,
                      pack_size=6, location="B2", tags=["chemical"]))
    return inv


class ItemTests(unittest.TestCase):
    def test_value_rounds_to_cents(self):
        self.assertEqual(Item("A", "a", qty=3, cost=0.333).value(), 1.0)

    def test_needs_reorder_at_level(self):
        self.assertTrue(Item("A", "a", qty=5, reorder_level=5).needs_reorder())
        self.assertFalse(Item("A", "a", qty=6, reorder_level=5).needs_reorder())

    def test_validate_rejects_bad_fields(self):
        for bad in (Item("", "a"), Item("A B", "a"), Item("A", " "), Item("A", "a", qty=-1),
                    Item("A", "a", pack_size=0)):
            with self.assertRaises(ValueError):
                bad.validate()

    def test_has_tag_ignores_case(self):
        self.assertTrue(Item("A", "a", tags=["Steel"]).has_tag("steel"))


class InventoryTests(unittest.TestCase):
    def test_add_and_get(self):
        inv = sample()
        self.assertEqual(len(inv), 3)
        self.assertEqual(inv.get("NUT-M6").name, "Nut M6")
        self.assertEqual([i.sku for i in inv], ["BOLT-M6", "GLUE-50", "NUT-M6"])

    def test_duplicate_and_unknown(self):
        inv = sample()
        with self.assertRaises(DuplicateItem):
            inv.add_item(Item("NUT-M6", "again"))
        with self.assertRaises(UnknownItem):
            inv.get("NOPE")

    def test_remove_refuses_stock_unless_forced(self):
        inv = sample()
        with self.assertRaises(StockError):
            inv.remove_item("GLUE-50")
        inv.remove_item("GLUE-50", force=True)
        self.assertNotIn("GLUE-50", inv)

    def test_receive_and_ship(self):
        inv = sample()
        self.assertEqual(inv.receive("NUT-M6", 50), 200)
        self.assertEqual(inv.ship("NUT-M6", 30), 30)
        self.assertEqual(inv.get("NUT-M6").qty, 170)

    def test_ship_more_than_stock_ships_what_is_there(self):
        inv = sample()
        self.assertEqual(inv.ship("GLUE-50", 10), 4)
        self.assertEqual(inv.get("GLUE-50").qty, 0)

    def test_adjust_never_goes_negative(self):
        inv = sample()
        self.assertEqual(inv.adjust("GLUE-50", -10, "count"), 0)
        self.assertEqual(inv.movements("GLUE-50")[-1].delta, -4)

    def test_quantities_must_be_positive(self):
        inv = sample()
        with self.assertRaises(ValueError):
            inv.receive("NUT-M6", 0)
        with self.assertRaises(ValueError):
            inv.ship("NUT-M6", -1)

    def test_move_logs_locations(self):
        inv = sample()
        self.assertEqual(inv.move("GLUE-50", "C3"), "B2")
        self.assertEqual(inv.movements("GLUE-50")[-1].note, "B2 -> C3")

    def test_bulk_receive(self):
        inv = sample()
        n = inv.bulk_receive(["# delivery 17", "NUT-M6 500", "", "GLUE-50 12  # two packs"])
        self.assertEqual(n, 512)
        self.assertEqual(inv.get("GLUE-50").qty, 16)
        with self.assertRaises(ValueError):
            inv.bulk_receive(["NUT-M6 five"])

    def test_search_and_locations(self):
        inv = sample()
        self.assertEqual([i.sku for i in inv.search("m6")], ["BOLT-M6", "NUT-M6"])
        self.assertEqual([i.sku for i in inv.search("chem")], ["GLUE-50"])
        self.assertEqual(sorted(inv.by_location()), ["A1", "B2"])

    def test_total_value(self):
        self.assertEqual(sample().total_value(), 58.5)

    def test_movements_since(self):
        inv = sample()
        cut = inv.history[-1].when
        inv.receive("NUT-M6", 1)
        self.assertEqual(len(inv.movements(since=cut)), 2)


class CsvTests(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.path = os.path.join(self.dir.name, "stock.csv")

    def tearDown(self):
        self.dir.cleanup()

    def test_round_trip(self):
        save_csv(sample(), self.path)
        inv = load_csv(self.path)
        self.assertEqual([(i.sku, i.qty, i.pack_size, i.tags) for i in inv],
                         [(i.sku, i.qty, i.pack_size, i.tags) for i in sample()])
        self.assertEqual(inv.history, [])

    def test_bad_number_names_the_line(self):
        with open(self.path, "w", encoding="utf-8") as f:
            f.write("sku,name,qty\nA,Alpha,3\nB,Beta,lots\n")
        with self.assertRaises(CsvFormatError) as cm:
            load_csv(self.path)
        self.assertEqual(cm.exception.line, 3)

    def test_missing_columns_default(self):
        with open(self.path, "w", encoding="utf-8") as f:
            f.write("sku,name\nA,Alpha\n")
        item = load_csv(self.path).get("A")
        self.assertEqual((item.qty, item.pack_size, item.tags), (0, 1, []))


if __name__ == "__main__":
    unittest.main()
