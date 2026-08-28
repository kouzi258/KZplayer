import { id, sha256 } from '../../core/ids.js';
import { nowIso } from '../../core/time.js';
import type { Store } from '../../storage/store.js';
import type { User } from '../../storage/types.js';

export type RegisterResult = { ok: true; user: User } | { ok: false; message: string };
export type LoginResult = { ok: true; user: User; token: string } | { ok: false; message: string };

export class AuthService {
  constructor(private readonly store: Store) {}

  async register(input: {
    username: string;
    password: string;
    nickname?: string;
    email?: string;
    phone?: string;
  }): Promise<RegisterResult> {
    const username = input.username.trim();
    if (!username || !input.password) return { ok: false, message: 'username and password required' };

    return this.store.update((data) => {
      if (data.users.some((user) => user.username === username)) {
        return { ok: false, message: 'username already exists' as const };
      }
      const user: User = {
        userId: id('user_'),
        username,
        passwordHash: sha256(input.password),
        nickname: input.nickname?.trim() || username,
        email: input.email?.trim() || '',
        phone: input.phone?.trim() || '',
        createdAt: nowIso()
      };
      data.users.push(user);
      data.inbox.push({
        messageId: id('msg_'),
        sender: 'system',
        subject: 'Welcome to QtMusic',
        body: `${username}, your account is ready.`,
        category: 'welcome',
        recipientScope: 'private',
        recipientUserId: user.userId,
        payload: {},
        expireAt: '',
        createdAt: nowIso()
      });
      return { ok: true, user };
    });
  }

  async login(username: string, password: string): Promise<LoginResult> {
    return this.store.update((data) => {
      const user = data.users.find((item) => item.username === username.trim());
      if (!user || user.passwordHash !== sha256(password)) {
        return { ok: false, message: 'invalid username or password' as const };
      }
      const token = id('tok_');
      data.tokens.push({ token, userId: user.userId, createdAt: nowIso() });
      return { ok: true, user, token };
    });
  }

  async userForToken(token: string): Promise<User | null> {
    const data = await this.store.read();
    const record = data.tokens.find((item) => item.token === token);
    if (!record) return null;
    return data.users.find((item) => item.userId === record.userId) ?? null;
  }
}
