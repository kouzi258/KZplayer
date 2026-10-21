# Song Tag Server Foundation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the legacy snapshot-based tag mutations with a governed, transactional server tag foundation while preserving existing read routes.

**Architecture:** Keep canonical tags in the existing MySQL/JSON storage boundary, but route all tag behavior through `TagCatalogService` and `TrackTagService`. MySQL mutations use row locks and unique constraints; the JSON fallback uses the existing serialized `Store.update` path. `TagService` becomes a compatibility facade instead of owning persistence rules.

**Tech Stack:** TypeScript 5.8, Fastify 5, TypeBox, mysql2/promise, Node test runner, existing `Store` and request identity infrastructure.

**Spec:** `docs/superpowers/specs/2026-09-11-song-tag-governance-design.md`

## Global Constraints

- Reuse the existing MySQL database, `tags`, and `song_tags`; do not add another database or JSON tag column.
- A song may have at most three `primary` tag assignments.
- Prominence belongs to the song/tag assignment, not the canonical tag.
- Only `owner` and `admin` may mutate canonical server tags or server assignments.
- Plugins and clients never receive database credentials or unrestricted storage access.
- Preserve the JSON storage driver as the development/compatibility fallback.
- Add no runtime dependency.
- Do not implement hierarchy, automatic classification, federation, or learned ranking in this plan.
- Execute inline in the current task; do not dispatch subagents.
- Stop for review if one implementation task reaches 20 minutes.

---

## File Map

**Create**

- `QtMusicServerFastify/src/modules/tags/tagTypes.ts`: canonical tag and assignment vocabulary, normalization, errors, and constants.
- `QtMusicServerFastify/src/modules/tags/tagRepository.ts`: persistence contract shared by MySQL and JSON adapters.
- `QtMusicServerFastify/src/modules/tags/legacyTagRepository.ts`: serialized JSON/legacy implementation.
- `QtMusicServerFastify/src/modules/tags/mysqlTagRepository.ts`: transactional MySQL implementation and legacy-row normalization.
- `QtMusicServerFastify/src/modules/tags/tagCatalogService.ts`: canonical tag lifecycle and merge policy.
- `QtMusicServerFastify/src/modules/tags/trackTagService.ts`: assignment policy and three-primary invariant.
- `QtMusicServerFastify/tests/tagDomain.test.ts`: pure domain and service tests.
- `QtMusicServerFastify/tests/tagRepository.test.ts`: repository contract and schema assertions.
- `QtMusicServerFastify/tests/tagRoutes.test.ts`: authorization and compatibility route tests.

**Modify**

- `CONTEXT.md`: add the approved tag-domain terms.
- `QtMusicServerFastify/src/storage/types.ts`: persist new tag fields, aliases, and proposals in legacy snapshots.
- `QtMusicServerFastify/src/storage/mysql/schema.ts`: add columns/tables/index definitions through the sole approved DDL owner.
- `QtMusicServerFastify/src/storage/mysql/mysqlStore.ts`: round-trip new fields so unrelated legacy updates cannot erase them.
- `QtMusicServerFastify/src/modules/tags/tagService.ts`: reduce to a compatibility facade over the new services.
- `QtMusicServerFastify/src/modules/tags/tagRoutes.ts`: authorize mutations and return assignment metadata.
- `QtMusicServerFastify/src/modules/admin/adminRoutes.ts`: advertise tag administration capability.
- `QtMusicServerFastify/src/serverContext.ts`: expose the two tag services.
- `QtMusicServerFastify/src/app.ts`: construct the proper repository, initialize it, and register services once.

---

### Task 1: Freeze Domain Vocabulary and Validation

**Files:**
- Create: `QtMusicServerFastify/src/modules/tags/tagTypes.ts`
- Create: `QtMusicServerFastify/tests/tagDomain.test.ts`
- Modify: `CONTEXT.md`

**Interfaces:**
- Produces: `MAX_PRIMARY_TAGS`, `TagStatus`, `TagProminence`, `TagAssignmentSource`, `CanonicalTag`, `SongTagAssignment`, `TagAlias`, `TagProposal`, `TagDomainError`, and `normalizeTagTitle(raw)`.
- Consumes: no new project interface.

- [ ] **Step 1: Write normalization and vocabulary tests**

