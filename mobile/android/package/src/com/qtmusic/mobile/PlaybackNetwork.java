package com.qtmusic.mobile;

import android.content.Context;
import android.net.Uri;
import android.os.SystemClock;
import android.util.Base64;
import androidx.media3.common.util.UnstableApi;
import androidx.media3.datasource.DataSource;
import androidx.media3.datasource.DataSpec;
import androidx.media3.datasource.TransferListener;
import androidx.media3.datasource.okhttp.OkHttpDataSource;
import java.io.File;
import java.io.IOException;
import java.io.InterruptedIOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.security.MessageDigest;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.TimeUnit;
import javax.net.ssl.SSLContext;
import javax.net.ssl.TrustManager;
import javax.net.ssl.X509TrustManager;
import okhttp3.HttpUrl;
import okhttp3.OkHttpClient;
import okhttp3.Request;
import okhttp3.RequestBody;
import okhttp3.Response;
import org.json.JSONObject;

/** Service-side transport: no Qt event loop or Activity is needed to open the next song. */
@UnstableApi
final class PlaybackNetwork {
    private final File credentialFile;
    private final String serverId, scope, recordId;
    private final Map<String, Uri> resolved = new ConcurrentHashMap<>();
    private volatile String quality = "auto";
    private volatile boolean emergency;
    private volatile double throughputKbps;
    private volatile int rebuffers;
    private String credentialDigest = "";
    private Grant cachedGrant;
    private volatile boolean closed;

