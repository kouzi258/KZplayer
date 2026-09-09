# Administrator Upload Moderation Design

## 1. Purpose

QtMusic previously supported uploading, downloading, online playback, and mailbox
notifications through a server/client pair and a separate reviewer application.
The plugin architecture must preserve those workflows rather than replacing them
with partial placeholders.

This design folds reviewer workflows into the existing administrator plugin.
Only accounts with the `owner` or `admin` role may review uploads. The host keeps
credentials, network policy, playback, downloads, and cache ownership; plugins see
only typed data and semantic commands.

## 2. Scope

The first moderation slice provides:

- streamed music upload with server-authoritative quotas;
- a durable quarantine area and review queue;
- administrator-only preview, approval, and rejection;
- publication into the server music catalog after approval;
- deletion of rejected files;
- durable submission and final-result mailbox messages;
- a global unread-message indicator;
- compatibility adapters for the existing upload and mailbox routes;
- end-to-end verification that approved music can be browsed, streamed, and
  downloaded.

Role delegation, multiple reviewer roles, automated content classification, and
public moderation are outside this slice. For now, `owner` and `admin` are the only
reviewers.

## 3. Chosen Architecture

The existing `qt_music.admin` plugin is extended instead of introducing a second
reviewer plugin. The deep module seam is a host-provided administration interface:

```text
Upload plugin
    -> host upload capability
    -> server upload module
    -> quarantine + durable upload record

Administrator plugin
    -> host administration capability
    -> server moderation module
    -> publish or reject
    -> durable inbox result

Mailbox projection
    -> host user-data sync
    -> unread count
    -> shell notification indicator
```

The server owns policy and state transitions. The client may show early validation
messages, but client-side checks are not authoritative. Plugins never receive
bearer tokens, refresh tokens, certificate pins, or unrestricted network clients.

## 4. Modules and Interfaces

### 4.1 Server Upload Module

The upload module streams incoming bytes into a server-generated quarantine path.
It validates authenticated account identity, allowed extension/content type,
configured file-size limit, and configured per-account daily quota. Original file
names are metadata only and never become server paths.

On acceptance it writes a durable `pending_review` record and creates a private
mailbox message stating that the upload was received for review. The response
contains the upload ID, accepted byte count, and state.

If the server has established the account and upload record before a later failure,
it records the failure and creates a private failure message. Failures before an
authenticated record exists are returned synchronously to the client only.

### 4.2 Server Moderation Module

The moderation module exposes administrator-authorized operations to:

- list and inspect pending uploads;
- obtain a short-lived preview grant;
- approve an upload;
- reject an upload with a required reason;
- retry recoverable publication or deletion failures.

Every operation derives identity from the account session. Client-supplied user IDs
or roles are ignored. Mutation commands carry an operation ID and are idempotent.

### 4.3 Host Upload Capability

The host upload capability accepts a local path and publishes progress, completion,
and structured failure state. It owns authenticated request construction, TLS pin
validation, streaming multipart transport, cancellation, and session-change
handling. The upload plugin owns only presentation and user interaction.

### 4.4 Host Administration Capability

`IServerAdministrationService` is expanded with small typed DTOs for review rows and
semantic methods for refresh, preview, approve, reject, and retry. It continues to
hide credentials and transport details. Preview resolves through a host-controlled
playable source so the administrator plugin does not receive a reusable media URL.

### 4.5 Mailbox and Shell Indicator

Mailbox messages are synchronized into the host user-data projection. The projection
publishes an unread count independent of whether the mailbox page has been created.
The shell displays a red indicator when the count is nonzero. Reading, archiving, or
deleting messages updates the projection and removes the indicator when no unread
messages remain.

## 5. Upload Policy

Limits are server configuration, with initial defaults matching existing behavior:

- maximum file size: 200 MiB;
- maximum accepted uploads per account per day: 5;
- accepted formats: MP3, FLAC, WAV, M4A, OGG, AAC, and WMA.

The server is authoritative. The client reads advertised limits for guidance and
does not maintain a separate quota counter. An upload counts against the daily quota
only after the server accepts a durable upload record. Failed network attempts and
client-side validation failures do not consume quota.

The implementation must stream from disk and must not materialize the entire file in
client or server memory.

## 6. State Machine

Uploads use explicit durable states:

```text
receiving
  -> pending_review
  -> upload_failed

pending_review
  -> publishing
  -> rejecting

publishing
  -> approved
  -> publishing_failed

rejecting
  -> rejected
  -> rejecting_failed
```

