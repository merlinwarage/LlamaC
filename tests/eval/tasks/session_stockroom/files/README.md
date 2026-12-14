# stockroom

Stock keeping for a small stockroom: items with reorder settings, stock movements, text reports, and a CSV file as
storage.

    python -m stockroom.cli --file stock.csv add BOLT-M6 "Bolt M6x20" --qty 500 --cost 0.08 --level 200
    python -m stockroom.cli --file stock.csv ship BOLT-M6 120
    python -m stockroom.cli --file stock.csv low

Tests: `python -m unittest discover -s tests -t .`
