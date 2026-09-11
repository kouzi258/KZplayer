# Song Tag Upload Moderation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Connect governed tag proposals to authenticated uploads, independent administrator review, publication assignments, and the existing mailbox workflow.

**Architecture:** Reuse the existing `tag_proposals` persistence, upload state machine, account identity, inbox deduplication, and canonical tag services. Add one proposal repository/service pair to own proposal transitions; upload and administrator routes consume that service through `ServerContext`. The Qt host later exposes semantic DTOs to plugins, so plugins never receive tokens, SQL access, or unrestricted networking.

**Tech Stack:** Fastify 5, TypeScript 5, MySQL 8.4, JSON compatibility store, Qt 6/C++ host capabilities and plugins.

**Spec:** `docs/superpowers/specs/2026-09-11-song-tag-governance-design.md`

## Global Constraints

- One song has at most three primary tags and one song/tag pair exists at most once.
- Only accepted or administrator-created tags enter canonical vocabulary.
- Upload approval and tag proposal decisions remain independent.
- Repeated operation IDs are idempotent and cannot be reused for another proposal.
- Account and role always come from the authenticated server session.
- Existing upload, inbox, catalog, and tag compatibility routes retain their response fields.
- No task may introduce another upload state machine, tag store, media catalog, or mailbox implementation.
- Execute inline without subagents; stop for review if one task exceeds 20 minutes.

---

### Task 1: Durable Proposal Repository and Service

**Files:**
- Create: `QtMusicServerFastify/src/modules/tags/tagProposalRepository.ts`
- Create: `QtMusicServerFastify/src/modules/tags/legacyTagProposalRepository.ts`
- Create: `QtMusicServerFastify/src/modules/tags/mysqlTagProposalRepository.ts`
- Create: `QtMusicServerFastify/src/modules/tags/tagProposalService.ts`
- Create: `QtMusicServerFastify/tests/tagProposalService.test.ts`

**Interfaces:**
- Consumes: existing `TagProposal`, `TagCatalogService`, `UploadRepository`, `MediaCatalog`, and `InboxService` contracts.
- Produces: `TagProposalRepository.create`, `findByOperation`, `findById`, `listForUpload`, `listPending`, and `resolve`; `TagProposalService.submit`, `forUpload`, `pending`, and `review`.

- [ ] **Step 1: Write failing repository/service tests**

Cover normalized submission, upload ownership, canonical-name reuse without early publication, idempotent operation replay, operation-ID conflict, and pending-only review transitions.

```ts
const first = await service.submit({
  actorId: 'user-1', operationId: 'op-1', uploadId: 'upl-1',
  enteredTitle: '  Ｊａｚｚ ', requestedProminence: 'primary'
});
assert.equal(first.normalizedTitle, 'jazz');
assert.equal(first.state, 'pending');
assert.equal((await service.submit(sameInput)).proposalId, first.proposalId);
```

- [ ] **Step 2: Run the focused test and verify red**

Run: `cd QtMusicServerFastify; npx tsx --test tests/tagProposalService.test.ts`

Expected: imports fail because the proposal repository and service do not exist.

- [ ] **Step 3: Implement both persistence adapters**

The shared repository contract is:

```ts
interface TagProposalRepository {
  create(proposal: TagProposal): Promise<TagProposal>;
  findByOperation(proposerAccountId: string, operationId: string): Promise<TagProposal | null>;
  findById(proposalId: string): Promise<TagProposal | null>;
  listForUpload(uploadId: string): Promise<TagProposal[]>;
  listPending(limit: number, offset: number): Promise<TagProposal[]>;
  resolve(input: ProposalResolution): Promise<TagProposal>;
}
```

The JSON adapter performs transitions inside `Store.update`. The MySQL adapter uses an update constrained by `proposal_id` and `state = 'pending'`, then distinguishes not-found from an already completed proposal. Duplicate `(proposer_account_id, operation_id)` inserts load and return the previous row.

- [ ] **Step 4: Implement proposal validation and transitions**

`submit` requires exactly one of `uploadId` or `musicId`, verifies upload ownership or catalog existence, normalizes the title, records an existing canonical match only as `resolvedTagKey`, and keeps state `pending`. `review` supports:

```ts
type ProposalDecision =
  | { kind: 'accept'; prominence?: TagProminence }
  | { kind: 'merge'; targetTagKey: string; prominence?: TagProminence }
  | { kind: 'reject'; reason: string };
```

Accept creates/reuses a canonical tag through `TagCatalogService`; merge resolves an active target; reject requires a reason. All decisions record reviewer and timestamp, and repeated completed decisions return the stored result only when the requested outcome is equivalent.

- [ ] **Step 5: Verify and commit**

Run:

```powershell
cd QtMusicServerFastify
npx tsx --test tests/tagProposalService.test.ts tests/tagDomain.test.ts tests/tagRepository.test.ts
npm run typecheck
npm run check:architecture
```

Commit: `feat(server): add durable tag proposal workflow`

---

### Task 2: Authenticated Proposal and Administrator Review APIs

**Files:**
- Modify: `QtMusicServerFastify/src/serverContext.ts`
- Modify: `QtMusicServerFastify/src/app.ts`
- Modify: `QtMusicServerFastify/src/modules/tags/tagRoutes.ts`
- Modify: `QtMusicServerFastify/src/modules/admin/adminRoutes.ts`
- Create: `QtMusicServerFastify/tests/tagProposalRoutes.test.ts`

**Interfaces:**
- Consumes: `TagProposalService` from Task 1 and existing request identity hooks.
- Produces: user submission/read routes and administrator pending/review routes.

- [ ] **Step 1: Write route authorization and compatibility tests**

