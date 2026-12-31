package com.qtmusic.link;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.database.DatabaseUtils;
import android.database.sqlite.SQLiteConstraintException;
import android.database.sqlite.SQLiteDatabase;
import android.database.sqlite.SQLiteException;
import android.database.sqlite.SQLiteOpenHelper;
import android.database.sqlite.SQLiteStatement;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.provider.OpenableColumns;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.UUID;
import java.util.concurrent.CopyOnWriteArraySet;
import java.util.concurrent.Executor;
import java.util.concurrent.ExecutorService;
import java.util.function.Consumer;

/** Append-only local catalog shared by the picker and the transfer service. I/O is worker-only. */
final class LocalTracks extends SQLiteOpenHelper {
    static final String KEY = "tracks";
    private static final String BY_URI = "SELECT EXISTS(SELECT 1 FROM tracks WHERE uri=?)";
    private static LocalTracks shared;
    private final SharedPreferences legacy;
    private final Set<Runnable> observers = new CopyOnWriteArraySet<>();
    private final Handler main = new Handler(Looper.getMainLooper());
    // Main-thread state, shared across Activity recreation. A picker may acquire a
    // persistent permission well before it commits the corresponding track.
    private final List<Runnable> deferredGrantChecks = new ArrayList<>();
    private int activePickers;
    private long pickerGeneration;

    static synchronized LocalTracks get(Context context) {
        if (shared == null) {
            Context app = context.getApplicationContext();
            shared = new LocalTracks(app, "phone-tracks.db", app.getSharedPreferences("MainActivity", 0));
        }
        return shared;
    }

    LocalTracks(Context context, String name, SharedPreferences legacy) {
        super(context.getApplicationContext(), name, null, 1);
        this.legacy = legacy;
        setWriteAheadLoggingEnabled(true);
    }

    @Override public void onCreate(SQLiteDatabase db) {
        db.execSQL("CREATE TABLE tracks(seq INTEGER PRIMARY KEY, id TEXT NOT NULL UNIQUE," +
                " uri TEXT NOT NULL UNIQUE, metadata TEXT NOT NULL)");
        // SQLiteOpenHelper creates the schema and imports the old list in one transaction.
        // Never clear the original preference or replace a broken library with an empty one.
        try {
            JSONArray rows = new JSONArray(legacy.getString(KEY, "[]"));
            try (SQLiteStatement insert = insertStatement(db)) {
                for (int i = 0; i < rows.length(); ++i) insert(db, insert, rows.getJSONObject(i));
            }
        } catch (JSONException | ClassCastException error) {
            throw new SQLiteException("Cannot migrate the local music library", error);
        }
    }

    @Override public void onUpgrade(SQLiteDatabase db, int from, int to) {
        throw new SQLiteException("Unsupported local music library version");
    }

    void observe(Runnable callback) { observers.add(callback); }
    void stopObserving(Runnable callback) { observers.remove(callback); }

    static final class Delta {
        final JSONArray rows = new JSONArray();
        long through;

        // Playback may still own the previous queue. Keep that snapshot unchanged.
        JSONArray appendTo(JSONArray before) {
            if (before.length() == 0) return rows;
            if (rows.length() == 0) return before;
            JSONArray all = new JSONArray();
            for (int i = 0; i < before.length(); ++i) all.put(before.opt(i));
            for (int i = 0; i < rows.length(); ++i) all.put(rows.opt(i));
            return all;
        }
    }

    Delta after(long seq) throws JSONException {
        Delta delta = new Delta();
        delta.through = seq;
        try (Cursor c = getReadableDatabase().rawQuery(
                "SELECT seq, metadata FROM tracks WHERE seq>? ORDER BY seq",
                new String[]{Long.toString(seq)})) {
            while (c.moveToNext()) {
                delta.rows.put(new JSONObject(c.getString(1)));
                delta.through = c.getLong(0);
            }
        }
        return delta;
    }

    boolean contains(Uri uri) {
        return DatabaseUtils.longForQuery(getReadableDatabase(), BY_URI, new String[]{uri.toString()}) != 0;
    }