    PlaybackNetwork(Context context, String root, String serverId, String scope) throws Exception {
        File dataRoot = new File(root).getCanonicalFile();
        String appRoot = new File(context.getApplicationInfo().dataDir).getCanonicalPath();
        if (!dataRoot.getPath().equals(appRoot) && !dataRoot.getPath().startsWith(appRoot + File.separator)) throw new IOException("Invalid data root");
        this.serverId = serverId;
        this.scope = scope;
        recordId = hex(MessageDigest.getInstance("SHA-256").digest(serverId.getBytes(StandardCharsets.UTF_8)));
        credentialFile = new File(dataRoot, "credentials/devices/" + recordId + ".secure");
    }
    void setQuality(String value) { quality = value; resolved.clear(); }
    void beginTrack() { emergency = false; rebuffers = 0; }
    void noteRebuffer() { rebuffers = Math.min(100, rebuffers + 1); }
    void downgrade() { emergency = true; resolved.clear(); }
    private static String hex(byte[] bytes) {
        StringBuilder text = new StringBuilder();
        for (byte value : bytes) text.append(String.format(java.util.Locale.ROOT, "%02x", value & 255));
        return text.toString();
    }
    synchronized void close() {
        closed = true;
        invalidateGrant();
    }
    private void invalidateGrant() {
        if (cachedGrant != null) {
            cachedGrant.revoked = true;
            cachedGrant.client.dispatcher().cancelAll();
            cachedGrant.client.connectionPool().evictAll();
        }
        cachedGrant = null;
        credentialDigest = "";
        resolved.clear();
    }
    private synchronized Grant grant() throws IOException {
        try {
            if (closed) throw new InterruptedIOException();
            if (credentialFile.length() <= 0 || credentialFile.length() > 256 * 1024 + 64)
                throw new IOException("Pairing required");
            byte[] record = Files.readAllBytes(credentialFile.toPath());
            if (record.length > 256 * 1024 + 64) throw new IOException("Pairing record too large");
            String digest = hex(MessageDigest.getInstance("SHA-256").digest(record));
            if (cachedGrant != null && credentialDigest.equals(digest)) return cachedGrant;
            String opened = CredentialCipher.open(Base64.encodeToString(record, Base64.NO_WRAP),
                    "qtmusic/device/v1/" + recordId);
            if (opened == null) throw new IOException("Pairing unavailable");
            JSONObject value = new JSONObject(new String(Base64.decode(opened, Base64.NO_WRAP), StandardCharsets.UTF_8));
            if (value.optInt("version") != 1 || !serverId.equals(value.optString("serverId")))
                throw new IOException("Pairing identity mismatch");
            Grant replacement = new Grant(value);
            invalidateGrant();
            cachedGrant = replacement;
            credentialDigest = digest;
            return replacement;
        } catch (IOException failure) { throw failure; }
        catch (Exception failure) { throw new IOException("无法读取配对凭据，请重新绑定服务器"); }
    }
    private static final class Grant {
        final HttpUrl base;
        final String fingerprint;
        final OkHttpClient client;
        volatile boolean revoked;
        Grant(JSONObject value) throws Exception {
            base = HttpUrl.get(value.getString("baseUrl"));
            fingerprint = value.getString("certificateSha256").toLowerCase(java.util.Locale.ROOT);
            String token = new String(Base64.decode(value.getString("bearerToken"), Base64.NO_WRAP), StandardCharsets.UTF_8);
            if (!base.isHttps() || !base.username().isEmpty() || !base.password().isEmpty()
                    || base.query() != null || base.fragment() != null || !base.encodedPath().equals("/")
                    || !fingerprint.matches("[0-9a-f]{64}") || token.isEmpty() || token.contains("\r") || token.contains("\n"))
                throw new IOException("Invalid pairing record");
            X509TrustManager trust = new X509TrustManager() {
                @Override public X509Certificate[] getAcceptedIssuers() { return new X509Certificate[0]; }
                @Override public void checkClientTrusted(X509Certificate[] chain, String type) throws CertificateException {
                    throw new CertificateException("Client certificates are not supported");
                }
                @Override public void checkServerTrusted(X509Certificate[] chain, String type) throws CertificateException {
                    try {
                        if (chain == null || chain.length == 0) throw new CertificateException("Missing certificate");
                        chain[0].checkValidity();
                        String actual = hex(MessageDigest.getInstance("SHA-256").digest(chain[0].getEncoded()));
                        if (!MessageDigest.isEqual(actual.getBytes(StandardCharsets.US_ASCII), fingerprint.getBytes(StandardCharsets.US_ASCII)))
                            throw new CertificateException("Paired certificate changed");
                    } catch (CertificateException failure) { throw failure; }
                    catch (Exception failure) { throw new CertificateException("Certificate verification failed"); }
                }
            };
            SSLContext tls = SSLContext.getInstance("TLS");
            tls.init(null, new TrustManager[]{trust}, null);
            client = new OkHttpClient.Builder()
                    .sslSocketFactory(tls.getSocketFactory(), trust)
                    // The explicitly paired leaf certificate is the trust anchor, including LAN IP certificates.
                    .hostnameVerifier((host, session) -> {
                        try {
                            return host.equals(base.host()) && fingerprint.equals(hex(MessageDigest.getInstance("SHA-256")
                                    .digest(session.getPeerCertificates()[0].getEncoded())));
                        } catch (Exception failure) { return false; }
                    })
                    .followRedirects(false).followSslRedirects(false)
                    .connectTimeout(12, TimeUnit.SECONDS).readTimeout(20, TimeUnit.SECONDS)
                    .addInterceptor(chain -> {
                        if (revoked) throw new InterruptedIOException();
                        if (!sameOrigin(chain.request().url())) throw new IOException("Cross-origin media rejected");
                        return chain.proceed(chain.request().newBuilder().header("Authorization", "Bearer " + token).build());
                    }).build();
        }
        boolean sameOrigin(HttpUrl url) {
            return url.isHttps() && url.host().equals(base.host()) && url.port() == base.port()
                    && url.username().isEmpty() && url.password().isEmpty() && url.fragment() == null;
        }
    }
    private Uri resolve(DataSpec spec, Grant grant) throws IOException {
        Uri logical = spec.uri;
        if (!"qtmusic".equals(logical.getScheme()) || !"audio".equals(logical.getHost())
                || logical.getPathSegments().size() != 1 || !scope.equals(logical.getQueryParameter("scope")))
            throw new IOException("Media scope mismatch");
        String mediaId = logical.getLastPathSegment();
        String profile = emergency && quality.equals("auto") ? "speech-saver" : quality;
        String key = grant.base + ":" + grant.fingerprint + ":" + profile + ":" + mediaId;
        Uri cached = resolved.get(key);
        if (cached != null) return cached;
        if (profile.equals("original")) {
            return Uri.parse(grant.base.newBuilder().addPathSegments("media/stream").addPathSegment(mediaId).build().toString());
        }
        long deadline = SystemClock.elapsedRealtime() + 45000;
        try {
            HttpUrl endpoint = grant.base.newBuilder().addPathSegments("media/representations")
                    .addPathSegment(mediaId).addPathSegment(profile).addPathSegment("prepare").build();
            JSONObject hints = new JSONObject().put("throughput_kbps", throughputKbps).put("rebuffer_count", rebuffers);
            String body = new JSONObject().put("network", hints).toString();
            while (SystemClock.elapsedRealtime() < deadline) {
                if (closed || Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
                Request request = new Request.Builder().url(endpoint)
                        .post(RequestBody.create(okhttp3.MediaType.get("application/json"), body)).build();
                int delay;
                okhttp3.Call call = grant.client.newCall(request);
                call.timeout().timeout(Math.max(1, Math.min(12000, deadline - SystemClock.elapsedRealtime())), TimeUnit.MILLISECONDS);
                try (Response response = call.execute()) {
                    if (response.body() == null || response.body().contentLength() > 256 * 1024)
                        throw new IOException("Invalid representation response");
                    // Bound unknown-length responses as well as Content-Length responses.
                    okio.BufferedSource source = response.body().source();
                    source.request(256 * 1024 + 1);
                    if (source.getBuffer().size() > 256 * 1024) throw new IOException("Representation response too large");
                    JSONObject payload = new JSONObject(source.readUtf8()).optJSONObject("payload");
                    if (payload == null) throw new IOException("Invalid representation envelope");
                    if (response.code() == 200 && "ready".equals(payload.optString("state"))) {
                        JSONObject representation = payload.getJSONObject("representation");
                        String actual = representation.getString("profile");
                        if (!actual.equals("balanced") && !actual.equals("data-saver") && !actual.equals("speech-saver"))
                            throw new IOException("Unexpected representation profile");
                        HttpUrl content = grant.base.resolve(representation.getString("content_url"));
                        HttpUrl expected = grant.base.newBuilder().addPathSegments("media/representations")
                                .addPathSegment(mediaId).addPathSegment(actual).addPathSegment("content").build();
                        if (!mediaId.equals(representation.getString("media_id")) || content == null
                                || !grant.sameOrigin(content) || !expected.equals(content)) throw new IOException("Untrusted representation URL");
                        Uri selected = Uri.parse(content.toString());
                        if (resolved.size() > 1000) resolved.clear();
                        resolved.put(key, selected);
                        return selected;
                    }
                    if (response.code() != 202 || !"preparing".equals(payload.optString("state")))
                        throw new IOException("低码率音频不可用，请检查服务器转码配置");
                    delay = Math.max(1, Math.min(5, payload.optInt("retry_after_seconds", 2)));
                }
                Thread.sleep(delay * 1000L);
            }
            throw new IOException("低码率音频准备超时，请稍后重试");
        } catch (InterruptedException failure) { Thread.currentThread().interrupt(); throw new InterruptedIOException(); }
        catch (IOException failure) { throw failure; }
        catch (Exception failure) { throw new IOException("无法解析服务器音频响应"); }
    }
    DataSource createSource() {
        return new DataSource() {
            private final List<TransferListener> listeners = new ArrayList<>();
            private DataSource upstream;
            private Uri selected;
            private String entityTag;
            private long started, bytes;
            @Override public long open(DataSpec spec) throws IOException {
                Grant credentials = grant();
                // Keep one rendition for this media period, including byte-range reopens/seeks.
                // Quality changes take effect only when a new period is created.
                if (selected == null) selected = resolve(spec, credentials);
                if (closed || credentials.revoked) throw new InterruptedIOException();
                if (!credentials.sameOrigin(HttpUrl.get(selected.toString()))) throw new IOException("Media origin changed");
                upstream = new OkHttpDataSource.Factory(credentials.client).setUserAgent("QtMusic-Android/0.1").createDataSource();
                for (TransferListener listener : listeners) upstream.addTransferListener(listener);
                started = SystemClock.elapsedRealtime();
                bytes = 0;
                DataSpec request = spec.withUri(selected);
                if (entityTag != null) {
                    java.util.HashMap<String, String> headers = new java.util.HashMap<>(request.httpRequestHeaders);
                    headers.put("If-Range", entityTag);
                    request = request.withRequestHeaders(headers);
                }
                long length = upstream.open(request);
                String observed = null;
                for (Map.Entry<String, List<String>> header : upstream.getResponseHeaders().entrySet()) {
                    if ("ETag".equalsIgnoreCase(header.getKey()) && !header.getValue().isEmpty()) observed = header.getValue().get(0);
                }
                if (entityTag != null && !entityTag.equals(observed)) throw new IOException("音频版本已改变，请重新播放");
                entityTag = observed;
                return length;
            }
            @Override public int read(byte[] buffer, int offset, int length) throws IOException {
                if (upstream == null) throw new IOException("Media source is closed");
                int count = upstream.read(buffer, offset, length);
                if (count > 0) bytes += count;
                return count;
            }
            @Override public Uri getUri() { return upstream == null ? null : upstream.getUri(); }
            @Override public Map<String, List<String>> getResponseHeaders() {
                return upstream == null ? Collections.emptyMap() : upstream.getResponseHeaders();
            }
            @Override public void addTransferListener(TransferListener listener) { listeners.add(listener); }
            @Override public void close() throws IOException {
                try { if (upstream != null) upstream.close(); }
                finally {
                    upstream = null;
                    long elapsed = SystemClock.elapsedRealtime() - started;
                    if (bytes > 32768 && elapsed > 0) throughputKbps = Math.min(1_000_000, bytes * 8.0 / elapsed);
                }
            }
        };
    }
}
