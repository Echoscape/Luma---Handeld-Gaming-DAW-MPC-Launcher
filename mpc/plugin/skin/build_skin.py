#!/usr/bin/env python3
"""build_skin.py - builds Luma 8's MPC touch pages into ../skins/.

  F1 SOUND   the picked lane's engine, sound and main knobs, with a picture that moves with it
  F2 PLAY    arp, chords, octave, glide, and how pads play
  F3 STEPS   sixteen steps of eight rows, tap to change
  F4 LOAD    2,100 chop recipes, and samples from any drive
  F5 MIX     a fader, pan, mute and solo for each lane
  F6 SONG    starter songs, patterns that play in turn, key and scale

The pictures are drawn by art/pages.js (node skin/art/render.js) into images/, with their places in layout.json.
The parameters come from the plugin:  host_sim <native build> dump > params.json

    python3 skin/build_skin.py params.json
"""
import json
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PLUGIN = os.path.dirname(HERE)

# ---------------------------------------------------------------- order-preserving JSON
# The MPC's skin parser reads keys in order and relies on duplicate "version" keys, so the
# files are handled as lists of (key, value) pairs, never as dicts.

class Obj(list):
    pass


def load_pairs(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f, object_pairs_hook=lambda pairs: Obj(pairs))


def dump_pairs(value, indent=0):
    pad = "  " * indent
    if isinstance(value, Obj):
        if not value:
            return "{}"
        items = ["%s  %s: %s" % (pad, json.dumps(k), dump_pairs(v, indent + 1)) for k, v in value]
        return "{\n" + ",\n".join(items) + "\n" + pad + "}"
    if isinstance(value, list):
        if not value:
            return "[]"
        items = ["%s  %s" % (pad, dump_pairs(v, indent + 1)) for v in value]
        return "[\n" + ",\n".join(items) + "\n" + pad + "]"
    return json.dumps(value)


def get(obj, key):
    for k, v in obj:
        if k == key:
            return v
    raise KeyError(key)


def setk(obj, key, value):
    for i, (k, v) in enumerate(obj):
        if k == key:
            obj[i] = (k, value)
            return
    obj.append((key, value))


def O(*pairs):
    return Obj(list(pairs))

# ---------------------------------------------------------------- component helpers

def bounds(x, y, w, h, focus="No", when=None, hide=False):
    pairs = [("version", 2 if when else 1), ("acceptsHWFocus", focus), ("showWhenDataModelInvalid", "Hide" if hide else "Show"),
             ("whenVisible", "Always"), ("boundsType", "Absolute"), ("bounds", "%d %d %d %d" % (x, y, w, h))]
    if when:
        pairs.append(("additionalInvalidatingHandles", list(when)))
    return Obj(pairs)


def entry(name, kind, data, b, handle=None):
    remap = [O(("key", "Data"), ("value", handle))] if handle else []
    return O(("version", 2), ("componentData", O(("version", 1), ("name", name), ("type", kind), ("data", data))),
             ("handle remapping", O(("version", 1), ("map", remap))), ("bounds", b))


def text_style(height, colour, just, style="Bold"):
    return O(("version", 1), ("font", O(("version", 1), ("name", "Titillium Web"), ("style", style), ("height", float(height)))),
             ("colour", colour), ("justification", just), ("case", "Original"))


def background(colour="0"):
    side = lambda: O(("version", 1), ("colour", colour), ("image", ""))
    return O(("version", 1), ("focussed", side()), ("unfocussed", side()))


def component(children, actions=(), colour="0", ignore=False):
    return O(("version", 2), ("actions", list(actions)), ("backgroundData", background(colour)), ("ignoreMousePresses", ignore),
             ("disableCoarseDataWheel", False), ("componentsData", children))


def action(on, handler, extra=""):
    return O(("version", 1), ("onAction", on), ("handler", handler), ("handleName", "Data"), ("additionalData", extra))


def overlay(kind, *extra):
    lost = O(("version", 1), ("onAction", "Focus Lost"), ("handler", "Focus Lost"), ("handleName", "Focus Lost"), ("additionalData", ""))
    first = 2 if kind == "KnobOverlay" else 1
    data = O(("version", first), ("version", 1), ("actions", [lost]), *extra, ("handleName", "Data"))
    return component([entry("overlay", kind, data, bounds(0, 0, 1280, 800))], colour="ff17181d", ignore=True)


