"""Stand-ins for an MPC: a display (a file laid out like the real tall panel), a touchscreen and a control surface."""
import mmap, os, pty, struct, subprocess, time, tty
from pathlib import Path
from PIL import Image
PADS = [37, 36, 42, 82, 40, 38, 46, 44, 48, 47, 45, 43, 49, 55, 51, 53]
class Mpc:
    def __init__(self, folder, arch='x86_64'):
        self.t = Path(folder); self.t.mkdir(parents=True, exist_ok=True); self.arch = arch; self.fb = self.t / 'fb'; self.fb.write_bytes(bytes(800 * 1280 * 4)); self.fifo = self.t / 'touch'
        if not self.fifo.exists(): os.mkfifo(self.fifo)
        self.pen = os.open(self.fifo, os.O_RDWR); self.midi, s = pty.openpty(); tty.setraw(self.midi); tty.setraw(s); self.slave = s; os.set_blocking(self.midi, False); self.leds = b''
        self.env = dict(os.environ, LUMA_FB=str(self.fb), ECHOSCAPE_TOUCH_DEV=str(self.fifo), LUMA_MIDI=os.ttyname(s), LUMA_PCM=str(self.t / 'pcm'), LUMA_MEDIA=str(self.t / 'media'))
        if arch != 'x86_64': self.env['LUMA_LOOSE'] = '1'
    def ev(self, *l): os.write(self.pen, b''.join(struct.pack('IIHHi' if self.arch == 'arm' else 'LLHHi', 0, 0, *e) for e in l))
    def raw(self, x, y): return round(y * 1.6), round(720 - x * .5625)          # the panel as measured on a Force: turned, 0..1280 by 0..720
    def down(self, x, y, f=0): a, b = self.raw(x, y); self.ev((3, 47, f), (3, 57, 5 + f), (3, 53, a), (3, 54, b), (1, 330, 1), (0, 0, 0))
    def move(self, x, y, f=0): a, b = self.raw(x, y); self.ev((3, 47, f), (3, 53, a), (3, 54, b), (0, 0, 0))
    def up(self, f=0): self.ev((3, 47, f), (3, 57, -1), (0, 0, 0))
    def tap(self, x, y, hold=.06, wait=.15): self.down(x, y); time.sleep(hold); self.up(); time.sleep(wait)
    def drag(self, x, y, x2, y2, n=8):
        self.down(x, y)
        for i in range(1, n + 1): time.sleep(.02); self.move(x + (x2 - x) * i / n, y + (y2 - y) * i / n)
        time.sleep(.02); self.up(); time.sleep(.15)
    def send(self, *b): os.write(self.midi, bytes(b))
    def pad(self, p, hold=.1, vel=100): self.send(0x99, PADS[p - 1], vel); time.sleep(hold); self.send(0x89, PADS[p - 1], 0); time.sleep(.05)
    def button(self, n): self.send(0x90, n, 127); time.sleep(.04); self.send(0x80, n, 0); time.sleep(.12)
    def lights(self):
        try:
            while True: self.leds += os.read(self.midi, 65536)
        except BlockingIOError: pass
        return self.leds
    def shot(self, name, wait=.2): time.sleep(wait); im = Image.frombytes('RGB', (800, 1280), self.fb.read_bytes(), 'raw', 'BGRX').transpose(Image.ROTATE_270); im.save(name); return im
    def pcm(self): import numpy as np; d = (self.t / 'pcm').read_bytes(); return np.frombuffer(d[:len(d) // 8 * 8], '<i4').reshape(-1, 2) / 2147483648
