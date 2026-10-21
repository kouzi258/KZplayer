import type { AccountRecord, CreateAccountInput } from './accountTypes.js';
import type { Pool } from 'mysql2/promise';

export interface AccountRepository {
  countOwners(): Promise<number>;
  findByUsername(username: string): Promise<AccountRecord | null>;
  findById(userId: string): Promise<AccountRecord | null>;
  create(input: CreateAccountInput): Promise<AccountRecord>;
  list(): Promise<AccountRecord[]>;
  setDisabled(userId: string, disabled: boolean): Promise<boolean>;
}

export type AccountSqlPool = Pick<Pool, 'execute' | 'getConnection'>;
