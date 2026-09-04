# Self-Hosted Account Session and User Data Sync Design

Date: 2026-09-05
Status: Approved design

## 1. Purpose

Extend the local-first QtMusic client and paired self-hosted server with
device-bound accounts, first-login user data bootstrap, incremental sync, and
an authenticated inbox. The feature must preserve offline-first behavior and
must reuse the host playback, media cache, download, library, and plugin
lifecycle modules.

This document supersedes the authentication and remote-favorite portions of
`2026-07-29-online-music-plugin-host-bridge-design.md`. That document remains
valid for playback, download, search, lifecycle, and host capability ownership.

## 2. Scope

The approved scope includes:

- paired-device guest access to browse, stream, and download the self-hosted
  library;
- account login from a paired device;
- device-bound access and refresh sessions;
- first-login merge and subsequent incremental synchronization of favorites,
  playlists, playback history, and inbox state;
- one unified favorite action in the client;
- a separately installed, disabled-by-default administrator plugin;
- one-time server owner initialization;
- per-device session revocation and auditable administration.

The following remain out of scope:

- public music-platform accounts, recommendations, and radio;
- automatic upload of local audio during account synchronization;
- strict real-time playback synchronization between devices;
- an independent plugin-owned player, cache, downloader, or database;
- fuzzy automatic matching based only on title or artist;
- a multi-service identity gateway.

## 3. Chosen Architecture

Use a single bearer credential for each authorization state.

Before account login, a paired client presents its device token. After login,
the server issues a short-lived access token bound to both `userId` and
`deviceId`, plus a long-lived refresh token. Authenticated requests present the
account-device access token through the standard `Authorization: Bearer`
header. This replaces the current impossible combination in which device
middleware expects a device token while account routes interpret the same
header as a user token.

The rejected alternatives are:

- two credentials in separate request headers, which complicates clients,
  cache isolation, logging, and route policy;
- a separate identity gateway, which adds deployment and operational cost that
  is not justified for a lightweight self-hosted server.

## 4. Ownership and Modules

### 4.1 Host Core

The host remains the sole owner of:

- `PlaybackCoordinator` and the VLC backend;
- `MediaCacheGateway`, range fetching, loopback serving, and prefetch;
- `DownloadRuntime` and final-file export;
- `LibraryCore` and the local projections for favorites, playlists, and
  playback history;
- plugin loading, capability registration, lifecycle, and navigation.

The host exposes narrow capabilities for account session state, local user data
projection, synchronization status, and media actions. No plugin receives a
host database connection or private widget pointer.

### 4.2 Online Service Plugin

The existing online service plugin owns:

- self-hosted library browsing and search presentation;
- account login, logout, and session presentation;
- first-login bootstrap orchestration;
- incremental pull and mutation upload orchestration;
- retry policy and user-visible synchronization state.

It calls host capabilities for playback, cache-backed download, and local
projection updates. Disabling the plugin removes network UI and synchronization
without stopping playback, active downloads, or local library use.

### 4.3 Administrator Plugin

The administrator plugin is independent and disabled by default. It owns UI for:

- first-use owner initialization;
- user, device, session, invitation, and role management;
- inbox composition and delivery administration;
- server health and audit-log inspection.

The plugin does not own ordinary account login or any media runtime. Owner-only
operations are enforced by server authorization, not merely hidden in the UI.

### 4.4 Server Modules

Server responsibilities are divided into focused modules:

- `Bootstrap`: one-time owner creation and permanent initialization closure;
- `Pairing`: device trust and device-token lifecycle;
- `Session`: login, refresh, logout, and device-bound revocation;
- `UserSync`: snapshots, mutation idempotency, revisions, and cursors;
- `Favorites`: account favorite state and tombstones;
- `Playlists`: playlist metadata and UUID-addressed item operations;
- `History`: bounded playback-history changes;
- `Inbox`: messages and per-user read/archive state;
- `Administration`: role-protected management and audit events.

Repositories hide MySQL from route and domain code. The media catalog and its
degraded read snapshot remain separate from account persistence.

## 5. Authentication and Authorization

### 5.1 States

A client connection is in one of three states:

1. `Unpaired`: health, bootstrap status, and pairing only.
2. `PairedGuest`: library browse, search, stream, and download.
3. `AccountSession`: paired-device rights plus account favorites, playlists,
   history, inbox, and synchronization.

Administrative routes additionally require the `admin` or `owner` capability.
Only the owner can grant or revoke administrator privileges and change critical
server security settings.

### 5.2 Session Lifetime

- Access tokens expire after 30 minutes by default.
- Refresh tokens expire after 30 days by default.
- Both lifetimes are server-configurable within documented bounds.
- Refresh tokens are random values of at least 256 bits and are stored only as
  hashes on the server.
