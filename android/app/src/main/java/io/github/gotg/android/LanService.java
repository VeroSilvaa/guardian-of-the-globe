package io.github.gotg.android;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;
import android.util.Log;

/**
 * Ligado enquanto o LAN esta em uso, no processo do jogo. Sem ele, o Android corta a rede poucos segundos depois de o app sair da tela (uma ligacao, uma notificacao aberta), e a
 * partida acaba para os dois; com ele, o outro jogador espera a volta.
 */
public class LanService extends Service {
    private static final String CHANNEL = "lan";

    // O Android fecha o app se um servico pedido para o primeiro plano acaba antes de la chegar. Uma conexao recusada na hora liga e desliga o LAN mais rapido do que
    // isso: quem desliga entao so deixa o recado, e o servico acaba depois de chegar ao primeiro plano.
    private static boolean wanted;
    private static int coming;  // pedidos que ainda nao chegaram a onStartCommand

    static synchronized void set(Context context, boolean on) {
        wanted = on;
        Intent service = new Intent(context, LanService.class);
        try {
            if (on) {
                context.startForegroundService(service);
                ++coming;
            } else if (coming == 0) {
                context.stopService(service);
            }
        } catch (RuntimeException e) {  // o sistema nao deixou (app ja fora da tela): o LAN funciona, so nao sobrevive a sair do app
            Log.w("GuardianGlobe", "[lan] service: " + e);
        }
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int id) {
        ((NotificationManager) getSystemService(NOTIFICATION_SERVICE)).createNotificationChannel(
                new NotificationChannel(CHANNEL, getString(R.string.lan), NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, StartActivity.class).setAction(Intent.ACTION_MAIN)
                .addCategory(Intent.CATEGORY_LAUNCHER).setFlags(Intent.FLAG_ACTIVITY_NEW_TASK), PendingIntent.FLAG_IMMUTABLE);
        Notification note = new Notification.Builder(this, CHANNEL).setSmallIcon(R.drawable.lan)
                .setContentTitle(getString(R.string.lan)).setContentText(getString(R.string.lan_espera)).setContentIntent(open).setOngoing(true).build();
        try {
            if (Build.VERSION.SDK_INT >= 29) startForeground(1, note, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
            else startForeground(1, note);
        } catch (RuntimeException e) {
            Log.w("GuardianGlobe", "[lan] service: " + e);
            stopSelf();
        }
        synchronized (LanService.class) {
            if (coming > 0) --coming;
            if (!wanted && coming == 0) stopSelf();
        }
        return START_NOT_STICKY;  // o jogo termina com o processo: nada para religar
    }

    @Override
    public IBinder onBind(Intent intent) { return null; }
}
