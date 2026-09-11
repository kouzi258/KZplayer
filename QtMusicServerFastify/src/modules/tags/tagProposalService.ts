import type { MediaCatalog } from '../../catalog/mediaCatalog.js';
import { id } from '../../core/ids.js';
import { nowIso } from '../../core/time.js';
import type { UploadRepository } from '../upload/uploadRepository.js';
import type { TagCatalogService } from './tagCatalogService.js';
import type { TagProposalRepository } from './tagProposalRepository.js';
import {
  TagDomainError,
  normalizeTagTitle,
  type TagProminence,
  type TagProposal
} from './tagTypes.js';

export type ProposalDecision =
  | { kind: 'accept'; prominence?: TagProminence }
  | { kind: 'merge'; targetTagKey: string; prominence?: TagProminence }
  | { kind: 'reject'; reason: string };

interface ProposalDependencies {
  now(): string;
  nextId(): string;
}

export class TagProposalService {
  constructor(
    private readonly repository: TagProposalRepository,
    private readonly tags: TagCatalogService,
    private readonly uploads: Pick<UploadRepository, 'findById'>,
    private readonly catalog: Pick<MediaCatalog, 'findById'>,
    private readonly dependencies: ProposalDependencies = {
      now: nowIso,
      nextId: () => id('tgp_')
    }
  ) {}

  async submit(input: {
    actorId: string;
    operationId: string;
    uploadId?: string;
    musicId?: string;
    enteredTitle: string;
    requestedProminence: TagProminence;
  }): Promise<TagProposal> {
    const actorId = input.actorId.trim();
    const operationId = input.operationId.trim();
    if (!actorId || !operationId) {
      throw new TagDomainError(
        'invalid_proposal_operation', 'actor and operation id are required');
    }
    const normalized = normalizeTagTitle(input.enteredTitle);
    const uploadId = input.uploadId?.trim() ?? '';
    const musicId = input.musicId?.trim() ?? '';
    if (Number(Boolean(uploadId)) + Number(Boolean(musicId)) !== 1) {
      throw new TagDomainError(
        'invalid_proposal_target', 'exactly one upload or music target is required');
    }

    const previous = await this.repository.findByOperation(actorId, operationId);
    if (previous) {
      if (this.sameSubmission(previous, {
        uploadId, musicId, normalizedTitle: normalized.normalizedTitle,
        requestedProminence: input.requestedProminence
      })) return previous;
      throw new TagDomainError(
        'proposal_operation_conflict', 'operation id was used for another proposal', 409);
    }

    await this.requireTarget(actorId, uploadId, musicId);
    const canonical = await this.tags.resolve(normalized.title);
    const at = this.dependencies.now();
    const created = await this.repository.create({
      proposalId: this.dependencies.nextId(),
      operationId,
      proposerAccountId: actorId,
      uploadId,
      musicId,
      enteredTitle: normalized.title,
      normalizedTitle: normalized.normalizedTitle,
      requestedProminence: input.requestedProminence,
      state: 'pending',
      resolvedTagKey: canonical?.tagKey ?? '',
      reviewerAccountId: '',
      reason: '',
      createdAt: at,
      updatedAt: at
    });
    if (!this.sameSubmission(created, {
      uploadId, musicId, normalizedTitle: normalized.normalizedTitle,
      requestedProminence: input.requestedProminence
    })) {
      throw new TagDomainError(
        'proposal_operation_conflict', 'operation id was used for another proposal', 409);
    }
    return created;
  }

  async forUpload(uploadId: string, actorId: string): Promise<TagProposal[]> {
    await this.requireUploadOwner(actorId.trim(), uploadId.trim(), false);
    return this.repository.listForUpload(uploadId.trim());
  }

  pending(limit: number, offset: number): Promise<TagProposal[]> {
    return this.repository.listPending(
      Math.min(Math.max(limit, 1), 200),
      Math.max(offset, 0)
    );
  }

