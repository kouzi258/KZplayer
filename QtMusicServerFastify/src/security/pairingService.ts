import { randomBytes, randomInt } from 'node:crypto';
import type { DeviceRepository } from './deviceRepository.js';

export interface PairingCode {
  code: string;
  expiresAtMs: number;
}

export interface PairingClaim {
  code: string;
  deviceId: string;
  displayName: string;
  protocolVersion: number;
  remoteAddress: string;
}

export interface PairingResult {
  deviceId: string;
  token: string;
}

export type PairingErrorCode =
  | 'invalid_code'
  | 'rate_limited'
  | 'protocol_mismatch'
  | 'invalid_device';

export class PairingError extends Error {
  constructor(readonly code: PairingErrorCode, message: string) {
    super(message);
  }
}

export interface PairingServiceOptions {
  protocolVersion: number;
  codeTtlMs?: number;
  maximumFailures?: number;
  failureWindowMs?: number;
  now?: () => number;
}

export class PairingService {
  private activeCode: PairingCode | null = null;
  private readonly failures = new Map<string, number[]>();
  private readonly now: () => number;
  private readonly codeTtlMs: number;
  private readonly maximumFailures: number;
  private readonly failureWindowMs: number;

  constructor(
    private readonly repository: DeviceRepository,
    private readonly options: PairingServiceOptions
  ) {
    this.now = options.now ?? Date.now;
    this.codeTtlMs = options.codeTtlMs ?? 300_000;
    this.maximumFailures = options.maximumFailures ?? 5;
    this.failureWindowMs = options.failureWindowMs ?? 300_000;
  }

  issueCode(): PairingCode {
    const code = randomInt(0, 1_000_000).toString().padStart(6, '0');
    this.activeCode = { code, expiresAtMs: this.now() + this.codeTtlMs };
    return { ...this.activeCode };
  }

  private recentFailures(address: string, nowMs: number): number[] {
    const threshold = nowMs - this.failureWindowMs;
    const recent = (this.failures.get(address) ?? []).filter((value) => value > threshold);
    if (recent.length > 0) this.failures.set(address, recent);
    else this.failures.delete(address);
    return recent;
  }

  private rejectCode(address: string, nowMs: number): never {
    const failures = this.recentFailures(address, nowMs);
    failures.push(nowMs);
    this.failures.set(address, failures);
    throw new PairingError('invalid_code', 'Pairing code is invalid, expired or already used');
  }

  async claim(claim: PairingClaim): Promise<PairingResult> {
    const nowMs = this.now();
    const address = claim.remoteAddress || 'unknown';
    if (this.recentFailures(address, nowMs).length >= this.maximumFailures) {
      throw new PairingError('rate_limited', 'Too many pairing attempts');
    }
    if (claim.protocolVersion !== this.options.protocolVersion) {
      throw new PairingError('protocol_mismatch', 'Client protocol is incompatible');
    }
    const deviceId = claim.deviceId.trim();
    const displayName = claim.displayName.trim();
    if (!deviceId || deviceId.length > 128 || !displayName || displayName.length > 128) {
      throw new PairingError('invalid_device', 'Device identity is invalid');
    }
    if (
      !this.activeCode
      || this.activeCode.expiresAtMs < nowMs
      || claim.code !== this.activeCode.code
    ) {
      this.rejectCode(address, nowMs);
    }

    this.activeCode = null;
    this.failures.delete(address);
    const token = randomBytes(32).toString('base64url');
    await this.repository.register({ deviceId, displayName, token, nowMs });
    return { deviceId, token };
  }
}
