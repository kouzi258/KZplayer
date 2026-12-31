package com.qtmusic.link;

import android.app.Activity;
import android.content.*;
import android.database.sqlite.SQLiteException;
import android.graphics.Color;
import android.net.Uri;
import android.os.*;
import android.speech.RecognizerIntent;
import android.view.*;
import android.webkit.*;
import android.widget.FrameLayout;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.concurrent.*;
import org.json.*;

public final class MainActivity extends Activity {
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private WebView view;
    private DeckService deck;
    private boolean active, loaded, polling, pending, connected, finding;
    private int missed;
    private volatile boolean listening;
    private Link link;
    private JSONObject state=new JSONObject();
    private JSONArray local=new JSONArray();
    private String code="";
    private boolean chatOpen, chatSending;
    private String chatCursor="", lastTurn="";
    private Link dictating;

    private ExchangeService transfers;
    private final ExecutorService catalogWorker=Executors.newSingleThreadExecutor();
    private final ExecutorService serverWorker=Executors.newSingleThreadExecutor();
    private int pcRefresh,cloudRefresh;
    private boolean cloudMore;
    private String query="",pickTarget="";
    private MusicServer candidate;
    private JSONArray online=new JSONArray();
    private ExchangeService.Job saving;
    private Object pickerEndpoint;
    private boolean cloudBusy;
    private volatile int libraryGeneration;
    private long localCursor;
    private LocalTracks localTracks;
    private final Runnable libraryListener = () -> ui.post(this::refreshLocalTracks);
    private final ExecutorService playlistWorker=Executors.newSingleThreadExecutor();
    private PhonePlaylists playlists;

    // Resolve selections from native snapshots while still on the UI thread.
    // Search results may have changed by the time a bottom sheet is confirmed.
    private JSONArray selectedSongs(JSONArray refs)throws JSONException{
        JSONArray additions=new JSONArray();
        if(refs==null)return additions;
        for(int i=0;i<refs.length();i++){
            JSONObject ref=refs.getJSONObject(i);
            String source=ref.getString("source"),target;
            JSONArray catalog;
            if("phone".equals(source)){catalog=local;target="phone";}
            else if("pc".equals(source)&&connected&&link!=null){catalog=deck.catalog;target=link.library();}
            else if("server".equals(source)&&server()!=null&&server().paired()){
                catalog=online;target=server().transferTarget();
            }else throw new IllegalArgumentException("请先连接歌曲所在的设备");
            JSONObject t=catalog.optJSONObject(trackIndex(catalog,source,ref));
            if(t==null)
                throw new IllegalArgumentException("曲库已刷新，请重新选择歌曲");
            additions.put(PhonePlaylists.entry(source,target,t));
        }
        return additions;
    }
    private void playlistAction(String action,String arg){
        final JSONObject request;
        final JSONArray additions;
        try{
            request=arg.isEmpty()?new JSONObject():new JSONObject(arg);
            additions=selectedSongs(request.optJSONArray("songs"));
        }catch(IllegalArgumentException e){send("playlistError",e.getMessage());return;}
        catch(JSONException e){send("playlistError","请重新选择歌曲");return;}
        playlistWorker.execute(()->{
            try{
                if(action.equals("open")||action.equals("play")){
                    long id=request.getLong("id");
                    JSONArray songs=playlists.songs(id);
                    ui.post(()->presentPlaylist(action,id,request.optLong("entry",-1),songs));
                    return;
                }
                JSONObject result=action.equals("list")?null:playlists.edit(action,request,additions);
                JSONArray index=playlists.lists();
                ui.post(()->{
                    send("playlists",index);
                    if(result!=null)send("playlistDone",result);
                });
            }catch(android.database.sqlite.SQLiteConstraintException e){
                ui.post(()->send("playlistError","已有同名歌单，换个名字吧"));
            }catch(IllegalArgumentException e){
                ui.post(()->send("playlistError",e.getMessage()));
            }catch(Exception e){
                ui.post(()->send("playlistError","歌单操作失败，请检查手机存储空间"));
            }
        });
    }
    private void presentPlaylist(String action,long id,long entry,JSONArray songs){
        if(isDestroyed() || deck==null)return;
        try{
            JSONArray visible=new JSONArray();
            int first=-1;
            for(int i=0;i<songs.length();i++){
                JSONObject t=songs.getJSONObject(i);
                boolean available=deck.available(t);
                if(available && first<0 && (entry<0 || entry==t.getLong("entry")))first=i;
                if(action.equals("open")){
                    visible.put(new JSONObject().put("entry",t.getLong("entry")).put("title",t.optString("title"))
                        .put("artist",t.optString("artist")).put("source",t.getString("source")).put("available",available));
                }
            }
            if(action.equals("open")){
                send("playlistRows",new JSONObject().put("id",id).put("songs",visible));
            }else if(first>=0 && deck.selectPlaylist(songs,first)){
                publish();
                send("playlistStarted",Long.toString(id));
            }else{
                hint(songs.length()==0?"先往歌单里添加歌曲吧":"歌曲暂不可用，请连接原来的电脑或服务器");
            }
        }catch(JSONException e){hint("歌单加载失败，请重新打开");}
    }
    private int receivedOnPC;
    private final Runnable refreshReceived=()->{if(connected&&link!=null&&!isDestroyed())request("list","");};
    private final ServiceConnection transferBinding=new ServiceConnection(){
        public void onServiceConnected(ComponentName n,IBinder b){
            transfers=((ExchangeService.Connection)b).get();
            transfers.changed=MainActivity.this::filesChanged;
            filesChanged();
        }
        public void onServiceDisconnected(ComponentName n){transfers=null;}
    };
    private void filesChanged(){
        if(transfers==null||isDestroyed())return;
        JSONArray jobs=transfers.snapshot(connected?link:null,server(),state.optBoolean("receive"));
        send("jobs",jobs);
        int received=0;
        for(int i=0;i<jobs.length();i++){
            JSONObject j=jobs.optJSONObject(i);
            if(j!=null&&"done".equals(j.optString("state"))&&j.optBoolean("toPC"))received++;
        }
        if(received>receivedOnPC&&connected){ui.removeCallbacks(refreshReceived);ui.postDelayed(refreshReceived,1800);}
        receivedOnPC=received;
    }

