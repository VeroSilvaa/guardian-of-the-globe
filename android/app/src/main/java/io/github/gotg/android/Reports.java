package io.github.gotg.android;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.MediaStore;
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
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Date;
import java.util.HashSet;
import java.util.Locale;
import java.util.Set;

/**
 * Copia as medicoes e os registros das ultimas partidas para B10/registros, de onde saem por FTP ou cabo: a pasta do app em Android/data e
 * fechada para os outros programas. copia.txt conta cada copia e o que falhou nela; se a pasta B10 recusar a escrita, tudo vai para
 * Download/Ben10-registros.
 */
final class Reports {
    private static final int KEEP = BuildConfig.TESTES ? 40 : 5;

    private Reports() {}

    private static final StringBuilder failures = new StringBuilder();
    private static int written;

    static void copy(Activity a, String why) {
        Context c = a.getApplicationContext();
        new Thread(() -> now(c, why, true), "registros").start();
    }

    /** all: tambem as gravacoes, que sao grandes; com o jogo na tela vao so as medicoes e os registros. */
    static void now(Context c, String why, boolean all) {
        synchronized (Reports.class) {
            failures.setLength(0);
            written = 0;
            File to = new File(Options.shared(), "registros");
            File measures = new File(Options.saves(c), "desempenho"), logs = new File(Options.saves(c), "logs");
            try {
                if (!to.isDirectory() && !to.mkdirs()) failed(to, "a pasta nao pode ser criada");
                newest(measures, to);
                newest(logs, to);
                one(new File(measures, "gargalos.txt"), to);
                if (all) recordings(new File(Options.saves(c), "states"), new File(to, "gravacoes"), new File(to, "gargalos.txt"));
                one(new File(Options.saves(c), "keys.ini"), to);
                one(new File(Options.found(c), "misses.txt"), to);
                if (all) device(new File(to, "aparelho.txt"));
            } catch (RuntimeException e) {
                failed(to, e.toString());
            }
            String text = diary(c, why, measures, logs);
            boolean told = append(new File(to, "copia.txt"), text);
            if (!told || failures.length() > 0) downloads(c, "copia-" + why.replace(' ', '-') + ".txt", text, measures, logs);
        }
    }

    private static void failed(File f, String why) {
        Log.w("GuardianGlobe", "registros: " + f + ": " + why);
        if (failures.length() < 4000) failures.append("  falhou ").append(f).append(": ").append(why).append('\n');
    }

    private static String count(File folder) {
        String[] names = folder.list();
        return folder + (names == null ? " (nao abre)" : " (" + names.length + ")");
    }

    private static String diary(Context c, String why, File measures, File logs) {
        SimpleDateFormat time = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.ROOT);
        StringBuilder s = new StringBuilder(time.format(new Date())).append(' ').append(why).append(": ").append(written).append(" arquivos\n");
        if (!why.equals("jogando")) {
            s.append("  app ").append(BuildConfig.VERSION_CODE).append(", todos os arquivos ")
                    .append(Build.VERSION.SDK_INT < 30 ? "?" : Environment.isExternalStorageManager() ? "sim" : "nao")
                    .append(", livre ").append(Options.shared().getUsableSpace() >> 20).append(" MB\n");
            s.append("  ").append(count(measures)).append("\n  ").append(count(logs)).append('\n');
        }
        if (why.equals("abriu") && Build.VERSION.SDK_INT >= 30) {  // como as ultimas partidas terminaram: sem adb, so o proprio app pode dizer
            ActivityManager m = (ActivityManager) c.getSystemService(Context.ACTIVITY_SERVICE);
            try {
                for (ApplicationExitInfo e : m.getHistoricalProcessExitReasons(null, 0, 5))
                    s.append("  fim ").append(time.format(new Date(e.getTimestamp()))).append(' ').append(e.getProcessName()).append(" motivo ")
                            .append(e.getReason()).append(" status ").append(e.getStatus()).append(' ').append(e.getDescription()).append('\n');
            } catch (RuntimeException e) {
                s.append("  fim: ").append(e).append('\n');
            }
        }
        return s.append(failures).toString();
    }

    private static boolean append(File out, String text) {
        try (OutputStream o = new FileOutputStream(out, out.length() < 200_000)) {
            o.write(text.getBytes(StandardCharsets.UTF_8));
            return true;
        } catch (IOException e) {
            failed(out, e.toString());
            return false;
        }
    }

    /** O caminho de reserva: a pasta Download aceita arquivos do app sem permissao nenhuma. */
    private static void downloads(Context c, String name, String diary, File measures, File logs) {
        if (Build.VERSION.SDK_INT < 29) return;
        try {
            for (File folder : new File[] {measures, logs}) {
                File[] files = folder.listFiles(File::isFile);
                if (files == null) continue;
                Arrays.sort(files, (x, y) -> Long.compare(y.lastModified(), x.lastModified()));
                for (int i = 0; i < files.length && i < 3; i++) download(c, files[i].getName(), Files.readAllBytes(files[i].toPath()));
            }
            download(c, name, diary.getBytes(StandardCharsets.UTF_8));
        } catch (IOException | RuntimeException e) {
            Log.w("GuardianGlobe", "registros em Download: " + e);
        }
    }

    private static void download(Context c, String name, byte[] data) throws IOException {
        Uri all = MediaStore.Downloads.EXTERNAL_CONTENT_URI, item = null;
        String folder = Environment.DIRECTORY_DOWNLOADS + "/Ben10-registros/";
        try (Cursor q = c.getContentResolver().query(all, new String[] {MediaStore.MediaColumns._ID},
                MediaStore.MediaColumns.RELATIVE_PATH + "=? AND " + MediaStore.MediaColumns.DISPLAY_NAME + "=?", new String[] {folder, name}, null)) {
            if (q != null && q.moveToFirst()) item = ContentUris.withAppendedId(all, q.getLong(0));
        }
        if (item == null) {
            ContentValues v = new ContentValues();
            v.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
            v.put(MediaStore.MediaColumns.MIME_TYPE, name.endsWith(".txt") ? "text/plain" : "application/octet-stream");
            v.put(MediaStore.MediaColumns.RELATIVE_PATH, folder);
            item = c.getContentResolver().insert(all, v);
        }
        if (item == null) throw new IOException("sem lugar para " + name);
        try (OutputStream o = c.getContentResolver().openOutputStream(item, "wt")) {
            o.write(data);
        }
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
            written++;
        } catch (IOException e) {
            failed(out, e.toString());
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
            failed(out, e.toString());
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
