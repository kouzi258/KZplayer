import Bonjour from 'bonjour-service';
import type { ServerIdentity } from '../security/securityTypes.js';

export interface PublishedService {
  stop(callback?: () => void): void;
}

export interface BonjourAdapter {
  publish(options: Record<string, unknown>): PublishedService;
  unpublishAll(callback?: () => void): void;
  destroy(callback?: () => void): void;
}

export interface MdnsPublisherOptions {
  identity: ServerIdentity;
  port: number;
  protocolVersion: number;
  enabled: boolean;
  createBonjour?: (onError: (error: Error) => void) => BonjourAdapter;
  onWarning?: (message: string, error?: Error) => void;
}

function callbackOperation(operation: (done: () => void) => void): Promise<void> {
  return new Promise((resolve) => operation(resolve));
}

export class MdnsPublisher {
  private adapter: BonjourAdapter | null = null;
  private service: PublishedService | null = null;
  private stopped = false;

  constructor(private readonly options: MdnsPublisherOptions) {}

  start(): void {
    if (!this.options.enabled || this.adapter || this.stopped) return;
    try {
      const onError = (error: Error) => this.options.onWarning?.(
        'mDNS publisher reported an error; manual address remains available',
        error
      );
      this.adapter = this.options.createBonjour
        ? this.options.createBonjour(onError)
        : new Bonjour({}, onError) as unknown as BonjourAdapter;
      this.service = this.adapter.publish({
        name: this.options.identity.displayName,
        type: 'qtmusic',
        protocol: 'tcp',
        port: this.options.port,
        txt: {
          serverId: this.options.identity.serverId,
          name: this.options.identity.displayName,
          protocol: String(this.options.protocolVersion),
          tls: 'required',
          port: String(this.options.port)
        }
      });
    } catch (error) {
      this.options.onWarning?.(
        'mDNS publisher could not start; manual address remains available',
        error instanceof Error ? error : new Error(String(error))
      );
      this.adapter = null;
      this.service = null;
    }
  }

  async stop(): Promise<void> {
    if (this.stopped) return;
    this.stopped = true;
    const service = this.service;
    const adapter = this.adapter;
    this.service = null;
    this.adapter = null;
    if (!adapter) return;
    if (service) await callbackOperation((done) => service.stop(done));
    await callbackOperation((done) => adapter.unpublishAll(done));
    await callbackOperation((done) => adapter.destroy(done));
  }
}
