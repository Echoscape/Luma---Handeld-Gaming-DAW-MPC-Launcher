"""Uses the app the way a person would, with the real engine: buttons, touch, recording, saving.   start app_server.py first, with an empty folder for saves;  python3 engine/test/app_test.py http://127.0.0.1:8123"""
import base64, json, struct, sys, wave, math, io
from playwright.sync_api import sync_playwright
bad = 0
def check(ok, what):
    global bad; print(("ok    " if ok else "FAIL  ") + what); bad += not ok
with sync_playwright() as p:
    b = p.chromium.launch(); pg = b.new_page(viewport={"width": 360, "height": 360}, device_scale_factor=2, has_touch=True); er = []; pg.on("pageerror", lambda e: er.append(str(e)))
    J = pg.evaluate; wait = pg.wait_for_timeout; key = lambda c: (J(f"__key({c},true,false)"), wait(40), J(f"__key({c},false,false)")); combo = lambda c: (J("__key(109,true,false)"), key(c), J("__key(109,false,false)"))
    def go(): pg.goto(sys.argv[1]); pg.wait_for_selector("#head"); wait(300)
    go(); J("load(5);draw()"); wait(200); lv = lambda: J("st.out")
    check(J("S.lanes[2].e") == 3 and J("lane") == 2, "a new song opens with eight lanes"); J("touchNote(0,true)"); wait(300); a = lv(); J("touchNote(0,false)"); wait(3500); check(a > .02 and lv() < .01, "a note button plays and stops")
    for page in (1, 2, 3, 0): key(105); check(J("page") == page, f"R2 opens {['Sound','Steps','Mix','Song'][page]}") if page else None
    key(103); check(J("L().e") == 4, "R1 changes the engine"); key(102); combo(22); check(J("lane") == 3, "Select + Right changes lane"); combo(19); check(J("L().p[P.octave]") == 2, "Select + Up raises the octave"); combo(97); check(J("L().p[P.arp]") == 1, "Select + B turns the arp on"); combo(97); [combo(97) for _ in range(4)]; combo(100); check(J("L().p[P.mute]") == 1, "Select + Y mutes"); combo(100)
    key(105); J("cur={s:4,r:3}"); key(96); check(J("!!L().steps[S.pat][4]"), "A puts a step under the cursor"); l0 = J("L().steps[S.pat][4].l"); key(99); check(J("L().steps[S.pat][4].l") == l0 + 1, "X makes it longer"); key(97); check(not J("!!L().steps[S.pat][4]"), "B clears it")
    g = pg.query_selector("#grid").bounding_box(); cell = lambda s, r: (g["x"] + (8 + 65 + (s + .5) * (g["width"] * 2 - 81) / 16) / 2, g["y"] + (8 + (r + .5) * (g["height"] * 2 - 16) / 8) / 2)
    pg.mouse.move(*cell(8, 2)); pg.mouse.down(); pg.mouse.move(*cell(11, 2), steps=4); pg.mouse.up(); x = J("L().steps[S.pat][8]"); check(x and x["l"] == 4, "drawing on the grid makes a long note"); pg.mouse.click(*cell(8, 2)); check(not J("!!L().steps[S.pat][8]"), "tapping it again removes it")
    key(104); J("pickLane(3)"); key(108); wait(300); combo(96); J("touchNote(4,true)"); wait(120); J("touchNote(4,false)"); wait(200); n = J("L().steps[S.pat].filter(Boolean).length"); check(n == 1 and J("st.play") == 1, "Select + A records a played note into the steps"); combo(96); h0 = J("st.hits"); wait(2400); check(J("st.hits") > h0, "and the song plays it back")
    k = pg.query_selector('.knob[data-k="cut"]').bounding_box(); v = J("L().p[P.cut]"); pg.mouse.move(k["x"] + 20, k["y"] + 30); pg.mouse.down(); pg.mouse.move(k["x"] + 20, k["y"] + 70, steps=5); pg.mouse.up(); check(J("L().p[P.cut]") < v - .2, "dragging a knob turns it")
    J("pickLane(0);ACT.groove()"); check(J("L().beat[S.pat].flat().filter(Boolean).length") > 10, "a drum groove loads"); J("pickLane(7);ACT.recipes()"); key(20); r = J("L().rec"); check(r == [6, 1] and J("L().steps[S.pat].filter(Boolean).length") > 3, "the D-pad steps through recipes"); key(96); check(J("L().rec") != r, "A picks a surprise recipe"); key(97); check(not J("recipes"), "B goes back to the chops")
    f = io.BytesIO(); w = wave.open(f, "wb"); w.setnchannels(1); w.setsampwidth(2); w.setframerate(22050); w.writeframes(b"".join(struct.pack("<h", int(20000 * math.sin(i * .08) * (1 - (i % 5512) / 5512))) for i in range(44100))); w.close(); pg.set_input_files("#file", {"name": "my vox.wav", "mimeType": "audio/wav", "buffer": f.getvalue()}); wait(1200); check(J("clip().name") == "my vox", "a sample loads from a file"); J("ACT.cut()"); J("pickLane(3);pickPage(1);ACT.idea();pickLane(7)"); J("change();save()"); before = J("JSON.stringify(S)")
    J("load(6);draw()"); wait(200); J("pickLane(7)"); check(J("clip().name") == "Demo Loop 92", "another song has its own samples"); J("load(5);draw()"); wait(700); check(J("JSON.stringify(S)") == before and J("clip().name") == "my vox", "going back brings the song and its sample back"); go(); wait(500); check(J("slot") == 5 and J("JSON.stringify(S)") == before, "and so does closing and reopening the app")
    J("pickPage(3);ACT.teach()"); press = lambda *k: ([J(f"__raw('{x}')") for x in k], wait(330)); [press(*x) for x in (("a32-", "a15-"), ("a32-",), ("a33+",), ("a33-",), ("a32+",), ("k97",))]; J("ACT.teachSkip()"); press("k99"); press("k96"); check(J("LumaNative.read('buttons')") == "a32-=21,a33+=20,a33-=19,a32+=22,k97=100,k99=99,k96=96" and not J("over"), "each button can be taught, and one can be skipped"); J("ACT.teach();ACT.teachOff()"); check(J("LumaNative.read('buttons')") == "", "and put back to normal")
    J("pickPage(0);ACT.sounds()"); key(4); check(not J("over"), "Back closes a list")
    for e in range(9):
        for i in range(J(f"SOUNDS[{e}].length")):
            J(f"pickLane(1);L().e={e};cmd('p 1 25 {e}');pickSound({i});keymap();draw()"); J("touchNote(2,true)"); m = 0
            for _ in range(9 if J("L().p[P.att]") < .3 else 24): wait(45); m = max(m, lv())
            J("touchNote(2,false)"); J("cmd('x')"); wait(60)
            if m < .012 or m > .99: check(False, f"sound {J(f'SOUNDS[{e}][{i}][0]')} level {m:.3f}")
    check(True, "every starter sound was played"); J("load(1);draw()"); J("cmd('t 1')"); wait(14000); open("/tmp/luma-demo.pcm", "wb").write(base64.b64decode(J("LumaNative._tape(13)"))); check(not er and not J("LumaNative._log()"), f"no errors in the app {er[:2]}"); b.close()
print(f"{bad} FAILED" if bad else "all passed"); sys.exit(bool(bad))