```ts
import assert from 'node:assert/strict';
import test from 'node:test';
import {
  MAX_PRIMARY_TAGS, TagDomainError, normalizeTagTitle
} from '../src/modules/tags/tagTypes.js';

test('tag titles use NFKC, collapsed spaces, and lowercase identity', () => {
  assert.deepEqual(normalizeTagTitle('  Ｅlectronic   Pop  '), {
    title: 'Electronic Pop', normalizedTitle: 'electronic pop'
  });
  assert.equal(MAX_PRIMARY_TAGS, 3);
});

test('tag titles reject empty and overlong values', () => {
  assert.throws(() => normalizeTagTitle('  '),
    (error) => error instanceof TagDomainError && error.code === 'invalid_tag_title');
  assert.throws(() => normalizeTagTitle('x'.repeat(129)), TagDomainError);
});
```

- [ ] **Step 2: Run the test and verify the module is missing**

Run: `cd QtMusicServerFastify; npx tsx --test tests/tagDomain.test.ts`

Expected: FAIL because `tagTypes.js` cannot be resolved.

- [ ] **Step 3: Add the domain types and exact normalizer**

```ts
export const MAX_PRIMARY_TAGS = 3;
export type TagStatus = 'active' | 'disabled' | 'merged';
export type TagProminence = 'primary' | 'secondary';
export type TagAssignmentSource = 'moderation' | 'administrator' | 'migration';
export type TagProposalState = 'pending' | 'accepted' | 'merged' | 'rejected' | 'cancelled';

export class TagDomainError extends Error {
  constructor(readonly code: string, message: string, readonly httpStatus = 400) {
    super(message);
  }
}

export function normalizeTagTitle(raw: string): { title: string; normalizedTitle: string } {
  const title = raw.normalize('NFKC').trim().replace(/\s+/gu, ' ');
  if (!title || [...title].length > 128) {
    throw new TagDomainError('invalid_tag_title', 'tag title must contain 1 to 128 characters');
  }
  return { title, normalizedTitle: title.toLowerCase() };
}
```

Define the records with the exact fields approved by the spec: stable IDs/keys,
titles, normalized titles, status/prominence/source, actor/reviewer IDs, operation
ID, resolution target, reason, and ISO timestamps. Keep records transport-neutral;
snake_case conversion belongs to routes.

```ts
export interface CanonicalTag {
  tagKey: string; title: string; normalizedTitle: string;
  description: string; color: string; status: TagStatus;
  createdByAccountId: string; mergedIntoTagKey: string;
  createdAt: string; updatedAt: string;
}
export interface SongTagAssignment {
  musicId: string; tagKey: string; prominence: TagProminence;
  weight: number; source: TagAssignmentSource;
  createdAt: string; updatedAt: string;
}
export interface TagAlias {
  aliasNormalized: string; tagKey: string; displayTitle: string;
  createdByAccountId: string; createdAt: string;
}
export interface TagProposal {
  proposalId: string; operationId: string; proposerAccountId: string;
  uploadId: string; musicId: string; enteredTitle: string;
  normalizedTitle: string; requestedProminence: TagProminence;
  state: TagProposalState; resolvedTagKey: string;
  reviewerAccountId: string; reason: string;
  createdAt: string; updatedAt: string;
}
```

- [ ] **Step 4: Add glossary entries**

Append concise definitions for `Canonical Tag`, `Tag Proposal`, `Song Tag Assignment`,
`Primary Tag`, `Secondary Tag`, and `Local Tag` to `CONTEXT.md`, matching the spec.

- [ ] **Step 5: Verify and commit**

Run: `cd QtMusicServerFastify; npx tsx --test tests/tagDomain.test.ts; npm run typecheck`

Expected: both commands PASS.

```powershell
git add CONTEXT.md QtMusicServerFastify/src/modules/tags/tagTypes.ts QtMusicServerFastify/tests/tagDomain.test.ts
git commit -m "feat(server): define governed tag domain"
```

---

### Task 2: Add Backward-Compatible Persistence Shape

**Files:**
- Modify: `QtMusicServerFastify/src/storage/types.ts`
- Modify: `QtMusicServerFastify/src/storage/mysql/schema.ts`
- Modify: `QtMusicServerFastify/src/storage/mysql/mysqlStore.ts`
- Create: `QtMusicServerFastify/tests/tagRepository.test.ts`

