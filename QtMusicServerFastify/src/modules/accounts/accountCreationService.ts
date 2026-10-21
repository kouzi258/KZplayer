import { id } from '../../core/ids.js';
import { hashPassword } from '../../security/passwordHasher.js';
import type { AccountRepository } from './accountRepository.js';

export interface OrdinaryAccountInput {
  username: string;
  password: string;
  displayName?: string;
}

export class AccountCreationError extends Error {
  constructor(readonly status: number, message: string) { super(message); }
}

export async function createOrdinaryAccount(accounts: AccountRepository, input: OrdinaryAccountInput) {
  const username = input.username.trim();
  const displayName = input.displayName?.trim() || username;
  if ([...username].length < 3 || [...username].length > 128)
    throw new AccountCreationError(400, 'username must contain 3 to 128 characters');
  if ([...input.password].length < 10 || [...input.password].length > 1024)
    throw new AccountCreationError(400, 'password must contain 10 to 1024 characters');
  if ([...displayName].length > 128)
    throw new AccountCreationError(400, 'display name must contain at most 128 characters');
  if (await accounts.findByUsername(username))
    throw new AccountCreationError(409, 'username already exists');
  try {
    return await accounts.create({
      userId: id('account_'), username, displayName,
      passwordHash: await hashPassword(input.password), role: 'user'
    });
  } catch (error) {
    // The repository's unique constraint decides concurrent registration races.
    if (await accounts.findByUsername(username))
      throw new AccountCreationError(409, 'username already exists');
    throw error;
  }
}