Only `pending_review` may begin approval or rejection. Conditional state updates
ensure that concurrent reviewers cannot produce duplicate outcomes. Repeating the
same operation ID returns the existing result.

`approved` and `rejected` are final states. Failed transitional states retain enough
information for an administrator retry and recovery worker.

## 7. Approval and Rejection

### Approval

1. Reserve the transition from `pending_review` to `publishing`.
2. Validate the quarantined file and compute its exact content hash.
3. Move it atomically into the configured music directory. The server uses a stable
   hash-based storage name to avoid collisions; the original name remains metadata.
4. Trigger catalog reconciliation and verify that the item is addressable.
5. Mark the upload `approved` and create a private approval message.

If file publication or catalog reconciliation fails, the upload becomes
`publishing_failed`. The server does not send a false success message.

### Rejection

1. Require and persist a nonblank rejection reason.
2. Reserve the transition from `pending_review` to `rejecting`.
3. Delete the quarantined file.
4. Mark the upload `rejected` and create a private rejection message containing the
   reason.

If deletion fails, the upload becomes `rejecting_failed`. No final rejection message
is sent until deletion succeeds.

## 8. Administrator Experience

The existing administrator plugin gains an upload review area visible only when the
connected account has the `owner` or `admin` role and the server advertises the
moderation capability.

The review table shows original file name, uploader, size, submission time, and
state. Actions are refresh, preview, approve, and reject. Rejection requires a short
reason. Busy and completed rows cannot be submitted again.

The plugin remains disabled by default. When enabled by a non-administrator, it may
show bootstrap or authorization status but never review data or controls.

## 9. Compatibility and Migration

The existing `/upload` and `/inbox/pull` routes become compatibility adapters over
the new upload, moderation, and mailbox modules. They do not own separate persistence
or policy. This preserves the previously working server/client combination while
the new plugins migrate.

The legacy upload and mailbox plugins are migrated from direct token access to host
capabilities. The compatibility routes are removed only in the later legacy-cleanup
task after both old-client compatibility and new-plugin acceptance tests pass.

Approval publishes into the same catalog consumed by online browsing, Range
streaming, host cache, and download flows. No second online music store is created.

## 10. Error Handling and Recovery

- Quarantine and music roots are canonicalized before filesystem operations.
- Partial upload files are deleted after cancellation or failed acceptance.
- Recovery scans transitional records after startup and resumes or marks them failed.
- Database state is never declared final before the corresponding filesystem action
  succeeds.
- Catalog publication failure remains visible to administrators and can be retried.
- Client errors use structured codes for authentication, quota, format, size,
  transport, conflict, and server recovery states.
- Mailbox creation is part of finalization; retry must not create duplicate messages.

## 11. Security

- Only authenticated account sessions may upload.
- Only `owner` and `admin` roles may access moderation operations or preview grants.
- Preview grants are short-lived, single-purpose, and scoped to one upload.
- Ordinary media routes cannot resolve quarantine files.
- Plugins never handle raw authentication tokens or certificate pins.
- Audit entries record reviewer, upload ID, operation, reason, outcome, and timestamp
  without storing credentials.

## 12. Verification

Automated tests cover:

- server-enforced size, daily quota, and format limits;
- streaming behavior without whole-file buffering;
- path traversal and unauthorized review rejection;
- pending list visibility for owner/admin only;
- preview grant scope and expiry;
- idempotent approval and rejection under concurrent requests;
- approved-file publication and catalog reconciliation;
- rejected-file deletion;
- approval, rejection, submission, and recorded-failure messages;
- unread-count and shell-indicator transitions;
- compatibility route behavior;
- approved music browse, Range stream, cache playback, and download.

Manual acceptance verifies the administrator page, preview playback, result wording,
red indicator visibility, and recovery after restarting the server mid-transition.

## 13. Delivery Checkpoints

### Checkpoint 1: Server Moderation Closure

Implement durable review state, administrator routes, quarantine publication/deletion,
result messages, and server tests. Extend the administrator plugin with the review
page through the host administration capability.

### Checkpoint 2: Upload Capability Migration

Replace direct-token and whole-file upload code with the host streaming capability.
Move limits to server configuration and retain compatibility adapters.

### Checkpoint 3: Mailbox Indicator and End-to-End Acceptance

Drive mailbox UI from the host projection, add the unread red indicator, and verify
upload through approval into browse, playback, and download. Only then may legacy
paths be removed by the planned cleanup task.

Each checkpoint is independently buildable and testable. Work stops for review when
a subtask reaches the existing 20-minute limit.
