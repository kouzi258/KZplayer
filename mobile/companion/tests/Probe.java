package com.qtmusic.link;

import android.app.Activity;
import android.content.*;
import android.media.MediaDataSource;
import android.net.Uri;
import android.os.*;
import android.util.Log;
import org.json.*;
import java.io.*;
import java.util.*;
import java.util.concurrent.*;
import java.security.MessageDigest;

/** Runs only in the isolated test application, against the loopback fixture. */
public final class Probe extends Activity implements ServiceConnection {
    private static final String TAG="QtLinkProbe";
    private ExchangeService files;
    private MusicServer server;
    private Link pc;
    private JSONObject track;
    private int failures;
    private boolean realDesktop, interruptTransfer, queueTest;
    private android.widget.TextView pairing;
    private JSONObject desktopTrack;
    private static long now(){return SystemClock.elapsedRealtime();}
    private void check(boolean ok,String what){
        if(!ok){Log.i(TAG,"RED "+what);failures++;}
    }
    public void onCreate(Bundle state){
        super.onCreate(state);
        realDesktop=getIntent().getBooleanExtra("qt",false);
        if(realDesktop){
            pairing=new android.widget.TextView(this);
            pairing.setGravity(android.view.Gravity.CENTER);
            pairing.setTextSize(24);
            setContentView(pairing);
        }
        // This APK has its own package and database. Never carry the previous
        // run's synthetic download rows or completed transfers into a sample.
        if (!"replay".equals(getIntent().getStringExtra("test"))) {
            deleteDatabase("phone-tracks.db");
            getSharedPreferences("MainActivity",MODE_PRIVATE).edit().remove("tracks").apply();
            getSharedPreferences("transfer-tasks-v1",MODE_PRIVATE).edit().clear().apply();
        }
        bindService(new Intent(this,ExchangeService.class),this,BIND_AUTO_CREATE);
    }
    public void onServiceDisconnected(ComponentName n){}
    public void onServiceConnected(ComponentName n,IBinder b){
        files=((ExchangeService.Connection)b).get();
        new Thread(()->{
            try{
                if ("replay".equals(getIntent().getStringExtra("test"))) {
                    verifyReplay();
                    Log.i(TAG, failures == 0 ? "RESTORE_OK" : "RESTORE_FAIL");
                    return;
                }
                server=new MusicServer("10.0.2.2:49231","");
                server.inspect();server.pair("123456");server.login("fixture","fixture");
                track=server.page("",0).getJSONObject(0);
                pc = realDesktop ? new Link("10.0.2.2") : new Link("10.0.2.2", 49232);
                desktopTrack=new JSONObject(track.toString());
                if(realDesktop){
                    pc.token=rpc("pair").getString("pending");
                    String digits=pc.verification();
                    runOnUiThread(()->pairing.setText("QtMusic 联调码 "+digits));
                    Log.i(TAG,"WAITING_FOR_FIXTURE");
                    long until=now()+24000;
                    JSONObject state=rpc("state");
                    while("waiting".equals(state.optString("error")) && now()<until){
                        Thread.sleep(300);
                        state=rpc("state");
                    }
                    runOnUiThread(()->pairing.setText(""));
                    pc.identify(state.getString("libraryId"));
                    check(state.optBoolean("receive") && state.optBoolean("keepAlive"), "fixture capabilities");
                    desktopTrack.put("id","song");
                    if (getIntent().getBooleanExtra("speed", false)) checkSpeed();
                }else{pc.token="fixture";pc.identify("pc-library");}
                playlistChecks();
                localImportChecks();
                String mode=getIntent().getStringExtra("test");
                if ("all".equals(mode)) burstChecks();
                interruptTransfer="resume".equals(mode);
                queueTest="queue".equals(mode);
                if(interruptTransfer)streamChecks();
                if("play".equals(mode) || "all".equals(mode)){
                    play(new TrackStream(pc,desktopTrack.getString("id")),"PC");
                    play(new MusicServer.Stream(server,track),"Server");
                }
                if(!"play".equals(mode)){
                    if(!queueTest)transfer(pc,null,"PC");
                    transfer(null,server,"Server");
                }
                if ("all".equals(mode)) prepareReplay();
                // The runner force-stops us as soon as it sees PASS. Finish the
                // desktop handshake first, including the revocation acknowledgement.
                if (realDesktop) {
                    check(rpc("disconnect").optBoolean("ok"), "Qt disconnect acknowledged");
                    pc.token = null;
                    Log.i(TAG, "Qt disconnect checked");
                }
                Log.i(TAG,failures==0?"PASS":"FAIL count="+failures);
            }catch(Throwable e){
                Log.e(TAG,"ERROR "+e.getClass().getSimpleName()+" "+e.getMessage(),e);
            }finally{
                if(realDesktop)runOnUiThread(()->pairing.setText(""));
                if(realDesktop && pc!=null && pc.token!=null)try{rpc("disconnect");}catch(Exception ignored){}
                if(pc!=null)pc.close();
                runOnUiThread(()->{unbindService(this);finish();});
            }
        },"link-check").start();
    }
    private JSONObject rpc(String op)throws Exception{
        return pc.exchange(new JSONObject().put("op",op),null,(response,in)->response);
    }
    private void checkSpeed() throws Exception {
        JSONObject ask = new JSONObject().put("op", "assistant.ask").put("previous", "")
                .put("text", "这首歌用一倍半播放");
        JSONObject chat = pc.exchange(ask, null, (reply, in) -> reply.getJSONObject("assistant"));
        check(chat.optBoolean("accepted"), "desktop accepted speed command");
        long end = now() + 8000;
        JSONObject status = new JSONObject().put("op", "state").put("chat", true);
        do {
            Thread.sleep(100);
            chat = pc.exchange(status, null, (reply, in) -> reply.getJSONObject("assistant"));
        } while (chat.optBoolean("busy") && now() < end);
        check(!chat.optBoolean("busy") && chat.toString().contains("1.5"), "speed result returned");
        Log.i(TAG, "Qt test assistant and playback speed checked");
    }
    private ExchangeService.Job publication(int number) throws JSONException {
        Uri uri = Uri.parse("content://saved/" + number);
        JSONObject song = new JSONObject().put("title", "Song " + number).put("artist", "Artist");
        ExchangeService.Job job = new ExchangeService.Job(pc, null, song, null, uri);
        job.state = "done";
        job.publishing = uri;
        return job;
    }

