# QtMusicServerFastify

## Docker Quick Start

For one-command server + MySQL deployment, run `sh start.sh` (Linux) or
`powershell -NoProfile -ExecutionPolicy Bypass -File .\start.ps1` (Windows) from
`deployment/`. See [Docker deployment guide](deployment/README.md) for music mounts,
   pairing, owner bootstrap, persistence, degraded mode and maintenance. Docker runtime
   acceptance remains a release-host check because Docker is unavailable in this workspace.

This is the more modular server version for the current QtMusic client. It uses Fastify + TypeScript because that gives the project a lightweight enterprise shape: plugins, schemas, lifecycle hooks, clear module registration, and low framework ceremony.

## Why This Version

- Fastify keeps the authenticated HTTP infrastructure small and fast.
- Modules are split by domain: sessions, synchronization, media, upload, inbox, themes, and administration.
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

User accounts, synchronized favorites, playlist relationships, tags, uploads and inbox data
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

- `users`, device-bound account session records
- `songs` (frozen compatibility snapshot; not the media catalog truth)
- `tags`, `song_tags`
- `playlists`, `playlist_songs`
- `user_favorites`
- `inbox_messages`
- `uploads`
- `themes`, `music_themes`

`song_tags` uses a composite primary key and indexes for database-level protection. The server also validates song/tag existence before writes and can remove dangling tag/theme links on read, so remote database edits do not depend only on hard foreign keys.

## Ordinary Account Registration

Bind the client to the server with a pairing code first. The server advertises
registration through `GET /connection/info` in `payload.accountRegistration`.
After pairing, the client can submit:

```http
POST /v1/session/register
Authorization: Bearer <paired-device-token>
Content-Type: application/json

{"username":"listener","displayName":"Listener","password":"choose-a-long-password"}
```

Usernames must contain 3–128 characters; passwords must contain 10–1024 characters.
`displayName` is optional and defaults to the username. A successful request returns
HTTP 201 with the same device-bound access/refresh session payload as login, so the
client signs in immediately. Accounts created through this endpoint always have
the `user` role. An unpaired or revoked device receives HTTP 401, an account token
receives HTTP 403, invalid input receives HTTP 400, and an existing username receives
HTTP 409. JSON fallback and MySQL use the same registration service.

The client exposes registration on the bound server page and in the music hall.
Update the server source and rebuild/restart it to enable the new endpoint. For
Docker deployments, run `docker compose up -d --build server` in `deployment/`;
retain the existing database and identity volumes.

## QtMusic Client Config

```ini
[Network]
  MediaBaseUrl=https://<server-host>:9001/media
  UploadUrl=https://<server-host>:9001/upload
  MailboxBaseUrl=https://<server-host>:9001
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

- `GET /health/live`
- `GET /health`
- `GET /health/ready` (HTTP 200 when ready, 503 when a dependency is unavailable)
- `GET /catalog/snapshot`
- `GET /catalog/changes?since=<revision>`
- `GET /catalog/mvs` (available MV metadata only)
- `GET /media/:musicId/mv` (song availability)
- `HEAD /media/mv/:mvId`, `GET /media/mv/:mvId` (authenticated video Range stream)
- `GET /v1/admin/mvs`, `PUT /v1/admin/mvs/:musicId`, `DELETE /v1/admin/mvs/:musicId`
- `GET /media/list`
- `GET /media/search`
- `HEAD /media/stream/:musicId`
- `GET /media/stream/:musicId`
- `GET /media/download/:musicId`
- `GET /download/:musicId`
- `POST /upload`
- `GET /v1/inbox`
- `POST /v1/admin/inbox`
- `GET /themes`
- `GET /themes/:themeKey/music`
- `GET /tags`
- `POST /tags`
- `GET /tags/:tagKey/music`
- `GET /media/:musicId/tags`
- `POST /media/:musicId/tags/:tagKey`
- `DELETE /media/:musicId/tags/:tagKey`
- `GET /v1/playlists`
- `POST /v1/sync/mutations`
- `GET /v1/sync/changes`

## Media Streaming Contract

Server music videos are indexed from `data/music/MV_Video` (override with `QTMUSIC_MV_DIR`).
Unambiguous filenames match audio automatically; administrator bindings are stored atomically in
`data/mv-bindings.json`. Normal devices can read advertised metadata/streams, while only an owner/admin
can change bindings. See [online MV setup and client behavior](../docs/online-mv-streaming.md).

Automatic playback uses `POST /media/representations/:mediaId/auto/prepare` with receiver network hints,
then the returned authenticated AAC content URL (48/96/128 kbps, Range/HEAD supported). Transcoding is
enabled by default; FFmpeg and ffprobe must be installed. Original downloads remain unchanged.
See [adaptive audio streaming](../docs/adaptive-audio-streaming.md) for the API, client policy and upgrade settings.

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

Playlist and favorite writes use UUID-addressed `/v1/sync/mutations`. Identity is
always derived from the account access token; routes do not accept user IDs from
query strings or request bodies.
