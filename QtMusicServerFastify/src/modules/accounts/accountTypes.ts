export type AccountRole = 'user' | 'admin' | 'owner';

export interface AccountRecord {
  userId: string;
  username: string;
  passwordHash: string;
  displayName: string;
  role: AccountRole;
  disabledAt: string | null;
}

export interface CreateAccountInput {
  userId: string;
  username: string;
  passwordHash: string;
  displayName: string;
  role: AccountRole;
}

export function normalizeAccountInput(input: CreateAccountInput): CreateAccountInput {
  const normalized = {
    ...input,
    userId: input.userId.trim(),
    username: input.username.trim(),
    passwordHash: input.passwordHash.trim(),
    displayName: input.displayName.trim()
  };
  if (!normalized.userId) throw new Error('User id must not be blank');
  if (!normalized.username) throw new Error('Username must not be blank');
  if (!normalized.passwordHash) throw new Error('Password hash must not be blank');
  if (!normalized.displayName) throw new Error('Display name must not be blank');
  if (!['user', 'admin', 'owner'].includes(normalized.role)) {
    throw new Error('Unsupported account role');
  }
  return normalized;
}
