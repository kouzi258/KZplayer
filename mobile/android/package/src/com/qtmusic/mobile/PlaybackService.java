package com.qtmusic.mobile;

import android.app.PendingIntent;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import androidx.media3.common.AudioAttributes;
import androidx.media3.common.C;
import androidx.media3.common.MediaItem;
import androidx.media3.common.MediaMetadata;
import androidx.media3.common.PlaybackException;
import androidx.media3.common.Player;
import androidx.media3.common.util.UnstableApi;
import androidx.media3.exoplayer.DefaultLoadControl;
import androidx.media3.exoplayer.ExoPlayer;
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory;
import androidx.media3.exoplayer.upstream.DefaultLoadErrorHandlingPolicy;
import androidx.media3.session.MediaSession;
import androidx.media3.session.MediaSessionService;
import androidx.media3.session.SessionCommand;
import androidx.media3.session.SessionCommands;
import androidx.media3.session.SessionResult;
import com.google.common.util.concurrent.Futures;
import com.google.common.util.concurrent.ListenableFuture;
import java.util.ArrayList;
import java.util.List;
import org.json.JSONArray;
import org.json.JSONObject;

/** Single owner of playback state, network resolution and the device-local playback database. */
@UnstableApi
public final class PlaybackService extends MediaSessionService {
    private static final int MAX_QUEUE = 500;
    private final Handler main = new Handler(Looper.getMainLooper());
    private ExoPlayer player;
    private MediaSession session;
    private PlaybackStore store;
    private volatile PlaybackNetwork network;
    private String scope = "", serverId = "", error = "";
    private JSONObject preferences = new JSONObject();
    private boolean applying, hasPlayed, downgraded;
    private int ticks;
    private long generation;
    private final Runnable tick = new Runnable() {
        @Override public void run() {
            if (player == null) return;
            publish();
            if (++ticks % 5 == 0 && player.isPlaying()) persist();
            main.postDelayed(this, 1000);
        }
    };

