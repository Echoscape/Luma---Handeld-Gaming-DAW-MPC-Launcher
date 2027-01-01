package us.thumpermusic.luma;

import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;

/**
 * Turns whatever a handheld's controls send into one set of buttons (Android key codes).
 * The same button may arrive as a key, as a hat, or as a stick, or as two of these at once: it is down while any of them is.
 * Plain Java, so it can be tested off the device (android/test/PadTest.java).
 */
final class Pad {
    interface Out { void button(int code, boolean down, boolean repeat); void raw(String id); }
    static final int UP = 19, DOWN = 20, LEFT = 21, RIGHT = 22, L2 = 104, R2 = 105;
    /** Axes that mean something without being taught: hat, left stick, then the trigger pairs. */
    static final int[] AXES = {15, 16, 0, 1, 17, 23, 18, 22};
    final Out out;
    boolean learning = false;
    private final Map<String, Integer> taught = new HashMap<>();
    private final Map<String, int[]> held = new HashMap<>();             // signal -> the buttons it is holding down
    private final Map<Integer, Set<String>> by = new HashMap<>();        // button -> the signals holding it
    private final Set<String> pushed = new HashSet<>();

    Pad(Out o) { out = o; }

    /** "k21=21,a15-=21": signal = button. Anything that doesn't read as that is skipped. */
    void teach(String map) {
        clear(); taught.clear();
        for (String s : (map == null ? "" : map).split(",")) {
            int e = s.indexOf('=');
            if (e > 1) try { taught.put(s.substring(0, e), Integer.parseInt(s.substring(e + 1))); } catch (NumberFormatException x) { /* skipped */ }
        }
    }
    void learn(boolean on) { clear(); pushed.clear(); learning = on; }

    void key(int code, boolean down, boolean repeat) { signal("k" + code, down, repeat); }

    void axis(int axis, float v) {
        half("a" + axis + "-", -v);
        half("a" + axis + "+", v);
    }
    private void half(String id, float v) {
        boolean was = pushed.contains(id), is = was ? v > .3f : v > .5f;
        if (is == was) return;
        if (is) pushed.add(id); else pushed.remove(id);
        signal(id, is, false);
    }

    private void signal(String id, boolean down, boolean repeat) {
        if (learning) { if (down && !repeat) out.raw(id); return; }
        if (!down) { release(id); return; }
        int[] on = held.get(id);
        if (on != null) { if (repeat) for (int b : on) out.button(b, true, true); return; }
        on = meaning(id);
        held.put(id, on);
        for (int b : on) {
            Set<String> s = by.get(b);
            if (s == null) by.put(b, s = new HashSet<>());
            s.add(id);
            if (s.size() == 1) out.button(b, true, false);
        }
    }
    private void release(String id) {
        int[] on = held.remove(id);
        if (on != null) for (int b : on) { Set<String> s = by.get(b); if (s != null && s.remove(id) && s.isEmpty()) out.button(b, false, false); }
    }
    void clear() { for (String id : held.keySet().toArray(new String[0])) release(id); }
    /** True while only a hat or stick holds the button: those don't repeat by themselves. */
    boolean needsRepeat(int button) {
        Set<String> s = by.get(button);
        if (s == null || s.isEmpty()) return false;
        for (String id : s) if (id.charAt(0) == 'k') return false;
        return true;
    }

    private int[] meaning(String id) {
        Integer t = taught.get(id);
        if (t != null) return new int[]{t};
        switch (id) {
            case "a15-": case "a0-": return new int[]{LEFT};
            case "a15+": case "a0+": return new int[]{RIGHT};
            case "a16-": case "a1-": return new int[]{UP};
            case "a16+": case "a1+": return new int[]{DOWN};
            case "a17+": case "a23+": return new int[]{L2};
            case "a18+": case "a22+": return new int[]{R2};
            case "k268": return new int[]{UP, LEFT};                      // Android's diagonal D-pad keys
            case "k269": return new int[]{DOWN, LEFT};
            case "k270": return new int[]{UP, RIGHT};
            case "k271": return new int[]{DOWN, RIGHT};
            case "k280": return new int[]{UP};                            // and its navigation keys
            case "k281": return new int[]{DOWN};
            case "k282": return new int[]{LEFT};
            case "k283": return new int[]{RIGHT};
            default: return id.charAt(0) == 'k' ? new int[]{Integer.parseInt(id.substring(1))} : new int[0];
        }
    }
}
