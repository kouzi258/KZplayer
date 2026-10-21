import type {
  ProposalResolution,
  TagProposalRepository,
  TagProposalSqlPool
} from './tagProposalRepository.js';
import { TagDomainError, type TagProposal } from './tagTypes.js';
import { mysqlLimit } from '../../storage/mysql/mysqlPagination.js';

type SqlRow = Record<string, unknown>;

const selectProposal = `SELECT proposal_id, operation_id, proposer_account_id,
  upload_id, music_id, entered_title, normalized_title, requested_prominence,
  state, resolved_tag_key, reviewer_account_id, reason, created_at, updated_at
  FROM tag_proposals`;

function rows(result: [unknown, unknown]): SqlRow[] {
  return result[0] as SqlRow[];
}

function mapProposal(row: SqlRow): TagProposal {
  const state = String(row.state);
  return {
    proposalId: String(row.proposal_id),
    operationId: String(row.operation_id),
    proposerAccountId: String(row.proposer_account_id),
    uploadId: String(row.upload_id ?? ''),
    musicId: String(row.music_id ?? ''),
    enteredTitle: String(row.entered_title),
    normalizedTitle: String(row.normalized_title),
    requestedProminence: row.requested_prominence === 'primary' ? 'primary' : 'secondary',
    state: state === 'accepted' || state === 'merged' || state === 'rejected'
      || state === 'cancelled' ? state : 'pending',
    resolvedTagKey: String(row.resolved_tag_key ?? ''),
    reviewerAccountId: String(row.reviewer_account_id ?? ''),
    reason: String(row.reason ?? ''),
    createdAt: String(row.created_at),
    updatedAt: String(row.updated_at ?? row.created_at)
  };
}

function affectedRows(result: unknown): number {
  return Number((result as { affectedRows?: unknown }).affectedRows ?? 0);
}

function errorCode(error: unknown): string {
  return String((error as { code?: unknown })?.code ?? '');
}

export class MySqlTagProposalRepository implements TagProposalRepository {
  constructor(private readonly pool: TagProposalSqlPool) {}

  async create(proposal: TagProposal): Promise<TagProposal> {
    try {
      await this.pool.execute(
        `INSERT INTO tag_proposals
         (proposal_id, operation_id, proposer_account_id, upload_id, music_id,
          entered_title, normalized_title, requested_prominence, state,
          resolved_tag_key, reviewer_account_id, reason, created_at, updated_at)
         VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
        [proposal.proposalId, proposal.operationId, proposal.proposerAccountId,
         proposal.uploadId, proposal.musicId, proposal.enteredTitle,
         proposal.normalizedTitle, proposal.requestedProminence, proposal.state,
         proposal.resolvedTagKey, proposal.reviewerAccountId, proposal.reason,
         proposal.createdAt, proposal.updatedAt]
      );
      return { ...proposal };
    } catch (error) {
      if (errorCode(error) !== 'ER_DUP_ENTRY') throw error;
      const existing = await this.findByOperation(
        proposal.proposerAccountId, proposal.operationId);
      if (existing) return existing;
      throw error;
    }
  }

  async findByOperation(
    proposerAccountId: string,
    operationId: string
  ): Promise<TagProposal | null> {
    const result = rows(await this.pool.execute(
      `${selectProposal} WHERE proposer_account_id = ? AND operation_id = ? LIMIT 1`,
      [proposerAccountId.trim(), operationId.trim()]));
    return result[0] ? mapProposal(result[0]) : null;
  }

  async findById(proposalId: string): Promise<TagProposal | null> {
    const result = rows(await this.pool.execute(
      `${selectProposal} WHERE proposal_id = ? LIMIT 1`, [proposalId.trim()]));
    return result[0] ? mapProposal(result[0]) : null;
  }

  async listForUpload(uploadId: string): Promise<TagProposal[]> {
    return rows(await this.pool.execute(
      `${selectProposal} WHERE upload_id = ? ORDER BY created_at, proposal_id`,
      [uploadId.trim()])).map(mapProposal);
  }

  async listPending(limit: number, offset: number): Promise<TagProposal[]> {
    return rows(await this.pool.execute(
      `${selectProposal} WHERE state = 'pending'
       ORDER BY created_at, proposal_id LIMIT ? OFFSET ?`,
      [mysqlLimit(limit), mysqlLimit(offset)])).map(mapProposal);
  }

  async resolve(input: ProposalResolution): Promise<TagProposal> {
    const [result] = await this.pool.execute(
      `UPDATE tag_proposals SET state = ?, resolved_tag_key = ?,
       requested_prominence = ?, reviewer_account_id = ?, reason = ?, updated_at = ?
       WHERE proposal_id = ? AND state = 'pending'`,
      [input.state, input.resolvedTagKey, input.requestedProminence,
       input.reviewerAccountId, input.reason, input.updatedAt, input.proposalId]
    );
    if (affectedRows(result) !== 1) {
      const existing = await this.findById(input.proposalId);
      if (!existing) {
        throw new TagDomainError('proposal_not_found', 'tag proposal not found', 404);
      }
      throw new TagDomainError(
        'proposal_review_conflict', 'tag proposal is already reviewed', 409);
    }
    return (await this.findById(input.proposalId))!;
  }
}
