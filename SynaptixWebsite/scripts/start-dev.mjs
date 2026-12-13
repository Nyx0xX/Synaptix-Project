import { spawn, spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const ROOT = path.resolve(__dirname, '..');

const sharedContractsDist = path.join(ROOT, 'packages', 'shared-contracts', 'dist', 'index.js');
const designSystemDist = path.join(ROOT, 'packages', 'design-system', 'dist', 'index.js');

if (!fs.existsSync(sharedContractsDist) || !fs.existsSync(designSystemDist)) {
  console.log('[dev] Building workspace packages first...');
  for (const workspace of ['@reforged-faith/shared-contracts', '@reforged-faith/design-system']) {
    const result = spawnSync('npm', ['run', 'build', `--workspace=${workspace}`], {
      cwd: ROOT,
      shell: true,
      stdio: 'inherit',
    });
    if (result.status !== 0) {
      process.exit(result.status ?? 1);
    }
  }
}

function prefixStream(stream, prefix, target) {
  let buffer = '';
  stream.on('data', (chunk) => {
    buffer += chunk.toString();
    const lines = buffer.split(/\r?\n/);
    buffer = lines.pop() ?? '';
    for (const line of lines) {
      target.write(`${prefix}${line}\n`);
    }
  });
  stream.on('end', () => {
    if (buffer.length > 0) {
      target.write(`${prefix}${buffer}\n`);
    }
  });
}

function startService(name, prefix, args) {
  const child = spawn('npm', args, {
    cwd: ROOT,
    shell: true,
    stdio: ['ignore', 'pipe', 'pipe'],
  });
  prefixStream(child.stdout, prefix, process.stdout);
  prefixStream(child.stderr, prefix, process.stderr);
  child.on('exit', (code, signal) => {
    if (signal) {
      console.log(`${prefix}exited via signal ${signal}`);
    } else if (code !== 0) {
      console.error(`${prefix}exited with code ${code}`);
    }
  });
  return child;
}

const apiChild = startService('api', '[api] ', [
  'run',
  'dev',
  '--workspace=@reforged-faith/platform-api',
]);
const webChild = startService('web', '[web] ', [
  'run',
  'dev',
  '--workspace=@reforged-faith/web-platform',
]);

let shuttingDown = false;
function shutdown() {
  if (shuttingDown) return;
  shuttingDown = true;
  for (const child of [apiChild, webChild]) {
    if (!child.pid) continue;
    if (process.platform === 'win32') {
      spawnSync('taskkill', ['/PID', String(child.pid), '/T', '/F'], {
        stdio: 'ignore',
      });
    } else {
      child.kill('SIGTERM');
    }
  }
  process.exit(0);
}

process.on('SIGINT', shutdown);
process.on('SIGTERM', shutdown);
