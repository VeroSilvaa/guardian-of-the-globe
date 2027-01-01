package io.github.gotg.android;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import java.io.File;

/**
 * O icone do app abre o jogo direto: nao ha tela inicial. Aqui so se confere a permissao de ler a pasta B10, se ha nela uma versao nova do app e se a ISO esta la; quando
 * falta alguma coisa aparece uma mensagem.
 */
public class StartActivity extends Activity {
    private AlertDialog dialog;
    private boolean asked, skipped;  // skipped: o aviso de versao nova ja apareceu desta vez
    private boolean told;  // o aviso de versao publicada no GitHub ja foi respondido desta vez

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        asked = state != null && state.getBoolean("asked");
        skipped = state != null && state.getBoolean("skipped");
        told = state != null && state.getBoolean("told");
    }

    @Override
    protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putBoolean("asked", asked);
        out.putBoolean("skipped", skipped);
        out.putBoolean("told", told);
    }

    @Override
    protected void onResume() {
        super.onResume();
        check();
    }

    @Override
    protected void onDestroy() {
        if (dialog != null) dialog.dismiss();
        super.onDestroy();
    }

    private void check() {
        if (dialog != null) dialog.dismiss();
        dialog = null;
        if (!allowed()) {
            show(getString(R.string.precisa_permissao, Options.FOLDER), R.string.permitir, this::ask);
            return;
        }
        File folder = Options.shared();
        if (!folder.isDirectory()) folder.mkdirs();
        Reports.copy(this, "abriu");
        if (!skipped && Updater.newest(this) != null) {
            skipped = true;
            startActivity(new Intent(this, UpdateActivity.class));  // a volta passa por onResume
            return;
        }
        String published = told || skipped ? null : Releases.newer(this);
        if (published != null) {
            tell(published);
            return;
        }
        if (Options.iso(this) == null) {
            String other = Options.otherDisc();
            String text = other == null ? getString(R.string.sem_iso, Options.FOLDER, folder.getPath())
                    : getString(R.string.iso_errada, Options.FOLDER, other, BuildConfig.PROGRAMA);
            show(text, R.string.tentar, this::check);
            return;
        }
        if (BuildConfig.TESTES && Trials.next(this)) return;
        Releases.ask(this);
        startActivity(new Intent(this, GameActivity.class));
        finish();
    }

    /** Saiu uma versao nova no GitHub: Ver abre a pagina, Pular nao avisa mais dela, Jogar deixa para a proxima vez. */
    private void tell(String version) {
        dialog = new AlertDialog.Builder(this).setTitle(R.string.app_name).setMessage(getString(R.string.versao_publicada, version, BuildConfig.VERSION_NAME, Options.FOLDER))
                .setCancelable(false)
                .setPositiveButton(R.string.jogar, (d, w) -> answered())
                .setNeutralButton(R.string.pular, (d, w) -> {
                    Releases.skip(this, version);
                    answered();
                })
                .setNegativeButton(R.string.ver_pagina, (d, w) -> {
                    dialog = null;
                    told = true;
                    try {
                        startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(Releases.page(version))));  // a volta passa por onResume
                    } catch (ActivityNotFoundException e) {
                        check();
                    }
                }).show();
    }

    private void answered() {
        dialog = null;
        told = true;
        check();
    }

    private void show(String text, int action, Runnable run) {
        dialog = new AlertDialog.Builder(this).setTitle(R.string.app_name).setMessage(text).setCancelable(false)
                .setPositiveButton(action, (d, w) -> {
                    dialog = null;
                    run.run();
                })
                .setNegativeButton(R.string.sair, (d, w) -> finish()).show();
    }

    private boolean allowed() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    private void ask() {
        if (Build.VERSION.SDK_INT < 30) {
            if (asked && !shouldShowRequestPermissionRationale(Manifest.permission.WRITE_EXTERNAL_STORAGE))
                startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:" + getPackageName())));
            else requestPermissions(new String[] {Manifest.permission.WRITE_EXTERNAL_STORAGE}, 1);  // a volta passa por onResume
            asked = true;
            return;
        }
        try {
            startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName())));
        } catch (ActivityNotFoundException e) {
            startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
        }
    }
}
