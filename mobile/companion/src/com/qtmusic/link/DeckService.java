package com.qtmusic.link;

import android.app.*;
import android.content.*;
import android.media.*;
import android.media.session.*;
import android.net.Uri;
import android.os.*;
import java.util.BitSet;
import java.util.Random;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import org.json.*;

// The service owns the phone queue, even while the activity is in the background.
public final class DeckService extends Service {
    final class Connection extends Binder { DeckService get() { return DeckService.this; } }
    final Connection binder = new Connection();
    private final Random random = new Random();
    private final AudioAttributes attrs = new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
            .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build();
    private final AudioFocusRequest focus = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setAudioAttributes(attrs).setOnAudioFocusChangeListener(this::onFocus).build();
    private AudioManager audio;
    private MediaSession session;
    private MediaPlayer player;
    private BufferedAudioSource stream;
    private final Handler ui=new Handler(Looper.getMainLooper());
    private final ExecutorService preparation=Executors.newSingleThreadExecutor();
    private MusicServer cloudSource;
    MusicServer server;
    private JSONArray queue = new JSONArray();
    private boolean mixed;
    private final BitSet skipped=new BitSet();
    private int direction=1;
    private int index=-1, mode=0, volume=100;
    private boolean ready, wanted, resume;
    private String problem="";
    private Link source;
    Link paired;
    JSONArray catalog = new JSONArray();
    private final BroadcastReceiver noisy = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) { pause(); }
    };

    @Override public IBinder onBind(Intent i) { return binder; }
    @Override public int onStartCommand(Intent i,int flags,int id) { return START_NOT_STICKY; }
    @Override public void onCreate() {
        super.onCreate();
        audio=getSystemService(AudioManager.class);
        getSystemService(NotificationManager.class).createNotificationChannel(
            new NotificationChannel("player","音乐播放",NotificationManager.IMPORTANCE_LOW));
        session = new MediaSession(this,"QtMusic");
        session.setCallback(new MediaSession.Callback() {
            public void onPlay(){ play(); }
            public void onPause(){ pause(); }
            public void onSkipToNext(){ step(1); }
            public void onSkipToPrevious(){ step(-1); }
            public void onSeekTo(long ms){ seek(ms); }
            public void onStop(){ clear(); }
        });
        IntentFilter filter = new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY);
        if (Build.VERSION.SDK_INT>=33) registerReceiver(noisy,filter,RECEIVER_NOT_EXPORTED);
        else registerReceiver(noisy,filter);
    }
    private void onFocus(int change) {
        if (change==AudioManager.AUDIOFOCUS_GAIN && resume) play();
        if (change<0) {
            boolean again=change!=AudioManager.AUDIOFOCUS_LOSS && wanted;
            pause(); resume=again;
        }
    }
    void disconnect() {
        paired=null; catalog=new JSONArray();
        if (source!=null) {
            advanceOnDisconnect();
        }
    }
    void disconnectServer(){
        if(server!=null)server.closed=true;
        server=null;
        if(cloudSource!=null){
            advanceOnDisconnect();
        }
    }
    private void advanceOnDisconnect(){
        if(!mixed){clear();return;}
        boolean wasPlaying=wanted;
        step(1);
        if(!wasPlaying)pause();
    }
    private void releasePlayer(){
        ready=false; wanted=false; resume=false;
        if(stream!=null){stream.close();stream=null;}
        if(player!=null){ player.release(); player=null; }
    }
    private void clear(){
        releasePlayer();
        index=-1; source=null; cloudSource=null; queue=new JSONArray(); mixed=false;
        audio.abandonAudioFocusRequest(focus);
        session.setActive(false);
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }
    private void failed(){
        if(mixed && player!=null){
            // A saved reference can fail after the initial device check, e.g.
            // a replaced server file or a lost document grant. Try each entry
            // at most once. Post to avoid recursion on missing local files.
            MediaPlayer rejected=player;
            ready=false;
            skipped.set(index);
            ui.post(()->{
                if(player!=rejected)return;
                boolean wasPlaying=wanted;
                if(advancePlaylist()){
                    if(!wasPlaying)pause();
                    problem="已跳过无法播放的歌曲";
                }
            });
            return;
        }
        problem="播放失败，请检查歌曲格式或网络连接";
        clear();
    }
    void select(JSONArray list,int selected, Link remote) {
        select(list,selected,remote,0);
    }
    void select(JSONArray list,int selected, Link remote,long startAt) {
        select(list,selected,remote,startAt,null);
    }
    void select(JSONArray list,int selected,Link remote,long startAt,MusicServer cloud){
        if(list.optJSONObject(selected)==null) return;
        mixed=false;
        open(list,selected,remote,startAt,cloud);
    }
    // Resolve each playlist entry against its original device, including on
    // notification controls and automatic advances while the activity is gone.
    boolean available(JSONObject t){
        String target=t.optString("origin");
        switch(t.optString("source")){
            case "phone": return t.optString("uri").startsWith("content://");
            case "pc": return paired!=null && !paired.closed && target.equals(paired.library());
            case "server": return server!=null && server.paired() && target.equals(server.transferTarget());
            default: return false;
        }
    }
    boolean selectPlaylist(JSONArray list,int selected){
        skipped.clear();
        direction=1;
        return selectEntry(list,selected);
    }
    private boolean selectEntry(JSONArray list,int selected){
        JSONObject t=list.optJSONObject(selected);
        if(t==null || !available(t))return false;
        String kind=t.optString("source");
        mixed=true;
        open(list,selected,"pc".equals(kind)?paired:null,0,"server".equals(kind)?server:null);
        return true;
    }
    private void open(JSONArray list,int selected,Link remote,long startAt,MusicServer cloud){
        cloudSource=cloud;
        queue=list; source=remote; index=selected;
        releasePlayer();
        problem=""; wanted=true;
        try {
            startForegroundService(new Intent(this,DeckService.class));
            session.setActive(true);
            publish();
            JSONObject track = queue.getJSONObject(index);
            MediaPlayer p = new MediaPlayer();
            player=p;
            p.setAudioAttributes(attrs);
            p.setWakeMode(this,PowerManager.PARTIAL_WAKE_LOCK);
            p.setOnPreparedListener(mp->{
                if(player!=mp) return;
                ready=true; setVolume(volume);
                if(startAt>0 && startAt<mp.getDuration()) mp.seekTo(startAt,MediaPlayer.SEEK_CLOSEST);
                if(wanted) play(); else publish();
            });
            p.setOnCompletionListener(mp->{
                if(player!=mp) return;
                if(mode==2) { seek(0); play(); } else step(1);
            });
            p.setOnErrorListener((mp,what,extra)->{ if(player==mp) failed(); return true; });
            if(cloudSource!=null || remote!=null){
                BufferedAudioSource next=cloudSource!=null ? new MusicServer.Stream(cloudSource,track)
                    : new TrackStream(remote,track.getString("id"));
                stream=next;
                // Some extractors ask for length and header inside setDataSource.
                // Warm the opening block first without blocking the Android UI.
                preparation.execute(()->{
                    try{
                        if(next.readAt(0,new byte[1],0,1)!=1)throw new java.io.EOFException();
                        ui.post(()->{
                            if(player!=p || stream!=next)return;
                            try{p.setDataSource(next);p.prepareAsync();}
                            catch(Exception e){failed();}
                        });
                    }catch(Exception e){
                        ui.post(()->{if(player==p && stream==next)failed();});
                    }
                });
            }else{
                Uri uri=Uri.parse(track.getString("uri"));
                if (!"content".equals(uri.getScheme())) throw new IllegalArgumentException();
                p.setDataSource(this,uri);
                p.prepareAsync();
            }
        } catch(Exception e){ failed(); }
    }
    private boolean advancePlaylist(){
        int n=queue.length();
        if(mode==1){
            int candidate=-1,count=0;
            for(int i=0;i<n;i++)if(i!=index && !skipped.get(i) && available(queue.optJSONObject(i))){
                if(random.nextInt(++count)==0)candidate=i;
            }
            if(candidate<0 && !skipped.get(index))candidate=index;
            if(candidate>=0 && selectEntry(queue,candidate))return true;
        }else{
            for(int i=1;i<=n;i++){
                int next=(index+n+i*direction)%n;
                if(!skipped.get(next) && selectEntry(queue,next))return true;
            }
        }
        clear();
        problem="歌单里暂时没有可播放的歌曲，请检查连接和歌曲文件";
        return false;
    }
    void step(int delta) {
        int n=queue.length();
        if(n==0)return;
        if(mixed){
            skipped.clear();
            direction=delta;
            advancePlaylist();
            return;
        }
        int shift=mode==1 && n>1 ? 1+random.nextInt(n-1) : delta;
        select(queue,(index+n+shift)%n,source,0,cloudSource);
    }
    void play(){
        if(player==null)return;
        wanted=true; resume=false;
        if(!ready)return;
        if(audio.requestAudioFocus(focus)!=AudioManager.AUDIOFOCUS_REQUEST_GRANTED) {
            problem="其他应用正在使用音频"; pause(); return;
        }
        try{ player.start(); publish(); }catch(Exception e){ failed(); }
    }
    void pause(){
        wanted=false; resume=false;
        if(player!=null){
            try{ if(ready && player.isPlaying()) player.pause(); publish(); }catch(Exception e){ failed(); }
        }
    }
    void seek(long ms){
        if(ready) { player.seekTo(Math.max(0,ms),MediaPlayer.SEEK_CLOSEST); publish(); }
    }
    void setVolume(int v){
        volume=Math.max(0,Math.min(100,v));
        if(ready) player.setVolume(volume/100f,volume/100f);
    }
    void control(String op,int value){
        switch(op){
        case "play": play(); break;
        case "pause": pause(); break;
        case "prev": step(-1); break;
        case "next": step(1); break;
        case "seek": seek(value); break;
        case "volume": setVolume(value); break;
        case "mode": mode=(mode+1)%3; break;
        }
    }
    JSONObject state() throws JSONException {
        JSONObject t=queue.optJSONObject(index);
        JSONObject o=new JSONObject().put("position",ready?player.getCurrentPosition():0)
            .put("duration",ready?Math.max(0,player.getDuration()):0).put("playing",wanted)
            .put("mode",new String[]{"loop","shuffle","repeat"}[mode]).put("volume",volume)
            .put("loading",player!=null && !ready).put("errorText",problem);
        problem="";
        if(t!=null) o.put("title",t.optString("title")).put("artist",t.optString("artist")).put("id",t.optString("id"))
            .put("source",source!=null?"pc":cloudSource!=null?"server":"phone");
        return o;
    }
    private void publish() {
        JSONObject t=queue.optJSONObject(index);
        if(t==null) return;
        String title=t.optString("title"), artist=t.optString("artist");
        session.setMetadata(new MediaMetadata.Builder().putString(MediaMetadata.METADATA_KEY_TITLE,title)
                .putString(MediaMetadata.METADATA_KEY_ARTIST,artist)
                .putLong(MediaMetadata.METADATA_KEY_DURATION,ready?player.getDuration():0).build());
        int status=!ready ? PlaybackState.STATE_BUFFERING : wanted ? PlaybackState.STATE_PLAYING : PlaybackState.STATE_PAUSED;
        session.setPlaybackState(new PlaybackState.Builder().setActions(PlaybackState.ACTION_PLAY|PlaybackState.ACTION_PAUSE|
                PlaybackState.ACTION_PLAY_PAUSE|PlaybackState.ACTION_SKIP_TO_NEXT|PlaybackState.ACTION_SKIP_TO_PREVIOUS|
                PlaybackState.ACTION_SEEK_TO|PlaybackState.ACTION_STOP)
                .setState(status,ready?player.getCurrentPosition():0,wanted && ready?1:0).build());
        Intent open=new Intent(this,MainActivity.class);
        PendingIntent back=PendingIntent.getActivity(this,0,open,PendingIntent.FLAG_IMMUTABLE|PendingIntent.FLAG_UPDATE_CURRENT);
        session.setSessionActivity(back);
        Notification n=new Notification.Builder(this,"player")
                .setSmallIcon(android.R.drawable.ic_media_play).setContentTitle(title).setContentText(artist)
                .setContentIntent(back).setOnlyAlertOnce(true).setOngoing(wanted)
                .setStyle(new Notification.MediaStyle().setMediaSession(session.getSessionToken())).build();
        startForeground(51,n);
    }
    @Override public void onDestroy(){
        releasePlayer();
        preparation.shutdownNow();
        audio.abandonAudioFocusRequest(focus);
        session.release();
        unregisterReceiver(noisy);
        super.onDestroy();
    }
}
