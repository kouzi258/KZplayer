import type { RepresentationProfileDefinition } from './representationProfiles.js';

export interface TranscodeOutput {
  fileSize: number;
  contentType: string;
}

export interface TranscodeAdapter {
  available(): Promise<boolean>;
  transcode(sourcePath: string, outputPath: string, profile: RepresentationProfileDefinition): Promise<void>;
  probe(outputPath: string): Promise<TranscodeOutput>;
}
