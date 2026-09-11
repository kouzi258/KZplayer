# Song Tag Governance Design

## 1. Purpose

QtMusic needs reusable song classification across upload, download, LAN catalog,
local library, and search workflows. A song may have many tags, but only a small
number should be prominent in ordinary library views. User-created vocabulary
also needs moderation before it becomes shared server data.

This design adds governed, many-to-many tags without creating a second tag system.
It extends the existing server `tags` and `song_tags` storage and wraps the existing
tag routes behind deeper domain services. Audio files and embedded media metadata
do not become the source of truth for shared tags.

## 2. Scope

The first delivery provides:

- canonical server tags with aliases and lifecycle state;
- per-song primary and secondary tag assignments;
- at most three primary tags per song;
- user tag proposals during upload and from the local library;
- independent administrator review of songs and proposed tags;
- local-only tags that remain usable offline;
- server-to-client tag projection for browsing, downloads, and synchronization;
- primary/secondary-aware search and similar-song ranking;
- an administrator-only tag management plugin;
- compatibility adapters over the existing tag APIs and data.

Hierarchical taxonomies, automatic audio classification, public moderator roles,
cross-server federation, and machine-learned ranking are outside this slice.

## 3. Existing Assets and Non-Goals

The server already owns tag persistence and routes through:

- `QtMusicServerFastify/src/modules/tags/tagService.ts`;
- `QtMusicServerFastify/src/modules/tags/tagRoutes.ts`;
- the MySQL `tags` and `song_tags` tables;
- `TagRecord` and `MusicTagRecord` storage contracts.

These remain the migration base. The implementation must not introduce a parallel
JSON tag column, a second database instance, or plugin-owned database access.

The phrase "external tag database" means that tags are normalized relational data
outside song files and the basic media row. They remain in the server's existing
MySQL deployment so publication and tag changes can be transactional. Local-only
tags use the existing client library database for offline operation.

## 4. Domain Language

### Canonical Tag

An administrator-approved, reusable server vocabulary entry. It has a stable key,
display title, normalized title, optional description and color, and lifecycle
state.

### Tag Proposal

A user's request to create or map a label. A proposal is not visible as canonical
server vocabulary until an administrator accepts or merges it.

### Song Tag Assignment

The relationship between a song and a canonical tag. Prominence belongs to this
relationship, not to the tag itself. The same tag may be primary for one song and
secondary for another.

### Primary Tag

A prominent assignment shown in ordinary song lists and given elevated search and
similarity weight. A song may have no more than three primary tags.

### Secondary Tag

A searchable assignment hidden from compact song rows. It remains visible in song
details and administrator tools and contributes less to ranking.

### Local Tag

A client-owned tag that works offline. It may remain local or be explicitly
submitted as a server proposal. Local edits never mutate canonical server tags
without review.

## 5. Chosen Architecture

The chosen architecture is one canonical per-server vocabulary, moderated proposals,
and relationship-level prominence:

```text
Upload or local library UI
    -> host tag capability
    -> proposal/application services
    -> existing MySQL tag tables

Administrator tag plugin
    -> host administration capability
    -> proposal review + catalog management
    -> audit log + mailbox result

Catalog/search APIs
    -> tag query and ranking service
    -> online, LAN, download, and local projections
```

The server owns canonical vocabulary, moderation policy, assignment constraints,
and online ranking. The host owns credentials, transport, synchronization, and the
local database. Plugins own presentation and semantic user commands only.

## 6. Server Data Model

### 6.1 `tags`

The existing table is extended with:

- `normalized_title`: normalized uniqueness key;
- `status`: `active`, `disabled`, or `merged`;
- `created_by_account_id`: nullable for migrated/system tags;
- `merged_into_tag_key`: target for merged tags;
- existing title, description, color, and timestamps.

Active normalized titles are unique. Disabled and merged rows remain addressable so
historical assignments and old clients do not break.

### 6.2 `song_tags`

The existing association is extended with:

- `prominence`: `primary` or `secondary`;
- `weight`: deterministic order within the same prominence;
- `source`: `moderation`, `administrator`, or `migration`;
- `updated_at` and optional reviewer metadata.

`music_id + tag_key` is unique. A transactional service enforces no more than three
primary assignments for one song.

### 6.3 `tag_proposals`

Each proposal records:

