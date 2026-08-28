export interface RegisterDeviceInput {
  deviceId: string;
  displayName: string;
  token: string;
  nowMs: number;
}

export interface DeviceIdentity {
  deviceId: string;
  displayName: string;
}

export interface DeviceRecord extends DeviceIdentity {
  tokenHint: string;
  createdAtMs: number;
  lastSeenAtMs: number;
  revokedAtMs: number | null;
}

export interface DeviceRepository {
  register(input: RegisterDeviceInput): Promise<DeviceRecord>;
  authenticate(token: string, nowMs: number): Promise<DeviceIdentity | null>;
  list(): Promise<DeviceRecord[]>;
  revoke(deviceId: string, revokedAtMs: number): Promise<boolean>;
  close(): Promise<void>;
}