    void runPicker(Executor worker, Runnable work) {
        ++activePickers;
        ++pickerGeneration;
        worker.execute(() -> {
            try {
                work.run();
            } finally {
                main.post(() -> {
                    if (--activePickers != 0) return;
                    for (Runnable check : deferredGrantChecks) check.run();
                    deferredGrantChecks.clear();
                });
            }
        });
    }

    void checkGrant(Uri uri, ExecutorService worker, Consumer<Boolean> callback) {
        if (worker.isShutdown()) return;
        if (activePickers != 0) {
            deferredGrantChecks.add(() -> checkGrant(uri, worker, callback));
            return;
        }
        long generation = pickerGeneration;
        worker.execute(() -> {
            final boolean retained;
            try {
                retained = contains(uri);
            } catch (SQLiteException unavailable) {
                return; // Preserve grants if the old catalog could not be migrated.
            }
            main.post(() -> {
                if (worker.isShutdown()) return;
                // Never release based on a lookup predating a new picker.
                if (!retained && generation != pickerGeneration) checkGrant(uri, worker, callback);
                else callback.accept(retained);
            });
        });
    }

    static final class Result {
        int added;
        int failed;
    }

    interface TitleReader {
        String read(Uri uri);
    }

    static String readTitle(ContentResolver resolver, Uri uri) {
        String title = "";
        try (Cursor c = resolver.query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst() && !c.isNull(0)) {
                title = c.getString(0).replaceFirst("\\.[^.]+$", "").trim();
            }
        }
        resolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        return title.isEmpty() ? "本地音乐" : title;
    }

    Result importFiles(List<Uri> files, TitleReader reader) throws JSONException {
        Result result = new Result();
        Set<Uri> seen = new HashSet<>();
        List<JSONObject> additions = new ArrayList<>();
        // Binder calls can stall for cloud documents. Do not hold a write transaction here.
        try (SQLiteStatement known = getReadableDatabase().compileStatement(BY_URI)) {
            for (Uri uri : files) {
                if (uri == null || !"content".equals(uri.getScheme())) {
                    ++result.failed;
                    continue;
                }
                if (!seen.add(uri)) continue;
                known.bindString(1, uri.toString());
                if (known.simpleQueryForLong() != 0) continue;
                try {
                    additions.add(new JSONObject().put("uri", uri.toString())
                            .put("title", reader.read(uri)).put("artist", "手机本地"));
                } catch (RuntimeException deniedOrMissing) {
                    ++result.failed;
                }
            }
        }
        result.added = append(additions);
        return result;
    }

    static JSONObject download(String jobId, Uri uri, String title, String artist) throws JSONException {
        return new JSONObject().put("id", "saved-" + jobId).put("uri", uri.toString())
                .put("title", title).put("artist", artist);
    }

    private static SQLiteStatement insertStatement(SQLiteDatabase db) {
        return db.compileStatement("INSERT OR IGNORE INTO tracks(id,uri,metadata) VALUES (?,?,?)");
    }

    private static boolean insert(SQLiteDatabase db, SQLiteStatement stmt, JSONObject row) throws JSONException {
        String uri = row.getString("uri");
        if (!uri.startsWith("content://")) throw new JSONException("Invalid local track location");
        if (row.optString("id").isEmpty()) row.put("id", "local-" + UUID.randomUUID());
        stmt.bindString(1, row.getString("id"));
        stmt.bindString(2, uri);
        stmt.bindString(3, row.toString());
        if (stmt.executeInsert() != -1) return true;
        // Replaying a published URI is safe. Never acknowledge an ID collision at another URI.
        if (DatabaseUtils.longForQuery(db, BY_URI, new String[]{uri}) == 0)
            throw new SQLiteConstraintException("Local track ID already in use");
        return false;
    }

    int append(List<JSONObject> songs) throws JSONException {
        if (songs.isEmpty()) return 0;
        SQLiteDatabase db = getWritableDatabase();
        int added = 0;
        db.beginTransactionNonExclusive();
        try (SQLiteStatement stmt = insertStatement(db)) {
            for (JSONObject row : songs) if (insert(db, stmt, row)) ++added;
            db.setTransactionSuccessful();
        } finally {
            db.endTransaction();
        }
        if (added > 0) for (Runnable observer : observers) observer.run();
        return added;
    }
}