**Interfaces:**
- Consumes: domain field names from Task 1.
- Produces: durable `tags`, `song_tags`, `tag_aliases`, and `tag_proposals` schema; complete legacy snapshot round-trip.

- [ ] **Step 1: Write schema and JSON round-trip tests**

Add tests that assert:

```ts
const schema = schemaStatements.join('\n');
assert.match(schema, /normalized_title/i);
assert.match(schema, /prominence ENUM\('primary', 'secondary'\)/i);
assert.match(schema, /CREATE TABLE IF NOT EXISTS tag_aliases/i);
assert.match(schema, /CREATE TABLE IF NOT EXISTS tag_proposals/i);
assert.match(schema, /UNIQUE KEY uq_tag_proposal_operation/i);
```

Create a temporary `JsonFileStore`, write one canonical tag, alias, proposal, and
primary assignment, then read it back and compare all fields. This catches silent
loss during unrelated `Store.update` operations.

```ts
await store.update((data) => {
  data.tags.push(tagRow);
  data.musicTags.push(primaryAssignmentRow);
  data.tagAliases.push(aliasRow);
  data.tagProposals.push(proposalRow);
});
await store.update((data) => { data.inbox.push(messageRow); });
const saved = await store.read();
assert.deepEqual(saved.tagAliases, [aliasRow]);
assert.deepEqual(saved.tagProposals, [proposalRow]);
assert.equal(saved.musicTags[0]?.prominence, 'primary');
```

- [ ] **Step 2: Run tests and verify missing fields/tables**

Run: `cd QtMusicServerFastify; npx tsx --test tests/tagRepository.test.ts`

Expected: FAIL on missing schema and `DatabaseShape` properties.

- [ ] **Step 3: Extend storage records without importing module-layer types**

Extend `TagRecord` with `normalizedTitle`, `status`, `createdByAccountId`, and
`mergedIntoTagKey`. Extend `MusicTagRecord` with `prominence`, `source`, and
`updatedAt`. Add storage records for aliases and proposals, then add
`tagAliases` and `tagProposals` arrays to `DatabaseShape`.

Use optional fields only while reading an old JSON file; `cleanShape()` must return
fully normalized records.

- [ ] **Step 4: Add DDL and idempotent column migrations**

Fresh tables must contain these keys:

```sql
normalized_title VARCHAR(128) NOT NULL,
status ENUM('active','disabled','merged') NOT NULL DEFAULT 'active',
created_by_account_id VARCHAR(64) NOT NULL DEFAULT '',
merged_into_tag_key VARCHAR(96) NOT NULL DEFAULT ''
active_normalized_title VARCHAR(128)
  GENERATED ALWAYS AS (
    CASE WHEN status = 'active' THEN normalized_title ELSE NULL END
  ) STORED,
UNIQUE KEY uq_tags_active_normalized (active_normalized_title)
```

```sql
prominence ENUM('primary','secondary') NULL,
source ENUM('moderation','administrator','migration') NOT NULL DEFAULT 'migration',
updated_at DATETIME(3) NULL
```

Add `tag_aliases(alias_normalized PRIMARY KEY, tag_key, display_title,
created_by_account_id, created_at)` and `tag_proposals(proposal_id PRIMARY KEY,
operation_id, proposer_account_id, upload_id, music_id, entered_title,
normalized_title, requested_prominence, state, resolved_tag_key,
reviewer_account_id, reason, created_at, updated_at)`. Add unique key
`uq_tag_proposal_operation(proposer_account_id, operation_id)`.

Keep all DDL strings in `storage/mysql/schema.ts`. Add column migrations for old
tables, but leave legacy `prominence` nullable until the repository initialization
in Task 3 backfills every row.

- [ ] **Step 5: Round-trip all new rows in `MySqlStore`**

Update `empty`, `read`, `write`, `clear`, insert methods, row mappers, and
`cleanShape`. Delete children in this order before snapshot replacement:
`song_tags`, `tag_proposals`, `tag_aliases`, then `tags`. Insert parents before
children. Default old JSON assignments to an unset migration marker rather than
silently choosing prominence in the mapper.

- [ ] **Step 6: Verify and commit**

Run: `cd QtMusicServerFastify; npx tsx --test tests/tagRepository.test.ts; npm run typecheck; npm run check:architecture`

Expected: all commands PASS and DDL remains owned only by `schema.ts`.

