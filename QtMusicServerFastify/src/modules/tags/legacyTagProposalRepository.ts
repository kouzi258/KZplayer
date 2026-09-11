import type { Store } from '../../storage/store.js';
import type { TagProposalRecord } from '../../storage/types.js';
import type {
  ProposalResolution,
  TagProposalRepository
} from './tagProposalRepository.js';
import { TagDomainError, type TagProposal } from './tagTypes.js';

function proposal(row: TagProposalRecord): TagProposal {
  return { ...row };
}

export class LegacyTagProposalRepository implements TagProposalRepository {
  constructor(private readonly store: Store) {}

  async create(input: TagProposal): Promise<TagProposal> {
    return this.store.update((data) => {
      const existing = data.tagProposals.find((row) =>
        row.proposerAccountId === input.proposerAccountId
        && row.operationId === input.operationId);
      if (existing) return proposal(existing);
      data.tagProposals.push({ ...input });
      return { ...input };
    });
  }

  async findByOperation(
    proposerAccountId: string,
    operationId: string
  ): Promise<TagProposal | null> {
    const row = (await this.store.read()).tagProposals.find((item) =>
      item.proposerAccountId === proposerAccountId.trim()
      && item.operationId === operationId.trim());
    return row ? proposal(row) : null;
  }

  async findById(proposalId: string): Promise<TagProposal | null> {
    const row = (await this.store.read()).tagProposals.find((item) =>
      item.proposalId === proposalId.trim());
    return row ? proposal(row) : null;
  }

  async listForUpload(uploadId: string): Promise<TagProposal[]> {
    return (await this.store.read()).tagProposals
      .filter((row) => row.uploadId === uploadId.trim())
      .sort((left, right) => left.createdAt.localeCompare(right.createdAt)
        || left.proposalId.localeCompare(right.proposalId))
      .map(proposal);
  }

  async listPending(limit: number, offset: number): Promise<TagProposal[]> {
    return (await this.store.read()).tagProposals
      .filter((row) => row.state === 'pending')
      .sort((left, right) => left.createdAt.localeCompare(right.createdAt)
        || left.proposalId.localeCompare(right.proposalId))
      .slice(Math.max(0, offset), Math.max(0, offset) + Math.max(0, limit))
      .map(proposal);
  }

  async resolve(input: ProposalResolution): Promise<TagProposal> {
    return this.store.update((data) => {
      const row = data.tagProposals.find((item) => item.proposalId === input.proposalId);
      if (!row) throw new TagDomainError('proposal_not_found', 'tag proposal not found', 404);
      if (row.state !== 'pending') {
        throw new TagDomainError('proposal_review_conflict', 'tag proposal is already reviewed', 409);
      }
      Object.assign(row, input);
      return proposal(row);
    });
  }
}