    private void burstChecks() throws Exception {
        SharedPreferences legacy = getSharedPreferences("MainActivity", MODE_PRIVATE);
        JSONArray initial = new JSONArray();
        for (int i = 0; i < 10000; ++i)
            initial.put(new JSONObject().put("id", "local-" + i).put("uri", "content://picked/" + i)
                    .put("title", "Song " + i).put("artist", "Artist"));
        String backup = initial.toString();
        legacy.edit().putString(LocalTracks.KEY, backup).commit();
        try (PhonePlaylists lists = new PhonePlaylists(this)) {
            JSONObject item = PhonePlaylists.entry("phone", "phone", initial.getJSONObject(9999));
            JSONObject list = lists.edit("create", new JSONObject().put("name", "Migration " + now()),
                    new JSONArray().put(item));
            getSharedPreferences("replay", 0).edit().putLong("list", list.getLong("id")).commit();
        }
        LocalTracks catalog = LocalTracks.get(this);
        long start = now();
        LocalTracks.Delta old = catalog.after(0);
        check(old.rows.length() == 10000, "legacy migration");
        Log.i(TAG, "Migrate + read 10000 rows ms=" + (now() - start));
        TransferJournal journal = new TransferJournal(this);
        List<ExchangeService.Job> jobs = new ArrayList<>();
        for (int i = 0; i < 100; ++i) {
            ExchangeService.Job job = publication(i);
            journal.add(job);
            jobs.add(job);
        }
        journal.barrier(jobs.get(jobs.size() - 1));
        java.util.concurrent.atomic.AtomicInteger commits = new java.util.concurrent.atomic.AtomicInteger();
        Runnable listener = commits::incrementAndGet;
        catalog.observe(listener);
        start = now();
        try (DownloadIndex index = new DownloadIndex(catalog, journal, () -> {})) {
            for (ExchangeService.Job job : jobs) index.add(job);
        }
        for (ExchangeService.Job job : jobs)
            while (job.publishing != null && now() - start < 5000) Thread.sleep(1);
        long elapsed = now() - start;
        catalog.stopObserving(listener);
        for (ExchangeService.Job job : jobs) check(job.publishing == null, "flush pending download on close");
        LocalTracks.Delta delta = catalog.after(old.through);
        JSONArray saved = delta.appendTo(old.rows);
        check(delta.rows.length() == 100 && saved.length() == 10100 && old.rows.length() == 10000,
                "only new rows enter the page and the playing queue stays intact");
        check(commits.get() >= 4 && commits.get() < 10, "batch consecutive completions");
        check(backup.equals(legacy.getString(LocalTracks.KEY, "")), "unchanged migration backup");
        check(catalog.contains(jobs.get(99).output), "uploaded documents can check retained grants");
        Log.i(TAG, "Index old=10000 burst=100 rows=" + saved.length() + " commits=" + commits.get()
                + " delta=" + delta.rows.length() + " elapsed_ms=" + elapsed);
    }