```powershell
git add QtMusicServerFastify/src/storage/types.ts QtMusicServerFastify/src/storage/mysql/schema.ts QtMusicServerFastify/src/storage/mysql/mysqlStore.ts QtMusicServerFastify/tests/tagRepository.test.ts
git commit -m "feat(server): persist governed tag records"
```

---

### Task 3: Introduce Transactional Repositories and Deep Services

**Files:**
- Create: `QtMusicServerFastify/src/modules/tags/tagRepository.ts`
- Create: `QtMusicServerFastify/src/modules/tags/legacyTagRepository.ts`
- Create: `QtMusicServerFastify/src/modules/tags/mysqlTagRepository.ts`
- Create: `QtMusicServerFastify/src/modules/tags/tagCatalogService.ts`
- Create: `QtMusicServerFastify/src/modules/tags/trackTagService.ts`
- Modify: `QtMusicServerFastify/tests/tagDomain.test.ts`
- Modify: `QtMusicServerFastify/tests/tagRepository.test.ts`

**Interfaces:**
- Consumes: Task 1 domain records and Task 2 persistence.
- Produces:

```ts
export interface TagRepository {
  initialize(): Promise<void>;
  listTags(includeInactive: boolean): Promise<CanonicalTag[]>;
  findTag(tagKey: string): Promise<CanonicalTag | null>;
  findByNormalizedTitle(normalizedTitle: string): Promise<CanonicalTag | null>;
  saveTag(tag: CanonicalTag): Promise<CanonicalTag>;
  disableTag(tagKey: string, actorId: string, at: string): Promise<CanonicalTag>;
  mergeTag(sourceKey: string, targetKey: string, actorId: string, at: string): Promise<CanonicalTag>;
  aliasesFor(tagKey: string): Promise<TagAlias[]>;
  assignmentsForSong(musicId: string): Promise<SongTagAssignment[]>;
  setAssignment(input: SongTagAssignment): Promise<SongTagAssignment>;
  removeAssignment(musicId: string, tagKey: string): Promise<void>;
}
```

```ts
class TagCatalogService {
  list(includeInactive?: boolean): Promise<CanonicalTag[]>;
  createOrUpdate(input: { tagKey?: string; title: string; description?: string;
    color?: string; actorId: string }): Promise<CanonicalTag>;
  disable(tagKey: string, actorId: string): Promise<CanonicalTag>;
  merge(sourceKey: string, targetKey: string, actorId: string): Promise<CanonicalTag>;
  resolve(input: string): Promise<CanonicalTag | null>;
}

class TrackTagService {
  forSong(musicId: string): Promise<Array<{ tag: CanonicalTag;
    assignment: SongTagAssignment }>>;
  assign(input: { musicId: string; tagKey: string; prominence: TagProminence;
    weight?: number; actorId: string }): Promise<SongTagAssignment>;
  unassign(musicId: string, tagKey: string): Promise<void>;
}
```

- [ ] **Step 1: Write one repository contract for both adapters**

The contract must create two tags, assign three primary tags successfully, reject a
fourth with `too_many_primary_tags`, update an existing primary without increasing
the count, remove an assignment, disable a tag, and merge duplicate assignments
without producing a duplicate song/tag pair.

Use `LegacyTagRepository` with a temporary `JsonFileStore`. Use a focused in-memory
SQL pool, following `tests/uploadModerationRepository.test.ts`, for
`MySqlTagRepository`; assert that assignment writes acquire a transaction and lock
the song row with `FOR UPDATE`.

- [ ] **Step 2: Write service policy tests**

```ts
await assert.rejects(
  tracks.assign({ musicId: 'song-1', tagKey: 'missing', prominence: 'secondary', actorId: 'admin-1' }),
  (error) => error instanceof TagDomainError && error.code === 'tag_not_found'
);
assert.equal((await catalog.createOrUpdate({ title: '  Jazz ', actorId: 'admin-1' })).normalizedTitle, 'jazz');
assert.equal((await catalog.createOrUpdate({ title: 'Ｊａｚｚ', actorId: 'admin-1' })).tagKey,
  (await catalog.resolve('jazz'))?.tagKey);
```

- [ ] **Step 3: Run focused tests and verify missing implementations**

Run: `cd QtMusicServerFastify; npx tsx --test tests/tagDomain.test.ts tests/tagRepository.test.ts`

