# QtMusicServerFastify

## Docker Quick Start

For one-command server + MySQL deployment, run `sh start.sh` (Linux) or
`powershell -NoProfile -ExecutionPolicy Bypass -File .\start.ps1` (Windows) from
`deployment/`. See [Docker deployment guide](deployment/README.md) for music mounts,
pairing, persistence and maintenance. Docker runtime acceptance is still pending.

This is the more modular server version for the current QtMusic client. It uses Fastify + TypeScript because that gives the project a lightweight enterprise shape: plugins, schemas, lifecycle hooks, clear module registration, and low framework ceremony.

## Why This Version

- Fastify keeps HTTP/WebSocket infrastructure small and fast.
- Modules are split by domain: auth, media, favorites, upload, inbox, themes, websocket.
- User data remains behind the legacy `Store` interface. The default adapter is MySQL; `QTMUSIC_STORAGE_DRIVER=json` remains available for local fallback.
- Media discovery is owned by a separate revisioned SQLite catalog and never rewrites the complete user store.
- Route schemas are centralized near route modules, giving the server room to grow safely.

## Databases

The media catalog always uses SQLite at `<data>/catalog.db`. It recursively
indexes the music directory, preserves tombstones, and publishes monotonic
revisions. Override its location or refresh interval with:

```ini
QTMUSIC_CATALOG_DB=data/catalog.db
QTMUSIC_CATALOG_RESCAN_SECONDS=30
```

User accounts, favorites, playlist relationships, tags, uploads and inbox data
remain in MySQL. The server creates those tables on startup when the configured
user has permission.

```ini
QTMUSIC_STORAGE_DRIVER=mysql
QTMUSIC_MYSQL_HOST=<mysql-host>
QTMUSIC_MYSQL_PORT=3306
QTMUSIC_MYSQL_USER=qtmusic
QTMUSIC_MYSQL_PASSWORD=qtmusic
QTMUSIC_MYSQL_DATABASE=qtmusic
QTMUSIC_MYSQL_REPAIR_DANGLING_LINKS=true
```

User-data tables:

- `users`, `user_tokens`
- `songs` (frozen compatibility snapshot; not the media catalog truth)
- `tags`, `song_tags`
- `playlists`, `playlist_songs`
- `user_favorites`
- `inbox_messages`
- `uploads`
- `themes`, `music_themes`

`song_tags` uses a composite primary key and indexes for database-level protection. The server also validates song/tag existence before writes and can remove dangling tag/theme links on read, so remote database edits do not depend only on hard foreign keys.

## QtMusic Client Config

```ini
[Network]
MediaBaseUrl=http://<server-host>:9001/media
UploadUrl=http://<server-host>:9001/upload
MailboxBaseUrl=http://<server-host>:9001
WebSocketUrl=ws://<server-host>:9001/ws
```

## Run

```powershell
cd D:\workspace\Qt\QtMusic\QtMusicServerFastify
pnpm install
pnpm dev
```

Build check:

```powershell
pnpm test
pnpm check:architecture
pnpm typecheck
pnpm build
```

If pnpm runs inside a non-interactive automation shell and asks to purge `node_modules`, use the local TypeScript entry directly:

```powershell
.\node_modules\.bin\tsc.cmd -p .\tsconfig.json --noEmit
.\node_modules\.bin\tsc.cmd -p .\tsconfig.json
```

## Interfaces Implemented

- `GET /health`
- `GET /catalog/snapshot`
- `GET /catalog/changes?since=<revision>`
- `GET /media/list`
- `GET /media/search`
- `HEAD /media/stream/:musicId`
- `GET /media/stream/:musicId`
- `GET /media/download/:musicId`
- `GET /download/:musicId`
- `POST /upload`
- `GET /inbox/pull`
- `GET /themes`
- `GET /themes/:themeKey/music`
- `GET /tags`
- `POST /tags`
- `GET /tags/:tagKey/music`
- `GET /media/:musicId/tags`
- `POST /media/:musicId/tags/:tagKey`
- `DELETE /media/:musicId/tags/:tagKey`
- `GET /playlists`
- `POST /playlists`
- `PATCH /playlists/:playlistId`
- `DELETE /playlists/:playlistId`
- `GET /playlists/:playlistId/music`
- `POST /playlists/:playlistId/music/:musicId`
- `DELETE /playlists/:playlistId/music/:musicId`
- `WebSocket /ws`

## Media Streaming Contract

`HEAD /media/stream/:musicId` returns the complete media length and metadata
without a response body. Complete `GET` requests return `200`; supported
single-range requests return `206` with `Content-Range`. Open-ended and suffix
ranges are supported.

All successful stream responses provide `Accept-Ranges`, `Content-Type`,
`ETag`, `Last-Modified`, and `Content-Disposition`. Invalid or unsatisfiable
ranges return `416` with `Content-Range: bytes */<total>`. Multipart byte ranges
are intentionally not implemented yet; a syntactically valid multi-range
request falls back to a complete `200` response.

The stream and both download aliases share the same HEAD and Range contract.
Media payloads include `file_size`, `content_type`, `accepts_ranges`, `etag`,
`last_modified`, and `version_tag` for the client cache resolver.

Playlist WebSocket messages:

- `playlist.list`
- `playlist.create`
- `playlist.update`
- `playlist.remove`
- `playlist.music.list`
- `playlist.music.add`
- `playlist.music.remove`
