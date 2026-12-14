package io.github.nullmess.weave;

import android.Manifest;
import android.app.Notification;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.os.Build;
import android.service.notification.NotificationListenerService;
import android.service.notification.StatusBarNotification;
import android.telephony.PhoneStateListener;
import android.telephony.TelephonyManager;
import java.util.Locale;

/** Pont d'alertes opt-in ; seuls CALL/SMS/CALL_END sortent, jamais numéros ni texte */
@SuppressWarnings("deprecation")
public final class WeaveAlertListener extends NotificationListenerService {
    private static final String KEY_LAST_SMS = "last_sms_alert_event_ms";
    private boolean callForwarded;
    private TelephonyManager telephony;
    private PhoneStateListener callListener;

    private boolean enabled() {
        SharedPreferences prefs = getSharedPreferences(WeaveService.PREFS, MODE_PRIVATE);
        return prefs.getBoolean(WeaveService.KEY_ENABLED, false) &&
                prefs.getBoolean("alerts_bridge_enabled", false);
    }

    private void relay(String type) {
        if(!enabled() && !"call_end".equals(type)) return;
        Intent intent = new Intent(this, WeaveService.class)
                .setAction(WeaveService.ACTION_ALERT_EVENT).putExtra("type", type);
        try {
            // Livré en général au service Weave déjà actif, même si MainActivity est en fond
            startService(intent);
        } catch(RuntimeException error) {
            // Android 8+ refuse parfois démarrage depuis fond ; si permis, demander 1er plan
            if(Build.VERSION.SDK_INT >= 26) {
                try { startForegroundService(intent); } catch(RuntimeException ignored) { }
            }
        }
    }

    private void startCall() {
        if(!enabled() || callForwarded) return;
        callForwarded = true;
        relay("call");
    }

    private void endCall() {
        if(!callForwarded) return;
        callForwarded = false;
        relay("call_end");
    }

    private boolean hasPhoneState() {
        return Build.VERSION.SDK_INT < 23 ||
                checkSelfPermission(Manifest.permission.READ_PHONE_STATE) ==
                PackageManager.PERMISSION_GRANTED;
    }

    private void ensureCallListener() {
        if(callListener != null || !hasPhoneState()) return;
        try {
            telephony = (TelephonyManager)getSystemService(TELEPHONY_SERVICE);
            if(telephony == null) return; // Tablettes sans téléphonie
            callListener = new PhoneStateListener() {
                @Override public void onCallStateChanged(int state, String ignoredNumber) {
                    if(state == TelephonyManager.CALL_STATE_RINGING) startCall();
                    else if(state == TelephonyManager.CALL_STATE_OFFHOOK ||
                            state == TelephonyManager.CALL_STATE_IDLE) endCall();
                }
            };
            telephony.listen(callListener, PhoneStateListener.LISTEN_CALL_STATE);
        } catch(RuntimeException error) {
            callListener = null;
            telephony = null;
        }
    }

    @Override public void onListenerConnected() {
        super.onListenerConnected();
        ensureCallListener();
    }

    @Override public void onListenerDisconnected() {
        endCall();
        if(telephony != null && callListener != null) {
            try { telephony.listen(callListener, PhoneStateListener.LISTEN_NONE); }
            catch(RuntimeException ignored) { }
        }
        callListener = null;
        telephony = null;
        super.onListenerDisconnected();
    }

    private boolean isDialerCall(StatusBarNotification event) {
        if(event == null || event.getNotification() == null) return false;
        String pkg = event.getPackageName().toLowerCase(Locale.ROOT);
        return (pkg.equals("com.google.android.dialer") ||
                pkg.equals("com.android.dialer") ||
                pkg.equals("com.samsung.android.dialer") ||
                pkg.equals("com.samsung.android.incallui")) &&
                Notification.CATEGORY_CALL.equals(event.getNotification().category);
    }

    @Override public void onNotificationPosted(StatusBarNotification event) {
        if(!enabled() || event == null || event.getNotification() == null) return;
        ensureCallListener();
        if(isDialerCall(event)) {
            // Listener état tel ; RINGING vs OFFHOOK ; repli sur notif si permission absente
            if(callListener == null) startCall();
            return;
        }
        String pkg = event.getPackageName().toLowerCase(Locale.ROOT);
        // Catégorie notif plus fiable que le nom d'appli ; SMS/MMS seulement
        boolean smsProvider = pkg.equals("com.google.android.apps.messaging") ||
                pkg.equals("com.samsung.android.messaging") ||
                pkg.equals("com.android.mms") || pkg.equals("com.android.messaging") ||
                pkg.equals("com.sonyericsson.conversations") ||
                pkg.equals("com.huawei.message") || pkg.equals("com.miui.mms");
        if(smsProvider && Notification.CATEGORY_MESSAGE.equals(event.getNotification().category) &&
                SmsAlertRelay.shouldRelay(getSharedPreferences(WeaveService.PREFS, MODE_PRIVATE))) {
            relay("sms");
        }
    }

    @Override public void onNotificationRemoved(StatusBarNotification event) {
        // Repli ; dialers suppriment la notif à la réponse ; suivi tel autoritaire
        if(callListener == null && isDialerCall(event)) endCall();
    }
}
