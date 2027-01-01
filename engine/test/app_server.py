"""Runs the app's screens in a desktop browser with the real sound engine behind them, for testing.
   python3 engine/test/app_server.py libluma.so port [folder for saves]    then open http://127.0.0.1:port"""
import base64, ctypes as C, http.server, json, os, sys, threading, time
import numpy as np
lib = C.CDLL(sys.argv[1]); PORT = int(sys.argv[2]); SAVE = sys.argv[3] if len(sys.argv) > 3 else "/tmp/luma-saves"; os.makedirs(SAVE, exist_ok=True); WEB = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../web")
for f in ("status", "scope", "recipes", "recipe", "clip"): getattr(lib, "luma_" + f).restype = C.c_char_p
FP = C.POINTER(C.c_float); lib.luma_start.argtypes = [C.c_double]; lib.luma_keymap.argtypes = [C.c_int, C.c_float]; lib.luma_load.argtypes = [C.c_int, C.c_int, C.c_char_p, FP, FP, C.c_int, C.c_double]; lib.luma_start(48000); tape = []; log = []
def audio():
    t = time.time(); b = np.zeros(960, np.float32)
    while True:
        lib.luma_render(b.ctypes.data_as(FP), 480); tape.append((b * 32767).astype(np.int16).tobytes()); del tape[:-12000]; t += .01; d = t - time.time()
        if d > 0: time.sleep(d)
threading.Thread(target=audio, daemon=True).start(); s = lambda b: b.decode(); path = lambda k: os.path.join(SAVE, os.path.basename(k)); smp = {}
def put(k, lane, kind):
    try: m = json.load(open(path(k) + ".json")); d = np.fromfile(path(k) + ".pcm", np.int16).reshape(-1, 2).astype(np.float32) / 32768
    except OSError: return False
    a, b = d[:, 0].copy(), d[:, 1].copy(); lib.luma_load(lane, kind, m["name"].encode(), a.ctypes.data_as(FP), b.ctypes.data_as(FP), len(a), m["rate"]); return True
def write(k, t): open(path(k), "w").write(t)
def read(k): return open(path(k)).read() if os.path.exists(path(k)) else ""
def begin(k, n, r): smp.update(k=k, n=n, r=r, d=b"")
def chunk(b): smp["d"] += base64.b64decode(b)
def end(l, k): open(path(smp["k"]) + ".pcm", "wb").write(smp["d"]); json.dump({"name": smp["n"], "rate": smp["r"]}, open(path(smp["k"]) + ".json", "w")); put(smp["k"], l, k); return True
API = dict(ready=lambda: True, cmd=lambda t: lib.luma_cmd(t.encode()) and None, status=lambda: s(lib.luma_status()), scope=lambda: s(lib.luma_scope()), recipes=lambda p: s(lib.luma_recipes(p)), recipe=lambda l, p, r: s(lib.luma_recipe(l, p, r)), clip=lambda l, k: s(lib.luma_clip(l, k)), cut=lambda l, n: lib.luma_cut(l, n) and None, resetClip=lambda l, k: lib.luma_reset_clip(l, k) and None, key=lambda b, d: lib.luma_key(b, d) and None, keymap=lambda a, v: lib.luma_keymap(a, v) and None, direct=lambda b: None, leave=lambda: None, learn=lambda b: None, teach=lambda m: write('buttons', m), log=lambda t: log.append(t), read=read, write=write, restore=put, sampleBegin=begin, sampleChunk=chunk, sampleEnd=end, _tape=lambda sec: base64.b64encode(b"".join(tape[-int(sec * 100):])).decode(), _log=lambda: log)
SHIM = "<script>window.LumaNative=new Proxy({},{get:(_,m)=>(...a)=>{const x=new XMLHttpRequest();x.open('POST','/n/'+m,false);x.send(JSON.stringify(a));return x.responseText?JSON.parse(x.responseText):undefined;}});</script>"
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass
    def reply(self, b, t): self.send_response(200); self.send_header("Content-Type", t); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_GET(self):
        p = self.path.split("?")[0].strip("/") or "index.html"; f = os.path.join(WEB, os.path.basename(p))
        if not os.path.exists(f): self.reply(b"", "text/plain"); return
        b = open(f, "rb").read(); self.reply(b.replace(b"<script src=\"sounds.js\">", SHIM.encode() + b"<script src=\"sounds.js\">") if p == "index.html" else b, {"html": "text/html", "css": "text/css", "js": "text/javascript"}.get(p.split(".")[-1], "font/woff2"))
    def do_POST(self):
        a = json.loads(self.rfile.read(int(self.headers["Content-Length"])) or "[]"); self.reply(json.dumps(API[self.path[3:]](*a)).encode(), "application/json")
http.server.ThreadingHTTPServer(("127.0.0.1", PORT), H).serve_forever()
