package io.github.gotg.android;

import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Color;
import android.graphics.Typeface;
import android.hardware.input.InputManager;
import android.net.wifi.WifiManager;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Debug;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.PowerManager;
import android.provider.Settings;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.TextView;
import java.io.File;
import java.util.ArrayList;
import org.libsdl.app.SDLActivity;

/**
 * O jogo. O SDL cuida da janela, do som e dos controles; o codigo nativo comeca em host/android_main.cpp.
 *
 * Extras aceitos (usados pelo gotg.sh): "env" = "PS2_X=1;PS2_Y=2" (as chaves PS2_* do programa) e "args" = opcoes de linha de
 * comando separadas por "|" (por exemplo "--load-state|newest").
 */
public class GameActivity extends SDLActivity implements InputManager.InputDeviceListener {
    static native void nativePad(int buttons, int lx, int ly, int rx, int ry);
    static native boolean nativeMenuOpen();
    static native String nativePerfText();
    static native void nativeNote(String text);
    static native void nativeDevice(int graphicsKb, int thermal, int batteryDecidegrees);

    private final Handler ui = new Handler(Looper.getMainLooper());
    private HandlerThread measureThread;
    private Handler measure;
    private TextView perf;
    private TouchPad pad;
    private File iso;
    private boolean menuOpen, controller;

    @Override
    protected String[] getLibraries() { return new String[] {"SDL2", "main"}; }

    @Override
    public void loadLibraries() {
        super.loadLibraries();
        // antes do codigo do jogo comecar: ele le as chaves uma unica vez
        nativeSetenv("PS2_PERF", "1");  // medir custa quase nada; o menu do jogo mostra ou esconde o painel
        nativeSetenv("PS2_VU_RECORD", folder("vu1"));
        nativeSetenv("PS2_VU0_RECORD", folder("vu0"));
        nativeSetenv("TMPDIR", getCacheDir().getPath());
        String name = Settings.Global.getString(getContentResolver(), Settings.Global.DEVICE_NAME);  // o nome que o outro jogador ve no LAN
        nativeSetenv("PS2_DEVICE_NAME", name == null || name.trim().isEmpty() ? Build.MODEL : name.trim());
        String extra = getIntent().getStringExtra("env");
        if (extra == null) return;
        for (String entry : extra.split(";")) {
            int equals = entry.indexOf('=');
            if (equals > 0 && entry.startsWith("PS2_")) nativeSetenv(entry.substring(0, equals), entry.substring(equals + 1));
        }
    }

    private String folder(String name) {
        File f = new File(Options.found(this), name);
        f.mkdirs();
        return f.getPath();
    }

    @Override
    protected String[] getArguments() {
        ArrayList<String> args = new ArrayList<>();
        String saves = Options.saves(this).getPath();
        String[] fixed = {"--disc", iso.getPath(), "--fullscreen", "--memcard", saves + "/" + BuildConfig.JOGO + ".ps2",
                "--quick-dir", saves, "--game-dir", Options.found(this).getPath(), "--misses", Options.found(this).getPath() + "/misses.txt"};
        for (String a : fixed) args.add(a);
        String extra = getIntent().getStringExtra("args");
        if (extra != null && !extra.isEmpty()) for (String a : extra.split("\\|")) args.add(a);
        return args.toArray(new String[0]);
    }