    // Leave two durable checkpoints: one before catalog commit and one just after it.
    private void prepareReplay() throws Exception {
        TransferJournal journal = new TransferJournal(this);
        ExchangeService.Job first = publication(100), second = publication(101);
        journal.indexed(Collections.singletonList(second), false);
        check(second.publishing != null && second.detail.contains("重试"), "failed indexing stays pending");
        journal.barrier(first);
        journal.barrier(second);
        LocalTracks catalog = LocalTracks.get(this);
        catalog.append(Collections.singletonList(LocalTracks.download(first.id, first.output, "First", "Artist")));
        getSharedPreferences("replay", 0).edit().putString("a", first.id).putString("b", second.id)
                .putInt("pid", android.os.Process.myPid()).commit();
        Log.i(TAG, "Published two restart checkpoints");
    }

    private void verifyReplay() throws Exception {
        SharedPreferences replay = getSharedPreferences("replay", 0);
        check(android.os.Process.myPid() != replay.getInt("pid", -1), "new process");
        // Clearing the task list immediately must leave pending publications recoverable.
        FutureTask<Void> clear = new FutureTask<>(() -> { files.control("", "clear", null, null, false); return null; });
        runOnUiThread(clear);
        clear.get(3, TimeUnit.SECONDS);
        LocalTracks catalog = LocalTracks.get(this);
        long end = now() + 7000;
        while (!catalog.contains(Uri.parse("content://saved/101")) && now() < end) Thread.sleep(25);
        JSONArray rows = catalog.after(0).rows;
        check(rows.length() == 10104, "reopen 10000 + 100 + 2 real transfers + 2 checkpoint rows");
        for (String key : Arrays.asList("a", "b")) {
            String id = replay.getString(key, "");
            int count = 0;
            for (int i = 0; i < rows.length(); ++i)
                if (("saved-" + id).equals(rows.getJSONObject(i).optString("id"))) ++count;
            check(count == 1, "published task replayed exactly once");
            SharedPreferences tasks = getSharedPreferences("transfer-tasks-v1", 0);
            JSONObject record = new JSONObject(tasks.getString(id, "{}"));
            while (record.has("publishing") && now() < end) {
                Thread.sleep(10);
                record = new JSONObject(tasks.getString(id, "{}"));
            }
            check(!record.has("publishing"), "completed checkpoint released");
            if (key.equals("b")) check(!record.optString("detail").contains("重试"), "retry message cleared");
        }
        try (PhonePlaylists lists = new PhonePlaylists(this)) {
            long id = replay.getLong("list", -1);
            JSONObject item = lists.songs(id).getJSONObject(0);
            check(item.getString("id").equals(rows.getJSONObject(9999).getString("id")) &&
                    item.getString("uri").equals(rows.getJSONObject(9999).getString("uri")),
                    "playlist ID and URI survive migration and restart");
            lists.edit("delete", new JSONObject().put("id", id), new JSONArray());
        }
        Log.i(TAG, "Restart rows=" + rows.length() + " replay and playlist checked");
    }