- proposal ID and idempotency/operation ID;
- proposer account ID;
- optional upload ID or published music ID;
- entered title and normalized title;
- requested prominence;
- state: `pending`, `accepted`, `merged`, `rejected`, or `cancelled`;
- resolved canonical tag key when accepted or merged;
- reviewer, reason, and timestamps.

A proposal is independently reviewable from its song. Duplicate concurrent
proposals may resolve to one canonical tag.

### 6.4 `tag_aliases`

Aliases map normalized alternative names to one active canonical tag. Alias keys
are unique. Search may match aliases, but API results return the canonical tag.

### 6.5 Client Projection

The local library stores local tags and song assignments with:

- local stable ID;
- optional server ID and server tag key;
- origin: `local` or `server`;
- prominence and weight;
- sync state: `local_only`, `pending`, `synced`, `rejected`, or `conflict`;
- server revision/source identity.

Server tags are projected locally for offline browsing. A rejected proposal does
not delete the user's local tag.

## 7. Submission and Moderation Workflow

### 7.1 Upload

1. The user may select existing canonical tags and enter new tag proposals.
2. Existing selections become pending publication assignments attached to the
   upload; they do not modify the public catalog early.
3. New names become pending proposals.
4. The administrator reviews the song and each proposal independently.
5. For every proposal the administrator may accept, reject, merge into an existing
   tag, or change requested prominence.
6. Song approval publishes only accepted/resolved assignments.
7. Unresolved proposals remain in the tag review queue without blocking song
   publication.
8. Song rejection closes its pending assignments. An administrator may still
   promote a useful proposal into canonical vocabulary explicitly.

### 7.2 Local Library

Local tag creation takes effect immediately and remains available offline. The user
may explicitly submit a local tag for server review. Submission never blocks local
editing, search, download playback, or deletion.

When accepted, synchronization maps the local tag to the canonical server tag.
When merged, it records the canonical mapping while preserving the user's local
display data. When rejected, the tag remains local and its rejection state is shown
only where relevant.

### 7.3 Administrator Decisions

Song review and tag review use separate state transitions and permissions. A bad
tag cannot force rejection of a valid song, and approval of a song cannot silently
approve its new vocabulary.

Review completion creates a mailbox result for the submitting user. The result
describes song status and accepted, merged, or rejected tags without creating
duplicate messages on retry.

## 8. Tag Administration Plugin

Add an administrator-only `music.tag-admin` plugin. It is discoverable only when
the current account and server capabilities authorize tag administration.

The plugin supports:

- pending proposal review;
- canonical tag creation and editing;
- alias management;
- duplicate inspection and merge;
- disable/reactivate operations;
- song assignment inspection and correction;
- primary/secondary changes with a three-primary preview;
- audit history and structured failure display.

The plugin receives typed DTOs and invokes semantic host commands. It does not get
database credentials, bearer tokens, unrestricted HTTP clients, or direct MySQL
access. Existing upload moderation UI embeds a compact tag review section and links
to this plugin for vocabulary-wide operations instead of duplicating the full tool.

## 9. Client and Feature Integration

### Upload Plugin

Adds canonical tag search, selected-tag chips, proposal entry, and requested
prominence. Client validation is advisory; the server remains authoritative.

### Online and LAN Catalog

Catalog rows receive up to three primary tags. Song detail responses include both
primary and secondary assignments. Filters and searches send normalized tag terms
to the server.

### Downloads

A completed download stores the current server tag projection with the local song.
Later server changes synchronize as revisions without overwriting unrelated
local-only tags.

### Local Library

The library supports local tag CRUD, offline filtering, and explicit proposal
submission. Local and server origins use distinct semantic icons rather than
duplicating rows.

## 10. Display and Search Rules

Compact song rows show no more than three primary tags. Secondary tags are omitted
from compact rows but remain visible in details and administration views.

The baseline server search precedence is:

1. exact song-title match;
2. artist and album match;
3. primary-tag match;
4. secondary-tag match;
5. alias match.

The search service returns a server-computed relevance score and match reasons.
Clients display results and do not invent platform-specific online ranking.

Similar-song scoring uses shared primary tags at high weight, mixed
primary/secondary matches at medium weight, and shared secondary tags at low
weight. Artist, album, and existing popularity signals break ties. Offline search
uses the same ordering with a simpler deterministic local calculation.

