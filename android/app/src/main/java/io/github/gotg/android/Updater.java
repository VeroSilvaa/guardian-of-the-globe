package io.github.gotg.android;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import android.util.Log;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * "Atualizar" do menu do jogo: procura na pasta B10 um APK deste app mais novo que o instalado e o entrega ao instalador do Android.
 * Nada vem da internet: o APK contem o jogo traduzido e por isso nao e publicado em lugar nenhum.
 */
final class Updater {
    private static final String STATUS = "io.github.gotg.android.ATUALIZACAO";

    private Updater() {}

    static void run(Activity a, boolean portuguese) {
        File newest = null;
        long best = installed(a);
        File[] files = Options.shared().listFiles((d, n) -> n.toLowerCase(java.util.Locale.ROOT).endsWith(".apk"));
        if (files != null)
            for (File f : files) {
                PackageInfo p = a.getPackageManager().getPackageArchiveInfo(f.getPath(), 0);
                if (p == null || !a.getPackageName().equals(p.packageName) || p.getLongVersionCode() <= best) continue;
                best = p.getLongVersionCode();
                newest = f;
            }
        if (newest == null) {
            GameActivity.nativeNote(portuguese ? "Nenhum APK mais novo em " + Options.FOLDER : "No newer APK in " + Options.FOLDER);
            return;
        }
        if (!a.getPackageManager().canRequestPackageInstalls()) {
            GameActivity.nativeNote(portuguese ? "Permita instalar e escolha Atualizar de novo" : "Allow installing, then choose Update again");
            a.startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + a.getPackageName())));
            return;
        }
        GameActivity.nativeNote(portuguese ? "Preparando " + newest.getName() : "Preparing " + newest.getName());
        File apk = newest;
        new Thread(() -> install(a, apk, portuguese), "atualizacao").start();
    }

    private static long installed(Activity a) {
        try {
            return a.getPackageManager().getPackageInfo(a.getPackageName(), 0).getLongVersionCode();
        } catch (PackageManager.NameNotFoundException e) {
            return 0;
        }
    }

    private static void install(Activity a, File apk, boolean portuguese) {
        PackageInstaller installer = a.getPackageManager().getPackageInstaller();
        int id = -1;
        try {
            PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            params.setAppPackageName(a.getPackageName());
            params.setSize(apk.length());
            id = installer.createSession(params);
            try (PackageInstaller.Session session = installer.openSession(id)) {
                try (InputStream in = new FileInputStream(apk); OutputStream out = session.openWrite("base.apk", 0, apk.length())) {
                    byte[] buffer = new byte[1 << 18];
                    for (int n; (n = in.read(buffer)) > 0;) out.write(buffer, 0, n);
                    session.fsync(out);
                }
                Intent status = new Intent(a, GameActivity.class).setAction(STATUS);
                int flags = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);
                session.commit(PendingIntent.getActivity(a, id, status, flags).getIntentSender());
            }
        } catch (IOException | RuntimeException e) {
            Log.w("GuardianGlobe", "atualizacao: " + e);
            if (id >= 0) installer.abandonSession(id);
            GameActivity.nativeNote(portuguese ? "N\u00e3o foi poss\u00edvel instalar" : "The update could not be installed");
        }
    }

    /** A resposta do instalador, que volta para a tela do jogo. */
    static void answer(Activity a, Intent intent) {
        if (intent == null || !STATUS.equals(intent.getAction())) return;
        int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
        if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
            Intent confirm = intent.getParcelableExtra(Intent.EXTRA_INTENT);
            if (confirm != null) a.startActivity(confirm);
        } else if (status != PackageInstaller.STATUS_SUCCESS) {
            Log.w("GuardianGlobe", "atualizacao: " + status + " " + intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
            GameActivity.nativeNote(status == PackageInstaller.STATUS_FAILURE_ABORTED ? "Update: -" : "Update: " + status);
        }
    }
}
