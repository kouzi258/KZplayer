package com.qtmusic.link;

import android.media.MediaDataSource;
import java.io.IOException;
import java.io.InterruptedIOException;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.concurrent.*;

/**
 * A single network worker owns the streaming connection. Decoder reads use
 * aligned blocks so looking up tags at the end does not discard the intro.
 * No network I/O or waiting for a read holds the lock used by close().
 */
abstract class BufferedAudioSource extends MediaDataSource {
    static final int BLOCK = 384 * 1024;
    private static final int AHEAD = 2, MAX_BLOCKS = 5;
    private final Object reader = new Object();
    private final LinkedHashMap<Long,FutureTask<byte[]>> blocks =
        new LinkedHashMap<>(8, 0.75f, true);
    private final ThreadPoolExecutor loader = new ThreadPoolExecutor(1, 1, 0, TimeUnit.SECONDS,
        new LinkedBlockingQueue<>(), task -> new Thread(task, "QtMusic-audio-buffer"));
    private volatile long size;
    private volatile boolean closed;
    private long window = -1;

    BufferedAudioSource(long size) { this.size = size; }
    abstract boolean connected();
    abstract byte[] fetch(long offset) throws Exception;
    void releaseTransport() {}

    // Only the loader updates size. The PC supplies it with the first audio block.
    final void confirmSize(long total) throws IOException {
        if (total <= 0 || (size >= 0 && size != total)) throw new IOException("Track changed");
        size = total;
    }

    private FutureTask<byte[]> request(long base) {
        FutureTask<byte[]> task = blocks.get(base);
        if (task != null) return task;
        task = new FutureTask<>(() -> {
            if (closed || !connected()) throw new InterruptedIOException();
            byte[] data = fetch(base);
            if (size <= base || data.length != Math.min(size - base, BLOCK))
                throw new IOException("Incomplete audio block");
            return data;
        });
        blocks.put(base, task);
        if (blocks.size() > MAX_BLOCKS) {
            Iterator<FutureTask<byte[]>> it = blocks.values().iterator();
            FutureTask<byte[]> old = it.next();
            it.remove();
            if (loader.remove(old)) old.cancel(false);
        }
        loader.execute(task);
        return task;
    }

    private byte[] block(long base) throws IOException {
        final FutureTask<byte[]> task;
        synchronized (blocks) {
            if (closed || !connected()) return null;
            if (window != base) {
                // A seek takes priority over speculative reads for the old position.
                Iterator<Map.Entry<Long,FutureTask<byte[]>>> it = blocks.entrySet().iterator();
                while (it.hasNext()) {
                    Map.Entry<Long,FutureTask<byte[]>> item = it.next();
                    long delta = item.getKey() - base;
                    if ((delta < 0 || delta > AHEAD * BLOCK) && loader.remove(item.getValue())) {
                        item.getValue().cancel(false);
                        it.remove();
                    }
                }
            }
            task = request(base);
        }
        final byte[] data;
        try {
            data = task.get();
        } catch (CancellationException e) {
            return null;
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new InterruptedIOException();
        } catch (ExecutionException e) {
            synchronized (blocks) { blocks.remove(base); }
            if (closed || !connected()) return null;
            throw new IOException(e.getCause());
        }
        synchronized (blocks) {
            if (closed || !connected()) return null;
            if (window != base) {
                window = base;
                for (int i=1; i<=AHEAD && size - base > i * BLOCK; i++) request(base + i * BLOCK);
            }
        }
        return data;
    }

    @Override public final int readAt(long pos, byte[] dst, int off, int len) throws IOException {
        if (len == 0) return 0;
        synchronized (reader) {
            if (closed || !connected() || pos < 0 || (size >= 0 && pos >= size)) return -1;
            int within = (int)(pos % BLOCK);
            byte[] data = block(pos - within);
            if (data == null || within >= data.length) return -1;
            int count = Math.min(len, data.length - within);
            System.arraycopy(data, within, dst, off, count);
            return count;
        }
    }
    @Override public final long getSize() throws IOException {
        if (size < 0) synchronized (reader) { if (size < 0) block(0); }
        return size;
    }
    @Override public final void close() {
        synchronized (blocks) {
            if (closed) return;
            closed = true;
            for (FutureTask<byte[]> task : blocks.values()) task.cancel(true);
            blocks.clear();
            loader.getQueue().clear();
            // Closing a TLS stream may write to the network. Keep it off the UI thread.
            loader.execute(this::releaseTransport);
            loader.shutdown();
        }
    }
}
