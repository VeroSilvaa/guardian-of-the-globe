package io.github.gotg.android;

import android.app.Activity;
import android.os.Build;
import android.util.Log;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Set;

/**
 * Copia as medicoes e os registros das ultimas partidas para B10/registros, de onde saem por FTP ou cabo: a pasta do app em Android/data e
 * fechada para os outros programas.
 */
final class Reports {
    private static final int KEEP = BuildConfig.TESTES ? 40 : 5;

    private Reports() {}

    static void copy(Activity a) {
        new Thread(() -> {
            synchronized (Reports.class) {
                File to = new File(Options.shared(), "registros");
                if (!to.isDirectory() && !to.mkdirs()) return;
                newest(new File(Options.saves(a), "desempenho"), to);
                newest(new File(Options.saves(a), "logs"), to);
                one(new File(Options.saves(a), "desempenho/gargalos.txt"), to);
                recordings(new File(Options.saves(a), "states"), new File(to, "gravacoes"), new File(to, "gargalos.txt"));
                one(new File(Options.saves(a), "keys.ini"), to);
                one(new File(Options.found(a), "misses.txt"), to);
                device(new File(to, "aparelho.txt"));
            }
        }, "registros").start();
    }

    private static void newest(File from, File to) {
        File[] files = from.listFiles(File::isFile);
        if (files == null) return;
        Arrays.sort(files, (x, y) -> Long.compare(y.lastModified(), x.lastModified()));
        for (int i = 0; i < files.length && i < KEEP; i++) one(files[i], to);
    }

    /** As gravacoes das partidas mais novas da lista de gargalos, com o cartao e o ponto salvo de onde partiram: repetem o lugar no PC. */
    private static void recordings(File from, File to, File list) {
        File[] files = from.listFiles((d, name) -> name.endsWith(".inputs"));
        if (files == null || !list.isFile() || (!to.isDirectory() && !to.mkdirs())) return;
        Arrays.sort(files, (x, y) -> Long.compare(y.lastModified(), x.lastModified()));
        Set<String> kept = new HashSet<>();
        try {
            String wanted = new String(Files.readAllBytes(list.toPath()), StandardCharsets.UTF_8);
            int count = 0;
            for (File f : files) {
                String recorded = null, state = null;
                try (BufferedReader r = Files.newBufferedReader(f.toPath(), StandardCharsets.UTF_8)) {
                    String line;
                    for (int i = 0; i < 20 && (line = r.readLine()) != null; i++) {
                        if (line.startsWith("recorded ")) recorded = line.substring(9).trim();
                        if (line.startsWith("start state ")) state = line.substring(12, line.lastIndexOf(" frame "));
                    }
                }
                if (recorded == null || !wanted.contains(".inputs " + recorded) || ++count > 3) continue;
                for (String name : new String[] {f.getName(), f.getName() + ".ps2", state, state + ".ps2"}) {
                    if (name == null) continue;
                    kept.add(name);
                    one(new File(from, name), to);
                }
            }
        } catch (IOException | RuntimeException e) {
            Log.w("GuardianGlobe", "gravacoes: " + e);
            return;
        }
        File[] old = to.listFiles(File::isFile);
        if (old != null) for (File f : old) if (!kept.contains(f.getName())) f.delete();  // copias: as do app continuam em saves/states
    }

    private static void one(File f, File folder) {
        File out = new File(folder, f.getName());
        if (!f.isFile() || (out.length() == f.length() && out.lastModified() >= f.lastModified())) return;
        try (InputStream in = new FileInputStream(f); OutputStream o = new FileOutputStream(out)) {
            byte[] buffer = new byte[1 << 16];
            for (int n; (n = in.read(buffer)) > 0;) o.write(buffer, 0, n);
        } catch (IOException e) {
            Log.w("GuardianGlobe", "registros: " + e);
        }
    }

    private static void device(File out) {
        StringBuilder s = new StringBuilder();
        s.append(Build.MANUFACTURER).append(' ').append(Build.MODEL).append(", ").append(Build.HARDWARE).append(", Android ").append(Build.VERSION.RELEASE);
        if (Build.VERSION.SDK_INT >= 31) s.append(", ").append(Build.SOC_MODEL);
        s.append("\napp ").append(BuildConfig.VERSION_CODE).append('\n');
        for (int i = 0; i < Runtime.getRuntime().availableProcessors(); i++)
            s.append("cpu").append(i).append(": ").append(read("/sys/devices/system/cpu/cpu" + i + "/cpufreq/cpuinfo_max_freq")).append(" kHz\n");
        try (OutputStream o = new FileOutputStream(out)) {
            o.write(s.toString().getBytes(StandardCharsets.UTF_8));
        } catch (IOException e) {
            Log.w("GuardianGlobe", "registros: " + e);
        }
    }

    private static String read(String path) {
        try {
            return new String(Files.readAllBytes(new File(path).toPath()), StandardCharsets.UTF_8).trim();
        } catch (IOException | RuntimeException e) {
            return "?";
        }
    }
}