def touch(overlay_name):
    """Touching a control brings its Q-Links up; a double tap opens the big editor or the list."""
    return [action("Mouse Down", "Q-Link"), action("Double Click", "Show Overlay", overlay_name), action("Enter Pressed", "Show Overlay", overlay_name)]


def focus_ring(w, h):
    e = entry("focus", "Focus", O(("version", 1), ("backgroundColour", "14ffffff"), ("outlineColour", "ffe9e9ee"), ("backgroundInset", 4.0),
                                  ("outlineThickness", 2.0)), bounds(0, 0, w, h))
    setk(get(e, "bounds"), "whenVisible", "WhenFocussed")
    return e


def fader(pic, drag):
    w, h = pic["w"], pic["h"]
    knob = O(("version", 3), ("knobType", "FilmStrip"), ("filmStrip", pic["name"] + ".png"), ("numFrames", pic["frames"]), ("invert", False),
             ("dragOrientation", drag), ("handleName", "Data"))
    return component([focus_ring(w, h), entry("fader", "Knob", knob, bounds(0, 0, w, h))], touch("knob overlay"))


class Pages:
    def __init__(self, params, layout):
        self.index = {p["name"]: p["index"] for p in params}
        self.pics = {p["name"]: p for p in layout}
        self.defs = [("knob overlay", overlay("KnobOverlay", ("overlayType", "Knob With Header"), ("scaleType", "Linear"),
                                              ("polarityType", "Unipolar"), ("showMinusSign", True))),
                     ("menu overlay", overlay("MenuOverlay", ("withNumbers", False)))]
        self.items = []

    def p(self, name):
        return "Parameter %d" % self.index[name]

    def when(self, step, count, name):
        return "IndexedEnabling/%d/%d/%s" % (step, count, self.p(name))

    def picture(self, name, when=None, x=None, y=None):
        q = dict(self.pics[name])
        q["x"], q["y"] = q["x"] if x is None else x, q["y"] if y is None else y
        self.items.append(entry(name, "Image", O(("version", 2), ("imageType", "Regular"), ("colour", "0"), ("image", name + ".png")),
                                bounds(q["x"], q["y"], q["w"], q["h"], when=when)))

    def follow(self, name, param, x=None, y=None):
        """A picture strip that shows the frame of a parameter's step; one strip can be used in many places."""
        q = dict(self.pics[name])
        q["x"], q["y"] = q["x"] if x is None else x, q["y"] if y is None else y
        self.items.append(entry(name, "Image", O(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", name + ".png"),
                                                 ("numFrames", q["frames"]), ("handleName", self.p(param))), bounds(q["x"], q["y"], q["w"], q["h"])))

    def pick(self, name, param, step, count, when=None):
        """One choice of several."""
        q = self.pics[name + "_off"]
        self.items.append(entry(name, "Button", O(("version", 2), ("onImage", name + "_on.png"), ("offImage", name + "_off.png"), ("buttonId", step),
                                                  ("numButtonsInGroup", count), ("handleName", self.p(param)), ("gestureBehaviour", "Instant")),
                                bounds(q["x"], q["y"], q["w"], q["h"], when=when)))

    def switch(self, name, param):
        """On or off, flipped by a tap."""
        self.pick(name, param, 1, 1)

    def press(self, name, param, number=1, count=2, x=None, y=None):
        """A button that acts once per tap: it sets `param` to `number` of 0..count-1 while the finger is down."""
        q = self.pics[name + "_off"]
        x, y = q["x"] if x is None else x, q["y"] if y is None else y
        self.items.append(entry(name, "Button", O(("version", 2), ("onImage", name + "_on.png"), ("offImage", name + "_off.png"), ("buttonId", number),
                                                  ("numButtonsInGroup", count), ("handleName", "ResetOnGestureEnd/" + self.p(param)), ("gestureBehaviour", "Hold")),
                                bounds(x, y, q["w"], q["h"])))

    def slide(self, name, param, x, y, drag="Horizontal"):
        """A slider; one picture strip serves every slider of its kind."""
        q = self.pics[name]
        if name not in [k for k, _ in self.defs]:
            self.defs.append((name, fader(q, drag)))
        self.items.append(entry(name, name, O(("version", 1), ("handleName", "Data")), bounds(x, y, q["w"], q["h"], "Yes"), self.p(param)))

    def value(self, param, x, y, w, h, height, colour, just="horizontallyCentred verticallyCentred", style="Bold", when=None):
        self.items.append(entry(param, "Label", O(("version", 1), ("textStyle", text_style(height, colour, just, style)), ("type", "Value"),
                                                  ("handleName", self.p(param))), bounds(x, y, w, h, when=when, hide=True)))

    def tab(self, number, name):
        root = component(self.items, colour="ff111315")
        self.items = []
        return O(("version", 1), ("tabName", name), ("fnKeyIndex", number), ("fnKeySubIndex", 0), ("componentDefinition", root), ("qlinkBoundsData", []))


