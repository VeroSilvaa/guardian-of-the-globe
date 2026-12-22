package io.github.gotg.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.view.Gravity;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.Locale;

/** A tela inicial: escolher a ISO, as opcoes e jogar. */
public class LauncherActivity extends Activity {
    private static final int PICK_ISO = 1;

    private TextView status, last;
    private Button play, pick;
    private boolean copying;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        int pad = (int) (24 * getResources().getDisplayMetrics().density);
        column.setPadding(pad, pad, pad, pad);

        TextView title = text(22);
        title.setText(R.string.app_name);
        column.addView(title);
        status = text(15);
        column.addView(status);

        play = button("Jogar", v -> play());
        pick = button("Escolher ISO", v -> pickIso());
        column.addView(play);
        column.addView(pick);
        column.addView(option("Controles na tela", Options.TOUCH));
        column.addView(option("Medidor de CPU, GPU e RAM", Options.PERF));
        last = text(12);
        last.setTypeface(android.graphics.Typeface.MONOSPACE);
        column.addView(last);

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.addView(column);
        if (Build.VERSION.SDK_INT >= 30)
            scroll.setOnApplyWindowInsetsListener((v, insets) -> {
                android.graphics.Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                v.setPadding(bars.left, bars.top, bars.right, bars.bottom);
                return insets;
            });
        setContentView(scroll);
    }

    private TextView text(int size) {
        TextView t = new TextView(this);
        t.setTextSize(size);
        t.setPadding(0, 8, 0, 16);
        return t;
    }

    private Button button(String label, android.view.View.OnClickListener action) {
        Button b = new Button(this);
        b.setText(label);
        b.setGravity(Gravity.CENTER);
        b.setOnClickListener(action);
        return b;
    }

    private CheckBox option(String label, String name) {
        CheckBox box = new CheckBox(this);
        box.setText(label);
        box.setChecked(Options.prefs(this).getBoolean(name, true));
        // commit: o processo do jogo le o arquivo assim que nasce
        box.setOnCheckedChangeListener((v, on) -> Options.prefs(this).edit().putBoolean(name, on).commit());
        return box;
    }

    @Override
    protected void onResume() {
        super.onResume();
        refresh();
    }

    private void refresh() {
        if (copying) return;
        File iso = Options.iso(this);
        String found = iso.isFile() ? DiscCheck.program(iso) : null;
        boolean ready = false;
        if (!iso.isFile()) status.setText("Nenhuma ISO ainda. Toque em \"Escolher ISO\".");
        else if (found == null) status.setText("O arquivo escolhido n\u00e3o \u00e9 uma ISO de PS2 leg\u00edvel.");
        else if (!BuildConfig.PROGRAMA.isEmpty() && !found.equals(BuildConfig.PROGRAMA))
            status.setText("Esta ISO \u00e9 " + found + ", mas o app foi compilado para " + BuildConfig.PROGRAMA + ". Use a mesma ISO da compila\u00e7\u00e3o.");
        else {
            status.setText("Pronto: " + found + String.format(Locale.ROOT, " (%.0f MB)", iso.length() / 1048576.0));
            ready = true;
        }
        play.setEnabled(ready);
        last.setText(lastRun());
    }

    private void play() { startActivity(new Intent(this, GameActivity.class)); }

    private void pickIso() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        try {
            startActivityForResult(intent, PICK_ISO);
        } catch (ActivityNotFoundException e) {
            message("Este sistema n\u00e3o tem seletor de arquivos. No PC, use: gotg.sh iso caminho/da/sua.iso");
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == PICK_ISO && result == RESULT_OK && data != null && data.getData() != null) copy(data.getData());
    }

    /** O jogo le o disco com fseek e fread, entao ele precisa de um arquivo de verdade na pasta do app. */
    private void copy(Uri from) {
        copying = true;
        play.setEnabled(false);
        pick.setEnabled(false);
        getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        new Thread(() -> {
            File target = Options.iso(this), part = new File(target.getPath() + ".part");
            String problem = null;
            try (InputStream in = getContentResolver().openInputStream(from); FileOutputStream out = new FileOutputStream(part)) {
                if (in == null) throw new IOException("o arquivo n\u00e3o abre");
                byte[] buffer = new byte[1 << 20];
                long done = 0, shown = 0;
                for (int n; (n = in.read(buffer)) > 0;) {
                    out.write(buffer, 0, n);
                    done += n;
                    if (done - shown >= 32L << 20) {
                        shown = done;
                        long mb = done >> 20;
                        runOnUiThread(() -> status.setText("Copiando a ISO: " + mb + " MB"));
                    }
                }
                out.getFD().sync();
            } catch (IOException | SecurityException e) {
                problem = e.getMessage() == null ? e.toString() : e.getMessage();
            }
            if (problem == null && DiscCheck.program(part) == null) problem = "n\u00e3o \u00e9 uma ISO de PS2 (se for .chd, .cso ou .zip, converta para .iso)";
            if (problem == null && !part.renameTo(target)) problem = "n\u00e3o foi poss\u00edvel guardar o arquivo";
            if (problem != null) part.delete();
            String said = problem;
            runOnUiThread(() -> {
                copying = false;
                pick.setEnabled(true);
                getWindow().clearFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                refresh();
                if (said != null) message("A ISO n\u00e3o foi copiada: " + said);
            });
        }).start();
    }

    private void message(String text) { if (!isFinishing()) new AlertDialog.Builder(this).setMessage(text).setPositiveButton("OK", null).show(); }

    /** Como a ultima partida terminou, tirado do registro mais novo. */
    private String lastRun() {
        File[] logs = new File(Options.saves(this), "logs").listFiles((d, n) -> n.startsWith("ps2run_") && n.endsWith(".log"));
        if (logs == null || logs.length == 0) return "";
        Arrays.sort(logs);
        StringBuilder out = new StringBuilder();
        try (BufferedReader in = new BufferedReader(new InputStreamReader(new FileInputStream(logs[logs.length - 1]), StandardCharsets.UTF_8))) {
            for (String line; (line = in.readLine()) != null;)
                if (line.startsWith("[crash]") || line.startsWith("[ee] halted") || line.startsWith("[ee] stopped") || line.startsWith("[gpu] no ")) {
                    if (out.length() < 1500) out.append(line).append('\n');
                }
        } catch (IOException e) {
            return "";
        }
        return out.length() == 0 ? "" : "\u00daltima partida:\n" + out;
    }
}