    private void refreshLocalTracks() {
        if (!loaded || isDestroyed() || playlistWorker.isShutdown()) return;
        final int generation = ++libraryGeneration;
        final long cursor = localCursor;
        final JSONArray previous = local;
        playlistWorker.execute(() -> {
            if (generation != libraryGeneration) return;
            try {
                LocalTracks.Delta changes = localTracks.after(cursor);
                if (cursor != 0 && changes.rows.length() == 0) return;
                final JSONArray rows = cursor == 0 ? changes.rows : changes.appendTo(previous);
                final String event = cursor == 0 ? "local" : "localAppend";
                final String script = "window.receive('" + event + "'," + changes.rows + ")";
                ui.post(() -> {
                    if (isDestroyed() || generation != libraryGeneration) return;
                    local = rows;
                    localCursor = changes.through;
                    view.evaluateJavascript(script, null);
                });
            } catch (JSONException | SQLiteException error) {
                ui.post(() -> {
                    if (!isDestroyed() && generation == libraryGeneration) hint("手机曲库读取失败，已保留原记录");
                });
            }
        });
    }
    private void pcPage(Link client,int offset,int generation,int retry){
        catalogWorker.execute(()->{
            try{
                JSONObject reply=rpc(client,new JSONObject().put("op","list").put("offset",offset));
                JSONArray rows=reply.getJSONArray("tracks");
                ui.post(()->{
                    if(isDestroyed()||deck==null||link!=client||generation!=pcRefresh)return;
                    if(offset==0)deck.catalog=new JSONArray();
                    for(int k=0;k<rows.length();k++)deck.catalog.put(rows.opt(k));
                    send(offset==0?"catalog":"catalogAppend",rows);
                    if(rows.length()>0 && reply.optBoolean("more"))
                        pcPage(client,offset+rows.length(),generation,0);
                });
            }catch(Exception error){
                ui.post(()->{
                    if(!isDestroyed()&&client==link&&generation==pcRefresh){
                        if(retry<1)pcPage(client,offset,generation,retry+1);
                        else hint("电脑曲库加载中断，请刷新重试");
                    }
                });
            }
        });
    }
    private MusicServer server(){return deck==null?null:deck.server;}
    private void showServer(){
        try{
            MusicServer target=server()!=null?server():candidate;
            JSONObject status=target==null?new JSONObject().put("address",getPreferences(0).getString("serverAddress","")):target.status();
            send("cloud",status.put("busy",cloudBusy));
            filesChanged();
        }catch(Exception ignored){}
    }
    private void serverAction(String op,String arg){
        if(cloudBusy||deck==null)return;
        final MusicServer target=server()!=null?server():candidate;
        if(op.equals("restore")&&target!=null){showServer();return;}
        if(op.equals("reset")){
            candidate=null;showServer();return;
        }
        if(op.equals("forget")){
            ++cloudRefresh;
            deck.disconnectServer();candidate=null;MusicServer.forget(getPreferences(0));
            query="";cloudMore=false;online=new JSONArray();sendCloudRows(0,online);showServer();return;
        }
        cloudBusy=true;showServer();
        serverWorker.execute(()->{
            MusicServer next=target;String note="";
            try{
                switch(op){
                case "restore":next=MusicServer.restore(getPreferences(0));break;
                case "inspect":
                    if(target!=null&&target.paired())return;
                    next=new MusicServer(arg,"");next.inspect();break;
                case "pair":
                    if(next==null||next.paired())return;
                    next.pair(arg);
                    note=next.save(getPreferences(0))?"服务器配对成功":"已连接，设备无法保存配对凭据";
                    break;
                case "login":
                    JSONObject form=new JSONObject(arg);
                    next.login(form.getString("user"),form.getString("password"));
                    note="已登录，可以上传音乐";break;
                case "logout":next.logout();note="已退出服务器账户";break;
                default:return;
                }
                final MusicServer result=next;
                final String message=note;
                ui.post(()->{
                    if(deck==null||isDestroyed())return;
                    if(result!=null && result.paired()){
                        deck.server=result;candidate=null;
                        if(op.equals("pair")||op.equals("restore"))cloudPage("",false);
                    }else candidate=result;
                    if(!message.isEmpty())hint(message);
                });
            }catch(Exception e){
                String message=MusicServer.message(e);
                ui.post(()->{if(!isDestroyed())hint(message);});
            }finally{
                ui.post(()->{if(!isDestroyed()){cloudBusy=false;showServer();}});
            }
        });
    }
    private void sendCloudRows(int offset,JSONArray rows){
        try{
            send("cloudRows",new JSONObject().put("offset",offset).put("rows",rows)
                .put("more",cloudMore).put("query",query));
        }catch(JSONException e){send("cloudLoading","failed");}
    }
    private void cloudPage(String keyword,boolean append){
        final MusicServer client=server();
        if(client==null || (append&&!cloudMore))return;
        final int gen=++cloudRefresh;
        final int offset=append?online.length():0;
        send("cloudLoading","on");
        serverWorker.execute(()->{
            try{
                JSONArray rows=client.page(keyword,offset);
                ui.post(()->{
                    if(isDestroyed()||server()!=client||gen!=cloudRefresh)return;
                    if(!append){online=new JSONArray();query=keyword;}
                    for(int k=0;k<rows.length();k++)online.put(rows.opt(k));
                    cloudMore=rows.length()==60;
                    sendCloudRows(offset,rows);
                });
            }catch(Exception e){
                ui.post(()->{
                    if(isDestroyed()||gen!=cloudRefresh)return;
                    send("cloudLoading","failed");hint(MusicServer.message(e));
                });
            }
        });
    }
    private Object endpoint(String target,boolean upload){
        if(target.equals("pc")){
            if(!connected || link==null){hint("请先连接电脑");return null;}
            if(upload&&!state.optBoolean("receive")){hint("重新配对时，请在电脑勾选允许手机发送音频");return null;}
            return link;
        }
        if(server()==null){hint("请先在设备页连接服务器");return null;}
        if(upload&&server().user().isEmpty()){hint("请先在设备页登录服务器账户");return null;}
        return server();
    }
    private boolean enqueue(Object peer,JSONObject song,Uri input,Uri output){
        if(transfers==null||peer==null||peer!=link&&peer!=server())return false;
        return transfers.add(new ExchangeService.Job(peer instanceof Link?(Link)peer:null,
            peer instanceof MusicServer?(MusicServer)peer:null,song,input,output));
    }
    // The WebView can still show the previous page when a refresh finishes.
    // Refuse a delayed tap if the native row now belongs to a different song.
    static int trackIndex(JSONArray rows,String source,JSONObject ref){
        try{
            int index=ref.getInt("index");
            JSONObject song=rows.optJSONObject(index);
            String id=ref.getString("id");
            if(song!=null&&!id.isEmpty()&&source.equals(ref.getString("source"))
                &&id.equals(song.optString("id"))
                &&song.optString("title").equals(ref.getString("title"))
                &&song.optString("artist").equals(ref.getString("artist")))return index;
        }catch(JSONException ignored){}
        return -1;
    }
    private int checkedTrack(JSONArray rows,String source,String reference){
        try{
            int index=trackIndex(rows,source,new JSONObject(reference));
            if(index>=0)return index;
        }catch(JSONException ignored){}
        hint("曲库已刷新，请重新选择歌曲");
        return -1;
    }
    private void fileAction(String op,String arg){
        if(transfers==null){hint("传输服务正在准备");return;}
        try{
            if(op.startsWith("job.")){
                transfers.control(arg,op.substring(4),connected?link:null,server(),state.optBoolean("receive"));return;
            }
            String target=op.endsWith(".pc")?"pc":"server";
            boolean up=op.startsWith("upload.");
            Object peer=endpoint(target,up);
            if(peer==null)return;
            if(up&&arg.isEmpty()){
                pickTarget=target;pickerEndpoint=peer;
                Intent pick=new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("audio/*").addCategory(Intent.CATEGORY_OPENABLE)
                    .putExtra(Intent.EXTRA_ALLOW_MULTIPLE,true).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
                startActivityForResult(pick,12);return;
            }
            JSONArray rows=up?local:peer instanceof Link?deck.catalog:online;
            int index=checkedTrack(rows,up?"phone":target,arg);
            if(index<0)return;
            JSONObject song=rows.getJSONObject(index);
            if(!up && Build.VERSION.SDK_INT<29){
                saving=new ExchangeService.Job(peer instanceof Link?(Link)peer:null,
                    peer instanceof MusicServer?(MusicServer)peer:null,song,null,null);
                startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                    .setType("audio/*").putExtra(Intent.EXTRA_TITLE,ExchangeService.filename(song)),13);
                return;
            }
            if(enqueue(peer,song,up?Uri.parse(song.getString("uri")):null,null))send("added","1");
            else hint("任务已在传输列表中");
        }catch(Exception e){hint("无法添加任务，请刷新曲库后重试");}
    }

    private final ServiceConnection binding=new ServiceConnection(){
        public void onServiceConnected(ComponentName n,IBinder b){
            deck=((DeckService.Connection)b).get();
            link=deck.paired; connected=link!=null;
            serverAction("restore","");sync();
        }
        public void onServiceDisconnected(ComponentName n){ deck=null; }
    };
    @Override protected void onCreate(Bundle saved){
        super.onCreate(saved);
        playlists=new PhonePlaylists(this);
        getWindow().setStatusBarColor(Color.TRANSPARENT);
        getWindow().setNavigationBarColor(Color.TRANSPARENT);
        if(Build.VERSION.SDK_INT>=30)getWindow().setDecorFitsSystemWindows(false);
        FrameLayout box=new FrameLayout(this);
        view=new WebView(this);
        box.addView(view,new FrameLayout.LayoutParams(-1,-1));
        box.setOnApplyWindowInsetsListener((v,in)->{
            if(Build.VERSION.SDK_INT>=30) {
                android.graphics.Insets pad=in.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout()|WindowInsets.Type.ime());
                v.setPadding(pad.left,pad.top,pad.right,pad.bottom);
            }
            return in;
        });
        setContentView(box);
        applyTheme(getPreferences(0).getBoolean("dark",false));
        localTracks = LocalTracks.get(this);
        localTracks.observe(libraryListener);
        WebSettings cfg=view.getSettings();
        cfg.setJavaScriptEnabled(true); cfg.setAllowFileAccess(false); cfg.setAllowContentAccess(false);
        cfg.setBlockNetworkLoads(true);
        view.setWebViewClient(new WebViewClient(){
            @Override public boolean shouldOverrideUrlLoading(WebView w,WebResourceRequest r){ return true; }
            @Override public WebResourceResponse shouldInterceptRequest(WebView w,WebResourceRequest r) {
                Uri u=r.getUrl();
                String file=u.getLastPathSegment();
                if("https".equals(u.getScheme()) && "qtmusic.local".equals(u.getHost()) && file!=null &&
                    file.matches("index\\.html|style\\.css|app\\.js|playlists\\.(js|css)|lake-(sunset|nocturne)\\.png")) {
                    String type=file.endsWith("html")?"text/html":file.endsWith("css")?"text/css":
                        file.endsWith("js")?"application/javascript":"image/png";
                    try{return new WebResourceResponse(type,"UTF-8",getAssets().open(file));}catch(IOException ignored){}
                }
                return new WebResourceResponse("text/plain","UTF-8",new ByteArrayInputStream(new byte[0]));
            }
        });
        view.addJavascriptInterface(new Object(){
            @JavascriptInterface public void send(String op,String arg){ ui.post(()->handle(op,arg)); }
        },"Music");
        view.loadUrl("https://qtmusic.local/index.html");
        bindService(new Intent(this,ExchangeService.class),transferBinding,BIND_AUTO_CREATE);
        bindService(new Intent(this,DeckService.class),binding,BIND_AUTO_CREATE);
    }
    private void applyTheme(boolean dark){
        int color=Color.parseColor(dark?"#15222D":"#FAF8F3");
        ((View)view.getParent()).setBackgroundColor(color);
        view.setBackgroundColor(color);
        getWindow().getDecorView().setSystemUiVisibility(dark?0:
            View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR|View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR);
    }
    private void send(String name, Object value){
        if(!loaded || isDestroyed())return;
        String literal=(value instanceof JSONObject || value instanceof JSONArray)?value.toString():JSONObject.quote(String.valueOf(value));
        view.evaluateJavascript("window.receive('"+name+"',"+literal+")",null);
    }
    private void hint(String s){send("hint",s);}
    private void sync(){
        if(!loaded)return;
        send("theme",getPreferences(0).getBoolean("dark",false)?"dark":"light");
        playlistAction("list","");
        filesChanged();showServer();sendCloudRows(0,online);
        send("saved",getPreferences(0).getString("host",""));
        if(deck!=null && connected) send("catalog",deck.catalog);
        publish();
    }
    private void publish(){
        if(deck==null || !loaded)return;
        try {
            send("state",new JSONObject().put("connected",connected).put("pending",pending).put("code",code)
                .put("host",link!=null?link.host:"").put("desktop",state).put("phone",deck.state()));
        } catch(Exception ignored){}
    }
    private final Runnable tick=new Runnable(){
        @Override public void run(){
            if(!active)return;
            publish();
            if(link!=null && !polling && deck!=null) request("state","");
            ui.postDelayed(this,850);
        }
    };
    @Override protected void onResume(){super.onResume(); active=true; if(finding) discover(); ui.post(tick);}
    @Override protected void onPause(){active=false; listening=false; ui.removeCallbacks(tick); super.onPause();}
    @Override protected void onDestroy(){
        localTracks.stopObserving(libraryListener);
        ++libraryGeneration;
        playlistWorker.execute(playlists::close);
        playlistWorker.shutdown();
        listening=false; ui.removeCallbacksAndMessages(null); worker.shutdownNow();
        if(transfers!=null)transfers.changed=null;
        unbindService(transferBinding);catalogWorker.shutdownNow();serverWorker.shutdownNow();
        unbindService(binding); view.destroy(); super.onDestroy();
    }
    @Override public void onBackPressed(){ if(loaded) view.evaluateJavascript("window.goBack()",null); else super.onBackPressed(); }
    private void discover(){
        if(listening)return;
        listening=true;
        new Thread(()->{
            try(DatagramSocket socket=new DatagramSocket(Link.PORT)){
                socket.setSoTimeout(900);
                while(listening){
                    DatagramPacket msg=new DatagramPacket(new byte[64],64);
                    try{socket.receive(msg);}catch(SocketTimeoutException t){continue;}
                    String ip=msg.getAddress().getHostAddress();
                    if(Link.privateAddress(ip) && "QtMusic.Link.1".equals(new String(msg.getData(),0,msg.getLength(),StandardCharsets.US_ASCII)))
                        ui.post(()->send("discovered",ip));
                }
            }catch(Exception ignored){} finally{listening=false;}
        },"qt-discovery").start();
    }
    private static JSONObject rpc(Link client,JSONObject obj) throws Exception {
        return client.exchange(obj,null,(reply,in)->reply);
    }
    private void reset(){
        ++pcRefresh;
        if(link!=null)link.close();
        link=null; connected=false; pending=false; polling=false; missed=0; code=""; state=new JSONObject();
        dictating=null; chatSending=false; chatCursor=""; lastTurn="";
        send("chatReset","");
        if(deck!=null)deck.disconnect();
        send("catalog",new JSONArray()); publish();filesChanged();
    }
    private void request(String op,String arg){
        final Link client=link;
        if(client==null || isDestroyed())return;
        if(op.equals("list")){pcPage(client,0,++pcRefresh,0);return;}
        final String track;
        final int position;
        try {
            JSONObject from = "transfer".equals(op) ? deck.state() : state;
            track=from.optString("id","");
            position=from.optInt("position",0);
        } catch (Exception e) {return;}
        if("state".equals(op))polling=true;
        final boolean assistant=op.equals("assistant.ask") || op.equals("assistant.cancel");
        final boolean withChat=chatOpen && "state".equals(op);
        final String cursor=chatCursor, previous=lastTurn;
        worker.execute(()->{
            try{
                JSONObject req=new JSONObject().put("op",op);
                if(withChat)req.put("chat",true).put("cursor",cursor);
                if(assistant){
                    req.put("previous",previous);
                    if("assistant.ask".equals(op))req.put("text",arg);
                }
                if("take".equals(op)||"transfer".equals(op))req.put("id",track).put("value",position);
                if("select".equals(op))req.put("id",arg);
                if("seek".equals(op)||"volume".equals(op)||"mute".equals(op)||"rate".equals(op))req.put("value",Integer.parseInt(arg));
                JSONObject result=rpc(client,req);
                String error=result.optString("error","");
                if("pair".equals(op) && error.isEmpty()){
                    client.token=result.getString("pending");
                    String digits=client.verification();
                    ui.post(()->{if(link==client){code=digits; polling=false; publish();}});
                    return;
                }
                ui.post(()->{
                    if(client!=link || deck==null || isDestroyed())return;
                    if("state".equals(op)){ polling=false; missed=0; }
                    if(assistant){chatSending=false; send("chatSent","");}
                    if("waiting".equals(error))return;
                    if("busy".equals(error)||"denied".equals(error)){
                        reset(); hint("busy".equals(error)?"请先在电脑的手机联动页断开旧连接或取消配对":"连接已结束，请重新配对");return;
                    }
                    if(!error.isEmpty()){hint("电脑暂时无法执行此操作");return;}
                    if(assistant || withChat){
                        JSONObject chat=result.optJSONObject("assistant");
                        if(chat==null)send("chatUnsupported","");
                        else{
                            chatCursor=chat.optString("cursor","");
                            lastTurn=chat.optString("latest","");
                            send("chat",chat);
                        }
                        if(assistant)return;
                        result.remove("assistant");
                    }
                    boolean receiveChanged=result.optBoolean("receive")!=state.optBoolean("receive");
                    state=result;
                    if("take".equals(op)){
                        for(int i=0;i<deck.catalog.length();i++){
                            if(track.equals(deck.catalog.optJSONObject(i).optString("id"))){
                                deck.select(deck.catalog,i,client,result.optLong("position",0));
                                send("moved","phone");
                                break;
                            }
                        }
                    }else if("transfer".equals(op)){
                        deck.pause(); send("moved","pc");
                    }
                    if(!connected){
                        try{client.identify(result.optString("libraryId",""));}
                        catch(Exception e){reset();hint("无法识别电脑曲库，请重新配对");return;}
                        receiveChanged=true;
                        pending=false; connected=true; code=""; deck.paired=client;
                        getPreferences(0).edit().putString("host",client.host).apply();
                        request("list",""); send("paired",client.host);
                    }
                    if(receiveChanged)filesChanged();
                    publish();
                });
            }catch(Exception ex){
                ui.post(()->{
                    if(link!=client || isDestroyed())return;
                    if(assistant){
                        chatSending=false; send("chatSent","");
                        hint("未收到电脑回执，请先核对对话，避免重复执行");
                        return;
                    }
                    if("state".equals(op)||"pair".equals(op)){
                        if(connected && ++missed<3){polling=false;return;}
                        reset(); hint("未连接，请检查 Wi-Fi、电脑联动开关和专用网络防火墙");
                    }else hint("操作失败，请检查电脑连接");
                });
            }
        });
    }
    private static int number(String arg){
        try{return Math.max(0,Integer.parseInt(arg));}catch(Exception ignored){return 0;}
    }
    private void handle(String op,String arg){
        if(isDestroyed())return;
        if("ready".equals(op)){loaded=true;localCursor=0;refreshLocalTracks();sync();return;}
        if("background".equals(op)){moveTaskToBack(true);return;}
        if("chat.open".equals(op)){
            chatOpen="on".equals(arg);
            if(chatOpen && connected && !polling && deck!=null) request("state","");
            return;
        }
        if("theme".equals(op)){
            boolean dark="dark".equals(arg); getPreferences(0).edit().putBoolean("dark",dark).apply(); applyTheme(dark);return;
        }
        if(deck==null){hint("播放器正在准备");return;}
        if(op.startsWith("playlist.")){playlistAction(op.substring(9),arg);return;}
        if(op.startsWith("job.")||op.startsWith("upload.")||op.startsWith("download.")){fileAction(op,arg);return;}
        if(op.equals("cloud.list")){cloudPage(arg,false);return;}
        if(op.equals("cloud.more")){cloudPage(query,true);return;}
        if(op.equals("cloud.play")){
            if(server()!=null)deck.select(online,checkedTrack(online,"server",arg),null,0,server());
            publish();return;
        }
        if(op.startsWith("cloud.")){serverAction(op.substring(6),arg);return;}
        if("chat.voice".equals(op)){
            if(!connected || chatSending)return;
            Intent voice=new Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
                .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL,RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
                .putExtra(RecognizerIntent.EXTRA_LANGUAGE,"zh-CN")
                .putExtra(RecognizerIntent.EXTRA_PREFER_OFFLINE,true)
                .putExtra(RecognizerIntent.EXTRA_PROMPT,"告诉小汐想在电脑上做什么");
            dictating=link;
            try{startActivityForResult(voice,11);}
            catch(Exception e){dictating=null;hint("系统语音识别不可用，可用键盘语音输入或打字");}
            return;
        }
        if("chat.ask".equals(op)||"chat.cancel".equals(op)){
            if(!connected || link==null || !chatOpen || chatSending){send("chatSent","");return;}
            chatSending=true;
            request("chat.ask".equals(op)?"assistant.ask":"assistant.cancel",arg);
            return;
        }
        if("discover".equals(op)){finding="on".equals(arg);if(finding)discover();else listening=false;return;}
        if("pair".equals(op)){
            if(link!=null)return;
            if(!Link.privateAddress(arg)){hint("请输入电脑上显示的局域网 IPv4 地址");return;}
            try{
                link=new Link(arg); pending=true; polling=true; finding=false;listening=false;publish();request("pair","");
            }catch(Exception e){reset();hint("无法初始化连接");}
            return;
        }
        if("disconnect".equals(op)){
            Link old=link;reset();
            if(old!=null && old.token!=null)worker.execute(()->{try{rpc(old,new JSONObject().put("op","disconnect"));}catch(Exception ignored){}});
            return;
        }
        if("pick".equals(op)){
            Intent pick=new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("audio/*").addCategory(Intent.CATEGORY_OPENABLE)
                .putExtra(Intent.EXTRA_ALLOW_MULTIPLE,true).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            try{startActivityForResult(pick,10);}catch(Exception ex){hint("无法打开文件选择器");}
            return;
        }
        if(op.startsWith("pc.") && connected){request(op.substring(3),arg);return;}
        if("stream".equals(op) && connected)deck.select(deck.catalog,checkedTrack(deck.catalog,"pc",arg),link);
        else if("local".equals(op))deck.select(local,checkedTrack(local,"phone",arg),null);
        else if(op.startsWith("phone."))deck.control(op.substring(6),number(arg));
        publish();
    }
    @Override public void onActivityResult(int code,int result,Intent it){
        super.onActivityResult(code,result,it);
        if(code==11){
            Link target=dictating; dictating=null;
            if(target==null || target!=link || !connected || !chatOpen || result!=RESULT_OK || it==null)return;
            java.util.ArrayList<String> words=it.getStringArrayListExtra(RecognizerIntent.EXTRA_RESULTS);
            if(words==null || words.isEmpty() || words.get(0)==null || words.get(0).trim().isEmpty())
                hint("没听清，请再说一次");
            else send("dictated",words.get(0).trim());
            return;
        }
        if(code==12||code==13){
            if(result!=RESULT_OK||it==null||deck==null)return;
            int count=0;
            if(code==13){
                Uri dest=it.getData();
                if(dest!=null&&saving!=null&&"content".equals(dest.getScheme())){
                    try{getContentResolver().takePersistableUriPermission(dest,Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_WRITE_URI_PERMISSION);}
                    catch(Exception ignored){}
                    if(enqueue(saving.pc!=null?saving.pc:saving.cloud,saving.song,null,dest))count++;
                }
                saving=null;
            }else if(pickerEndpoint!=null && pickerEndpoint==endpoint(pickTarget,true)){
                ClipData selected=it.getClipData();
                for(int k=0;k<(selected==null?1:selected.getItemCount());k++){
                    Uri file=selected==null?it.getData():selected.getItemAt(k).getUri();
                    if(file==null||!"content".equals(file.getScheme()))continue;
                    try{getContentResolver().takePersistableUriPermission(file,Intent.FLAG_GRANT_READ_URI_PERMISSION);}
                    catch(SecurityException ignored){} // Some providers only offer a temporary grant.
                    if(enqueue(pickerEndpoint,null,file,null))count++;
                }
                pickerEndpoint=null;
            }
            if(count>0)send("added",Integer.toString(count));else hint("未添加任务，请检查连接或重复文件");
            return;
        }
        if(code!=10 || result!=RESULT_OK || it==null)return;
        ClipData clip = it.getClipData();
        final ArrayList<Uri> files = new ArrayList<>();
        if (clip == null) files.add(it.getData());
        else for (int i = 0; i < clip.getItemCount(); ++i) files.add(clip.getItemAt(i).getUri());
        final ContentResolver resolver = getApplicationContext().getContentResolver();
        if (files.size() > 1) hint("正在读取 " + files.size() + " 个音频文件");
        localTracks.runPicker(playlistWorker, () -> {
            try {
                LocalTracks.Result saved = localTracks.importFiles(files,
                        uri -> LocalTracks.readTitle(resolver, uri));
                String skipped = saved.failed == 0 ? "" : "，" + saved.failed + " 个文件无法读取或授权";
                ui.post(() -> hint("新增 " + saved.added + " 首歌曲" + skipped));
            } catch (JSONException | SQLiteException error) {
                ui.post(() -> hint("无法保存手机曲库，请检查存储空间"));
            }
        });
    }
}
