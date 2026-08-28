export interface ServerIdentityConfig {
  serverIdPath: string;
  certificatePath: string;
  privateKeyPath: string;
  displayName: string;
}

export interface ServerIdentity {
  serverId: string;
  displayName: string;
  certificatePem: string;
  privateKeyPem: string;
  fingerprintSha256: string;
}
