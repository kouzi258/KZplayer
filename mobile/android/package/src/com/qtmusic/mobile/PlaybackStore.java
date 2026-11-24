package com.qtmusic.mobile;

import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.sqlite.SQLiteDatabase;
import android.database.sqlite.SQLiteOpenHelper;
import org.json.JSONObject;

/** Owned exclusively by PlaybackService. UI/native C++ never writes this database. */
final class PlaybackStore extends SQLiteOpenHelper {
    PlaybackStore(Context context) { super(context, "mobile-playback.db", null, 1); }
    @Override public void onCreate(SQLiteDatabase db) {
        db.execSQL("CREATE TABLE playback_state (state_key TEXT PRIMARY KEY, value TEXT NOT NULL)");
    }
    @Override public void onUpgrade(SQLiteDatabase db, int oldVersion, int newVersion) {
        throw new IllegalStateException("Playback database migration required");
    }
    JSONObject read(String key) throws Exception {
        try (Cursor rows = getReadableDatabase().query("playback_state", new String[]{"value"},
                "state_key=?", new String[]{key}, null, null, null)) {
            return rows.moveToFirst() ? new JSONObject(rows.getString(0)) : new JSONObject();
        }
    }
    void write(String key, JSONObject value) {
        ContentValues row = new ContentValues();
        row.put("state_key", key);
        row.put("value", value.toString());
        if (getWritableDatabase().insertWithOnConflict("playback_state", null, row,
                SQLiteDatabase.CONFLICT_REPLACE) < 0) throw new IllegalStateException("Playback save failed");
    }
}
