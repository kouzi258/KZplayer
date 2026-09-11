export const MAX_PRIMARY_TAGS = 3;

export type TagStatus = 'active' | 'disabled' | 'merged';
export type TagProminence = 'primary' | 'secondary';
export type TagAssignmentSource = 'moderation' | 'administrator' | 'migration';
export type TagProposalState = 'pending' | 'accepted' | 'merged' | 'rejected' | 'cancelled';

export interface CanonicalTag {
  tagKey: string;
  title: string;
  normalizedTitle: string;
  description: string;
  color: string;
  status: TagStatus;
  createdByAccountId: string;
  mergedIntoTagKey: string;
  createdAt: string;
  updatedAt: string;
}

export interface SongTagAssignment {
  musicId: string;
  tagKey: string;
  prominence: TagProminence;
  weight: number;
  source: TagAssignmentSource;
  createdAt: string;
  updatedAt: string;
}

export interface TagAlias {
  aliasNormalized: string;
  tagKey: string;
  displayTitle: string;
  createdByAccountId: string;
  createdAt: string;
}

export interface TagProposal {
  proposalId: string;
  operationId: string;
  proposerAccountId: string;
  uploadId: string;
  musicId: string;
  enteredTitle: string;
  normalizedTitle: string;
  requestedProminence: TagProminence;
  state: TagProposalState;
  resolvedTagKey: string;
  reviewerAccountId: string;
  reason: string;
  createdAt: string;
  updatedAt: string;
}

export class TagDomainError extends Error {
  constructor(
    readonly code: string,
    message: string,
    readonly httpStatus = 400
  ) {
    super(message);
    this.name = 'TagDomainError';
  }
}

export function normalizeTagTitle(raw: string): {
  title: string;
  normalizedTitle: string;
} {
  const title = raw.normalize('NFKC').trim().replace(/\s+/gu, ' ');
  if (!title || [...title].length > 128) {
    throw new TagDomainError(
      'invalid_tag_title',
      'tag title must contain 1 to 128 characters'
    );
  }
  return {
    title,
    normalizedTitle: title.toLowerCase()
  };
}
