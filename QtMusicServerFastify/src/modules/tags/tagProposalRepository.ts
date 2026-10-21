import type { ExecuteValues } from 'mysql2/promise';
import type { TagProminence, TagProposal, TagProposalState } from './tagTypes.js';

export interface ProposalResolution {
  proposalId: string;
  state: Exclude<TagProposalState, 'pending' | 'cancelled'>;
  resolvedTagKey: string;
  requestedProminence: TagProminence;
  reviewerAccountId: string;
  reason: string;
  updatedAt: string;
}

export interface TagProposalSqlPool {
  execute(sql: string, values?: ExecuteValues): Promise<[unknown, unknown]>;
}

export interface TagProposalRepository {
  create(proposal: TagProposal): Promise<TagProposal>;
  findByOperation(proposerAccountId: string, operationId: string): Promise<TagProposal | null>;
  findById(proposalId: string): Promise<TagProposal | null>;
  listForUpload(uploadId: string): Promise<TagProposal[]>;
  listPending(limit: number, offset: number): Promise<TagProposal[]>;
  resolve(input: ProposalResolution): Promise<TagProposal>;
}
