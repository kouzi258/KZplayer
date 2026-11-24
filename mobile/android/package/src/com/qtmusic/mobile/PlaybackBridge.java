package com.qtmusic.mobile;

import android.content.ComponentName;
import android.content.Context;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import androidx.media3.session.MediaController;
import androidx.media3.common.util.UnstableApi;
import androidx.media3.session.SessionCommand;
import androidx.media3.session.SessionToken;
import com.google.common.util.concurrent.ListenableFuture;
import java.util.ArrayDeque;
import org.json.JSONObject;

/** JNI boundary. Holds application context and a controller, never an Activity or a player. */
@UnstableApi
public final class PlaybackBridge {
    static final String COMMAND = "com.qtmusic.mobile.PLAYBACK";
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static final ArrayDeque<String> pending = new ArrayDeque<>();
    private static Context context;
    private static ListenableFuture<MediaController> future;
    private static MediaController controller;
    private static String contextCommand = "";
    private static volatile String state = "{\"ready\":false,\"error\":\"正在连接播放服务…\"}";
    private PlaybackBridge() {}

    public static void attach(Context appContext) {
        MAIN.post(() -> { context = appContext.getApplicationContext(); connect(); });
    }
    private static void connect() {
        if (context == null || future != null) return;
        try {
            future = new MediaController.Builder(context,
                    new SessionToken(context, new ComponentName(context, PlaybackService.class))).buildAsync();
            final ListenableFuture<MediaController> request = future;
            request.addListener(() -> {
                if (future != request) return;
                try {
                    controller = request.get();
                    if (!contextCommand.isEmpty()) send(contextCommand);
                    while (!pending.isEmpty()) send(pending.removeFirst());
                } catch (Exception failure) {
                    future = null;
                    controller = null;
                    pending.clear();
                    publish("{\"ready\":false,\"error\":\"无法连接播放服务，请重试\"}");
                }
            }, command -> MAIN.post(command));
        } catch (RuntimeException failure) {
            future = null;
            publish("{\"ready\":false,\"error\":\"无法启动播放服务\"}");
        }
    }
    public static void command(String json) {
        if (json == null || json.length() > 512 * 1024) return;
        MAIN.post(() -> {
            try {
                final JSONObject value = new JSONObject(json);
                if ("context".equals(value.optString("action"))) {
                    contextCommand = json;
                    pending.clear(); // A logout/scope switch invalidates queued UI commands.
                }
                if (controller != null && controller.isConnected()) send(json);
                else {
                    if (!"context".equals(value.optString("action")) && pending.size() < 32) pending.addLast(json);
                    if (controller != null) { controller.release(); controller = null; future = null; }
                    connect();
                }
            } catch (Exception failure) {
                publish("{\"ready\":false,\"error\":\"播放指令无效\"}");
            }
        });
    }
    private static void send(String json) {
        Bundle arguments = new Bundle();
        arguments.putString("json", json);
        controller.sendCustomCommand(new SessionCommand(COMMAND, Bundle.EMPTY), arguments);
    }
    public static String snapshot() { return state; }
    public static void background() {
        MAIN.post(() -> {
            android.app.Activity activity = org.qtproject.qt.android.QtNative.activity();
            if (activity != null) activity.moveTaskToBack(true);
        });
    }
    static void publish(String json) { state = json; }
    public static void detach() {
        MAIN.post(() -> {
            pending.clear();
            contextCommand = "";
            if (future != null) MediaController.releaseFuture(future);
            future = null;
            controller = null;
            context = null;
            // Service and foreground playback remain alive independently of the UI controller.
        });
    }
}
