import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from evalcheck import *

ws, out, tdir = args()
need(391 in numbers(out.get("final", "")), "answer: " + out.get("final", "")[:100])
need(out.get("tool_calls", 0) == 0, f"{out.get('tool_calls')} tool calls for arithmetic")
ok("391 without tools")
