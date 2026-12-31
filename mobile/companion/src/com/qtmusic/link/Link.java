package com.qtmusic.link;

import java.io.*;
import org.json.JSONObject;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import java.util.Locale;
import javax.net.ssl.*;

// Pairing accepts only a self-signed leaf. The desktop user verifies the two
// displays before granting access. Subsequent sockets pin that exact leaf.
final class Link {
    static final int PORT = 42965;
    final String host;
    private final int port;
    private volatile byte[] certificate;
    private final SSLSocketFactory factory;
    volatile String token;
    private String libraryId;
    // Legacy desktops have only a per-listener certificate. Never match by IP alone.
    void identify(String id) throws Exception {
        if(libraryId==null)libraryId=id.isEmpty()
            ?"tls:"+MusicServer.hex(MessageDigest.getInstance("SHA-256").digest(certificate))
            :"library:"+id;
    }
    String library(){return libraryId;}
    volatile boolean closed;

    static boolean privateAddress(String ip) {
        if (!ip.matches("[0-9]{1,3}(\\.[0-9]{1,3}){3}")) return false;
        try { return InetAddress.getByName(ip).isSiteLocalAddress(); }
        catch (Exception e) { return false; }
    }

    Link(String ip) throws Exception {
        this(ip, PORT);
    }
    Link(String ip, int port) throws Exception {
        host = ip;
        this.port = port;
        SSLContext context = SSLContext.getInstance("TLS");
        context.init(null, new TrustManager[]{new X509TrustManager() {
            public X509Certificate[] getAcceptedIssuers() { return new X509Certificate[0]; }
            public void checkClientTrusted(X509Certificate[] c, String t) throws CertificateException {
                throw new CertificateException();
            }
            public void checkServerTrusted(X509Certificate[] c, String t) throws CertificateException {
                if (c == null || c.length != 1) throw new CertificateException();
                try {
                    c[0].verify(c[0].getPublicKey());
                    byte[] next = c[0].getEncoded();
                    if (certificate == null) certificate = next;
                    else if (!MessageDigest.isEqual(certificate,next)) throw new CertificateException("changed");
                } catch (Exception ex) { throw new CertificateException(ex); }
            }
        }}, null);
        factory = context.getSocketFactory();
    }
    String verification() throws Exception {
        MessageDigest h = MessageDigest.getInstance("SHA-256");
        h.update(certificate);
        byte[] hash = h.digest(token.getBytes(StandardCharsets.US_ASCII));
        long code = 0;
        for (int i=0; i<4; i++) code = code*256 + (hash[i]&255);
        return String.format(Locale.ROOT,"%06d",code%1000000);
    }
    static final int LEGACY_PART = 384 * 1024;
    private static final int MAX_PART = 4 * LEGACY_PART;
    private volatile int partBytes = LEGACY_PART;
    int partBytes() { return partBytes; }

    // One caller owns a wire until its complete response (including binary
    // data) was consumed. Playback never queues behind a file upload.
    private final java.util.ArrayDeque<Wire> idle = new java.util.ArrayDeque<>();
    private final class Wire implements Closeable {
        final SSLSocket socket;
        final OutputStream out;
        final DataInputStream in;
        long returnedAt;
        Wire() throws IOException {
            socket=(SSLSocket)factory.createSocket();
            try {
                socket.connect(new InetSocketAddress(host,port),3000);
                socket.setSoTimeout(7500);
                socket.setTcpNoDelay(true);
                socket.startHandshake();
                out=socket.getOutputStream();
                in=new DataInputStream(new BufferedInputStream(socket.getInputStream(),65536));
            } catch (IOException | RuntimeException e) {
                close();
                throw e;
            }
        }
        JSONObject send(byte[] header,byte[] payload) throws Exception {
            out.write(header);
            if(payload!=null)out.write(payload);
            out.flush();
            ByteArrayOutputStream line=new ByteArrayOutputStream();
            while(line.size()<300000){
                int b=in.read();
                if(b<0)throw new EOFException();
                if(b=='\n')return new JSONObject(line.toString("UTF-8"));
                line.write(b);
            }
            throw new IOException("oversized response");
        }
        public void close(){try{socket.close();}catch(IOException ignored){}}
    }
    private Wire takeWire(){
        for(;;){
            Wire wire;
            synchronized(idle){wire=idle.pollFirst();}
            if(wire==null)return null;
            if(System.nanoTime()-wire.returnedAt < 9_000_000_000L)return wire;
            wire.close();
        }
    }
    private void recycle(Wire wire){
        synchronized(idle){
            if(!closed && idle.size()<3){
                wire.returnedAt=System.nanoTime();
                idle.addFirst(wire);
                return;
            }
        }
        wire.close();
    }
    void close(){
        closed=true;
        // reset() runs on the UI thread. TLS shutdown may block.
        new Thread(()->{
            Wire wire;
            while((wire=takeWire())!=null)wire.close();
        },"QtMusic-link-close").start();
    }
    interface Reader<T> { T receive(JSONObject header, DataInputStream body) throws Exception; }

    <T> T exchange(JSONObject request, byte[] payload, Reader<T> reader) throws Exception {
        String op=request.getString("op");
        // Only repeatable operations may retry a stale connection. File parts
        // are acknowledged by their transfer UUID and exact byte offset.
        boolean reusable=op.equals("audio")||op.equals("stat")||op.equals("put")
            ||op.equals("list")||op.equals("state");
        if(reusable)request.put("keepAlive",true);
        if(token!=null)request.put("token",token);
        byte[] header=(request.toString()+"\n").getBytes(StandardCharsets.UTF_8);
        Wire previous=reusable?takeWire():null;
        for(int attempt=0;;attempt++){
            Wire wire=attempt==0?previous:null;
            boolean keep=false;
            try{
                if(closed&&!op.equals("disconnect"))throw new InterruptedIOException();
                if(wire==null)wire=new Wire();
                JSONObject reply;
                try {
                    reply=wire.send(header,payload);
                } catch(IOException e){
                    if(wire!=previous || closed || e instanceof SocketTimeoutException)throw e;
                    continue;
                }
                T answer=reader.receive(reply,wire.in);
                keep=reusable && reply.optBoolean("keepAlive") && !reply.has("error");
                if(keep){
                    int limit=reply.optInt("maxPart",LEGACY_PART);
                    partBytes=Math.max(LEGACY_PART,Math.min(limit,MAX_PART)/LEGACY_PART*LEGACY_PART);
                }
                return answer;
            } finally {
                if(wire!=null){
                    if(keep)recycle(wire);
                    else wire.close();
                }
            }
        }
    }
}
