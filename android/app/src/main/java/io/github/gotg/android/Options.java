package io.github.gotg.android;

import android.content.Context;
import android.content.SharedPreferences;
import java.io.File;

/** As escolhas da tela inicial e as pastas do jogo. */
final class Options {
    static final String TOUCH = "controles_na_tela", PERF = "medidor";

    private Options() {}

    static SharedPreferences prefs(Context c) {
        // MODE_MULTI_PROCESS nao e preciso: o processo do jogo le o arquivo ao nascer
        return c.getSharedPreferences("opcoes", Context.MODE_PRIVATE);
    }

    /** A pasta que o adb tambem alcanca: /sdcard/Android/data/io.github.gotg.android/files */
    static File base(Context c) {
        File external = c.getExternalFilesDir(null);
        return external != null ? external : c.getFilesDir();
    }

    static File iso(Context c) { return new File(base(c), "jogo.iso"); }

    static File saves(Context c) { return folder(c, "saves"); }

    /** O que o jogo encontra e a compilacao ainda nao tem (gotg.sh sincronizar leva para o PC). */
    static File found(Context c) { return folder(c, "descobertas"); }

    static File folder(Context c, String name) {
        File f = new File(base(c), name);
        if (!f.isDirectory()) f.mkdirs();
        return f;
    }
}
