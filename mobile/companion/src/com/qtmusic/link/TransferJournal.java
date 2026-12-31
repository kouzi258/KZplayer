package com.qtmusic.link;

import android.content.*;
import android.util.Log;
import com.qtmusic.link.ExchangeService.Job;
import java.io.*;
import java.util.*;
import org.json.*;

/** Private, non-backed-up task metadata. No session tokens or account credentials. */
final class TransferJournal {
    private static final String INDEX_RETRY = "音频已保存，下次启动时重试添加到曲库";
    private final SharedPreferences rows;
    private final File directory;
    private long next;

    TransferJournal(Context context){
        rows=context.getSharedPreferences("transfer-tasks-v1",Context.MODE_PRIVATE);
        directory=new File(context.getNoBackupFilesDir(),"music-parts");
        directory.mkdirs();
    }

    private File partial(Job job){return new File(directory,job.id+".part");}

    void restore(List<Job> jobs){
        HashSet<String> live=new HashSet<>();
        for(Map.Entry<String,?> entry:rows.getAll().entrySet()){
            try{
                Job j=new Job(new JSONObject((String)entry.getValue()));
                if(!entry.getKey().equals(j.id))throw new JSONException("id mismatch");
                next=Math.max(next,j.order);
                if(!j.upload()&&!j.finished()){
                    j.partial=partial(j);
                    live.add(j.partial.getName());
                    long size=j.partial.length();
                    // Never use bytes from an interrupted write beyond a confirmed block.
                    int block=j.desktop?384*1024:1048576;
                    j.offset=size==j.total?size:size<j.total?size/block*block:0;
                }
                jobs.add(j);
            }catch(Exception e){
                Log.w("QtMusic","Skipped damaged task record");
            }
        }
        jobs.sort(Comparator.comparingLong(j->j.order));
        File[] leftovers=directory.listFiles((d,n)->n.endsWith(".part")&&!live.contains(n));
        if(leftovers!=null)for(File f:leftovers)f.delete();
    }
    void add(Job j){
        j.order=++next;
        if(!j.upload())j.partial=partial(j);
        save(j);
    }
    void save(Job j){write(j,false);}
    // One journal update per committed catalog batch. A crash before apply() is
    // harmless: restore replays the same URI through the unique catalog index.
    synchronized void indexed(List<Job> batch, boolean saved) {
        SharedPreferences.Editor edit = rows.edit();
        for (Job job : batch) {
            if (job.removed) continue;
            if (saved) {
                job.publishing = null;
                if (INDEX_RETRY.equals(job.detail))
                    job.detail = job.output == null ? "已保存至 Music/QtMusic" : "已保存至所选位置";
            } else job.detail = INDEX_RETRY;
            try {
                edit.putString(job.id, job.record().toString());
            } catch (JSONException e) {
                throw new IllegalStateException(e);
            }
        }
        edit.apply();
    }
    void barrier(Job j)throws IOException{
        if(!write(j,true))throw new IOException("Cannot checkpoint transfer");
    }
    // UI events use apply. Only the file worker waits for durable metadata before I/O.
    private synchronized boolean write(Job j,boolean sync){
        if(j.removed)return true;
        try{
            SharedPreferences.Editor edit=rows.edit().putString(j.id,j.record().toString());
            if(sync)return edit.commit();
            edit.apply();return true;
        }catch(JSONException e){throw new IllegalStateException(e);}
    }
    synchronized void remove(Job j){
        j.removed=true;
        rows.edit().remove(j.id).apply();
    }
}
