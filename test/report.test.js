import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawnSync } from 'node:child_process';

const engine = new URL('../src/engine.js', import.meta.url).pathname;

test('a local-only run never replaces saved Landmark results', t => {
  const home = fs.mkdtempSync(path.join(os.tmpdir(), 'wrapped-'));
  t.after(() => fs.rmSync(home, { recursive: true }));
  const dir = path.join(home, '.mac-wrapped');
  const main = path.join(dir, 'report-2025.json'), local = path.join(dir, 'report-2025-local.json');
  const scan = { event: 'scanned', year: 2025, stats: {}, problems: [], preview: { docs: [], pieces: [], chunkLimit: 1000, separatorLength: 2, removed: [], excluded: [] } };
  const run = () => {
    const out = spawnSync(process.execPath, [engine, 'local'], { input: JSON.stringify({ scan }), env: { ...process.env, HOME: home }, encoding: 'utf8' });
    assert.equal(out.status, 0, out.stdout + out.stderr);
    return JSON.parse(out.stdout.trim().split('\n').pop()).report;
  };
  // With nothing live to protect, local runs use the usual file, again and again.
  assert.equal(run(), main);
  assert.equal(run(), main);
  assert.equal(fs.existsSync(local), false);

  const live = JSON.stringify({ app: 'mac-wrapped', year: 2025, mode: 'live', landmark: { requests: [{}] } });
  fs.writeFileSync(main, live);
  assert.equal(run(), local);
  assert.equal(run(), local);
  assert.equal(fs.readFileSync(main, 'utf8'), live);
  assert.equal(JSON.parse(fs.readFileSync(local)).mode, 'local-only');
});