    private void localImportChecks() throws Exception {
        SharedPreferences prefs = getSharedPreferences("test-import", MODE_PRIVATE);
        JSONArray old = new JSONArray();
        List<Uri> files = new ArrayList<>();
        for (int i = 0; i < 1500; ++i) {
            Uri uri = Uri.parse("content://picked/" + i);
            if (i < 1000) old.put(new JSONObject().put("uri", uri.toString()).put("id", "local-" + i));
            files.add(uri);
            files.add(uri);
        }
        files.add(Uri.parse("content://picked/denied"));
        int[] reads = {0};
        Uri saved = Uri.parse("content://downloads/1");
        String name = "probe-picker.db";
        deleteDatabase(name);
        try (LocalTracks catalog = new LocalTracks(this, name, prefs)) {
            final String broken = "[{\"uri\":\"content://partial/0\"},null]";
            prefs.edit().putString(LocalTracks.KEY, broken).commit();
            try {
                catalog.after(0);
                check(false, "malformed local library must not be overwritten");
            } catch (android.database.sqlite.SQLiteException expected) {
                check(broken.equals(prefs.getString(LocalTracks.KEY, "")), "preserve unreadable local library");
            }
            prefs.edit().putString(LocalTracks.KEY, old.toString()).commit();
            List<JSONObject> completion = Collections.singletonList(LocalTracks.download("one", saved, "New", "Test"));
            LocalTracks.Result result = catalog.importFiles(files, uri -> {
                if ("denied".equals(uri.getLastPathSegment())) throw new SecurityException();
                if (++reads[0] == 1) {
                    // A download finishes after the picker read the original snapshot.
                    try { catalog.append(completion); }
                    catch (Exception e) { throw new IllegalStateException(e); }
                }
                return "Song";
            });
            catalog.append(completion);
            JSONArray rows = catalog.after(0).rows;
            check(result.added == 500 && result.failed == 1 && reads[0] == 500, "filter duplicates before metadata reads");
            check(rows.length() == 1501 && rows.getJSONObject(1000).getString("id").equals("saved-one"),
                    "concurrent download survives picker merge and retry");
            Set<String> ids = new HashSet<>();
            for (int i = 0; i < rows.length(); ++i) ids.add(rows.getJSONObject(i).getString("id"));
            check(ids.size() == rows.length(), "local IDs stay unique");
            Log.i(TAG, "Local selection=3001 reads=" + reads[0] + " rows=" + rows.length());
            check(!catalog.contains(Uri.parse("content://partial/0")), "rollback a partially imported legacy list");
            try {
                catalog.append(Arrays.asList(LocalTracks.download("temp", Uri.parse("content://new/1"), "X", "Y"),
                        LocalTracks.download("one", Uri.parse("content://new/2"), "X", "Y")));
                check(false, "same job ID at a different URI must fail");
            } catch (android.database.sqlite.SQLiteConstraintException expected) {
                check(!catalog.contains(Uri.parse("content://new/1")), "rollback entire failed batch");
            }
            grantChecks(catalog);
        } finally {
            deleteDatabase(name);
            prefs.edit().clear().commit();
        }
    }

