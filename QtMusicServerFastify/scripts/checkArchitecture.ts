import { readFile, readdir } from 'node:fs/promises';
import { join } from 'node:path';

async function sourceFiles(directory: string): Promise<string[]> {
  const result: string[] = [];
  for (const entry of await readdir(directory, { withFileTypes: true })) {
    const path = join(directory, entry.name);
    if (entry.isDirectory()) result.push(...await sourceFiles(path));
    else if (entry.isFile() && entry.name.endsWith('.ts')) result.push(path);
  }
  return result;
}

const moduleRoot = join(process.cwd(), 'src', 'modules');
const failures: string[] = [];
for (const file of await sourceFiles(moduleRoot)) {
  const source = await readFile(file, 'utf8');
  if (/\bstore\.music\s*\(/.test(source) || /\bdata\.music\b/.test(source)) {
    failures.push(`${file}: media truth must be read through MediaCatalog`);
  }
  if (/syncMusicDir/.test(source)) {
    failures.push(`${file}: legacy request-time directory scan is forbidden`);
  }
}

const mediaService = await readFile(join(moduleRoot, 'media', 'mediaService.ts'), 'utf8');
if (/storage\/store|\bStore\b/.test(mediaService)) {
  failures.push('mediaService.ts: full Store dependency is forbidden');
}

const sourceRoot = join(process.cwd(), 'src');
const ddlOwners: string[] = [];
for (const file of await sourceFiles(sourceRoot)) {
  const source = await readFile(file, 'utf8');
  if (/\bCREATE\s+TABLE\b|\bALTER\s+TABLE\b/i.test(source)) {
    ddlOwners.push(file.replaceAll('\\', '/'));
  }
}
const allowedDdlSuffixes = [
  '/catalog/sqlite/sqliteMediaCatalogRepository.ts',
  '/modules/representations/sqliteRepresentationRepository.ts',
  '/security/sqlite/sqliteDeviceRepository.ts',
  '/storage/mysql/schema.ts'
];
for (const file of ddlOwners) {
  if (!allowedDdlSuffixes.some((suffix) => file.endsWith(suffix))) {
    failures.push(`${file}: SQL DDL escaped an approved repository`);
  }
}

if (failures.length > 0) {
  for (const failure of failures) console.error(failure);
  process.exitCode = 1;
} else {
  console.log('QtMusic server catalog architecture check passed');
}
