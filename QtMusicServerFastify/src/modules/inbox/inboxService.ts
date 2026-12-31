import { id } from '../../core/ids.js';
import { nowIso } from '../../core/time.js';
import type { Store } from '../../storage/store.js';
import type { InboxMessage } from '../../storage/types.js';

export class InboxService {
  constructor(private readonly store: Store) {}

  async createPrivate(
    userId: string,
    subject: string,
    body: string,
    category: string,
    payload: Record<string, unknown> = {}
  ): Promise<void> {
    await this.store.update((data) => {
      data.inbox.push({
        messageId: id('msg_'),
        sender: 'system',
        subject,
        body,
        category,
        recipientScope: 'private',
        recipientUserId: userId,
        payload,
        expireAt: '',
        createdAt: nowIso()
      });
    }, 'inbox');
  }

  async createPrivateOnce(
    userId: string,
    subject: string,
    body: string,
    category: string,
    dedupeKey: string,
    payload: Record<string, unknown> = {}
  ): Promise<void> {
    await this.store.update((data) => {
      const duplicate = data.inbox.some((message) =>
        message.recipientScope === 'private'
        && message.recipientUserId === userId
        && message.category === category
        && message.payload?.dedupeKey === dedupeKey);
      if (duplicate) return;
      data.inbox.push({
        messageId: id('msg_'),
        sender: 'system',
        subject,
        body,
        category,
        recipientScope: 'private',
        recipientUserId: userId,
        payload: { ...payload, dedupeKey },
        expireAt: '',
        createdAt: nowIso()
      });
    }, 'inbox');
  }

  async pull(userId: string, limit = Number.MAX_SAFE_INTEGER): Promise<InboxMessage[]> {
    const now = Date.now();
    return (await this.store.inbox())
      .filter((item) => item.recipientScope === 'broadcast' || item.recipientUserId === userId)
      .filter((item) => !item.expireAt || Date.parse(item.expireAt) > now)
      .sort((a, b) => {
        if (a.createdAt !== b.createdAt) return a.createdAt < b.createdAt ? 1 : -1;
        return a.messageId === b.messageId ? 0 : a.messageId < b.messageId ? 1 : -1;
      })
      .slice(0, limit);
  }

  payload(message: InboxMessage): Record<string, unknown> {
    return {
      messageId: message.messageId,
      sender: message.sender,
      subject: message.subject,
      body: message.body,
      category: message.category,
      recipientScope: message.recipientScope,
      recipientUserId: message.recipientUserId,
      payload: message.payload,
      expire_at: message.expireAt,
      isRead: false,
      receivedAt: message.createdAt
    };
  }
}