LEFT, RIGHT, MID = "left verticallyCentred", "right verticallyCentred", "horizontallyCentred verticallyCentred"
INK, SOFT, ICE = "ffeff1ee", "ffa3aba9", "ff86e4ff"
DO = {n: i + 1 for i, n in enumerate("up down idea clear copy undo thin groove over pack_b pack_n page_b page_n surprise cut fold drives file_b file_n builtin prev next".split())}
SAME = {"idea_s": "idea", "undo2": "undo", "groove_thin": "thin"}          # one action, drawn twice
ROWS, FILES, GRID = 10, 7, 128


def do(g, *names):
    for name in names:
        g.press(name, "Do Tap", DO[SAME.get(name, name)], len(DO) + 1)


def head(g, background):
    g.picture(background)
    g.value("Title", 176, 4, 340, 46, 36, INK, LEFT)
    g.value("Message", 520, 4, 500, 46, 31, ICE, LEFT, "SemiBold")
    g.value("Info", 1024, 4, 244, 46, 33, SOFT, RIGHT, "SemiBold")
    for i in range(8):
        x = 8 + i * 158
        g.value("Lane Name %d" % (i + 1), x + 22, 64, 130, 42, 27, INK, LEFT)
        g.follow("lmeter", "Meter %d" % (i + 1), x + 24, 110)
        g.pick("lane%d" % i, "Lane", i, 8)


def menu(g, param, x, y):
    """A value that opens the MPC's own list on a double tap, and turns with a drag."""
    q = g.pics["menu_edge"]
    g.picture("menu_edge", x=x, y=y)
    name = "menu"
    if name not in [k for k, _ in g.defs]:
        label = entry("value", "Label", O(("version", 1), ("textStyle", text_style(38, INK, MID)), ("type", "Value"), ("handleName", "Data")), bounds(0, 0, q["w"], q["h"]))
        drag = entry("drag", "Knob", O(("version", 3), ("knobType", "FilmStrip"), ("filmStrip", "clear.png"), ("numFrames", 2), ("invert", False),
                                       ("dragOrientation", "Vertical"), ("handleName", "Data")), bounds(0, 0, q["w"], q["h"]))
        g.defs.append((name, component([label, drag, focus_ring(q["w"], q["h"])], touch("menu overlay"))))
    g.items.append(entry(param, name, O(("version", 1), ("handleName", "Data")), bounds(x, y, q["w"], q["h"], "Yes"), g.p(param)))


