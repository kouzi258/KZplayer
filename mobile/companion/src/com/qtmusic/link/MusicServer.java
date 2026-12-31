package com.qtmusic.link;

import android.content.SharedPreferences;
import android.net.Uri;
import android.util.Base64;
import com.qtmusic.mobile.CredentialCipher;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.cert.*;
import java.util.Locale;
import java.util.UUID;
import javax.net.ssl.*;
import org.json.*;

/** A paired Fastify endpoint. Credentials never cross the WebView bridge. */
final class MusicServer {
    static final class Problem extends IOException {
        final int status;
        Problem(String message){ this(0,message); }
        Problem(int status,String message){super(message);this.status=status;}
    }
    private static final String KEY="directDevice.v1";
    private final SSLSocketFactory sockets;
    private final HostnameVerifier verifier;
    final String address;
    private final String host;
    private volatile String fingerprint;
    private String device="", serverId="", name="";
    private volatile JSONObject account;
    volatile boolean closed;
    private final Object loginLock=new Object();

    MusicServer(String input,String expected) throws Exception {
        String[] parts=input.trim().replaceFirst("^https://","").replaceFirst("/$","").split(":",-1);
        host=parts[0];
        if(parts.length>2 || !Link.privateAddress(host))throw new Problem("请输入局域网 IPv4 地址和端口");
        int port;
        try{port=parts.length==2?Integer.parseInt(parts[1]):9001;}catch(Exception e){port=0;}
        if(port<1 || port>65535)throw new Problem("端口应为 1 到 65535");
        address=host+":"+port;
        fingerprint=expected;
        // Android keys its HTTPS connection pool by verifier identity. Keep
        // one verifier and one pinned socket factory per paired server.
        verifier=(candidate,session)->host.equals(candidate)&&!fingerprint.isEmpty();
        SSLContext tls=SSLContext.getInstance("TLS");
        tls.init(null,new TrustManager[]{new X509TrustManager(){
            public X509Certificate[] getAcceptedIssuers(){return new X509Certificate[0];}
            public void checkClientTrusted(X509Certificate[] chain,String auth)throws CertificateException{throw new CertificateException();}
            public void checkServerTrusted(X509Certificate[] chain,String auth)throws CertificateException{
                try{
                    if(chain==null || chain.length==0)throw new CertificateException();
                    chain[0].checkValidity();
                    String actual=hex(MessageDigest.getInstance("SHA-256").digest(chain[0].getEncoded()));
                    synchronized(MusicServer.this){
                        if(fingerprint.isEmpty())fingerprint=actual;
                        else if(!actual.equals(fingerprint))throw new CertificateException("changed");
                    }
                }catch(Exception e){throw new CertificateException(e);}
            }
        }},null);
        sockets=tls.getSocketFactory();
    }
    static String hex(byte[] bytes){
        StringBuilder s=new StringBuilder();
        for(byte b:bytes)s.append(String.format(Locale.ROOT,"%02x",b&255));
        return s.toString();
    }
    static String message(Exception e){
        if(e instanceof Problem)return e.getMessage();
        if(e instanceof SSLException)return "服务器证书校验失败，请核对地址和指纹";
        if(e instanceof SocketTimeoutException)return "连接超时，请检查局域网";
        if(e instanceof JSONException)return "服务器返回的数据不完整，请检查版本";
        return "连接失败，请检查局域网、地址和端口";
    }
    private HttpsURLConnection connect(String path,String bearer)throws Exception {
        if(closed)throw new Problem("服务器已断开");
        HttpsURLConnection c=(HttpsURLConnection)new URL("https://"+address+path).openConnection(Proxy.NO_PROXY);
        c.setSSLSocketFactory(sockets);
        c.setHostnameVerifier(verifier);
        c.setConnectTimeout(5500);c.setReadTimeout(15000);
        c.setInstanceFollowRedirects(false);c.setUseCaches(false);
        c.setRequestProperty("Accept-Encoding","identity");
        if(!bearer.isEmpty())c.setRequestProperty("Authorization","Bearer "+bearer);
        return c;
    }
    private static Problem rejected(int status){
        switch(status){
        case 401: case 403:return new Problem(status,"授权已失效，请重新登录或配对");
        case 404:return new Problem(status,"歌曲或接口不存在，请刷新或更新服务器");
        case 409:return new Problem(status,"配对码无效或文件已变化，请重新核对");
        case 410:return new Problem(status,"上传断点已过期，请重新添加文件");
        case 413:return new Problem(status,"文件过大，已超过服务器限制");
        case 415:return new Problem(status,"服务器不支持此音频格式");
        case 429:return new Problem(status,"已达到服务器配额或请求过于频繁");
        default:return new Problem(status,"服务器请求失败（HTTP "+status+"）");
        }
    }
    private JSONObject response(HttpsURLConnection c)throws Exception{
        int status=c.getResponseCode();
        if(status<200 || status>=300)throw rejected(status);
        try(InputStream in=c.getInputStream();ByteArrayOutputStream bytes=new ByteArrayOutputStream()){
            byte[] buf=new byte[8192];
            for(int n;(n=in.read(buf))!=-1;){
                if(bytes.size()+n>2097152)throw new Problem("服务器响应过大");
                bytes.write(buf,0,n);
            }
            return new JSONObject(bytes.toString("UTF-8")).getJSONObject("payload");
        }
    }
    private JSONObject json(String path,String bearer,JSONObject body)throws Exception{
        HttpsURLConnection c=connect(path,bearer);
        try{
            if(body!=null){
                byte[] bytes=body.toString().getBytes(StandardCharsets.UTF_8);
                c.setDoOutput(true);c.setRequestMethod("POST");c.setFixedLengthStreamingMode(bytes.length);
                c.setRequestProperty("Content-Type","application/json");
                try(OutputStream out=c.getOutputStream()){out.write(bytes);}
            }
            return response(c);
        }finally{c.disconnect();}
    }
    void inspect()throws Exception{
        JSONObject info=json("/connection/info","",null);
        if(!fingerprint.equals(info.getString("certificateFingerprint").replace(":","").toLowerCase(Locale.ROOT))
            || info.optInt("protocolVersion")!=1)throw new Problem("服务器身份或协议版本不匹配");
        if(!serverId.isEmpty() && !serverId.equals(info.getString("serverId")))throw new Problem("服务器身份已改变，请重新配对");
        serverId=info.getString("serverId");name=info.optString("displayName","QtMusic");
    }
    void pair(String code)throws Exception {
        if(fingerprint.isEmpty()||serverId.isEmpty()||!code.matches("[0-9]{6}"))throw new Problem("请核对指纹并输入六位配对码");
        device=json("/connection/pair","",new JSONObject().put("protocolVersion",1)
            .put("displayName","QtMusic Android").put("deviceId",UUID.randomUUID().toString()).put("code",code)).getString("token");
    }
    boolean paired(){return !device.isEmpty()&&!closed;}
    String identity(){return serverId;}
    String transferTarget(){return serverId+"@"+fingerprint;}
    String user(){JSONObject a=account;return a==null?"":a.optString("userId");}
    JSONObject status()throws JSONException{
        JSONObject a=account;
        return new JSONObject().put("address",address).put("name",name).put("pin",fingerprint)
            .put("paired",paired()).put("account",a==null?"":a.optString("username"));
    }
    boolean save(SharedPreferences prefs)throws Exception {
        String data=new JSONObject().put("pin",fingerprint).put("address",address).put("id",serverId)
            .put("device",device).put("name",name).toString();
        String sealed=CredentialCipher.seal(Base64.encodeToString(data.getBytes(StandardCharsets.UTF_8),Base64.NO_WRAP),KEY);
        prefs.edit().putString(KEY,sealed).putString("serverAddress",address).apply();
        return sealed!=null;
    }
    static MusicServer restore(SharedPreferences prefs)throws Exception{
        String saved=prefs.getString(KEY,"");
        if(saved.isEmpty())return null;
        String plain=CredentialCipher.open(saved,KEY);
        if(plain==null)throw new Problem("设备凭据不可用，请重新配对");
        JSONObject data=new JSONObject(new String(Base64.decode(plain,Base64.NO_WRAP),StandardCharsets.UTF_8));
        MusicServer s=new MusicServer(data.getString("address"),data.getString("pin"));
        if(s.fingerprint.length()!=64)throw new Problem("请重新配对服务器");
        s.serverId=data.getString("id");s.device=data.getString("device");s.name=data.getString("name");
        return s;
    }
    static void forget(SharedPreferences prefs){prefs.edit().remove(KEY).apply();}
    void login(String user,String pass)throws Exception{
        synchronized(loginLock){
            try{account=json("/v1/session/login",device,new JSONObject().put("username",user).put("password",pass));}
            catch(Problem p){if(p.status==401)throw new Problem("请检查用户名、密码和设备配对状态");throw p;}
        }
    }
    void logout()throws Exception {
        synchronized(loginLock){
            JSONObject old=account;account=null;
            if(old!=null)json("/v1/session/logout",old.getString("accessToken"),new JSONObject());
        }
    }
    private String access(String owner)throws Exception{
        synchronized(loginLock){
            if(owner.isEmpty()||!owner.equals(user()))throw new Problem("请先登录原服务器账户");
            if(account.getLong("accessExpiresAtMs")<System.currentTimeMillis()+15000){
                try{account=json("/v1/session/refresh",account.getString("refreshToken"),new JSONObject());}
                catch(Problem e){if(e.status==401)account=null;throw e;}
            }
            return account.getString("accessToken");
        }
    }
    JSONArray page(String q,int offset)throws Exception{
        String path=q.isEmpty()?"/media/list?":"/media/search?keyword="+Uri.encode(q)+"&";
        JSONArray a=json(path+"limit=60&offset="+offset,device,null).getJSONArray("list");
        JSONArray rows=new JSONArray();
        for(int i=0;i<a.length();i++){
            JSONObject t=a.getJSONObject(i);
            String id=t.getString("music_id");
            rows.put(new JSONObject().put("id",id).put("title",t.optString("title"))
                .put("artist",t.optString("artist")).put("album",t.optString("album"))
                .put("size",t.getLong("file_size")).put("quality",t.optString("quality"))
                .put("hash",t.optString("content_hash")).put("etag",t.getString("etag")));
        }
        return rows;
    }