Verify authenticated users may submit only against their own upload, owner/admin may list and decide pending proposals, ordinary users receive 403 from administrator routes, and response DTOs never trust caller-supplied account or role fields.

```text
POST /v1/uploads/:uploadId/tag-proposals
GET  /v1/uploads/:uploadId/tag-proposals
GET  /v1/admin/tag-proposals?limit=100&offset=0
POST /v1/admin/tag-proposals/:proposalId/review
```

- [ ] **Step 2: Run the focused test and verify red**

Run: `cd QtMusicServerFastify; npx tsx --test tests/tagProposalRoutes.test.ts`

Expected: 404 for all new endpoints.

- [ ] **Step 3: Wire one proposal service into `buildApp()`**

Choose `MySqlTagProposalRepository(store.connectionPool())` for MySQL and `LegacyTagProposalRepository(store)` for JSON. Construct `TagProposalService` once and expose it as `app.qt.tagProposals`; routes never construct repositories.

- [ ] **Step 4: Add authenticated routes and error envelopes**

Submission derives `actorId` from `request.requestIdentity`. Administrator review reuses `isAdministrator`. Domain conflicts return `{ code: 409, payload: { error_code } }`; invalid decisions return 400; missing upload/proposal/tag returns 404.

- [ ] **Step 5: Verify and commit**

Run focused tests, `npm test`, `npm run typecheck`, `npm run check:architecture`, and `npm run build`.

Commit: `feat(server): expose moderated tag proposal APIs`

---

### Task 3: Upload Publication and Mailbox Integration

**Files:**
- Modify: `QtMusicServerFastify/src/modules/upload/uploadModerationService.ts`
- Modify: `QtMusicServerFastify/src/modules/admin/adminRoutes.ts`
- Modify: `QtMusicServerFastify/src/modules/tags/tagProposalService.ts`
- Modify: `QtMusicServerFastify/tests/uploadModerationRoutes.test.ts`
- Modify: `QtMusicServerFastify/tests/uploadPublicationE2E.test.ts`

**Interfaces:**
- Consumes: resolved upload proposals and existing `TrackTagService`.
- Produces: publication-time canonical assignments and one deduplicated combined result message.

- [ ] **Step 1: Write publication integration tests**

Cover mixed accepted/merged/rejected proposals, unresolved proposals remaining queued, accepted assignments applied only after media publication, fourth-primary conflict handling, song rejection leaving proposals independently reviewable, and retry producing no duplicate assignment or inbox result.

- [ ] **Step 2: Run integration tests and verify red**

Run: `cd QtMusicServerFastify; npx tsx --test tests/uploadModerationRoutes.test.ts tests/uploadPublicationE2E.test.ts`

Expected: publication succeeds but creates no tag assignments or tag decision summary.

- [ ] **Step 3: Add a publication hook to the existing moderation service**

After catalog reconciliation yields `mediaId`, load resolved proposals for the upload and assign accepted/merged tags through `TrackTagService` with source `moderation`. Do not introduce another publisher or mutate `song_tags` directly. If assignment fails, retain the quarantine recovery behavior and finish as `publishing_failed`.

- [ ] **Step 4: Deduplicate the combined result notification**

Extend the existing `createPrivateOnce` payload with accepted, merged, rejected, and pending proposal summaries, keyed by the upload review operation ID. Replays return the same underlying decision and do not add messages.

- [ ] **Step 5: Verify and commit**

Run focused tests, full server tests, typecheck, architecture check, and build.

Commit: `feat(server): publish reviewed upload tags`

---

### Task 4: Host Capability and Compact Moderation Surface

**Files:**
- Create: `interface/IMusicTagService.h`
- Create: `account_sync/musictagruntime.h`
- Create: `account_sync/musictagruntime.cpp`
- Modify: `interface/PluginCapabilities.h`
- Modify: `qtmusic.h`
- Modify: `qtmusic.cpp`
- Modify: `pluginmanager.cpp`
- Modify: `plugins/upload/uploadmodulepage.h`
- Modify: `plugins/upload/uploadmodulepage.cpp`
- Modify: administrator plugin source selected by the existing `server.administration` capability
- Create: `tests/plugin_runtime/tst_musictagruntime.cpp`
- Create: `tests/plugin_runtime/tst_tagmoderationui.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: Task 2 proposal DTOs/routes and existing authenticated account transport.
- Produces: token-free `music.tags/1.0` semantic capability used by upload and administrator plugins.

- [ ] **Step 1: Write fake-capability Qt tests**

Verify DTO parsing, submit/list/review commands, role/capability visibility, plugin stop safety, and that plugin sources contain no `Authorization`, bearer token, SQL, or unrestricted network client.

- [ ] **Step 2: Implement the host runtime**

The runtime owns authenticated HTTP and maps envelopes into typed DTOs. The interface exposes semantic methods only: canonical search, proposal submission, pending review, and review decision.

- [ ] **Step 3: Add upload and administrator presentation**

Upload receives canonical search, selected tags, new proposal entry, and primary/secondary choice. Administrator upload rows embed a compact proposal summary and link to the full tag administration page; controls appear only for owner/admin with `tag-admin`.

- [ ] **Step 4: Verify and commit**

Run focused CTest targets, server tests, static capability checks, and the configured Qt Release build.

Commit: `feat(plugin): add moderated tag workflow`

---

## Checkpoint Acceptance

- Ordinary users can propose tags without mutating canonical vocabulary.
- Existing canonical selections and new names remain hidden from public song data until publication.
- Administrators can independently accept, merge, reject, or defer each proposal.
- Approved uploads publish only resolved assignments and retain the three-primary invariant.
- Song rejection does not silently reject or promote tag proposals.
- Result messages are deduplicated across retries.
- Plugins use host capabilities and never receive credentials or storage access.
