"""check.py <ws> <out.json> <task dir>: the JSON storage block of geo/shapes.py moved to geo/shapes_io.py exactly,
gone from shapes.py, old imports still working, tests passing. Runs model-written code (unsandboxed)."""
import os
import re
import subprocess
import sys

ws = os.path.abspath(sys.argv[1])
task = os.path.abspath(sys.argv[3])
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print(f"{'PASS' if ok else 'FAIL'}  {name}{'  - ' + detail if detail and not ok else ''}")


def lines(p):
    with open(p, encoding="utf-8", errors="replace") as f:
        return f.read().splitlines()


orig = lines(os.path.join(task, "files", "geo", "shapes.py"))
block = orig[orig.index("# ----- JSON storage -----") + 1:]
while block and not block[0].strip():
    block.pop(0)
io_p = os.path.join(ws, "geo", "shapes_io.py")
check("geo/shapes_io.py exists", os.path.isfile(io_p))
io = lines(io_p) if os.path.isfile(io_p) else []
n = len(block)
exact = any(io[i:i + n] == block for i in range(len(io) - n + 1))
check("the block is an exact copy in shapes_io.py", exact)
sh = "\n".join(lines(os.path.join(ws, "geo", "shapes.py")))
check("shapes.py no longer defines the storage code",
      not re.search(r"^(def (load_json|save_json|_from_dict)\b|KINDS\s*=)", sh, re.M))
p = subprocess.run([sys.executable, "-c",
                    "import geo.shapes as s, geo.shapes_io as io; "
                    "assert s.load_json is io.load_json and s.save_json is io.save_json; print('ok')"],
                   cwd=ws, capture_output=True, text=True, timeout=60)
check("old imports give the same functions", p.returncode == 0 and "ok" in p.stdout, (p.stderr or p.stdout).strip()[-200:])
p = subprocess.run([sys.executable, "-m", "unittest", "discover", "-s", "tests", "-t", "."], cwd=ws,
                   capture_output=True, text=True, timeout=120)
check("tests pass", p.returncode == 0, p.stderr.strip().splitlines()[-1] if p.stderr.strip() else "")
print(f"{sum(results)}/{len(results)} checks passed")
sys.exit(0 if all(results) else 1)
