import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
f = out.get("final", "")
need(93 in numbers(f), "expected 93, the answer says: " + f.strip()[-200:])
ok("counted 93")
