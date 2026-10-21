import argon2 from 'argon2';

const passwordHashOptions = {
  type: argon2.argon2id,
  memoryCost: 19_456,
  timeCost: 2,
  parallelism: 1,
  hashLength: 32
} as const;

function requirePassword(password: string): void {
  if (password.trim().length === 0) {
    throw new Error('Password must not be blank');
  }
}

export async function hashPassword(password: string): Promise<string> {
  requirePassword(password);
  return argon2.hash(password, passwordHashOptions);
}

export async function verifyPassword(
  hash: string,
  password: string
): Promise<boolean> {
  requirePassword(password);
  return argon2.verify(hash, password);
}