    @Override
    protected void onCreate(Bundle state) {
        iso = Options.iso(this);
        if (iso == null) {  // aberto direto, sem passar pela conferencia
            super.onCreate(state);
            startActivity(new Intent(this, StartActivity.class));
            finish();
            return;
        }
        super.onCreate(state);
        if (mBrokenLibraries || mLayout == null) return;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        ViewGroup.LayoutParams full = new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
        pad = new TouchPad(this);
        mLayout.addView(pad, full);
        perf = new TextView(this);
        perf.setTypeface(Typeface.MONOSPACE);
        perf.setTextSize(10);
        perf.setTextColor(Color.WHITE);
        perf.setBackgroundColor(0x90000000);
        perf.setPadding(10, 4, 10, 4);
        perf.setClickable(false);
        mLayout.addView(perf, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        showChoices();
        ((InputManager) getSystemService(Context.INPUT_SERVICE)).registerInputDeviceListener(this, ui);
        findController();
        if (BuildConfig.TESTES) Trials.stopLater(this);
    }

    @Override
    protected void onDestroy() {
        ((InputManager) getSystemService(Context.INPUT_SERVICE)).unregisterInputDeviceListener(this);
        super.onDestroy();
    }

    // --- com um controle ligado os botoes da tela somem; sem ele, voltam ---

    @Override
    public void onInputDeviceAdded(int id) { findController(); }

    @Override
    public void onInputDeviceRemoved(int id) { findController(); }

    @Override
    public void onInputDeviceChanged(int id) { findController(); }

    private void findController() {
        boolean found = false;
        for (int id : InputDevice.getDeviceIds()) found |= isController(InputDevice.getDevice(id));
        if (found == controller) return;
        controller = found;
        showPad();
    }

    /** Pede analogico e botao A: em alguns celulares o leitor de digital ou os botoes laterais se dizem "gamepad". */
    private static boolean isController(InputDevice d) {
        return d != null && !d.isVirtual() && d.supportsSource(InputDevice.SOURCE_GAMEPAD) && d.supportsSource(InputDevice.SOURCE_JOYSTICK)
                && d.getMotionRange(MotionEvent.AXIS_X, InputDevice.SOURCE_JOYSTICK) != null && d.hasKeys(KeyEvent.KEYCODE_BUTTON_A)[0];
    }

    private void showPad() {
        boolean show = !menuOpen && !controller;
        if (!show) pad.release();
        pad.setVisibility(show ? View.VISIBLE : View.GONE);
    }

    private void showChoices() {
        pad.setPlaying(Options.prefs(this).getBoolean(Options.TOUCH, true));
        perf.setVisibility(Options.prefs(this).getBoolean(Options.PERF, true) ? View.VISIBLE : View.GONE);
    }

    // --- chamados pelo menu do jogo (host/android_main.cpp), na thread do SDL ---

    boolean choice(String name) { return Options.prefs(this).getBoolean(name, true); }

    void choose(String name, boolean on) {
        Options.prefs(this).edit().putBoolean(name, on).apply();
        runOnUiThread(this::showChoices);
    }

    void menuShown(boolean on) {
        runOnUiThread(() -> {
            menuOpen = on;
            showPad();
        });
    }

    private WifiManager.WifiLock wifiAwake;
    private WifiManager.MulticastLock wifiHears;

    /** Durante o LAN: sem economia de energia no Wi-Fi (atraso) e com os pacotes de busca, que vao para todos, chegando ao app. */
    void keepWifi(boolean on) {
        LanService.set(this, on);
        WifiManager wifi = (WifiManager) getApplicationContext().getSystemService(Context.WIFI_SERVICE);
        if (wifi == null) return;
        if (wifiAwake == null) {
            wifiAwake = wifi.createWifiLock(Build.VERSION.SDK_INT >= 29 ? WifiManager.WIFI_MODE_FULL_LOW_LATENCY : WifiManager.WIFI_MODE_FULL_HIGH_PERF, "gotg:lan");
            wifiAwake.setReferenceCounted(false);
            wifiHears = wifi.createMulticastLock("gotg:lan");
            wifiHears.setReferenceCounted(false);
        }
        if (on) {
            wifiAwake.acquire();
            wifiHears.acquire();
        } else {
            wifiAwake.release();
            wifiHears.release();
        }
    }

    void update(boolean portuguese) { runOnUiThread(() -> Updater.run(this, portuguese)); }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        int status = Updater.answer(this, intent);
        if (status > 0) nativeNote(status == android.content.pm.PackageInstaller.STATUS_FAILURE_ABORTED ? "Update: -" : "Update: " + status);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (perf == null || measureThread != null) return;
        measureThread = new HandlerThread("medidor");
        measureThread.start();
        measure = new Handler(measureThread.getLooper());
        measure.post(deviceTask);
        ui.post(textTask);
    }

    @Override
    protected void onPause() {
        ui.removeCallbacks(textTask);
        if (measureThread != null) measureThread.quitSafely();
        measureThread = null;
        if (iso != null) Reports.copy(this, "saiu da tela");
        super.onPause();
    }

    private final Runnable textTask = new Runnable() {
        @Override
        public void run() {
            perf.setText(nativePerfText());
            ui.postDelayed(this, 1000);
        }
    };

    // memoria de video, temperatura: so o Java consegue perguntar. Fora da tela, porque a leitura da memoria demora
    private final Runnable deviceTask = new Runnable() {
        private int measured;

        @Override
        public void run() {
            Debug.MemoryInfo info = new Debug.MemoryInfo();
            Debug.getMemoryInfo(info);
            int graphics = -1, thermal = -1, battery = -1;
            try {
                graphics = Integer.parseInt(info.getMemoryStat("summary.graphics"));
            } catch (NumberFormatException ignored) {
            }
            if (Build.VERSION.SDK_INT >= 29) {
                PowerManager power = (PowerManager) getSystemService(Context.POWER_SERVICE);
                if (power != null) thermal = power.getCurrentThermalStatus();
            }
            Intent status = getApplicationContext().registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
            if (status != null) battery = status.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, -1);
            nativeDevice(graphics, thermal, battery);
            if (iso != null && ++measured % 4 == 0) Reports.now(getApplicationContext(), "jogando", false);  // a cada 20 s: chega ao FTP com a partida aberta
            Handler h = measure;
            if (h != null) h.postDelayed(this, 5000);
        }
    };

    /** Voltar abre e fecha o menu "Mais Ajustes": salvar, carregar, resolucao, sair. */
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK && !fromGamepad(event)) {
            if (event.getAction() == KeyEvent.ACTION_UP) toggleMenu();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    private static boolean fromGamepad(KeyEvent e) {
        return (e.getSource() & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD || (e.getSource() & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    static void toggleMenu() {
        onNativeKeyDown(KeyEvent.KEYCODE_F1);
        onNativeKeyUp(KeyEvent.KEYCODE_F1);
    }
}
