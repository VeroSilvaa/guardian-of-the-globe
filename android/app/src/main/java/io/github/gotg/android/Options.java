package io.github.gotg.android;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Environment;
import java.io.File;
import java.util.Arrays;
import java.util.Locale;

/** As escolhas do menu do jogo que sao do Android, e as pastas. */
final class Options {
    static final String TOUCH = "controles_na_tela", PERF = "medidor";

    /** A pasta fixa no armazenamento do aparelho: a ISO do jogo, lida direto dela, e os APKs novos. */
    static final String FOLDER = "B10";

    private Options() {}

    static File shared() { return new File(Environment.getExternalStorageDirectory(), FOLDER); }

    private static File[] discs() {
        File[] files = shared().listFiles((d, n) -> n.toLowerCase(Locale.ROOT).endsWith(".iso"));
        if (files == null) return new File[0];
        Arrays.sort(files);
        return files;
    }

    /** A primeira ISO da pasta B10 que e a do jogo compilado neste app, com qualquer nome de arquivo; null quando nao ha. */
    static File iso(Context c) {
        for (File f : discs()) {
            String program = DiscCheck.program(f);
            if (program != null && (BuildConfig.PROGRAMA.isEmpty() || program.equals(BuildConfig.PROGRAMA))) return f;
        }
        return null;
    }

    /** Ha ISO na pasta, mas nenhuma serve: o programa da primeira, ou o nome do arquivo quando nao e um disco de PS2. null: nao ha ISO. */
    static String otherDisc() {
        File[] files = discs();
        if (files.length == 0) return null;
        String program = DiscCheck.program(files[0]);
        return program != null ? program : files[0].getName();
    }

    static SharedPreferences prefs(Context c) {
        // MODE_MULTI_PROCESS nao e preciso: o processo do jogo le o arquivo ao nascer
        return c.getSharedPreferences("opcoes", Context.MODE_PRIVATE);
    }

    /** A pasta que o adb tambem alcanca: /sdcard/Android/data/io.github.gotg.android/files */
    static File base(Context c) {
        File external = c.getExternalFilesDir(null);
        return external != null ? external : c.getFilesDir();
    }

    static File saves(Context c) { return folder(c, "saves"); }

    /** O que o jogo encontra e a compilacao ainda nao tem (gotg.sh sincronizar leva para o PC). */
    static File found(Context c) { return folder(c, "descobertas"); }

    static File folder(Context c, String name) {
        File f = new File(base(c), name);
        if (!f.isDirectory()) f.mkdirs();
        return f;
    }
}
