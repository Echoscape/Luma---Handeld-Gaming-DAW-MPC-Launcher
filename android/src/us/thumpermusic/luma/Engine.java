package us.thumpermusic.luma;

/** The native sound engine (android/jni/luma_android.cpp). */
final class Engine {
    static { System.loadLibrary("luma"); }
    private Engine() {}
    static native void prepare();
    static native boolean resume();
    static native void pause();
    static native void cmd(String text);
    static native void key(int button, int down);
    static native void keymap(int shift, float velocity);
    static native String status();
    static native String scope();
    static native String recipes(int pack);
    static native String recipe(int lane, int pack, int recipe);
    static native String clip(int lane, int kind);
    static native void cut(int lane, int slices);
    static native void resetClip(int lane, int kind);
    static native void load(int lane, int kind, String name, byte[] pcm, int rate);
}
