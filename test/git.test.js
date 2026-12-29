import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { readGit } from '../src/sources/git.js';

test('only your commits count, plus names given with --author', t => {
  const repo = fs.mkdtempSync(path.join(os.tmpdir(), 'wrapped-git-'));
  t.after(() => fs.rmSync(repo, { recursive: true, force: true }));
  const git = (...args) => execFileSync('git', ['-C', repo, ...args], {
    stdio: 'ignore', env: { ...process.env, GIT_COMMITTER_DATE: '2025-06-01T12:00:00' },
  });
  git('init');
  git('config', 'user.name', 'Me');
  git('config', 'user.email', 'me@example.com');
  git('-c', 'commit.gpgsign=false', 'commit', '--allow-empty', '-m', 'theirs',
    '--author=Someone <someone@example.com>', '--date=2025-06-01T12:00:00');

  const none = readGit([repo], 2025);
  assert.equal(none.commits.length, 0);
  assert.match(none.problems[0], /none were counted.*--author/);
  const named = readGit([repo], 2025, { authors: ['someone@EXAMPLE.com'] });
  assert.equal(named.commits.length, 1);
  assert.deepEqual(named.problems, []);
  assert.equal(readGit([repo], 2025, { allAuthors: true }).commits.length, 1);
});
