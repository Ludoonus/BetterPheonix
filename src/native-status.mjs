// SPDX-License-Identifier: Apache-2.0
import { readFile } from 'node:fs/promises';
import path from 'node:path';

/** Read live renderer evidence. Historical screenshots never establish connection. */
export async function readNativeStatus(root, { now = Date.now(), processAlive = pid => {
  try { process.kill(pid, 0); return true; } catch { return false; }
} } = {}) {
  let desiredRevision = '';
  try {
    const config = JSON.parse(await readFile(path.join(root, '.local/native/config.json'), 'utf8'));
    if (typeof config.betterphoenix_revision === 'string') desiredRevision = config.betterphoenix_revision;
    else if (typeof config.betterpheonix_revision === 'string') desiredRevision = config.betterpheonix_revision;
  } catch (error) {
    if (error.code !== 'ENOENT') return { connected: false, presented: false, phase: 'error', message: 'Native configuration could not be read.', desiredRevision };
  }
  const offline = message => ({ connected: false, presented: false, phase: 'offline', message, desiredRevision });
  let status;
  try { status = JSON.parse(await readFile(path.join(root, '.local/native/status.json'), 'utf8')); }
  catch (error) { return offline(error.code === 'ENOENT' ? 'No compatible renderer session is reporting status.' : 'Native status is unreadable.'); }
  if (status.schemaVersion !== 1 || typeof status.sessionId !== 'string' || !status.sessionId || !Number.isSafeInteger(status.pid) || status.pid <= 0 || !Number.isSafeInteger(status.heartbeatUnixMs) || typeof status.revision !== 'string' || !['parsed', 'resources-ready', 'presented', 'error'].includes(status.phase)) return offline('Native status has an unsupported format.');
  if (now - status.heartbeatUnixMs > 5000 || status.heartbeatUnixMs - now > 2000) return offline('Renderer heartbeat is stale.');
  if (!processAlive(status.pid)) return offline('The reported renderer process is no longer running.');
  const common = { connected: true, presented: false, desiredRevision, reportedRevision: status.revision, sessionId: status.sessionId, pid: status.pid, effective: status.effective ?? null };
  if (status.phase === 'error') return { ...common, phase: 'error', message: typeof status.message === 'string' ? status.message : 'The renderer rejected the requested change.' };
  if (!desiredRevision || status.revision !== desiredRevision) return { ...common, phase: 'applying', message: 'Waiting for the renderer to acknowledge the saved revision.' };
  if (status.phase === 'presented') return { ...common, presented: true, phase: 'presented', message: 'The renderer presented this saved revision.' };
  return { ...common, phase: status.phase, message: status.phase === 'resources-ready' ? 'Resources loaded; waiting for a native frame.' : 'The renderer parsed this revision.' };
}