Expected: FAIL because repositories and services do not exist.

- [ ] **Step 4: Implement the legacy repository atomically**

Use only `Store.update` for mutations. During `initialize()`, group old assignments
by song, sort by descending weight then tag key, set the first three to `primary`,
the remainder to `secondary`, set source `migration`, and persist normalized tag
titles. Do not reclassify rows that already have prominence.

```ts
const pending = data.musicTags.filter((row) => !row.prominence);
for (const musicId of new Set(pending.map((row) => row.musicId))) {
  const ranked = pending.filter((row) => row.musicId === musicId)
    .sort((a, b) => b.weight - a.weight || a.tagKey.localeCompare(b.tagKey));
  ranked.forEach((row, index) => {
    row.prominence = index < MAX_PRIMARY_TAGS ? 'primary' : 'secondary';
    row.source = 'migration';
    row.updatedAt = row.createdAt;
  });
}
```

- [ ] **Step 5: Implement the MySQL repository with transaction locks**

`setAssignment()` must begin a transaction, lock the target song and its tag rows,
verify both records are active, count primary assignments excluding the same key,
reject a fourth primary, upsert the assignment, and commit. Roll back on every
error and always release the connection.

```sql
SELECT music_id FROM songs WHERE music_id = ? FOR UPDATE;
SELECT tag_key, prominence FROM song_tags WHERE music_id = ? FOR UPDATE;
INSERT INTO song_tags
  (music_id, tag_key, prominence, weight, source, created_at, updated_at)
VALUES (?, ?, ?, ?, ?, ?, ?)
ON DUPLICATE KEY UPDATE prominence = VALUES(prominence),
  weight = VALUES(weight), source = VALUES(source), updated_at = VALUES(updated_at);
```

`mergeTag()` must lock source and target tags, move source assignments with
`INSERT ... SELECT ... ON DUPLICATE KEY UPDATE`, preserve `primary` if either side
is primary, preserve maximum weight, delete source assignments, write source/alias
mappings, mark source `merged`, and commit.

`initialize()` must normalize old tag rows, merge duplicate active normalized names
deterministically by oldest `created_at` then `tag_key`, classify only null legacy
prominence values by descending weight/tag key, and then execute the unique active
normalized-title index statement exported by `schema.ts`. Re-running initialization
must make no further changes.

Use this exact merge precedence when duplicate legacy names are found:

```ts
const canonical = rows.sort((a, b) => a.createdAt.localeCompare(b.createdAt)
  || a.tagKey.localeCompare(b.tagKey))[0];
```

- [ ] **Step 6: Implement services as the only policy entry points**

Generate a stable tag key only after normalization. `createOrUpdate()` resolves an
existing normalized title before insertion. Reject mutations of merged tags except
through `merge()`. `TrackTagService` verifies media existence through `MediaCatalog`
before delegating the transactional assignment.

```ts
const normalized = normalizeTagTitle(input.title);
const existing = await repository.findByNormalizedTitle(normalized.normalizedTitle);
if (existing) return existing;
return repository.saveTag({
  tagKey: (input.tagKey?.trim() || stableId(normalized.normalizedTitle)).slice(0, 96),
  ...normalized, description: input.description?.trim() ?? '',
  color: input.color?.trim() ?? '', status: 'active',
  createdByAccountId: input.actorId, mergedIntoTagKey: '',
  createdAt: nowIso(), updatedAt: nowIso()
});
```

- [ ] **Step 7: Verify and commit**

Run: `cd QtMusicServerFastify; npx tsx --test tests/tagDomain.test.ts tests/tagRepository.test.ts; npm run typecheck; npm run check:architecture`

Expected: all commands PASS.

```powershell
git add QtMusicServerFastify/src/modules/tags QtMusicServerFastify/tests/tagDomain.test.ts QtMusicServerFastify/tests/tagRepository.test.ts
git commit -m "feat(server): add transactional tag services"
```

---

### Task 4: Wire Services and Secure Compatibility Routes

**Files:**
- Modify: `QtMusicServerFastify/src/modules/tags/tagService.ts`
- Modify: `QtMusicServerFastify/src/modules/tags/tagRoutes.ts`
- Modify: `QtMusicServerFastify/src/modules/admin/adminRoutes.ts`
- Modify: `QtMusicServerFastify/src/serverContext.ts`
- Modify: `QtMusicServerFastify/src/app.ts`
- Create: `QtMusicServerFastify/tests/tagRoutes.test.ts`