Exact numeric weights are configuration owned by `TagSearchService`, not embedded
in UI plugins. This allows tuning without changing the domain contract.

## 11. Invariants and Transactions

- One song has at most three primary tags.
- A song/tag pair exists at most once.
- Canonical normalized names and aliases do not conflict.
- Merged tags resolve to one active canonical target.
- Only accepted or administrator-created tags enter canonical vocabulary.
- Publication never exposes an unresolved proposal as a canonical tag.
- Repeated review and synchronization operation IDs are idempotent.
- Plugins cannot bypass server authorization or assignment constraints.

Song publication and accepted tag assignments commit in one transaction where the
existing upload state permits it. Primary-tag replacement locks or conditionally
updates the song's assignments so concurrent reviewers cannot exceed the limit.

## 12. Failure and Conflict Handling

- Duplicate proposals are accepted by mapping them to the existing canonical tag.
- A concurrent canonical-tag creation retries as a merge resolution, not an error
  that loses the review decision.
- Offline submissions remain queued across restart and use stable operation IDs.
- Server unavailability leaves local tags fully usable.
- Sync conflicts preserve local data and expose a resolvable mapping state.
- A failed mailbox write prevents final notification state but does not duplicate
  the underlying review on retry.
- Disabling or merging a tag never hard-deletes song relationships.
- Search ignores disabled tags unless resolving historical aliases or administrator
  queries.

## 13. Authorization and Audit

Authenticated users may create local tags and submit proposals. Only `owner` and
`admin` roles may create canonical tags directly, review proposals, merge aliases,
disable tags, or modify another user's server assignment.

The server derives account and role from the authenticated session. Client-supplied
role or account identifiers are ignored. Audit events record actor, operation,
affected proposal/tag/song, before/after summary, reason, outcome, and timestamp,
without recording credentials.

## 14. Compatibility and Migration

Existing `tags` and `song_tags` rows are migrated in place. For each song, existing
assignments are ordered by descending `weight`; the first three become primary and
the remainder become secondary. Ties use stable tag-key ordering.

Existing routes remain temporary adapters over the new services. Mutating legacy
routes receive the same authorization, normalization, idempotency, and three-primary
constraints. Deprecation logging identifies callers before removal.

Existing `TagService` responsibilities are split behind the new domain services;
there is no second repository or storage model. Legacy APIs are removed only after
new server, host, plugin, and compatibility acceptance tests pass.

## 15. Verification

Automated tests cover:

- normalized-name and alias uniqueness;
- at-most-three-primary enforcement under concurrency;
- mixed existing-tag and new-proposal upload submission;
- independent song and tag moderation outcomes;
- accept, reject, merge, disable, and idempotent retry behavior;
- mailbox result deduplication;
- ordinary-user rejection from administrator operations;
- online and LAN tag projection;
- download-to-local tag projection and offline persistence;
- local-only tag behavior during server outages;
- synchronization mapping for accepted, merged, and rejected proposals;
- primary matches ranking above secondary and alias matches;
- deterministic similar-song scoring;
- migration of existing weighted assignments;
- compatibility-route behavior.

Manual acceptance verifies compact tag display, tag source icons, upload entry,
administrator review, local offline editing, search ordering, and synchronization
after reconnect.

## 16. Delivery Checkpoints

### Checkpoint 1: Server Model and Compatibility

Add versioned schema changes, repositories, domain services, migration, and
compatibility adapters. Close authorization and concurrency tests first.

### Checkpoint 2: Upload and Moderation Integration

Extend upload DTOs and publication transactions, add proposal review APIs, mailbox
results, host capability methods, and the compact moderation surface.

### Checkpoint 3: Tag Administration Plugin

Deliver the administrator-only plugin with proposal review, canonical CRUD, merge,
disable, assignment correction, and audit views.

### Checkpoint 4: Catalog, Search, and Similarity

Project tags into online and LAN catalogs, implement server ranking, expose match
reasons, and add compatibility/search tests.

### Checkpoint 5: Local Library and Download Synchronization

Add the local projection, local-only CRUD, download snapshots, explicit proposal
submission, offline queueing, conflict handling, and end-to-end acceptance tests.

Each checkpoint is independently buildable and reviewable. Implementation work
should stop at a checkpoint if it approaches the user's twenty-minute review limit.
