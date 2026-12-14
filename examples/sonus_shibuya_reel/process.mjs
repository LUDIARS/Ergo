import { spawn } from 'node:child_process';

export function run(command, args, { cwd, capture = false } = {}) {
  return new Promise((resolve, reject) => {
    const child = spawn(command, args, { cwd, windowsHide: true,
      stdio: ['ignore', capture ? 'pipe' : 'inherit', 'inherit'] });
    const output = [];
    if (capture) child.stdout.on('data', chunk => output.push(chunk));
    child.once('error', reject);
    child.once('close', (code, signal) => {
      if (code === 0) resolve(Buffer.concat(output).toString('utf8'));
      else reject(new Error(command + ' exited with ' + (signal ?? code)));
    });
  });
}