    @Override public void onCreate() {
        super.onCreate();
        store = new PlaybackStore(this);
        try { preferences = store.read("preferences"); }
        catch (Exception failure) { error = "无法读取播放偏好，现有数据已保留"; }
        DefaultMediaSourceFactory media = new DefaultMediaSourceFactory(() -> {
            PlaybackNetwork current = network;
            if (current == null) throw new IllegalStateException("Playback context is not ready");
            return current.createSource();
        }).setLoadErrorHandlingPolicy(new DefaultLoadErrorHandlingPolicy(3));
        player = new ExoPlayer.Builder(this).setMediaSourceFactory(media)
                .setLoadControl(new DefaultLoadControl.Builder()
                        .setBufferDurationsMs(60000, 180000, 3000, 12000)
                        .setTargetBufferBytes(24 * 1024 * 1024)
                        .setPrioritizeTimeOverSizeThresholds(false).build())
                .setAudioAttributes(new AudioAttributes.Builder().setUsage(C.USAGE_MEDIA)
                        .setContentType(C.AUDIO_CONTENT_TYPE_MUSIC).build(), true)
                .setHandleAudioBecomingNoisy(true).setWakeMode(C.WAKE_MODE_NETWORK).build();
        player.addListener(new Player.Listener() {
            @Override public void onEvents(Player value, Player.Events events) {
                if (!applying) { persist(); publish(); }
            }
            @Override public void onMediaItemTransition(MediaItem item, int reason) {
                ++generation;
                hasPlayed = false;
                downgraded = false;
                if (network != null) network.beginTrack();
            }
            @Override public void onIsPlayingChanged(boolean playing) {
                if (playing) { hasPlayed = true; error = ""; }
            }
            @Override public void onPlaybackStateChanged(int state) {
                if (state != Player.STATE_BUFFERING || !hasPlayed || network == null) return;
                network.noteRebuffer();
                final long expected = generation;
                main.postDelayed(() -> {
                    if (player == null || expected != generation || downgraded || !quality().equals("auto")
                            || player.getPlaybackState() != Player.STATE_BUFFERING || !player.getPlayWhenReady()) return;
                    downgraded = true;
                    long position = player.getCurrentPosition();
                    network.downgrade();
                    // Renditions have different byte offsets. Reopen by time, never reuse a byte range.
                    player.stop();
                    player.seekTo(position);
                    player.prepare();
                    player.play();
                }, 8000);
            }
            @Override public void onPlayerError(PlaybackException failure) {
                error = "播放中断，请检查网络、服务器配对或转码配置后重试";
                persist();
                publish();
            }
        });
        MediaSession.Builder builder = new MediaSession.Builder(this, player).setCallback(new Commands());
        Intent launch = getPackageManager().getLaunchIntentForPackage(getPackageName());
        if (launch != null) builder.setSessionActivity(PendingIntent.getActivity(this, 0, launch,
                PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT));
        session = builder.build();
        main.post(tick);
    }
    @Override public MediaSession onGetSession(MediaSession.ControllerInfo controller) { return session; }
    @Override public void onDestroy() {
        main.removeCallbacksAndMessages(null);
        persist();
        if (session != null) session.release();
        if (player != null) player.release();
        if (network != null) network.close();
        player = null;
        if (store != null) store.close();
        PlaybackBridge.publish("{\"ready\":false,\"error\":\"播放服务已停止\"}");
        super.onDestroy();
    }
    private final class Commands implements MediaSession.Callback {
        @Override public MediaSession.ConnectionResult onConnect(MediaSession mediaSession, MediaSession.ControllerInfo controller) {
            boolean own = controller.getUid() == Process.myUid();
            if (!own && !controller.isTrusted()) return MediaSession.ConnectionResult.reject();
            SessionCommands commands = own
                    ? new SessionCommands.Builder().add(new SessionCommand(PlaybackBridge.COMMAND, Bundle.EMPTY)).build()
                    : SessionCommands.EMPTY;
            Player.Commands transport = MediaSession.ConnectionResult.DEFAULT_PLAYER_COMMANDS.buildUpon()
                    .remove(Player.COMMAND_CHANGE_MEDIA_ITEMS).remove(Player.COMMAND_SET_MEDIA_ITEM).build();
            return new MediaSession.ConnectionResult.AcceptedResultBuilder(mediaSession)
                    .setAvailableSessionCommands(commands).setAvailablePlayerCommands(transport).build();
        }
        @Override public ListenableFuture<SessionResult> onCustomCommand(MediaSession mediaSession,
                MediaSession.ControllerInfo controller, SessionCommand command, Bundle arguments) {
            if (controller.getUid() != Process.myUid() || !PlaybackBridge.COMMAND.equals(command.customAction))
                return Futures.immediateFuture(new SessionResult(SessionResult.RESULT_ERROR_PERMISSION_DENIED));
            try {
                String raw = arguments.getString("json", "");
                if (raw.length() > 512 * 1024) throw new IllegalArgumentException();
                execute(new JSONObject(raw));
                return Futures.immediateFuture(new SessionResult(SessionResult.RESULT_SUCCESS));
            } catch (Exception failure) {
                error = "播放操作未完成，请检查服务器连接或重试";
                publish();
                return Futures.immediateFuture(new SessionResult(SessionResult.RESULT_ERROR_BAD_VALUE));
            }
        }
    }
    private void execute(JSONObject command) throws Exception {
        String action = command.getString("action");
        if (action.equals("context")) { configure(command); return; }
        if (scope.isEmpty() || !scope.equals(command.optString("scope"))) throw new IllegalArgumentException();
        error = "";
        switch (action) {
        case "replace": {
            List<MediaItem> items = parseItems(command.getJSONArray("items"));
            if (items.isEmpty()) throw new IllegalArgumentException();
            int index = command.optInt("index", 0);
            if (index < 0 || index >= items.size()) throw new IllegalArgumentException();
            player.setMediaItems(items, index, 0);
            player.prepare();
            player.play();
            break;
        }
        case "append": {
            List<MediaItem> items = parseItems(command.getJSONArray("items"));
            if (items.isEmpty() || player.getMediaItemCount() + items.size() > MAX_QUEUE) throw new IllegalArgumentException();
            player.addMediaItems(items);
            break;
        }
        case "toggle":
            if (player.getPlayWhenReady() && player.getPlaybackState() != Player.STATE_ENDED && player.getPlayerError() == null) player.pause();
            else if (player.getMediaItemCount() > 0) {
                if (player.getPlaybackState() == Player.STATE_ENDED) player.seekToDefaultPosition();
                player.prepare(); player.play();
            }
            break;
        case "pause": player.pause(); break;
        case "next": player.seekToNextMediaItem(); break;
        case "previous": player.seekToPreviousMediaItem(); break;
        case "seek": {
            long duration = player.getDuration();
            if (duration > 0) player.seekTo(Math.max(0, Math.min(duration, command.getLong("position"))));
            break;
        }
        case "select": {
            int index = checkedIndex(command);
            player.seekToDefaultPosition(index); player.prepare(); player.play(); break;
        }
        case "remove": player.removeMediaItem(checkedIndex(command)); break;
        case "clear": player.stop(); player.clearMediaItems(); break;
        case "volume": player.setVolume(Math.max(0, Math.min(100, command.getInt("volume"))) / 100f); break;
        case "mode": {
            String mode = command.getString("mode");
            if (!mode.equals("sequence") && !mode.equals("repeat") && !mode.equals("shuffle")) throw new IllegalArgumentException();
            player.setShuffleModeEnabled(mode.equals("shuffle"));
            player.setRepeatMode(mode.equals("repeat") ? Player.REPEAT_MODE_ONE : Player.REPEAT_MODE_ALL);
            break;
        }
        case "preferences": {
            JSONObject value = command.getJSONObject("preferences");
            String quality = value.optString("quality", "auto");
            if (!quality.equals("auto") && !quality.equals("data-saver") && !quality.equals("original")) throw new IllegalArgumentException();
            preferences = new JSONObject().put("rememberVolume", value.optBoolean("rememberVolume", true))
                    .put("startupVolume", Math.max(0, Math.min(100, value.optInt("startupVolume", 20))))
                    .put("restoreQueue", value.optBoolean("restoreQueue", true))
                    .put("restorePosition", value.optBoolean("restorePosition", true)).put("quality", quality);
            store.write("preferences", preferences);
            if (network != null) network.setQuality(quality);
            // Each active media period retains its rendition across byte-range seeks.
            break;
        }
        default: throw new IllegalArgumentException();
        }
        persist();
        publish();
    }
    private int checkedIndex(JSONObject command) throws Exception {
        int index = command.getInt("index");
        if (index < 0 || index >= player.getMediaItemCount()) throw new IllegalArgumentException();
        // Ignore a stale row action after a notification/controller changes the queue.
        if (!player.getMediaItemAt(index).mediaId.equals(command.getString("id"))) throw new IllegalArgumentException();
        return index;
    }
    private void configure(JSONObject command) throws Exception {
        String next = command.optString("scope");
        String server = command.optString("serverId");
        if (next.equals(scope) && server.equals(serverId)) { publish(); return; }
        if (!next.isEmpty() && (!next.matches("[0-9a-f]{64}") || server.isEmpty())) throw new IllegalArgumentException();
        PlaybackNetwork replacement = next.isEmpty() ? null : new PlaybackNetwork(this, command.getString("dataRoot"), server, next);
        persist();
        applying = true;
        try {
            ++generation;
            player.pause(); player.stop(); player.clearMediaItems();
            if (network != null) network.close();
            scope = next; serverId = server; network = replacement;
            error = "";
            if (network != null) network.setQuality(quality());
            player.setVolume(preferences.optInt("startupVolume", 20) / 100f);
            player.setRepeatMode(Player.REPEAT_MODE_ALL);
            player.setShuffleModeEnabled(false);
            if (!scope.isEmpty()) {
                JSONObject saved = store.read("session/" + scope);
                if (serverId.equals(saved.optString("serverId"))) {
                    if (preferences.optBoolean("rememberVolume", true)) player.setVolume((float) Math.max(0, Math.min(1, saved.optDouble("volume", 0.2))));
                    if (preferences.optBoolean("restoreQueue", true) && saved.optJSONArray("items") != null) {
                        List<MediaItem> items = parseItems(saved.getJSONArray("items"));
                        if (!items.isEmpty()) {
                            int index = Math.max(0, Math.min(items.size() - 1, saved.optInt("index", 0)));
                            long position = preferences.optBoolean("restorePosition", true) ? Math.max(0, saved.optLong("position", 0)) : 0;
                            player.setMediaItems(items, index, position);
                        }
                    }
                    player.setShuffleModeEnabled(saved.optBoolean("shuffle", false));
                    player.setRepeatMode(saved.optInt("repeat", Player.REPEAT_MODE_ALL) == Player.REPEAT_MODE_ONE ? Player.REPEAT_MODE_ONE : Player.REPEAT_MODE_ALL);
                }
            }
            // Restoration is always paused. No network work or surprise audio on app startup.
        } finally { applying = false; publish(); }
    }
    private List<MediaItem> parseItems(JSONArray rows) throws Exception {
        if (rows.length() > MAX_QUEUE) throw new IllegalArgumentException();
        List<MediaItem> items = new ArrayList<>();
        for (int index = 0; index < rows.length(); ++index) {
            JSONObject value = rows.getJSONObject(index);
            String id = value.getString("id"), remote = value.getString("remoteId");
            if (id.isEmpty() || id.length() > 256 || remote.isEmpty() || remote.length() > 256) throw new IllegalArgumentException();
            Bundle extras = new Bundle();
            extras.putString("remoteId", remote);
            extras.putLong("duration", Math.max(0, value.optLong("duration", 0)));
            MediaMetadata metadata = new MediaMetadata.Builder().setTitle(value.optString("title", ""))
                    .setArtist(value.optString("artist", "")).setAlbumTitle(value.optString("album", "")).setExtras(extras).build();
            items.add(new MediaItem.Builder().setMediaId(id).setUri(new Uri.Builder().scheme("qtmusic").authority("audio")
                    .appendPath(remote).appendQueryParameter("scope", scope).build()).setMediaMetadata(metadata).build());
        }
        return items;
    }
    private JSONArray queue(boolean forStorage) throws Exception {
        JSONArray rows = new JSONArray();
        for (int index = 0; index < player.getMediaItemCount(); ++index) {
            MediaItem item = player.getMediaItemAt(index);
            Bundle extras = item.mediaMetadata.extras == null ? Bundle.EMPTY : item.mediaMetadata.extras;
            JSONObject row = new JSONObject().put("id", item.mediaId).put("title", item.mediaMetadata.title == null ? "" : item.mediaMetadata.title.toString())
                    .put("artist", item.mediaMetadata.artist == null ? "" : item.mediaMetadata.artist.toString())
                    .put("album", item.mediaMetadata.albumTitle == null ? "" : item.mediaMetadata.albumTitle.toString())
                    .put("duration", extras.getLong("duration", 0));
            if (forStorage) row.put("remoteId", extras.getString("remoteId", ""));
            rows.put(row);
        }
        return rows;
    }
    private String quality() { return preferences.optString("quality", "auto"); }
    private void persist() {
        if (applying || scope.isEmpty() || player == null || store == null) return;
        try {
            store.write("session/" + scope, new JSONObject().put("serverId", serverId)
                    .put("items", preferences.optBoolean("restoreQueue", true) ? queue(true) : new JSONArray())
                    .put("index", player.getCurrentMediaItemIndex()).put("position", player.getCurrentPosition())
                    .put("volume", player.getVolume()).put("repeat", player.getRepeatMode()).put("shuffle", player.getShuffleModeEnabled()));
        } catch (Exception failure) { error = "播放状态未能保存，请检查应用存储空间"; }
    }
    private void publish() {
        if (player == null) return;
        try {
            JSONArray rows = queue(false);
            int index = player.getCurrentMediaItemIndex();
            JSONObject current = index >= 0 && index < rows.length() ? rows.getJSONObject(index) : new JSONObject();
            long duration = player.getDuration() == C.TIME_UNSET ? current.optLong("duration", 0) : player.getDuration();
            JSONObject output = new JSONObject().put("scope", scope).put("ready", !scope.isEmpty()).put("queue", rows)
                    .put("current", current).put("index", index).put("playing", player.isPlaying())
                    .put("wantsPlay", player.getPlayWhenReady()).put("buffering", player.getPlaybackState() == Player.STATE_BUFFERING)
                    .put("ended", player.getPlaybackState() == Player.STATE_ENDED).put("position", player.getCurrentPosition())
                    .put("duration", Math.max(0, duration)).put("buffered", player.getBufferedPosition())
                    .put("volume", Math.round(player.getVolume() * 100)).put("quality", quality()).put("emergency", downgraded)
                    .put("mode", player.getShuffleModeEnabled() ? "shuffle" : player.getRepeatMode() == Player.REPEAT_MODE_ONE ? "repeat" : "sequence")
                    .put("preferences", new JSONObject().put("rememberVolume", preferences.optBoolean("rememberVolume", true))
                        .put("startupVolume", preferences.optInt("startupVolume", 20)).put("restoreQueue", preferences.optBoolean("restoreQueue", true))
                        .put("restorePosition", preferences.optBoolean("restorePosition", true)).put("quality", quality()))
                    .put("error", error);
            PlaybackBridge.publish(output.toString());
        } catch (Exception failure) { PlaybackBridge.publish("{\"ready\":false,\"error\":\"无法读取播放状态\"}"); }
    }
}