- A refresh token is bound to one account and one paired device.
- Refresh rotates the refresh token; reuse of a rotated token revokes that
  session family.
- Revoking a device revokes all account sessions bound to it.
- The client stores refresh credentials in the operating-system credential
  store, never as plaintext in SQLite or logs.

The client serializes refresh attempts so concurrent requests do not create a
refresh storm.

### 5.3 Transport and Secret Handling

- Public-network use requires HTTPS.
- Plain HTTP is accepted only when an explicit LAN development option is
  enabled.
- Passwords are hashed with Argon2id.
- Login, pairing, refresh, and bootstrap endpoints are rate limited.
- Authorization headers, cookies, passwords, refresh tokens, and bootstrap
  codes are redacted from logs.
- Routes derive identity from authenticated claims and never trust a client
  supplied `user_id` or username.

## 6. Owner Bootstrap

On first start, the server is `Uninitialized`. It generates a one-time
bootstrap code, prints it once to Docker logs, and stores only its hash.

The administrator plugin detects this state and asks for the bootstrap code,
owner username, and owner password. A successful transaction:

1. verifies and consumes the bootstrap code;
2. creates the unique owner account;
3. marks the server initialized;
4. permanently disables owner-bootstrap creation;
5. records an audit event without secrets.

A headless CLI performs the same protocol. There is no hard-coded owner name,
default password, recovery backdoor, or race in which the first public
registrant becomes administrator. The model permits exactly one owner but can
later support owner-authorized administrators.

## 7. User Data Model

### 7.1 Server Persistence

MySQL stores normalized account data through repositories:

- `users` and role assignments;
- `devices` and revocation state;
- `account_device_sessions` and hashed refresh tokens;
- `favorites`, unique by account and server track;
- `playlists` and `playlist_items`, identified by UUID;
- playback-history entries with a configured retention bound;
- `inbox_messages` and `inbox_user_states`;
- `user_change_log` with monotonically increasing revisions;
- `processed_mutations` keyed by account and mutation UUID;
- administrative audit events.

Favorite removals and deleted synchronized entities retain bounded tombstones
so an offline device cannot silently recreate deleted data.

### 7.2 Client Projection

The client SQLite database stores one projection rather than parallel local and
online feature databases. It includes:

- local favorites, playlists, and playback history;
- optional `serverTrackId` and exact content hash identity;
- account ownership or device-only scope;
- remote revision and synchronization state;
- an account-specific cursor;
- a durable mutation outbox with stable mutation UUIDs.

Synchronization states are `localOnly`, `pending`, `synced`, `conflict`, and
`failed`. Consecutive unsent favorite toggles for the same entity may be
compacted to their final desired state.

## 8. Track Identity

Tracks obtained from the server retain their stable server track ID. Independent
local files are hashed in a background task. Only an exact content-hash match
automatically links a local asset to a server track.

Matching title, artist, album, or duration produces a user-confirmable candidate
only. It never creates an automatic association. A local favorite with no
server match remains device-only and does not cause an audio upload. If the user
later uploads or explicitly links that track, the favorite can become
synchronized.

## 9. Synchronization Protocol

### 9.1 First Login

After login, the client requests a consistent account snapshot containing
favorites, playlists, bounded playback history, inbox state, and a sync cursor.

- Local and server favorites are merged by set union.
- Local favorites without a server track identity remain device-only.
- Playlists merge by UUID, never by display name.
- Same-name playlists with different UUIDs both survive and locally imported
  ones receive a non-destructive origin label.
- Media files and cache chunks are not part of bootstrap.
- Bootstrap runs in the background and never blocks playback.

Local additions created by the union are emitted as idempotent mutations after
the snapshot is applied.

### 9.2 Incremental Operation

Each client mutation contains:

- a globally unique mutation UUID;
- the target entity and operation;
- the known remote revision;
- the local operation time for diagnostics;
- the desired value or operation payload.

The server applies each mutation at most once, assigns a monotonic revision, and
appends a change record. Clients upload pending mutations and then pull changes
after their cursor. Server revision order is the deterministic convergence
order.

Favorites synchronize a desired boolean state and retain removal tombstones.
Playlist items use UUID-addressed add, remove, and reorder operations rather
than replacing a complete playlist. An invalid or expired cursor causes a fresh
account snapshot without clearing unsynchronized local data.

### 9.3 Logged-In Removal

Removing a favorite while logged in updates the local projection immediately
and queues a server removal, so all devices converge. A separate advanced
command, `Hide on this device`, creates a local visibility override without
changing the account favorite.

## 10. API Surface

The server exposes versioned routes with a common error envelope and request ID:

