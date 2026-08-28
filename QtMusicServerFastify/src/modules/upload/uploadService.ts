import { createWriteStream } from 'node:fs';
import { mkdir } from 'node:fs/promises';
import { extname } from 'node:path';
import { pipeline } from 'node:stream/promises';
import type { MultipartFile } from '@fastify/multipart';
import { id } from '../../core/ids.js';
import { nowIso } from '../../core/time.js';
import type { AppConfig } from '../../core/config.js';
import type { Store } from '../../storage/store.js';

export class UploadService {
  constructor(private readonly store: Store, private readonly config: AppConfig) {}

  async accept(file: MultipartFile, username: string, userId: string): Promise<{ uploadId: string; size: number }> {
    await mkdir(this.config.uploadDir, { recursive: true });
    const uploadId = id('upl_');
    const suffix = extname(file.filename || '') || '.bin';
    const storedName = `${uploadId}${suffix}`;
    const targetPath = `${this.config.uploadDir}/${storedName}`;
    let size = 0;
    file.file.on('data', (chunk: Buffer) => {
      size += chunk.length;
    });
    await pipeline(file.file, createWriteStream(targetPath));

    await this.store.update((data) => {
      data.uploads.push({
        uploadId,
        userId,
        username,
        originalName: file.filename || 'upload.bin',
        storedName,
        size,
        status: 'pending_review',
        createdAt: nowIso()
      });
      data.inbox.push({
        messageId: id('msg_'),
        sender: 'system',
        subject: '上传已收到',
        body: `文件 ${file.filename || 'upload.bin'} 已上传，当前状态为 pending_review。`,
        category: 'upload_success',
        recipientScope: userId ? 'private' : 'broadcast',
        recipientUserId: userId,
        payload: { uploadId },
        expireAt: '',
        createdAt: nowIso()
      });
    });

    return { uploadId, size };
  }
}