  async review(input: {
    proposalId: string;
    reviewerId: string;
    decision: ProposalDecision;
  }): Promise<TagProposal> {
    const proposal = await this.repository.findById(input.proposalId.trim());
    if (!proposal) {
      throw new TagDomainError('proposal_not_found', 'tag proposal not found', 404);
    }
    const reviewerId = input.reviewerId.trim();
    if (!reviewerId) {
      throw new TagDomainError('proposal_forbidden', 'reviewer account is required', 403);
    }
    const resolution = await this.resolutionFor(proposal, reviewerId, input.decision);
    if (proposal.state !== 'pending') {
      if (this.sameResolution(proposal, resolution)) return proposal;
      throw new TagDomainError(
        'proposal_review_conflict', 'tag proposal is already reviewed', 409);
    }
    try {
      return await this.repository.resolve(resolution);
    } catch (error) {
      if (!(error instanceof TagDomainError)
          || error.code !== 'proposal_review_conflict') throw error;
      const raced = await this.repository.findById(proposal.proposalId);
      if (raced && this.sameResolution(raced, resolution)) return raced;
      throw error;
    }
  }

  private async resolutionFor(
    proposal: TagProposal,
    reviewerId: string,
    decision: ProposalDecision
  ) {
    const requestedProminence = decision.kind === 'reject'
      ? proposal.requestedProminence
      : decision.prominence ?? proposal.requestedProminence;
    if (decision.kind === 'reject') {
      const reason = decision.reason.trim();
      if (!reason) {
        throw new TagDomainError(
          'invalid_proposal_decision', 'rejection reason is required');
      }
      return {
        proposalId: proposal.proposalId,
        state: 'rejected' as const,
        resolvedTagKey: '',
        requestedProminence,
        reviewerAccountId: reviewerId,
        reason,
        updatedAt: this.dependencies.now()
      };
    }

    let canonical;
    if (decision.kind === 'merge') {
      canonical = await this.tags.resolve(decision.targetTagKey);
      if (!canonical) {
        throw new TagDomainError('tag_not_found', 'active target tag not found', 404);
      }
    } else {
      canonical = await this.tags.resolve(proposal.enteredTitle);
      if (!canonical) {
        try {
          canonical = await this.tags.createOrUpdate({
            title: proposal.enteredTitle,
            actorId: reviewerId
          });
        } catch (error) {
          if (!(error instanceof TagDomainError)
              || error.code !== 'tag_title_conflict') throw error;
          canonical = await this.tags.resolve(proposal.enteredTitle);
          if (!canonical) throw error;
        }
      }
    }
    return {
      proposalId: proposal.proposalId,
      state: decision.kind === 'merge' ? 'merged' as const : 'accepted' as const,
      resolvedTagKey: canonical.tagKey,
      requestedProminence,
      reviewerAccountId: reviewerId,
      reason: '',
      updatedAt: this.dependencies.now()
    };
  }

  private async requireTarget(actorId: string, uploadId: string, musicId: string) {
    if (uploadId) {
      await this.requireUploadOwner(actorId, uploadId, true);
      return;
    }
    if (!await this.catalog.findById(musicId)) {
      throw new TagDomainError('music_not_found', 'music not found', 404);
    }
  }

  private async requireUploadOwner(actorId: string, uploadId: string, requireOpen: boolean) {
    const upload = await this.uploads.findById(uploadId);
    if (!upload) throw new TagDomainError('upload_not_found', 'upload not found', 404);
    if (upload.userId !== actorId) {
      throw new TagDomainError('proposal_forbidden', 'upload belongs to another account', 403);
    }
    if (requireOpen && upload.status !== 'pending_review') {
      throw new TagDomainError(
        'proposal_target_closed', 'upload no longer accepts tag proposals', 409);
    }
  }

  private sameSubmission(
    proposal: TagProposal,
    input: {
      uploadId: string;
      musicId: string;
      normalizedTitle: string;
      requestedProminence: TagProminence;
    }
  ): boolean {
    return proposal.uploadId === input.uploadId
      && proposal.musicId === input.musicId
      && proposal.normalizedTitle === input.normalizedTitle
      && proposal.requestedProminence === input.requestedProminence;
  }

  private sameResolution(
    proposal: TagProposal,
    resolution: {
      state: TagProposal['state'];
      resolvedTagKey: string;
      requestedProminence: TagProminence;
      reason: string;
    }
  ): boolean {
    return proposal.state === resolution.state
      && proposal.resolvedTagKey === resolution.resolvedTagKey
      && proposal.requestedProminence === resolution.requestedProminence
      && proposal.reason === resolution.reason;
  }
}
