package io.github.gotg.android;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.Log;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/**
 * Pergunta ao GitHub se o projeto publicou uma versao Android mais nova. A pergunta corre ao lado e a resposta fica guardada para a proxima vez
 * que o app abrir: o jogo nunca espera pela rede. So avisa e mostra a pagina: o APK tem o jogo, entao cada um compila o seu e nada e baixado.
 */
final class Releases {
    private static final String PROJECT = "VeroSilvaa/guardian-of-the-globe";
    private static final Pattern TAG = Pattern.compile("android-v(\\d{1,4})\\.(\\d{1,4})\\.(\\d{1,4})");
    private static final long WAIT_MS = 6 * 60 * 60 * 1000L;
    private static final int MOST_BYTES = 1 << 20;
    private static final String SEEN = "publicada", SKIPPED = "pulada", ASKED = "perguntou";

    private Releases() {}

    // so o processo principal usa este arquivo; "opcoes" e tambem do processo do jogo
    private static SharedPreferences prefs(Context c) { return c.getSharedPreferences("versoes", Context.MODE_PRIVATE); }

    /** A versao publicada mais nova que esta e que nao foi pulada, como "1.1.1"; null quando nao ha. */
    static String newer(Context c) {
        String seen = prefs(c).getString(SEEN, "");
        return number(seen) > number(BuildConfig.VERSION_NAME) && !seen.equals(prefs(c).getString(SKIPPED, "")) ? seen : null;
    }

    static void skip(Context c, String version) { prefs(c).edit().putString(SKIPPED, version).apply(); }

    static String page(String version) { return "https://github.com/" + PROJECT + "/releases/tag/android-v" + version; }

    /** Pergunta ao lado, no maximo uma vez a cada 6 horas; sem rede, tenta de novo na proxima vez que abrir. */
    static void ask(Context context) {
        Context c = context.getApplicationContext();
        long now = System.currentTimeMillis(), last = prefs(c).getLong(ASKED, 0);
        if (last <= now && now - last < WAIT_MS) return;
        new Thread(() -> {
            try {
                String found = newest(new JSONArray(read("https://api.github.com/repos/" + PROJECT + "/releases?per_page=30")));
                prefs(c).edit().putString(SEEN, found).putLong(ASKED, now).commit();
                Log.i("GuardianGlobe", "versao publicada: " + (found.isEmpty() ? "nenhuma" : found) + ", esta: " + BuildConfig.VERSION_NAME);
            } catch (IOException | JSONException | RuntimeException e) {
                Log.i("GuardianGlobe", "versao publicada: sem resposta (" + e + ")");
            }
        }, "versoes").start();
    }

    private static String newest(JSONArray releases) throws JSONException {
        String best = "";
        for (int i = 0; i < releases.length(); ++i) {
            JSONObject r = releases.getJSONObject(i);
            Matcher m = TAG.matcher(r.optString("tag_name"));
            if (r.optBoolean("draft") || r.optBoolean("prerelease") || !m.matches()) continue;
            String version = m.group(1) + "." + m.group(2) + "." + m.group(3);
            if (number(version) > number(best)) best = version;
        }
        return best;
    }

    /** "1.10.2" como um numero que se compara; 0 quando nao e uma versao. */
    private static long number(String version) {
        Matcher m = TAG.matcher("android-v" + version);
        return m.matches() ? (Long.parseLong(m.group(1)) * 10000 + Long.parseLong(m.group(2))) * 10000 + Long.parseLong(m.group(3)) : 0;
    }

    private static String read(String address) throws IOException {
        HttpURLConnection http = (HttpURLConnection) new URL(address).openConnection();
        try {
            http.setConnectTimeout(5000);
            http.setReadTimeout(5000);
            http.setRequestProperty("User-Agent", "gotg-update");
            http.setRequestProperty("Accept", "application/vnd.github+json");
            if (http.getResponseCode() != 200) throw new IOException("HTTP " + http.getResponseCode());
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            try (InputStream in = http.getInputStream()) {
                byte[] buffer = new byte[1 << 14];
                for (int n; (n = in.read(buffer)) > 0;) {
                    out.write(buffer, 0, n);
                    if (out.size() > MOST_BYTES) throw new IOException("resposta grande demais");
                }
            }
            return new String(out.toByteArray(), StandardCharsets.UTF_8);
        } finally {
            http.disconnect();
        }
    }
}
