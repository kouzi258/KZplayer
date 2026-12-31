import assert from 'node:assert/strict';
import { mkdtemp, copyFile, readFile, rm, writeFile, stat } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { spawnSync } from 'node:child_process';
import test from 'node:test';

test('PowerShell launcher preserves credentials and propagates Docker failures', {
  skip: process.platform !== 'win32'
}, async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-launcher-'));
  await copyFile(new URL('../deployment/start.ps1', import.meta.url), join(root, 'start.ps1'));
  const run = (fail = '') => spawnSync('powershell.exe', ['-NoProfile', '-Command', `
    function global:docker {
      $global:LASTEXITCODE = 0
      if ($args -contains $env:QTMUSIC_TEST_FAIL) { $global:LASTEXITCODE = 7 }
    }
    & './start.ps1'
  `], { cwd: root, encoding: 'utf8', env: { ...process.env, QTMUSIC_TEST_FAIL: fail } });
  try {
    assert.notEqual(run('info').status, 0);
    await assert.rejects(readFile(join(root, '.env')));
    const first = run();
    assert.equal(first.status, 0, first.stderr);
    const original = await readFile(join(root, '.env'), 'utf8');
    assert.match(original, /^MYSQL_PASSWORD=[a-f0-9]{64}\nMYSQL_ROOT_PASSWORD=[a-f0-9]{64}\n$/);
    const customized = original + 'SERVER_PORT=9011\n';
    await writeFile(join(root, '.env'), customized);
    assert.equal(run().status, 0);
    assert.equal(await readFile(join(root, '.env'), 'utf8'), customized);
    const failure = run('up');
    assert.notEqual(failure.status, 0);
    assert.doesNotMatch(failure.stdout, /Ready\./);
    assert.equal(await readFile(join(root, '.env'), 'utf8'), customized);
  } finally { await rm(root, { recursive: true, force: true }); }
});

test('shell launcher preserves credentials and propagates Docker failures', {
  skip: spawnSync('bash', ['--version'], { stdio: 'ignore' }).status !== 0
}, async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-shell-launcher-'));
  await copyFile(new URL('../deployment/start.sh', import.meta.url), join(root, 'start.sh'));
  const run = (fail = '') => spawnSync('bash', ['-c', `
    docker() {
      for arg in "$@"; do
        if [ "$arg" = "$QTMUSIC_TEST_FAIL" ]; then return 7; fi
      done
      return 0
    }
    export -f docker
    bash ./start.sh
  `], { cwd: root, encoding: 'utf8', env: { ...process.env, QTMUSIC_TEST_FAIL: fail } });
  try {
    assert.notEqual(run('info').status, 0);
    await assert.rejects(readFile(join(root, '.env')));
    const first = run();
    assert.equal(first.status, 0, first.stderr);
    const original = await readFile(join(root, '.env'), 'utf8');
    assert.match(original, /^MYSQL_PASSWORD=[a-f0-9]{64}\nMYSQL_ROOT_PASSWORD=[a-f0-9]{64}\n$/);
    if (process.platform !== 'win32') {
      assert.equal((await stat(join(root, '.env'))).mode & 0o777, 0o600);
      assert.equal((await stat(join(root, 'music'))).mode & 0o777, 0o755);
    }
    const customized = original + 'SERVER_PORT=9011\n';
    await writeFile(join(root, '.env'), customized);
    assert.equal(run().status, 0);
    assert.equal(await readFile(join(root, '.env'), 'utf8'), customized);
    const failure = run('up');
    assert.notEqual(failure.status, 0);
    assert.doesNotMatch(failure.stdout, /Ready\./);
    assert.equal(await readFile(join(root, '.env'), 'utf8'), customized);
  } finally { await rm(root, { recursive: true, force: true }); }
});

test('Linux can initialize before starting Docker and validate without deploying', {
  skip: spawnSync('bash', ['--version'], { stdio: 'ignore' }).status !== 0
}, async () => {
  const root = await mkdtemp(join(tmpdir(), 'qtmusic-launcher-init-'));
  await copyFile(new URL('../deployment/start.sh', import.meta.url), join(root, 'start.sh'));
  const run = (mode: string) => spawnSync('bash', ['-c', `
    docker() {
      case "$*" in
        'compose version'|'compose --env-file .env -f compose.yaml config --quiet') return 0 ;;
        *) echo "unexpected docker invocation" >&2; return 8 ;;
      esac
    }
    export -f docker
    bash ./start.sh "$1"
  `, 'launcher', mode], { cwd: root, encoding: 'utf8' });
  try {
    assert.notEqual(run('--unknown').status, 0);
    await assert.rejects(readFile(join(root, '.env')));
    assert.notEqual(run('--check').status, 0);
    await assert.rejects(readFile(join(root, '.env')));
    const first = run('--init');
    assert.equal(first.status, 0, first.stderr);
    const custom = await readFile(join(root, '.env'), 'utf8') + 'SERVER_PORT=9023\n';
    await writeFile(join(root, '.env'), custom);
    assert.equal(run('--init').status, 0);
    assert.equal(run('--check').status, 0);
    assert.equal(await readFile(join(root, '.env'), 'utf8'), custom);
  } finally { await rm(root, { recursive: true, force: true }); }
});
