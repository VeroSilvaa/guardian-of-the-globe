package io.github.gotg.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.provider.Settings;
import java.io.File;
import java.text.DateFormat;
import java.util.Date;

/**
 * O aviso de versao nova ao abrir o app: ha na pasta B10 um APK mais novo que o instalado. Atualizar o entrega ao instalador do Android; Pular
 * segue para o jogo, e o aviso volta na proxima vez. Nao e exportada: a resposta do instalador traz um Intent para abrir, e so ele deve manda-la.
 */
public class UpdateActivity extends Activity {
    private AlertDialog dialog;
    private boolean asked;  // foi mandado para a tela que permite instalar

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        setResult(RESULT_OK);
        File apk = Updater.newest(this);
        if (apk == null) {
            finish();
            return;
        }
        offer(apk);
    }

    private void offer(File apk) {
        show(getString(R.string.versao_nova, date(Updater.version(this, apk)), date(Updater.installed(this))), R.string.atualizar, () -> update(apk));
    }

    private void update(File apk) {
        if (!getPackageManager().canRequestPackageInstalls()) {
            asked = true;
            startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + getPackageName())));
            return;
        }
        dialog = new AlertDialog.Builder(this).setTitle(R.string.app_name).setMessage(R.string.preparando).setCancelable(false).show();
        Updater.start(this, UpdateActivity.class, apk, () -> runOnUiThread(this::failed));
    }

    @Override
    protected void onRestart() {
        super.onRestart();
        if (!asked) return;
        asked = false;
        File apk = Updater.newest(this);
        if (apk == null) finish();
        else if (getPackageManager().canRequestPackageInstalls()) update(apk);
        else offer(apk);
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        int status = Updater.answer(this, intent);
        if (status > 0) failed();
    }

    private void failed() {
        if (isFinishing()) return;
        File apk = Updater.newest(this);
        if (apk == null) finish();
        else show(getString(R.string.nao_instalou), R.string.tentar, () -> update(apk));
    }

    private void show(String text, int action, Runnable run) {
        close();
        dialog = new AlertDialog.Builder(this).setTitle(R.string.app_name).setMessage(text).setCancelable(false)
                .setPositiveButton(action, (d, w) -> run.run())
                .setNegativeButton(R.string.pular, (d, w) -> finish()).show();
    }

    private void close() {
        if (dialog != null) dialog.dismiss();
        dialog = null;
    }

    /** O numero da versao e o minuto em que ela foi compilada (build.gradle). */
    private static String date(long version) {
        return DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT).format(new Date(version * 60000L));
    }

    @Override
    protected void onDestroy() {
        close();
        super.onDestroy();
    }
}
