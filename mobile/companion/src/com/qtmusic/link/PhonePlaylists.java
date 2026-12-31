package com.qtmusic.link;

import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.sqlite.SQLiteDatabase;
import android.database.sqlite.SQLiteOpenHelper;
import java.text.Normalizer;
import java.util.Locale;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** Phone-owned playlists, independent of the latest search page and active session. */
final class PhonePlaylists extends SQLiteOpenHelper {
    private static final String SELECT = "SELECT p.id,p.name,count(t.id) FROM playlists p " +
        "LEFT JOIN items t ON t.list_id=p.id GROUP BY p.id ORDER BY p.id DESC";
    private static final String[] META = {"title","artist","album","quality","size","etag","hash"};

    PhonePlaylists(Context context) {
        super(context.getApplicationContext(),"phone-playlists.db",null,1);
    }
    @Override public void onConfigure(SQLiteDatabase db) { db.setForeignKeyConstraintsEnabled(true); }
    @Override public void onCreate(SQLiteDatabase db) {
        db.execSQL("CREATE TABLE playlists(id INTEGER PRIMARY KEY AUTOINCREMENT," +
            " name TEXT NOT NULL, normalized TEXT NOT NULL UNIQUE)");
        db.execSQL("CREATE TABLE items(id INTEGER PRIMARY KEY AUTOINCREMENT," +
            " list_id INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE," +
            " source TEXT NOT NULL, origin TEXT NOT NULL, track TEXT NOT NULL, metadata TEXT NOT NULL," +
            " UNIQUE(list_id,source,origin,track))");
    }
    @Override public void onUpgrade(SQLiteDatabase db,int oldVersion,int newVersion) {
        throw new IllegalStateException("Unsupported playlist schema");
    }
    private static ContentValues nameValues(String raw) {
        String name=Normalizer.normalize(raw,Normalizer.Form.NFC).replaceAll("[\\s\\p{Z}]+"," ").trim();
        if(name.isEmpty() || name.codePointCount(0,name.length())>40)
            throw new IllegalArgumentException("歌单名请输入 1 到 40 个字");
        ContentValues v=new ContentValues();
        v.put("name",name);
        v.put("normalized",name.toLowerCase(Locale.ROOT));
        return v;
    }
    // All input rows come from the actual catalogs, never from a WebView URL.
    // No server or desktop session object, password or token is ever serialized.
    static JSONObject entry(String source,String origin,JSONObject t)throws JSONException {
        if(t==null || t.optString("id").isEmpty() || origin==null || origin.isEmpty())
            throw new IllegalArgumentException("歌曲已变化，请刷新曲库后再添加");
        JSONObject copy=new JSONObject().put("source",source).put("origin",origin).put("id",t.getString("id"));
        for(String key:META) if(t.has(key))copy.put(key,t.get(key));
        if("phone".equals(source)){
            String uri=t.getString("uri");
            if(!uri.startsWith("content://"))throw new IllegalArgumentException("请重新导入这首歌");
            copy.put("uri",uri);
        }else if(!"pc".equals(source)&&!"server".equals(source)){
            throw new IllegalArgumentException("无法识别歌曲来源");
        }
        return copy;
    }
    JSONArray lists()throws JSONException {
        JSONArray result=new JSONArray();
        try(Cursor cursor=getReadableDatabase().rawQuery(SELECT,null)){
            while(cursor.moveToNext())result.put(new JSONObject().put("id",cursor.getLong(0))
                .put("name",cursor.getString(1)).put("count",cursor.getInt(2)));
        }
        return result;
    }
    JSONArray songs(long list)throws JSONException {
        JSONArray result=new JSONArray();
        try(Cursor c=getReadableDatabase().query("items",new String[]{"id","metadata"},
                "list_id=?",new String[]{Long.toString(list)},null,null,"id")){
            while(c.moveToNext())result.put(new JSONObject(c.getString(1)).put("entry",c.getLong(0)));
        }
        return result;
    }
    private static void require(boolean ok) {
        if(!ok)throw new IllegalArgumentException("歌单或歌曲已被移除");
    }
    // Create-and-add and multi-select additions are single transactions.
    JSONObject edit(String op,JSONObject input,JSONArray additions)throws JSONException {
        SQLiteDatabase db=getWritableDatabase();
        long id=input.optLong("id",-1);
        db.beginTransaction();
        try {
            if(op.equals("create")){
                id=db.insertOrThrow("playlists",null,nameValues(input.getString("name")));
            }else{
                try(Cursor c=db.rawQuery("SELECT 1 FROM playlists WHERE id=?",new String[]{Long.toString(id)})){
                    require(c.moveToFirst());
                }
            }
            String[] key={Long.toString(id)};
            int added=0;
            switch(op){
                case "create": case "add":
                    for(int i=0;i<additions.length();i++){
                        JSONObject item=additions.getJSONObject(i);
                        ContentValues row=new ContentValues();
                        row.put("list_id",id);
                        row.put("source",item.getString("source"));
                        row.put("origin",item.getString("origin"));
                        row.put("track",item.getString("id"));
                        row.put("metadata",item.toString());
                        if(db.insertWithOnConflict("items",null,row,SQLiteDatabase.CONFLICT_IGNORE)!=-1)added++;
                    }
                    break;
                case "rename":
                    require(db.update("playlists",nameValues(input.getString("name")),"id=?",key)==1);
                    break;
                case "delete":
                    require(db.delete("playlists","id=?",key)==1);
                    break;
                case "remove":
                    require(db.delete("items","list_id=? AND id=?",
                        new String[]{key[0],Long.toString(input.getLong("entry"))})==1);
                    break;
                default: throw new IllegalArgumentException("不支持的歌单操作");
            }
            db.setTransactionSuccessful();
            return new JSONObject().put("id",id).put("action",op).put("added",added)
                .put("requested",additions.length());
        }finally{db.endTransaction();}
    }
}