    private void grantChecks(LocalTracks catalog) throws Exception {
        Uri picked = Uri.parse("content://shared/new");
        Uri uploadOnly = Uri.parse("content://shared/other");
        ExecutorService worker = Executors.newSingleThreadExecutor();
        CompletableFuture<Boolean> started = new CompletableFuture<>();
        CompletableFuture<Boolean> during = new CompletableFuture<>();
        CompletableFuture<Boolean> unrelated = new CompletableFuture<>();
        try {
            runOnUiThread(() -> {
                // Force an old DB result before the picker, while its callback is still queued.
                catalog.checkGrant(picked, worker, started::complete);
                catalog.runPicker(worker, () -> {
                    try { catalog.importFiles(Collections.singletonList(picked), uri -> "Shared"); }
                    catch (JSONException e) { throw new IllegalStateException(e); }
                });
                catalog.checkGrant(picked, worker, during::complete);
                catalog.checkGrant(uploadOnly, worker, unrelated::complete);
            });
            boolean keep = started.get(3, TimeUnit.SECONDS);
            boolean alsoKeep = during.get(3, TimeUnit.SECONDS);
            boolean release = !unrelated.get(3, TimeUnit.SECONDS);
            check(keep && alsoKeep, "retain grant when import overlaps upload cleanup");
            check(release, "release unrelated task-only grant");
            Log.i(TAG, "Grant before=" + keep + " during=" + alsoKeep + " unrelatedReleased=" + release);
        } finally {
            worker.shutdownNow();
        }
    }

