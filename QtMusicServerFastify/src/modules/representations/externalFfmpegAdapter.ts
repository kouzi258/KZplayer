import { spawn } from 'node:child_process';
import { stat } from 'node:fs/promises';
import type { RepresentationProfileDefinition } from './representationProfiles.js';
import type { TranscodeAdapter, TranscodeOutput } from './transcodeAdapter.js';

export class ExternalFfmpegAdapter implements TranscodeAdapter {
  constructor(private readonly ffmpegPath: string, private readonly ffprobePath: string) {}

  async available(): Promise<boolean> {
    try {
      await this.run(this.ffmpegPath, ['-version']);
      await this.run(this.ffprobePath, ['-version']);
      return true;
    } catch { return false; }
  }

  async transcode(sourcePath: string, outputPath: string, profile: RepresentationProfileDefinition): Promise<void> {
    await this.run(this.ffmpegPath, [
      '-hide_banner', '-loglevel', 'error', '-nostdin', '-y', '-i', sourcePath,
      '-map', '0:a:0', '-vn', '-c:a', 'aac', '-b:a', profile.bitrate,
      '-movflags', '+faststart', outputPath
    ]);
  }

  async probe(outputPath: string): Promise<TranscodeOutput> {
    const raw = await this.run(this.ffprobePath, [
      '-v', 'error', '-select_streams', 'a:0', '-show_entries', 'stream=codec_name',
      '-of', 'default=noprint_wrappers=1:nokey=1', outputPath
    ]);
    if (raw.trim() !== 'aac') throw new Error(`unexpected output codec: ${raw.trim() || 'none'}`);
    const info = await stat(outputPath);
    if (!info.isFile() || info.size <= 0) throw new Error('transcoder produced an empty artifact');
    return { fileSize: info.size, contentType: 'audio/mp4' };
  }

  private run(command: string, args: string[]): Promise<string> {
    return new Promise((resolve, reject) => {
      const child = spawn(command, args, { shell: false, windowsHide: true });
      const stdout: Buffer[] = [];
      const stderr: Buffer[] = [];
      let stderrBytes = 0;
      child.stdout.on('data', (chunk: Buffer) => stdout.push(chunk));
      child.stderr.on('data', (chunk: Buffer) => {
        if (stderrBytes < 64 * 1024) stderr.push(chunk);
        stderrBytes += chunk.length;
      });
      child.once('error', reject);
      child.once('close', (code) => code === 0
        ? resolve(Buffer.concat(stdout).toString('utf8'))
        : reject(new Error(`${command} exited with ${code}: ${Buffer.concat(stderr).toString('utf8')}`)));
    });
  }
}
