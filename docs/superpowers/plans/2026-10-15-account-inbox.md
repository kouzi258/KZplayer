# Account and Inbox Implementation Plan

> **For agentic workers:** Execute the scoped tasks in this session with parallel agents and a final integration review. The user explicitly authorized implementation and skipped brainstorming.

**Goal:** Complete the desktop account and inbox journey, including session recovery, reliable synchronization, and usable message management.

**Architecture:** Keep credentials and network requests in host runtimes. Plugins consume account/sync capabilities, while the existing SQLite projection owns optimistic state and durable mutations. Extend the current server endpoint compatibly for pagination.

**Tech Stack:** Qt 6 Widgets / Network / SQL, C++17, Fastify / TypeScript, Qt Test and Node test runner.

**Spec:** User request in this session: inspect and improve client inbox and user workflows; decide and implement without brainstorming or approval checkpoints.

## Global Constraints

- Preserve the dirty working tree and unrelated features; do not reset or commit existing work.
- Keep device pairing separate from account authentication; never expose credentials to plugins.
- Delayed responses must never restore a logged-out account or write into another user's projection.
- Pending local message actions survive stale server snapshots.
- Keep existing capability implementations source-compatible with default methods for new inbox actions.

## Task 1: Account lifecycle

Files: `account_sync/accountsessionruntime.{h,cpp}`, `tests/account_sync/tst_accountsessionruntime.cpp`.

- [x] Guard network callbacks with a session generation and cancel active requests when identity changes.
- [x] Clear stale credentials on new login, validate refreshed identity, recover remembered sessions when paired servers become ready.
- [x] Verify logout during login/refresh, retry after failure, and remembered-session recovery with controlled network replies.

## Task 2: Sync and projection

Files: `account_sync/userdatasyncruntime.{h,cpp}`, `interface/IUserDataSyncService.h`, `library_core/libraryusersyncstore.{h,cpp}`, `library_core/libraryuserdatacoordinator.{h,cpp}`, associated existing tests.

- [x] Automatically synchronize after login, preserve identity during token refresh, invalidate responses when the account changes.
- [x] Add `archivedInbox() const`, `restoreInboxMessage(const QString&, QString*)`, `deleteInboxMessage(const QString&, QString*)`, and `markAllInboxRead(QString*)` to the capability.
- [x] Preserve pending mutations while applying remote inbox content, and make already-read actions idempotent.
- [x] Accumulate `/v1/inbox?limit=200&before=...` pages before updating the projection; accept legacy responses without pagination fields.
- [x] Verify stale replies, pending-state preservation, archive/restore/delete, and multipage results through existing Qt tests.

## Task 3: Inbox experience

Files: `plugins/mailbox/*`, `tests/plugin_runtime/tst_mailboxplugin.cpp`.

- [x] Add inbox/unread/archive views, search, explicit message actions, selection preservation, and useful empty/error/loading states.
- [x] Route signed-out users to the online account panel via `PluginWidgetOpenRequested` with `OnlineMusicSource` capability.
- [x] Render message strings as plain text; background renders must not mark messages read.
- [x] Verify filtering, actions, signed-out behavior, and error presentation with Qt widget tests.

## Task 4: Account navigation and pagination API

Files: `plugins/online_music/accountpanel.{h,cpp}`, `plugins/online_music/onlinemusicplugin.{h,cpp}`, `qtmusicshell.{h,cpp}`, `qtmusic_navigation.cpp`, `qtmusic.cpp`, `QtMusicServerFastify/src/modules/inbox/*`, existing bridge tests and server inbox tests.

- [x] Expose an always-available account entry and actionable account panel with role, server, sync status, inbox and connection shortcuts.
- [x] Disable duplicate authentication, support Enter to submit valid credentials, and clear optimistic presentation when identities change.
- [x] Add stable descending `(createdAt,messageId)` keyset pagination with `hasMore` and `nextBefore`; filter deleted/expired messages before slicing.
- [x] Verify page boundaries, invalid cursor rejection, private-message isolation, and account UI state transitions.

## Validation

Build the existing configured MSVC/Qt workspace using `scripts/build_deepseek_voice.ps1` for account, sync, projection, mailbox, online bridge, plugins, and main application targets. Run the relevant Qt tests offscreen with CTest. Run server TypeScript typechecking and targeted account/inbox tests. Review the final scoped diff and document any remaining limits.
