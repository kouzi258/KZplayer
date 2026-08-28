# Architecture

The server uses the same main seams as the client:

- HTTP media seam: list, search, stream, download.
- Upload seam: multipart upload intake.
- Inbox seam: mailbox pull for client-local persistence.
- WebSocket seam: login, registration, favorites, health.
- Media catalog seam: HTTP and relationship modules depend on `MediaCatalog`, backed by a revisioned SQLite Repository Adapter.
- User-data storage seam: account and profile modules still depend on the legacy `Store`; its media collection is frozen compatibility data.
- Tag seam: songs can be grouped by many tags through `song_tags`, with app-level validation in addition to database uniqueness.
- Playlist seam: remote playlists own metadata and ordered song links, while UI plugins only consume HTTP/WebSocket payloads.

## Module Layout

- `core`: config, ids, time, response envelope helpers.
- `catalog`: recursive scanner, deep catalog module, Repository Interface, and SQLite Adapter with revision/change-log ownership.
- `storage`: legacy user-data store interface, JSON-file fallback adapter, and MySQL adapter/schema.
- `modules/catalog`: snapshot and incremental directory HTTP projection.
- `modules/auth`: account registration and login.
- `modules/media`: media payload and stable raw-file streaming projection.
- `modules/favorites`: favorite list/add/remove.
- `modules/upload`: upload intake and upload mailbox notification.
- `modules/inbox`: pullable messages.
- `modules/themes`: future recommendation theme support.
- `modules/tags`: remote-editable song tags and many-to-many song/tag links.
- `modules/playlists`: remote playlist metadata, ordered playlist songs, and playlist payloads.
- `modules/ws`: QtMusic WebSocket protocol adapter.

This is intentionally lighter than NestJS but leaves similar extension points.
The catalog is the first extracted Repository family. Further Store splitting is
deferred until a stage actually changes those domains; media code is guarded
against returning to `Store.music()` or request-time directory scans.