def tabs(g):
    head(g, "bg_sound")
    for i in range(9):
        q = g.pics["eng%d_off" % i]
        g.press("eng%d" % i, "Engine Tap", i + 1, 10)
        g.picture("eng_lit%d" % i, [g.when(i + 1, 10, "Engine Lit")], q["x"], q["y"])
    for i in range(8):
        x, y = 8 + (i % 2) * 206, 324 + (i >> 1) * 74
        g.picture("snd_lit", [g.when(i + 1, 9, "Sound Lit")], x, y)
        g.value("Sound Name %d" % (i + 1), x + 8, y + 4, 186, 62, 34, INK)
        g.press("snd", "Sound Tap", i + 1, 9, x, y)
    g.follow("move", "Picture")
    do(g, "idea_s", "prev", "next")
    for i, n in enumerate(SOUND_KNOBS):
        x, y = 428 + (i % 4) * 212, 290 + (i // 4) * 112
        if i < 2:
            g.value("Name " + "AB"[i], x + 12, y + 4, 110, 40, 28, SOFT, LEFT, "SemiBold")
        g.value(n, x + 104, y + 4, 92, 40, 33, INK, RIGHT)
        g.slide("sl_a" if i < 2 else "sl_b", n, x + 5, y + 52)
    yield g.tab(0, "SOUND")

    head(g, "bg_play")
    for name, param, count in (("arp", "Arp", 6), ("chord", "Chord", 6), ("oct", "Octave", 7), ("kit", "Kit", 4), ("notes", "Pad Notes", 2)):
        for i in range(count):
            g.pick("%s%d" % (name, i), param, i, count)
    g.switch("chan", "Lanes By Channel")
    for i, n in enumerate(PLAY_KNOBS):
        x, y = 852 + (i % 2) * 212, 132 + (i >> 1) * 120
        g.value(n, x + 8, y + 36, 190, 34, 33, INK, RIGHT)
        g.slide("sl_mid" if n in ("Pan", "Filter Env") else "sl_b", n, x + 6, y + 68)
    yield g.tab(1, "PLAY")

    head(g, "bg_steps")
    g.follow("now", "Now Step")
    for r in range(8):
        y = 150 + r * 46
        g.value("Row Name %d" % (r + 1), 16, y, 130, 46, 30, INK, LEFT)
        for i in range(16):
            g.follow("cell", "Cell %d" % (r * 16 + i + 1), 150 + i * 54, y)
            g.press("cellb", "Grid Tap", r * 16 + i + 1, GRID + 1, 150 + i * 54, y)
    do(g, "up", "down", "idea", "groove_thin", "clear", "copy", "undo")
    for i in range(4):
        g.pick("pat%d" % i, "Pattern", i, 4)
    for i in range(3):
        g.pick("tool%d" % i, "Step Tool", i, 3)
    g.switch("withmpc", "Play With MPC")
    yield g.tab(2, "STEPS")

    head(g, "bg_load")
    g.value("Pack", 92, 140, 460, 58, 38, INK)
    for i in range(ROWS):
        x, y = 16 + (i % 2) * 308, 206 + (i >> 1) * 68
        g.picture("rec_lit", [g.when(i + 1, ROWS + 1, "Recipe Lit")], x, y)
        g.value("Recipe %d" % (i + 1), x + 8, y + 2, 288, 60, 30, INK)
        g.press("rec", "Recipe Tap", i + 1, ROWS + 1, x, y)
    do(g, "pack_b", "pack_n", "page_b", "page_n", "surprise", "fold", "drives", "file_b", "file_n", "builtin")
    g.value("Cut", 792, 552, 228, 58, 32, INK)
    g.press("cut", "Do Tap", DO["cut"], len(DO) + 1, 788, 550)
    g.value("Recipe Page", 84, 550, 140, 62, 30, SOFT)
    g.value("Where", 736, 140, 320, 58, 32, INK, LEFT)
    for i in range(FILES):
        y = 206 + i * 48
        g.picture("file_lit", [g.when(i + 1, FILES + 1, "File Lit")], 652, y)
        g.follow("fkind", "File Kind %d" % (i + 1), 660, y + 3)
        g.value("File %d" % (i + 1), 708, y, 548, 46, 32, INK, LEFT)
        g.press("file", "File Tap", i + 1, FILES + 1, 652, y)
    yield g.tab(3, "LOAD")

    head(g, "bg_mix")
    for i in range(8):
        x, lane = 8 + i * 158, str(i + 1) + " "
        g.value(lane + "Level", x + 4, 132, 146, 34, 31, INK)
        g.slide("fader", lane + "Level", x + 4, 168, "Vertical")
        g.slide("pan", lane + "Pan", x + 4, 356)
        g.switch("mute%d" % i, lane + "Mute")
        g.press("solo%d" % i, "Solo Tap", i + 1, 9)
        g.picture("solo%d_on" % i, [g.when(1, 2, "Solo %d" % (i + 1))])
    g.slide("wide", "Volume", 130, 569)
    g.value("Volume", 520, 562, 110, 58, 34, INK, RIGHT)
    g.slide("wide", "Pump", 750, 569)
    g.value("Pump", 1146, 562, 116, 58, 34, INK, RIGHT)
    yield g.tab(4, "MIX")

    head(g, "bg_song")
    for i in range(9):
        q = g.pics["song%d_off" % i]
        g.press("song%d" % i, "Song Tap", i + 1, 10)
        g.picture("song_lit%d" % i, [g.when(i + 1, 10, "Song Lit")], q["x"], q["y"])
    for i in range(4):
        g.switch("ch%d" % i, "Play " + "ABCD"[i])
    menu(g, "Key", 952, 324)
    menu(g, "Scale", 952, 400)
    do(g, "undo2", "over")
    yield g.tab(5, "SONG")


SOUND_KNOBS = ["Tone A", "Tone B", "Cutoff", "Reso", "Attack", "Decay", "Sustain", "Release", "Drive", "Chorus", "Delay", "Reverb"]
PLAY_KNOBS = ["Arp Rate", "Arp Octaves", "Arp Gate", "Swing", "Filter Env", "Glide", "Vibrato", "Pan"]
# The Q-Links, top row of knobs first. On an MPC with four knobs the top row comes up first.
QLINKS = [["Tone A", "Tone B", "Cutoff", "Reso", "Attack", "Decay", "Sustain", "Release", "Drive", "Chorus", "Delay", "Reverb", "Lane", "Pan", "Level", "Volume"],
          ["Arp", "Arp Rate", "Arp Octaves", "Arp Gate", "Chord", "Octave", "Swing", "Glide", "Filter Env", "Vibrato", "Kit", "Pan", "Lane", "Pattern", "Level", "Volume"],
          ["Lane", "Pattern", "Swing", "Level", "Tone A", "Tone B", "Cutoff", "Reso", "Delay", "Reverb", "Octave", "Arp", "Attack", "Release", "Pump", "Volume"],
          ["Lane", "Tone A", "Tone B", "Level", "Cutoff", "Reso", "Delay", "Reverb", "Attack", "Release", "Drive", "Pan"],
          ["%d %s" % (n, k) for k, r in (("Level", (1, 2, 3, 4)), ("Level", (5, 6, 7, 8)), ("Pan", (1, 2, 3, 4)), ("Pan", (5, 6, 7, 8))) for n in r],
          ["Key", "Scale", "Pattern", "Pump", "Play A", "Play B", "Play C", "Play D", "Lane", "Level", "Pan", "Volume"]]
KNOB_ORDER = [13, 14, 15, 16, 9, 10, 11, 12, 5, 6, 7, 8, 1, 2, 3, 4]
# Lists for the pop-up menus. Only for values whose words never change: a list here replaces the plugin's own words.
LISTS = ["Lane", "Pattern", "Key", "Scale", "Arp", "Chord", "Octave", "Kit", "Pad Notes", "Step Tool", "Lanes By Channel", "Play With MPC"] + ["Play " + c for c in "ABCD"] + ["%d Mute" % n for n in range(1, 9)]


def knobs(index, names):
    at = dict(zip(KNOB_ORDER, names))
    return O(*[("Q-Link %d" % n, index[at[n]] if at.get(n) else -1) for n in range(1, 17)])


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    params = json.load(open(sys.argv[1]))["params"]
    choices = {p["name"]: p.get("choices") or ["-3", "-2", "-1", "0", "+1", "+2", "+3"] for p in params}
    g = Pages(params, json.load(open(os.path.join(HERE, "layout.json"))))
    pages = list(tabs(g))
    info = lambda: O(("version", 1), ("type", "CompleteDescription"))
    tui = O(("pageData", O(("version", 1),
                           ("componentDefinitions", O(("version", 2), ("importFiles", []),
                                                      ("localComponentDefinitions", [O(("key", k), ("value", v)) for k, v in g.defs]))),
                           ("replacementStrings", [O(("key", g.p(n)), ("value", choices[n])) for n in sorted(LISTS, key=g.index.get)]),
                           ("info", info()), ("tabs", pages))))
    ql = O(("version", 4), ("info", info()),
           ("Screen Mode Q-Links", O(("version", 4), ("map", [O(("Tab", i + 1), ("SubTab", 1), ("Bank Direction", "RowTopDown"),
                                                               ("Q-Links", knobs(g.index, n))) for i, n in enumerate(QLINKS)]))),
           ("Program Mode Q-Links", knobs(g.index, QLINKS[0])))
    dest = os.path.join(PLUGIN, "skins")
    shutil.rmtree(dest, ignore_errors=True)
    shutil.copytree(os.path.join(HERE, "images"), dest)
    open(os.path.join(dest, "TUI.json"), "w").write(dump_pairs(tui) + "\n")
    open(os.path.join(dest, "Q-Links.json"), "w").write(dump_pairs(ql) + "\n")
    used = open(os.path.join(dest, "TUI.json")).read()
    spare = [f for f in os.listdir(dest) if f.endswith(".png") and '"%s"' % f not in used]
    print("skins written to", dest, "- unused pictures:", spare or "none")


if __name__ == "__main__":
    main()
