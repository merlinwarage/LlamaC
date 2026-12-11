import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
import json as _j
try:
    d = _j.loads(read(os.path.join(ws, "messages.json")))
except Exception as e:
    fail("not valid JSON: " + str(e))
need(d.get("hello") == "Hello!" and d.get("bye") == "Goodbye.", "other entries changed")
need(d.get("note") == 'She said "hi" and saved it to C:\\temp\\new folder', "note = " + repr(d.get("note")))
ok("exact value")
