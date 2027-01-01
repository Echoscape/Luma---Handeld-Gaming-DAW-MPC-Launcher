package us.thumpermusic.luma;

/** javac -d /tmp/t android/src/us/thumpermusic/luma/Pad.java android/test/PadTest.java && java -cp /tmp/t us.thumpermusic.luma.PadTest */
public class PadTest {
    static StringBuilder log = new StringBuilder();
    static int bad = 0;
    static Pad p = fresh();
    static Pad fresh() { return new Pad(new Pad.Out() {
        public void button(int c, boolean d, boolean r) { log.append(d ? r ? "r" : "+" : "-").append(c).append(' '); }
        public void raw(String id) { log.append("raw:").append(id).append(' '); }
    }); }
    static void is(String want, String what) { String got = log.toString().trim(); log.setLength(0); boolean ok = got.equals(want); if (!ok) bad++; System.out.println((ok ? "ok    " : "FAIL  ") + what + (ok ? "" : "  got " + got)); }
    public static void main(String[] a) {
        p.key(21, true, false); p.key(21, true, true); p.key(21, false, false); is("+21 r21 -21", "D-pad as keys");
        p.axis(15, -1); p.axis(15, -1); p.axis(15, 0); is("+21 -21", "D-pad as a hat");
        p.axis(1, 1); p.axis(1, -1); p.axis(1, 0); is("+20 -20 +19 -19".replace("-20 +19", "+19 -20"), "D-pad as a stick, straight from down to up");
        p.axis(15, 1); p.key(22, true, false); p.axis(15, 0); p.key(22, false, false); is("+22 -22", "both at once count as one press");
        p.key(96, true, false); p.key(96, false, false); p.key(22, true, false); p.key(22, false, false); p.axis(15, 1); p.axis(15, 0); is("+96 -96 +22 -22 +22 -22", "a key press never switches the hat off");
        p.key(271, true, false); p.key(271, false, false); is("+20 +22 -20 -22", "diagonal keys");
        p.axis(0, .2f); p.axis(0, -.25f); is("", "a stick at rest does nothing");
        p.axis(17, 1); is("+104", "trigger"); p.clear(); is("-104", "leaving the app lets go"); p.axis(17, 0); is("", "and nothing is left over");
        p.axis(16, -1); if (!p.needsRepeat(19)) bad++; p.axis(16, 0); p.key(19, true, false); if (p.needsRepeat(19)) bad++; p.key(19, false, false); log.setLength(0);
        p.learn(true); p.axis(32, 1); p.axis(32, 0); p.key(188, true, false); p.key(188, true, true); p.key(188, false, false); is("raw:a32+ raw:k188", "teaching reports the signal and presses nothing");
        p.learn(false); p.teach("a32+=21,k188=96,k97=100,k100=97,junk,=,x=y"); p.axis(32, 1); p.axis(32, 0); p.key(188, true, false); p.key(188, false, false); p.key(97, true, false); p.key(97, false, false); is("+21 -21 +96 -96 +100 -100", "taught buttons work");
        p.teach(""); p.key(97, true, false); p.key(97, false, false); is("+97 -97", "and can be forgotten");
        System.out.println(bad > 0 ? bad + " FAILED" : "all passed"); if (bad > 0) System.exit(1);
    }
}