    static final int UPLOAD_UNIT=1024*1024;
    private static final int LARGE_PART=4*UPLOAD_UNIT;
    interface DownloadSink { void write(byte[] data,int count)throws Exception; }

    private DataInputStream openRange(JSONObject track,long offset,long count,boolean saving)throws Exception{
        long total=track.getLong("size");
        if(offset<0 || count<=0 || offset>total-count)throw new Problem("文件长度异常");
        HttpsURLConnection c=connect((saving?"/media/download/":"/media/stream/")+Uri.encode(track.getString("id")),device);
        try{
            String range=offset+"-"+(offset+count-1);
            c.setRequestProperty("Range","bytes="+range);
            int code=c.getResponseCode();
            if(code!=206)throw rejected(code);
            if(!("bytes "+range+"/"+total).equals(c.getHeaderField("Content-Range")) ||
               !track.getString("etag").equals(c.getHeaderField("ETag")))throw new Problem("音频已更新，请刷新曲库后重新下载");
            return new DataInputStream(c.getInputStream());
        }catch(Exception e){c.disconnect();throw e;}
    }
    private byte[] audioBlock(JSONObject track,long offset)throws Exception{
        int n=(int)Math.min(track.getLong("size")-offset,BufferedAudioSource.BLOCK);
        try(DataInputStream in=openRange(track,offset,n,false)){
            byte[] bytes=new byte[n];
            in.readFully(bytes);
            return bytes;
        }
    }
    // The HTTP range starts at the last confirmed byte. Stream it to the task
    // file in small writes, without allocating a buffer the size of the song.
    void download(JSONObject track,long offset,DownloadSink sink)throws Exception{
        long remaining=track.getLong("size")-offset;
        try(DataInputStream in=openRange(track,offset,remaining,true)){
            byte[] buffer=new byte[65536];
            while(remaining>0){
                int n=(int)Math.min(remaining,buffer.length);
                in.readFully(buffer,0,n);
                sink.write(buffer,n);
                remaining-=n;
            }
        }
    }
    JSONObject upload(String owner,String id,String filename,long offset,long total,byte[] bytes)throws Exception{
        HttpsURLConnection c=connect("/v1/uploads/parts",access(owner));
        try{
            String boundary="QtMusic"+UUID.randomUUID().toString();
            byte[] header=("--"+boundary+"\r\nContent-Disposition: form-data; name=\"file\"; filename=\""+
                filename+"\"\r\nContent-Type: application/octet-stream\r\n\r\n").getBytes(StandardCharsets.UTF_8);
            byte[] tail=("\r\n--"+boundary+"--\r\n").getBytes(StandardCharsets.US_ASCII);
            c.setDoOutput(true);c.setRequestMethod("POST");
            c.setRequestProperty("Content-Type","multipart/form-data; boundary="+boundary);
            c.setRequestProperty("X-QtMusic-Transfer",id);
            c.setRequestProperty("X-QtMusic-Offset",Long.toString(offset));
            c.setRequestProperty("X-QtMusic-Total",Long.toString(total));
            if(bytes.length>UPLOAD_UNIT)c.setRequestProperty("X-QtMusic-Part-Size",Integer.toString(LARGE_PART));
            c.setFixedLengthStreamingMode(header.length+bytes.length+tail.length);
            try(OutputStream out=c.getOutputStream()){out.write(header);out.write(bytes);out.write(tail);}
            JSONObject answer=response(c);
            long pos=answer.getLong("received_bytes");
            if(pos<0||pos>total||pos==offset || (pos<total && pos%UPLOAD_UNIT!=0) ||
               !(pos==total?"pending_review":"receiving").equals(answer.optString("status")))
                throw new Problem("未收到有效的上传回执");
            // Start each job with a legacy request. Increase the wire size only
            // when the actual server has explicitly advertised support.
            return answer.put("nextPartBytes",c.getHeaderFieldInt("X-QtMusic-Max-Part",0)==LARGE_PART
                ? LARGE_PART : UPLOAD_UNIT);
        } finally {c.disconnect();}
    }
    void discard(String owner,String id)throws Exception{
        HttpsURLConnection c=connect("/v1/uploads/parts/"+Uri.encode(id),access(owner));
        try{c.setRequestMethod("DELETE");response(c);}finally{c.disconnect();}
    }

    static final class Stream extends BufferedAudioSource {
        private final MusicServer server;
        private final JSONObject song;
        Stream(MusicServer server,JSONObject song){
            super(song.optLong("size",-1));
            this.server=server;
            this.song=song;
        }
        @Override boolean connected(){ return !server.closed; }
        @Override byte[] fetch(long offset)throws Exception{ return server.audioBlock(song,offset); }
    }
}