    private void playlistChecks()throws Exception {
        JSONObject phone=new JSONObject().put("id","music-0").put("title","湖面").put("uri","content://local/item");
        JSONObject remote=PhonePlaylists.entry("pc",pc.library(),desktopTrack);
        JSONArray picks=new JSONArray().put(PhonePlaylists.entry("phone","phone",phone))
            .put(remote).put(PhonePlaylists.entry("server",server.transferTarget(),track)).put(remote);
        String name="晚风 "+System.nanoTime();
        JSONObject selection=new JSONObject().put("id",phone.getString("id")).put("index",0)
            .put("title",phone.getString("title")).put("artist","").put("source","phone");
        check(MainActivity.trackIndex(picks,"phone",selection)==0,"resolve the selected track");
        check(MainActivity.trackIndex(picks,"pc",selection)==-1,"reject wrong origin");
        check(MainActivity.trackIndex(new JSONArray().put(remote),"phone",selection)==-1,
            "old row cannot play or download a replacement track");
        check(MainActivity.trackIndex(picks,"phone",new JSONObject().put("index",0))==-1,
            "reject stale index-only requests");
        JSONObject request=new JSONObject().put("name",name);
        try(PhonePlaylists collection=new PhonePlaylists(this)){
            JSONObject made=collection.edit("create",request,picks);
            check(made.getInt("added")==3,"mixed songs and duplicate filter");
            request.put("id",made.getLong("id"));
            try{
                collection.edit("create",new JSONObject().put("name","  "+name+"  "),new JSONArray());
                check(false,"duplicate playlist name");
            }catch(android.database.sqlite.SQLiteConstraintException expected){}
        }
        try(PhonePlaylists collection=new PhonePlaylists(this)){
            long list=request.getLong("id");
            JSONArray saved=collection.songs(list);
            check(saved.length()==3 && saved.getJSONObject(2).getString("source").equals("server"),
                "reopen persisted playlist");
            check(!saved.toString().contains("token") && !saved.toString().contains("password"),"private playlist rows");
            request.put("name","蓝色公路 "+System.nanoTime());
            collection.edit("rename",request,new JSONArray());
            check(collection.lists().getJSONObject(0).getString("name").equals(request.getString("name")),"rename");
            collection.edit("remove",request.put("entry",saved.getJSONObject(0).getLong("entry")),new JSONArray());
            check(collection.songs(list).length()==2,"remove one song");
            collection.edit("delete",request,new JSONArray());
            check(collection.songs(list).length()==0,"empty deleted list");
        }
        Log.i(TAG,"Playlist create/mix/dedup/reopen/rename/remove/delete complete");
    }
    private void play(MediaDataSource source,String label)throws Exception{
        try(MediaDataSource input=source){
            long begin=now();
            long size=input.getSize();
            byte[] buffer=new byte[16384];
            int stalls=0,done=0;long peak=0,start=-1;
            int block=384*1024;
            // Six blocks of uninterrupted decoder requests at a fixed consumption rate.
            while(done<6*block){
                long t=now();
                int n=input.readAt(done,buffer,0,Math.min(buffer.length,6*block-done));
                long cost=now()-t;
                if(done==0)start=now()-begin;
                else{if(cost>=65)stalls++;peak=Math.max(peak,cost);}
                if(n<=0)throw new IOException("short audio");
                done+=n;
                Thread.sleep(12);
            }
            Log.i(TAG,label+" startup_ms="+start+" mid_read_stalls="+stalls+" max_read_ms="+peak);
            check(stalls==0,label+" waited for network while consuming sequential blocks");
            check(input.readAt(size,buffer,0,1)==-1,"EOF");
            check(input.readAt(size-13,buffer,0,16384)==13,"last read");
            check(input.readAt(0,buffer,0,4)==4 && buffer[0]=='R' && buffer[3]=='F',"seek back");
        }
    }
    private <T> T main(Callable<T> action)throws Exception{
        FutureTask<T> task=new FutureTask<>(action);
        runOnUiThread(task);
        return task.get(4,TimeUnit.SECONDS);
    }
    private JSONObject awaitPlayer(DeckService player,String source,boolean playing)throws Exception{
        long start=now();
        do{
            JSONObject state=main(player::state);
            if(source.equals(state.optString("source")) && !state.optBoolean("loading") &&
               state.optBoolean("playing")==playing && (!playing || state.optLong("position")>=200))return state;
            if(!state.has("id") && !source.isEmpty())break;
            Thread.sleep(65);
        }while(now()-start<7000);
        throw new IOException("Queue failed to reach "+(source.isEmpty()?"stopped":source));
    }
    // Play through the actual decoder and notification service on the emulator.
    private void queueChecks(Uri local)throws Exception{
        Intent intent=new Intent(this,DeckService.class);
        CompletableFuture<DeckService> connected=new CompletableFuture<>();
        ServiceConnection connection=new ServiceConnection(){
            public void onServiceConnected(ComponentName n,IBinder b){
                connected.complete(((DeckService.Connection)b).get());
            }
            public void onServiceDisconnected(ComponentName n){}
        };
        if(!main(()->bindService(intent,connection,BIND_AUTO_CREATE)))throw new IOException("Player not bound");
        try{
            DeckService player=connected.get(4,TimeUnit.SECONDS);
            JSONObject stale=PhonePlaylists.entry("server",server.transferTarget(),track).put("id","changed");
            JSONObject phone=PhonePlaylists.entry("phone","phone",
                new JSONObject().put("id","local").put("title","Lake").put("uri",local.toString()));
            JSONObject desktop=PhonePlaylists.entry("pc",pc.library(),desktopTrack);
            JSONObject remote=PhonePlaylists.entry("server",server.transferTarget(),track);
            JSONArray list=new JSONArray().put(stale).put(phone).put(desktop).put(remote);
            main(()->{player.paired=pc;player.server=server;return player.selectPlaylist(list,0);});
            awaitPlayer(player,"phone",true);
            main(()->{player.step(1);return null;});
            long position=awaitPlayer(player,"pc",true).getLong("position");
            long upload=runJob(new ExchangeService.Job(pc,null,track,local,null));
            long delta=main(player::state).getLong("position")-position;
            check(delta>=upload*0.8,"desktop playback made progress during upload");
            main(()->{player.pause();player.disconnect();return null;});
            awaitPlayer(player,"server",false);
            main(()->{player.play();return null;});
            awaitPlayer(player,"server",true);
            main(()->player.selectPlaylist(new JSONArray().put(stale),0));
            awaitPlayer(player,"",false);
            Log.i(TAG,"Decoder stale to local, PC playback_ms="+delta+" during upload_ms="+upload+
                ", paused disconnect, server playback and exhausted queue complete");
        }finally{
            main(()->{stopService(intent);unbindService(connection);return null;});
        }
    }
    private void streamChecks()throws Exception{
        JSONObject changed=new JSONObject(track.toString()).put("id","changed");
        try(MusicServer.Stream input=new MusicServer.Stream(server,changed)){
            input.readAt(0,new byte[1],0,1);
            check(false,"changed ETag must be rejected");
        }catch(IOException expected){
            check(expected.getCause() instanceof MusicServer.Problem,"ETag validation");
        }
        // The fake reader blocks until close(), like a decoder waiting for Wi-Fi.
        CountDownLatch started=new CountDownLatch(1),finish=new CountDownLatch(1);
        BufferedAudioSource stalled=new BufferedAudioSource(4096){
            boolean connected(){return true;}
            byte[] fetch(long pos)throws Exception{
                started.countDown();finish.await(5,TimeUnit.SECONDS);return new byte[4096];
            }
        };
        FutureTask<Integer> pending=new FutureTask<>(()->stalled.readAt(0,new byte[2],0,2));
        new Thread(pending,"test-close").start();
        try{
            check(started.await(2,TimeUnit.SECONDS),"reader started");
            stalled.close();
            check(pending.get(1,TimeUnit.SECONDS)==-1,"close unblocks media read");
            check(stalled.readAt(0,new byte[1],0,1)==-1,"closed source never reads again");
        }finally{finish.countDown();stalled.close();}
        Log.i(TAG,"Changed ETag and close during network read checked");
    }
    private void control(ExchangeService.Job job,String action)throws Exception{
        FutureTask<Void> change=new FutureTask<>(()->{files.control(job.id,action,pc,server,true);return null;});
        runOnUiThread(change);
        change.get(3,TimeUnit.SECONDS);
    }
    private long runJob(ExchangeService.Job job)throws Exception{
        FutureTask<Boolean> start=new FutureTask<>(()->files.add(job));
        long t=now();
        runOnUiThread(start);
        if(!start.get(3,TimeUnit.SECONDS))throw new IOException("duplicate task");
        if(interruptTransfer){
            while(job.active() && job.offset==0 && now()-t<15000)Thread.sleep(4);
            control(job,"pause");
            if(!job.state.equals("paused") || job.offset<=0 || job.offset>=job.total)
                throw new IOException("pause at a partial offset failed");
            // A part that is in flight may still receive its acknowledgement.
            Thread.sleep(350);
            long checkpoint=job.offset;
            control(job,"resume");
            check(job.offset>=checkpoint && job.attempt==2,"resume without resetting confirmed bytes");
            Log.i(TAG,(job.desktop?"PC":"Server")+(job.upload()?" upload":" download")+" resumed at "+checkpoint);
        }
        while(job.active() && now()-t<60000)Thread.sleep(10);
        if(!job.state.equals("done"))throw new IOException("Transfer "+job.state+" "+job.detail);
        if(job.offset!=track.getLong("size"))throw new IOException("wrong output length");
        return now()-t;
    }
    private void transfer(Link link,MusicServer cloud,String label)throws Exception{
        ExchangeService.Job job=new ExchangeService.Job(link,cloud,link!=null?desktopTrack:track,null,null);
        long down=runJob(job);
        Uri local=null;
        for(int k=0;k<80&&local==null;k++){
            JSONArray rows=LocalTracks.get(this).after(0).rows;
            for(int i=0;i<rows.length();i++){
                JSONObject row=rows.getJSONObject(i);
                if(row.getString("id").equals("saved-"+job.id))local=Uri.parse(row.getString("uri"));
            }
            if(local==null)Thread.sleep(25);
        }
        if(local==null)throw new IOException("missing download");
        try {
            MessageDigest hash=MessageDigest.getInstance("SHA-256");
            try(InputStream in=getContentResolver().openInputStream(local)){
                byte[] buf=new byte[65536];
                for(int n;(n=in.read(buf))!=-1;)hash.update(buf,0,n);
            }
            check(track.getString("hash").equals(MusicServer.hex(hash.digest())),label+" file integrity");
            if(queueTest){queueChecks(local);return;}
            long up=runJob(new ExchangeService.Job(link,cloud,track,local,null));
            Log.i(TAG,label+" size="+job.total+" download_ms="+down+" upload_ms="+up);
            // The runner verifies actual wire request counts. Device-dependent
            // elapsed times are reported independently for before/after runs.
        } finally {
            getContentResolver().delete(local,null,null);
        }
    }
}
