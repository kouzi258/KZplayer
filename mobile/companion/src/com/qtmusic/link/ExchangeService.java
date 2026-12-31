package com.qtmusic.link;

import android.app.*;
import android.content.*;
import android.database.Cursor;
import android.net.Uri;
import android.os.*;
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import android.webkit.MimeTypeMap;
import java.io.*;
import java.security.MessageDigest;
import java.util.*;
import java.util.concurrent.*;
import org.json.*;

/** One bounded file pipeline, independent of the transport and playback threads. */
public final class ExchangeService extends Service {
    final class Connection extends Binder { ExchangeService get(){ return ExchangeService.this; } }
    private final Connection binder=new Connection();
    private final ExecutorService files=Executors.newSingleThreadExecutor();
    private final Handler ui=new Handler(Looper.getMainLooper());
    private final ArrayList<Job> jobs=new ArrayList<>();
    private boolean foreground;
    Runnable changed;
    private TransferJournal journal;
    private DownloadIndex downloads;
    static final class Job {
        final String id, target, owner;
        final boolean desktop;
        final JSONObject song;
        final Uri input,output;
        volatile Link pc;
        volatile MusicServer cloud;
        volatile String name,state="queued",detail="",version="",transfer;
        volatile long offset,total,order;
        volatile boolean writing,removed,grant;
        volatile int attempt;
        volatile Uri publishing;
        File partial;
        Job(Link pc,MusicServer cloud,JSONObject song,Uri input,Uri output) {
            id=transfer=UUID.randomUUID().toString();
            this.pc=pc;this.cloud=cloud;this.song=song;this.input=input;this.output=output;
            desktop=pc!=null;grant=input!=null&&song==null;
            target=desktop?pc.library():cloud.transferTarget();
            owner=upload()&&!desktop?cloud.user():"";
            name=input==null?song.optString("title","音乐"):"正在读取文件";
        }
        Job(JSONObject data)throws JSONException{
            id=UUID.fromString(data.getString("id")).toString();
            transfer=UUID.fromString(data.getString("transfer")).toString();
            target=data.getString("target");owner=data.getString("owner");desktop=data.getBoolean("desktop");
            song=data.optJSONObject("song");
            grant=data.optBoolean("grant",data.has("input")&&!data.has("song"));
            input=content(data,"input");output=content(data,"output");publishing=content(data,"publishing");
            name=data.getString("name");version=data.getString("version");order=data.getLong("order");
            state=data.getString("state");detail=data.getString("detail");
            total=data.getLong("total");offset=data.getLong("offset");
            if(target.isEmpty()||offset<0||total<offset||(!upload()&&song==null)||
               (upload()&&!desktop&&owner.isEmpty()))throw new JSONException("bad task");
            if(active()){state="paused";detail="已保留任务，点继续恢复传输";}
            // A revoked desktop session discards uncommitted bytes on the PC.
            if(desktop&&upload()&&!finished()){
                offset=0;
                if(state.equals("paused"))detail="重新配对后从头发送";
            }
        }
        private static Uri content(JSONObject data,String key)throws JSONException{
            if(!data.has(key))return null;
            Uri value=Uri.parse(data.getString(key));
            if(!"content".equals(value.getScheme()))throw new JSONException("invalid document");
            return value;
        }
        JSONObject record()throws JSONException{
            return new JSONObject().put("id",id).put("transfer",transfer).put("order",order)
                .put("grant",grant).put("target",target).put("owner",owner).put("desktop",desktop)
                .put("input",input==null?null:input.toString()).put("output",output==null?null:output.toString())
                .put("publishing",publishing==null?null:publishing.toString()).put("song",song)
                .put("name",name).put("version",version).put("state",state).put("detail",detail)
                .put("offset",offset).put("total",total);
        }
        boolean upload(){return input!=null;}
        boolean active(){return state.equals("queued")||state.equals("running");}
        boolean finished(){return state.equals("done")||state.equals("canceled");}
        String direction(){return upload()?(desktop?"手机 → 电脑":"手机 → 服务器"):(desktop?"电脑 → 手机":"服务器 → 手机");}
        String blocked(Link link,MusicServer server,boolean receive){
            if(desktop){
                if(link==null||link.closed||!target.equals(link.library()))return "请重新配对原电脑";
                if(upload()&&!receive)return "请重新配对，并在电脑上允许接收音乐";
            }else{
                if(server==null||!server.paired()||!target.equals(server.transferTarget()))return "请连接原服务器";
                if(upload()&&!owner.equals(server.user()))return "请登录原服务器账号";
            }
            return "";
        }
    }
    @Override public IBinder onBind(Intent i){return binder;}
    @Override public void onCreate(){
        super.onCreate();
        getSystemService(NotificationManager.class).createNotificationChannel(
            new NotificationChannel("files","音乐传输",NotificationManager.IMPORTANCE_LOW));
        journal=new TransferJournal(this);
        downloads = new DownloadIndex(LocalTracks.get(this), journal, () -> ui.post(() -> {
            if (!files.isShutdown() && changed != null) changed.run();
        }));
        journal.restore(jobs);
        for(Job job:jobs){
            if (job.publishing != null && !job.state.equals("canceled")) {
                job.writing = true;
                files.execute(() -> {
                    try { recoverPublication(job); }
                    finally {
                        job.writing = false;
                        ui.post(this::update);
                    }
                });
            }
            if(job.finished()&&job.input!=null&&job.song==null)releaseDocument(job);
        }
        File[] old=getCacheDir().listFiles((d,n)->n.startsWith("music-part-"));
        if(old!=null)for(File f:old)f.delete();
    }
    private Notification notification(String title){
        PendingIntent back=PendingIntent.getActivity(this,0,new Intent(this,MainActivity.class),PendingIntent.FLAG_IMMUTABLE|PendingIntent.FLAG_UPDATE_CURRENT);
        return new Notification.Builder(this,"files").setContentTitle("QtMusic · 传输中")
            .setContentText(title).setSmallIcon(android.R.drawable.stat_sys_download).setOnlyAlertOnce(true)
            .setOngoing(true).setContentIntent(back).build();
    }
    @Override public int onStartCommand(Intent i,int flags,int id){
        startForeground(52,notification("正在处理音乐文件"));foreground=true;update();
        return START_NOT_STICKY;
    }
    @Override public void onTimeout(int startId,int type){
        for(Job j:jobs)if(j.active()&&!j.writing){j.state="paused";journal.save(j);}
        update();stopSelf();
    }
    @Override public void onDestroy(){
        for(Job j:jobs)if(j.active()&&!j.writing){j.state="paused";journal.save(j);}
        changed = null;
        files.shutdownNow();
        downloads.close();
        ui.removeCallbacksAndMessages(null);
        super.onDestroy();
    }
    private void update(){
        if(changed!=null)changed.run();
        if(!foreground)return;
        for(Job j:jobs)if(j.active()){
            getSystemService(NotificationManager.class).notify(52,notification(j.direction()+" · "+j.name));
            return;
        }
        stopForeground(STOP_FOREGROUND_REMOVE);foreground=false;stopSelf();
    }
    JSONArray snapshot(Link link,MusicServer server,boolean receive){
        JSONArray a=new JSONArray();
        for(Job j:jobs)try{
            a.put(new JSONObject().put("id",j.id).put("name",j.name).put("direction",j.direction())
                .put("state",j.state).put("detail",j.detail).put("current",j.offset).put("total",j.total)
                .put("writing",j.writing).put("toPC",j.upload()&&j.desktop).put("desktop",j.desktop)
                .put("blocked",j.active()||j.finished()?"":j.blocked(link,server,receive)));
        }catch(Exception ignored){}
        return a;
    }
    boolean add(Job job){
        if(job.target==null||job.target.isEmpty())return false;
        for(Job other:jobs)if(other.target.equals(job.target)&&other.owner.equals(job.owner)&&
            (other.active()||other.state.equals("paused")) && other.upload()==job.upload() &&
            (job.upload()?other.input.equals(job.input):other.song.optString("id").equals(job.song.optString("id"))))
            return false;
        jobs.add(job);journal.add(job);schedule(job,job.pc,job.cloud);return true;
    }
    // Only picker uploads acquire a task-specific persistent document grant.
    private void releaseDocument(Job job) {
        if (job.input == null || job.song != null || !job.grant || files.isShutdown()) return;
        LocalTracks.get(this).checkGrant(job.input, files, retained -> {
            if (!job.grant) return;
            if (!retained) {
                for (Job other : jobs)
                    if (!other.finished() && job.input.equals(other.input)) return;
                try {
                    getContentResolver().releasePersistableUriPermission(job.input, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                } catch (SecurityException ignored) {}
            }
            job.grant = false;
            journal.save(job);
        });
    }
    void control(String id,String action,Link link,MusicServer server,boolean receive){
        if("clear".equals(action)){
            jobs.removeIf(j->{
                // A published file may still need its durable retry record.
                if (!j.finished() || j.writing || j.publishing != null) return false;
                journal.remove(j);return true;
            });
            update();return;
        }
        for(Job j:jobs)if(j.id.equals(id))synchronized(j){
            if(j.writing)return;
            if(action.equals("pause")&&j.active())j.state="paused";
            else if(action.equals("resume")&&(j.state.equals("paused")||j.state.equals("failed"))){
                if(j.blocked(link,server,receive).isEmpty())schedule(j,link,server);
                else update();
                return;
            }else if(action.equals("cancel")&&!j.finished()){
                j.state="canceled"; j.detail="";
                releaseDocument(j);
                final boolean canDiscard=j.blocked(link,server,receive).isEmpty();
                files.execute(()->{
                    if(j.partial!=null)j.partial.delete();
                    if(j.upload()&&canDiscard)try{
                        if(j.desktop){j.pc=link;pc(j,new JSONObject().put("op","discard").put("transfer",j.transfer),null);}
                        else server.discard(j.owner,j.transfer);
                    }catch(Exception ignored){}
                });
            }
            journal.save(j);update();return;
        }
    }
    private void schedule(Job j,Link link,MusicServer server){
        final int attempt=++j.attempt;
        j.state="queued";j.detail="";
        journal.save(j);
        if(!foreground)startForegroundService(new Intent(this,ExchangeService.class));
        update();
        files.execute(()->{
            synchronized(j){
                if(j.attempt!=attempt||!j.state.equals("queued"))return;
                if(j.desktop&&j.upload()&&j.pc!=link)j.offset=0;
                j.pc=j.desktop?link:null;j.cloud=j.desktop?null:server;
                j.state="running";
            }
            ui.post(this::update);
            try{
                check(j);
                if(j.upload())upload(j);else download(j);
                if(j.attempt==attempt)j.state="done";
            }catch(Exception e){
                synchronized(j){
                    if(j.attempt!=attempt||!j.active())return;
                    j.state="failed";
                    j.detail=e instanceof MusicServer.Problem?e.getMessage():
                        e instanceof SecurityException?"文件授权已失效，请取消任务并重新选文件":
                        e instanceof FileNotFoundException?"找不到文件或存储空间不足":
                        "传输中断，请检查连接和剩余空间后继续";
                }
            }finally{
                j.writing=false;journal.save(j);
                ui.post(()->{if(j.state.equals("done"))releaseDocument(j);update();});
            }
        });
    }
    private void beginWrite(Job j)throws IOException{
        synchronized(j){check(j);j.writing=true;}
    }
    private void check(Job j)throws IOException{
        if(!j.state.equals("running")||Thread.currentThread().isInterrupted())throw new InterruptedIOException();
        if((j.pc!=null&&j.pc.closed)||(j.cloud!=null&&j.cloud.closed))
            throw new MusicServer.Problem("本次连接已结束，请重新连接后继续");
    }
    private long last;
    private void progress(){
        long now=SystemClock.elapsedRealtime();
        if(now-last>240){last=now;ui.post(this::update);}
    }
    private static void accepted(JSONObject result)throws Exception{
        String reason=result.optString("error","");
        if(reason.isEmpty())return;
        switch(reason){
        case "receive_disabled":throw new MusicServer.Problem("请在电脑配对时勾选允许手机发送音频");
        case "storage":throw new MusicServer.Problem("电脑未能保存文件，请检查下载目录或磁盘空间");
        case "changed":throw new MusicServer.Problem("电脑端文件已变化，请重新下载");
        case "format":throw new MusicServer.Problem("无法识别音频文件");
        case "missing":throw new MusicServer.Problem("未找到电脑歌曲，请刷新曲库");
        case "too_many":throw new MusicServer.Problem("请先完成或取消已暂停的上传");
        default:throw new MusicServer.Problem("电脑拒绝请求，请更新电脑端并重新配对");
        }
    }
    private JSONObject pc(Job j,JSONObject req,byte[] data)throws Exception{
        return j.pc.exchange(req,data,(result,in)->{
            accepted(result);return result;
        });
    }
    static String safe(String file){
        String n=file.replaceAll("[\\\\/:*?\"<>|\\p{Cntrl}]","_").trim().replaceFirst("^\\.+","").trim();
        if(n.length()>140)n=n.substring(n.length()-140);
        return n.isEmpty()?"QtMusic":n;
    }
    static String filename(JSONObject song){
        String ext=song.optString("quality","").toLowerCase(Locale.ROOT);
        if(!ext.matches("flac|mp3|wav|aac|m4a|ogg|wma|opus|mpga"))ext="mp3";
        String artist=song.optString("artist","");
        return safe((artist.isEmpty()?"":artist+" - ")+song.optString("title","Music")+"."+ext);
    }
    private void upload(Job j)throws Exception{
        String name="";
        long size=-1;
        try(Cursor c=getContentResolver().query(j.input,new String[]{OpenableColumns.DISPLAY_NAME,OpenableColumns.SIZE},null,null,null)){
            if(c!=null&&c.moveToFirst()){name=safe(c.getString(0));if(!c.isNull(1))size=c.getLong(1);}
        }
        if(size<=0||size>200L*1024*1024)throw new MusicServer.Problem("请选择大小明确且不超过 200 MiB 的音频文件");
        if(!name.toLowerCase(Locale.ROOT).matches(".+\\.(mp3|flac|wav|m4a|aac|ogg|wma|opus|mpga)"))
            throw new MusicServer.Problem("此格式暂不支持上传");
        if(j.total>0 && (j.total!=size || !j.name.equals(name)))throw new MusicServer.Problem("原文件已变化，请重新添加");
        j.total=size;j.name=name;progress();
        String digest;
        try(InputStream source=getContentResolver().openInputStream(j.input)){
            if(source==null)throw new FileNotFoundException();
            digest=fingerprint(j,source);
        }
        if(!j.version.isEmpty()&&!digest.equals(j.version))
            throw new MusicServer.Problem("原文件内容已变化，请取消任务并重新添加");
        j.version=digest;
        journal.barrier(j);
        for(int pass=0;pass<2;pass++){
            try{
                sendFile(j,name,size);
                if(j.offset==size)return;
            }catch(MusicServer.Problem e){
                if(e.status!=410||j.desktop||pass!=0)throw e;
                // The original server reservation was explicitly expired.
                j.transfer=UUID.randomUUID().toString();j.offset=0;
                journal.barrier(j);
            }
        }
        throw new MusicServer.Problem("接收端断点已变化，请点重试");
    }
    private String fingerprint(Job j,InputStream in)throws Exception{
        MessageDigest digest=MessageDigest.getInstance("SHA-256");
        byte[] buf=new byte[65536];
        for(int n;(n=in.read(buf))!=-1;){check(j);digest.update(buf,0,n);}
        return MusicServer.hex(digest.digest());
    }
    private void sendFile(Job j,String name,long size)throws Exception{
        try(InputStream in=getContentResolver().openInputStream(j.input)){
            if(in==null)throw new FileNotFoundException();
            DataInputStream data=new DataInputStream(in);
            long cursor=0;
            int serverPart=MusicServer.UPLOAD_UNIT;
            while(j.offset<size){
                check(j);
                if(cursor>j.offset)return;
                while(cursor<j.offset){
                    long n=data.skip(j.offset-cursor);
                    if(n<=0){data.readByte();n=1;}
                    cursor+=n;
                }
                int count=(int)Math.min(size-j.offset,j.desktop?j.pc.partBytes():serverPart);
                byte[] bytes=new byte[count];
                data.readFully(bytes);cursor+=count;
                if(cursor==size)beginWrite(j);else check(j);
                if(j.desktop){
                    JSONObject ack=pc(j,new JSONObject().put("op","put").put("transfer",j.transfer)
                        .put("name",name).put("offset",j.offset).put("total",size).put("length",count),bytes);
                    long next=ack.getLong("offset");
                    if(next<0||next>size||next==j.offset)throw new MusicServer.Problem("电脑返回的进度异常");
                    j.offset=next;
                    if(next==size)j.detail="已存入电脑曲库 · "+ack.getString("saved");
                }else{
                    JSONObject ack=j.cloud.upload(j.owner,j.transfer,name,j.offset,size,bytes);
                    serverPart=ack.getInt("nextPartBytes");
                    j.offset=ack.getLong("received_bytes");
                    if(j.offset==size)j.detail="已提交服务器，等待审核";
                }
                if(j.offset==size){
                    j.state="done";
                    journal.barrier(j);
                }else{
                    j.writing=false;
                    if(!j.desktop)journal.save(j);
                }
                progress();
            }
        }
    }

    private void download(Job j)throws Exception{
        if(j.pc!=null){
            JSONObject info=pc(j,new JSONObject().put("op","stat").put("offset",0).put("id",j.song.getString("id")),null);
            String version=info.getString("version");
            if(!j.version.isEmpty()&&!j.version.equals(version))throw new MusicServer.Problem("原歌曲已变化，请重新添加");
            j.version=version;j.name=safe(info.getString("name"));j.total=info.getLong("size");
        }else{
            j.name=filename(j.song);j.total=j.song.getLong("size");
        }
        if(j.total<=0)throw new MusicServer.Problem("歌曲大小未知，请刷新曲库");
        if(j.partial.length()<j.offset)j.offset=0;
        if(getNoBackupFilesDir().getUsableSpace()<j.total+(j.total-j.offset))
            throw new MusicServer.Problem("手机存储空间不足");
        journal.barrier(j);
        String hash=j.song.optString("hash","");
        MessageDigest digest=hash.isEmpty()?null:MessageDigest.getInstance("SHA-256");
        try(RandomAccessFile file=new RandomAccessFile(j.partial,"rw")){
            file.setLength(j.offset);
            if(digest!=null && j.offset>0){
                byte[] prefix=new byte[65536];
                for(int n;(n=file.read(prefix))!=-1;){
                    check(j);
                    digest.update(prefix,0,n);
                }
            }
            file.seek(j.offset);
            MusicServer.DownloadSink sink=(data,n)->{
                check(j);
                file.write(data,0,n);
                if(digest!=null)digest.update(data,0,n);
                j.offset+=n;
                progress();
            };
            if(j.cloud!=null && j.offset<j.total){
                check(j);
                j.cloud.download(j.song,j.offset,sink);
            }
            // Use a small reusable scratch buffer even when the desktop
            // negotiates large parts. Pause between writes and keep the prefix.
            byte[] buffer=j.pc==null?null:new byte[65536];
            while(j.pc!=null && j.offset<j.total){
                check(j);
                int chunk=j.pc.partBytes();
                JSONObject req=new JSONObject().put("op","audio").put("id",j.song.getString("id"))
                    .put("version",j.version).put("offset",j.offset).put("length",chunk);
                j.pc.exchange(req,null,(result,in)->{
                    accepted(result);
                    int n=result.getInt("length");
                    if(result.getLong("size")!=j.total || n<1 || n>chunk || j.offset+n>j.total ||
                       !j.version.equals(result.optString("version",j.version)))
                        throw new MusicServer.Problem("音频分块异常");
                    while(n>0){
                        int take=Math.min(n,buffer.length);
                        in.readFully(buffer,0,take);
                        sink.write(buffer,take);
                        n-=take;
                    }
                    return null;
                });
            }
        }
        check(j);
        if(j.offset!=j.total)throw new EOFException();
        if(digest!=null && !hash.equalsIgnoreCase(MusicServer.hex(digest.digest()))){
            j.offset=0;j.partial.delete();throw new MusicServer.Problem("文件校验未通过，请重试");
        }
        beginWrite(j);save(j);j.partial.delete();
    }
    private void save(Job j)throws Exception{
        ContentResolver r=getContentResolver();
        Uri destination=j.output;
        boolean store=Build.VERSION.SDK_INT>=29 && destination==null;
        if(store){
            ContentValues values=new ContentValues();
            values.put(MediaStore.Audio.Media.DISPLAY_NAME,j.name);
            values.put(MediaStore.Audio.Media.RELATIVE_PATH,Environment.DIRECTORY_MUSIC+"/QtMusic");
            values.put(MediaStore.Audio.Media.IS_PENDING,1);
            String ext=j.name.substring(j.name.lastIndexOf('.')+1).toLowerCase(Locale.ROOT);
            String mime=MimeTypeMap.getSingleton().getMimeTypeFromExtension(ext);
            values.put(MediaStore.Audio.Media.MIME_TYPE,mime!=null&&mime.startsWith("audio/")?mime:"audio/"+ext);
            destination=r.insert(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI,values);
        }
        if(destination==null)throw new MusicServer.Problem("请选择可以写入的保存位置");
        try{
            if(store){j.publishing=destination;journal.barrier(j);}
            try(InputStream in=new FileInputStream(j.partial);OutputStream out=r.openOutputStream(destination,"wt")){
                if(out==null)throw new FileNotFoundException();
                byte[] buf=new byte[65536];
                for(int n;(n=in.read(buf))!=-1;)out.write(buf,0,n);
            }
            if(store){
                ContentValues values=new ContentValues();values.put(MediaStore.Audio.Media.IS_PENDING,0);
                if(r.update(destination,values,null,null)!=1)throw new IOException();
            }
        }catch(Exception e){if(store){r.delete(destination,null,null);j.publishing=null;}throw e;}
        j.detail=store?"已保存至 Music/QtMusic":"已保存至所选位置";
        j.publishing=destination;
        j.state="done";
        journal.barrier(j);
        downloads.add(j);
    }
    private void recoverPublication(Job j){
        // A crash after clearing IS_PENDING must not create a second public copy.
        if(j.output==null&&Build.VERSION.SDK_INT>=29){
            ContentResolver resolver=getContentResolver();
            try(Cursor c=resolver.query(j.publishing,new String[]{MediaStore.Audio.Media.IS_PENDING},null,null,null)){
                if (c == null) return;
                boolean found = c.moveToFirst();
                if (!found || c.getInt(0) != 0) {
                    if (found) resolver.delete(j.publishing, null, null);
                    j.publishing=null;journal.save(j);return;
                }
            }catch(Exception ignored){return;}
            j.state="done";j.offset=j.total;j.detail="已保存至 Music/QtMusic";
            if(j.partial!=null)j.partial.delete();
        }
        if (j.state.equals("done")) downloads.add(j);
    }
}