**Interfaces:**
- Consumes: `TagCatalogService` and `TrackTagService` from Task 3.
- Produces: secured legacy-compatible routes and `tag-admin` capability discovery.

- [ ] **Step 1: Write route authorization and compatibility tests**

Construct a small Fastify fixture using a temporary `JsonFileStore`, legacy tag
repository, fake catalog, and request identity hook. Verify:

```ts
assert.equal((await app.inject({ method: 'POST', url: '/tags',
  payload: { title: 'Jazz' }, headers: { 'x-test-role': 'user' } })).statusCode, 403);

assert.equal((await app.inject({ method: 'POST', url: '/tags',
  payload: { title: 'Jazz' }, headers: { 'x-test-role': 'admin' } })).statusCode, 200);

const linked = await app.inject({ method: 'POST', url: '/media/song-1/tags/jazz',
  payload: { prominence: 'primary', weight: 10 }, headers: { 'x-test-role': 'owner' } });
assert.equal(linked.statusCode, 200);
assert.equal(linked.json().payload.link.prominence, 'primary');
```

Also verify public list/read routes still return `tag_key`, `title`, `description`,
and `color`; disabled tags are omitted; a fourth primary returns HTTP 409 with
`error_code: 'too_many_primary_tags'`; and admin status advertises `tag-admin`.

- [ ] **Step 2: Run tests and verify legacy routes are unsecured**

Run: `cd QtMusicServerFastify; npx tsx --test tests/tagRoutes.test.ts`

Expected: FAIL because ordinary users can mutate tags and assignment prominence is absent.

- [ ] **Step 3: Wire one repository and service pair in `buildApp()`**

Select `MySqlTagRepository(store.connectionPool())` for MySQL and
`LegacyTagRepository(store)` otherwise. Await `repository.initialize()` once.
Construct `TagCatalogService` and `TrackTagService`, place them in `ServerContext`,
and return them from `buildApp()` for integration tests. Routes must consume
`app.qt.tagCatalog` and `app.qt.trackTags`, never construct their own service.

- [ ] **Step 4: Convert `TagService` into a compatibility facade**

Keep existing public method names where useful, but delegate reads and mutations to
the two new services. Its payload mapper must preserve legacy fields and may add
`status`, `prominence`, `weight`, and `source`. Remove all direct `Store` mutation.

- [ ] **Step 5: Secure and adapt routes**

Reuse the owner/admin identity rule from `adminRoutes.ts`. GET routes remain
readable under existing connection policy. POST/DELETE routes require owner/admin.
Accept optional `prominence` and `weight`; default old callers to `secondary`.
Map `TagDomainError.httpStatus` and `code` into the existing envelope. Use HTTP 409
for duplicate/conflict and primary-limit failures.

- [ ] **Step 6: Advertise the capability and verify the full server**

Add `tag-admin` to `/v1/admin/status` capabilities.

Run:

```powershell
cd QtMusicServerFastify
npx tsx --test tests/tagRoutes.test.ts tests/tagDomain.test.ts tests/tagRepository.test.ts
npm run typecheck
npm run check:architecture
npm test
npm run build
```

Expected: all tests, architecture checks, typecheck, and build PASS.

- [ ] **Step 7: Commit the server foundation checkpoint**

```powershell
git add QtMusicServerFastify/src/app.ts QtMusicServerFastify/src/serverContext.ts QtMusicServerFastify/src/modules/tags QtMusicServerFastify/src/modules/admin/adminRoutes.ts QtMusicServerFastify/tests/tagRoutes.test.ts
git commit -m "feat(server): secure governed tag APIs"
```

---

## Phase-One Acceptance

- Existing tag data survives startup and unrelated legacy store writes.
- Existing weighted assignments migrate once into at most three primary tags.
- JSON and MySQL adapters satisfy the same repository contract.
- Concurrent MySQL mutations cannot create a fourth primary tag.
- Canonical-name normalization, disable, merge, and alias resolution are stable.
- Existing read routes retain their response fields.
- Existing mutation routes now require owner/admin and use the deep services.
- No upload, client, or plugin UI behavior is changed in this phase.
- The next plan starts with tag proposal persistence and upload moderation integration.
