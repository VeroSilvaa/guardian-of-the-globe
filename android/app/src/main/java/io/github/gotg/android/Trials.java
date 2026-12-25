package io.github.gotg.android;

import android.app.Activity;
import android.content.Intent;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.util.Log;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/**
 * So nas compilacoes com -Ptestes=true: compara ajustes no aparelho sem adb. B10/teste.txt tem um teste por linha,
 * "nome segundos env args" separados por tabulacao (env e args como os extras de GameActivity; @B10@ e a pasta). O app roda um depois do
 * outro, anota em B10/registros/testes.txt quando cada um comecou e no fim muda o nome do arquivo e fecha; na vez seguinte o jogo abre normal.
 */
final class Trials {
    private Trials() {}

    private static File list() { return new File(Options.shared(), "teste.txt"); }

    /** Abre o proximo teste; false quando nao ha nenhum. */
    static boolean next(Activity a) {
        List<String> lines = new ArrayList<>();
        try {
            for (String l : new String(Files.readAllBytes(list().toPath()), StandardCharsets.UTF_8).split("\n"))
                if (l.split("\t", -1).length >= 4) lines.add(l.trim().isEmpty() ? "" : l.replace("\r", ""));
        } catch (IOException e) {
            return false;
        }
        int at = a.getIntent().getIntExtra("teste", 0);
        if (at >= lines.size()) {
            list().renameTo(new File(Options.shared(), "teste-feito.txt"));
            if (at == 0) return false;
            a.finish();  // fim da lista: o processo do ultimo teste ainda esta fechando, o jogo nao pode abrir dentro dele
            return true;
        }
        String[] f = lines.get(at).replace("@B10@", Options.shared().getPath()).split("\t", -1);
        note(new SimpleDateFormat("yyyy-MM-dd_HH-mm-ss", Locale.ROOT).format(new Date()) + "\t" + lines.get(at) + "\n");
        // o processo do teste anterior precisa ter terminado
        new Handler(Looper.getMainLooper()).postDelayed(() -> {
            a.startActivity(new Intent(a, GameActivity.class).putExtra("teste", at + 1).putExtra("segundos", Integer.parseInt(f[1].trim()))
                    .putExtra("env", f[2]).putExtra("args", f[3]));
            a.finish();
        }, 1500);
        return true;
    }

    /** No processo do jogo: termina o teste depois do tempo dele e chama o proximo. */
    static void stopLater(Activity a) {
        int seconds = a.getIntent().getIntExtra("segundos", 0);
        if (seconds <= 0) return;
        new Handler(Looper.getMainLooper()).postDelayed(() -> {
            a.startActivity(new Intent(a, StartActivity.class).putExtra("teste", a.getIntent().getIntExtra("teste", 0))
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK));
            new Handler(Looper.getMainLooper()).postDelayed(() -> Process.killProcess(Process.myPid()), 600);
        }, seconds * 1000L);
    }

    private static void note(String line) {
        File folder = new File(Options.shared(), "registros");
        folder.mkdirs();
        try (OutputStream o = new FileOutputStream(new File(folder, "testes.txt"), true)) {
            o.write(line.getBytes(StandardCharsets.UTF_8));
        } catch (IOException e) {
            Log.w("GuardianGlobe", "testes: " + e);
        }
    }
}
