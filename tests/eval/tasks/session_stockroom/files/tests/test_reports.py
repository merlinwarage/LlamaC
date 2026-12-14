import io
import os
import tempfile
import unittest
from contextlib import redirect_stdout

from stockroom import cli, reports
from tests.test_inventory import sample


class ReportTests(unittest.TestCase):
    def test_format_table_aligns(self):
        t = reports.format_table(["A", "N"], [("x", 1), ("yy", 10)], right=(1,))
        self.assertEqual(t.splitlines(), ["A    N", "--  --", "x    1", "yy  10"])

    def test_low_stock_order(self):
        self.assertEqual([i.sku for i in reports.low_stock(sample())], ["NUT-M6", "GLUE-50"])

    def test_valuation(self):
        self.assertEqual(reports.valuation_by_location(sample()), [("A1", 2, 650, 44.5), ("B2", 1, 4, 14.0)])
        self.assertIn("TOTAL", reports.valuation_report(sample()))

    def test_movement_summary(self):
        inv = sample()
        inv.ship("NUT-M6", 20)
        inv.adjust("NUT-M6", -5)
        self.assertEqual(reports.movement_summary(inv)["NUT-M6"], {"received": 150, "shipped": 20, "adjusted": -5})

    def test_tag_counts(self):
        self.assertEqual(reports.tag_counts(sample())[0], ("fastener", 2))


class CliTests(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.file = os.path.join(self.dir.name, "stock.csv")

    def tearDown(self):
        self.dir.cleanup()

    def run_cli(self, *args):
        out = io.StringIO()
        with redirect_stdout(out):
            code = cli.main(["--file", self.file] + list(args))
        return code, out.getvalue()

    def test_add_receive_ship(self):
        self.assertEqual(self.run_cli("add", "TAPE", "Tape 25 m", "--qty", "10", "--level", "4")[0], 0)
        self.assertEqual(self.run_cli("receive", "TAPE", "5")[1].strip(), "TAPE: 15 in stock")
        self.assertEqual(self.run_cli("ship", "TAPE", "3")[1].strip(), "TAPE: shipped 3, 12 left")

    def test_unknown_item_is_an_error(self):
        self.run_cli("add", "TAPE", "Tape")
        self.assertEqual(self.run_cli("receive", "NOPE", "1")[0], 1)

    def test_low_report(self):
        self.run_cli("add", "TAPE", "Tape", "--qty", "2", "--level", "4")
        self.assertIn("TAPE", self.run_cli("low")[1])


if __name__ == "__main__":
    unittest.main()