```text
GET  /v1/health
GET  /v1/bootstrap/status
POST /v1/bootstrap/owner

POST /v1/pairing/request
POST /v1/pairing/confirm

POST /v1/session/login
POST /v1/session/refresh
POST /v1/session/logout

GET  /v1/library/snapshot
GET  /v1/library/search
GET  /v1/media/{trackId}/stream
POST /v1/media/{trackId}/download-ticket

GET  /v1/sync/bootstrap
GET  /v1/sync/changes?cursor=...
POST /v1/sync/mutations

GET  /v1/inbox
POST /v1/inbox/{id}/read
POST /v1/inbox/{id}/archive
DELETE /v1/inbox/{id}

GET/POST /v1/admin/...
```

Media range requests continue to use device authorization and the existing
request-context bridge. Account secrets do not become cache keys and are never
written into cache manifests or files.

## 11. Client Interaction

The client exposes one favorite control:

- outline heart: not favored;
- solid heart: favored;
- small activity marker: pending synchronization;
- warning marker: synchronization failed, with details and retry action.

Source and availability are independent indicators:

- device/folder icon for an original local file;
- server/cloud icon for a server source;
- completed-download icon for a fully cached or exported copy.

Status is never communicated by color alone. While signed out, the favorite
action creates a device-only favorite. While signed in, it updates immediately
and queues synchronization. Failure does not roll back the visible intent.

The Liked page provides All, Local Source, and Server Source filters. If an
exactly linked local and server copy represent one asset, one row displays both
source indicators. Playback resolution prefers local original, complete cache,
then cache-backed server streaming.

## 12. Inbox Semantics

The server is authoritative for inbox content. The client caches messages and
per-account read/archive state. Read and archive changes synchronize between
devices. Messages remain until explicitly deleted or expired by a server policy.

Inbox requests derive the recipient from the account session. Legacy endpoints
that accept `user_id` or username are removed after migration.

## 13. Failure and Degraded Operation

- An unreachable server returns the client to local operation without stopping
  local or completely cached playback.
- Expired access tokens trigger one serialized refresh attempt.
- Invalid refresh credentials sign out the account but preserve local data.
- Device revocation ends all sessions for that device and requires pairing.
- Network and retryable server failures retain mutations in the local outbox.
- MySQL failure places account writes in a retryable degraded state. The client
  continues to queue changes.
- The server may continue serving an already materialized read-only media
  catalog and media files while account persistence is unavailable.
- Cursor reset performs a scoped bootstrap and never deletes pending local
  mutations.

## 14. Migration

Migration is staged and reversible:

1. Add account-session, revision, mutation receipt, inbox-state, and audit
   schema without deleting current data.
2. Introduce repositories and adapters around current favorites, playlists,
   users, and inbox storage.
3. Add device-bound session routes and route authorization policy.
4. Add host account-session and user-sync capabilities.
5. Move online-plugin favorites and account behavior to the new capabilities.
6. Add first-login bootstrap and incremental synchronization.
7. Add the disabled-by-default administrator plugin and owner bootstrap.
8. Remove conflicting legacy token interpretation, trusted `user_id`
   parameters, and redundant plugin-local feature databases.

Each step receives its own commit. Schema changes are forward migrations with
backup and compatibility checks; a failed migration leaves the previous server
version runnable against its untouched backup.

## 15. Verification

Automated tests cover:

- bootstrap code single use and unique owner creation;
- login only from a paired, non-revoked device;
- access expiry, refresh rotation, replay detection, logout, and device revoke;
- role enforcement and rejection of caller-supplied identity;
- first-login favorite union and unmatched local favorite preservation;
- duplicate mutation idempotency and deterministic revision ordering;
- playlist UUID merge, same-name preservation, item removal, and reorder;
- offline mutation replay and cursor-reset bootstrap;
- inbox recipient isolation and cross-device read/archive synchronization;
- MySQL interruption and recovery without client data loss;
- plugin disable/reload while playback and downloads continue;
- absence of account secrets in logs, cache keys, and cache manifests.

Release acceptance additionally verifies HTTPS deployment, LAN-only HTTP opt-in,
two real client devices, restart persistence, and stable idle resource use.

## 16. Acceptance Criteria

The feature is complete when:

- paired guests can browse, stream, and download without an account;
- a paired device can establish and refresh an account-bound session;
- first login merges favorites without deletion or automatic media upload;
- favorites, playlists, bounded history, and inbox state converge across two
  devices after offline edits;
- the client displays one favorite action with independent source, cache, and
  sync state;
- revoking one device does not revoke another device;
- disabling network plugins leaves the local library and playback usable;
- the administrator plugin securely initializes exactly one owner;
- current playback, cache, download, library, and plugin runtimes remain the
  only implementations of their respective responsibilities.
