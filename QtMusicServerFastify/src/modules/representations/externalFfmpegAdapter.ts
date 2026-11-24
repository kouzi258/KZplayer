import { spawn } from 'node:child_process';
import { stat } from 'node:fs/promises';
import type { RepresentationProfileDefinition } from './representationProfiles.js';
import type { TranscodeAdapter, TranscodeOutput } from './transcodeAdapter.js';

export class ExternalFfmpegAdapter implements TranscodeAdapter {
  constructor(private readonly ffmpegPath: string, private readonly ffprobePath: string) {}

  async available(): Promise<boolean> {
    try {
      await this.run(this.ffmpegPath, ['-version'], 5000);
      await this.run(this.ffprobePath, ['-version'], 5000);
      return true;
    } catch { return false; }
  }

  async transcode(sourcePath: string, outputPath: string, profile: RepresentationProfileDefinition): Promise<void> {
    await this.run(this.ffmpegPath, [
      '-hide_banner', '-loglevel', 'error', '-nostdin', '-y', '-i', sourcePath,
      '-map', '0:a:0', '-vn', '-c:a', 'aac', '-b:a', profile.bitrate,
      ...(profile.channels ? ['-ac', String(profile.channels)] : []),
      ...(profile.sampleRate ? ['-ar', String(profile.sampleRate)] : []),
      '-threads', '2',
      '-movflags', '+faststart', outputPath
    ]);
  }

  async probe(outputPath: string): Promise<TranscodeOutput> {
    const raw = await this.run(this.ffprobePath, [
      '-v', 'error', '-select_streams', 'a:0', '-show_entries', 'stream=codec_name',
      '-of', 'default=noprint_wrappers=1:nokey=1', outputPath
    ], 15_000);
    if (raw.trim() !== 'aac') throw new Error(`unexpected output codec: ${raw.trim() || 'none'}`);
    const info = await stat(outputPath);
    if (!info.isFile() || info.size <= 0) throw new Error('transcoder produced an empty artifact');
    return { fileSize: info.size, contentType: 'audio/mp4' };
  }

  private run(command: string, args: string[], timeoutMs = 600_000): Promise<string> {
    return new Promise((resolve, reject) => {
      const child = spawn(command, args, { shell: false, windowsHide: true });
      let timedOut = false;
      const timer = setTimeout(() => { timedOut = true; child.kill('SIGKILL'); }, timeoutMs);
      timer.unref();
      const stdout: Buffer[] = [];
      const stderr: Buffer[] = [];
      let stderrBytes = 0;
      child.stdout.on('data', (chunk: Buffer) => stdout.push(chunk));
      child.stderr.on('data', (chunk: Buffer) => {
        if (stderrBytes < 64 * 1024) stderr.push(chunk);
        stderrBytes += chunk.length;
      });
      child.once('error', (error) => { clearTimeout(timer); reject(error); });
      child.once('close', (code) => {
        clearTimeout(timer);
        if (timedOut) reject(new Error('FFmpeg operation timed out'));
        else if (code === 0) resolve(Buffer.concat(stdout).toString('utf8'));
        else reject(new Error(`${command} exited with ${code}: ${Buffer.concat(stderr).toString('utf8')}`));
      });
    });
  }
}
