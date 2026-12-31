package com.qtmusic.link;

import android.database.sqlite.SQLiteException;
import com.qtmusic.link.ExchangeService.Job;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ScheduledFuture;
import java.util.concurrent.ScheduledThreadPoolExecutor;
import java.util.concurrent.TimeUnit;
import org.json.JSONException;
import org.json.JSONObject;

/** The publication journal owns pending URIs until the catalog transaction commits. */
final class DownloadIndex implements AutoCloseable {
    private static final int LIMIT = 32;
    private static final int WINDOW_MS = 180;
    private final ScheduledThreadPoolExecutor writer = new ScheduledThreadPoolExecutor(1);
    private final List<Job> pending = new ArrayList<>();
    private final LocalTracks tracks;
    private final TransferJournal journal;
    private final Runnable changed;
    private ScheduledFuture<?> timer;

    DownloadIndex(LocalTracks tracks, TransferJournal journal, Runnable changed) {
        this.tracks = tracks;
        this.journal = journal;
        this.changed = changed;
        writer.setRemoveOnCancelPolicy(true);
    }

    synchronized void add(Job job) {
        // A late file worker has already checkpointed its URI. Startup can replay it.
        if (writer.isShutdown()) return;
        if (pending.isEmpty())
            timer = writer.schedule(this::dispatch, WINDOW_MS, TimeUnit.MILLISECONDS);
        pending.add(job);
        if (pending.size() >= LIMIT) dispatch();
    }

    private synchronized void dispatch() {
        if (pending.isEmpty()) return;
        timer.cancel(false);
        List<Job> batch = new ArrayList<>(pending);
        pending.clear();
        writer.execute(() -> publish(batch));
    }

    private void publish(List<Job> batch) {
        boolean saved = false;
        try {
            List<JSONObject> rows = new ArrayList<>(batch.size());
            for (Job job : batch) {
                rows.add(LocalTracks.download(job.id, job.publishing,
                        job.song.optString("title", job.name), job.song.optString("artist", "手机本地")));
            }
            tracks.append(rows);
            saved = true;
        } catch (JSONException | SQLiteException error) {
            // Keep every publication checkpoint, including when the legacy import failed.
        }
        journal.indexed(batch, saved);
        changed.run();
    }

    @Override public synchronized void close() {
        dispatch();
        writer.shutdown();
    }
}
