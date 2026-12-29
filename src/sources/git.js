// Git source reader: commit metadata and line counts from explicitly selected
// repositories, or from repositories found inside a selected folder (up to 3 levels).
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { expandHome } from '../util.js';

function git(repo, args) {
  return execFileSync('git', ['-C', repo, ...args], {
    encoding: 'utf8',
    maxBuffer: 256 * 1024 * 1024,
    stdio: ['ignore', 'pipe', 'ignore'],
  });
}

const SKIP = new Set(['node_modules', 'Library', 'build', 'dist', 'target', 'vendor', 'Pods', 'DerivedData', '.build', 'third_party', '_deps']);

function findRepos(dir, depth, out) {
  if (depth > 3 || out.length > 300) return;
  if (fs.existsSync(path.join(dir, '.git'))) { out.push(dir); return; } // don't descend into a repo
  let entries = [];
  try { entries = fs.readdirSync(dir, { withFileTypes: true }); } catch { return; }
  for (const e of entries) {
    if (!e.isDirectory() || e.name.startsWith('.') || SKIP.has(e.name)) continue;
    findRepos(path.join(dir, e.name), depth + 1, out);
  }
}

export function resolveRepos(paths) {
  const repos = [];
  const problems = [];
  for (const raw of paths) {
    const p = path.resolve(expandHome(raw));
    if (!fs.existsSync(p)) { problems.push(`${raw}: not found`); continue; }
    const found = [];
    findRepos(p, 0, found);
    if (!found.length) problems.push(`${raw}: no git repositories found`);
    repos.push(...found);
  }
  return { repos: [...new Set(repos)], problems };
}

function identity(repo) {
  const get = (k) => { try { return git(repo, ['config', k]).trim().toLowerCase(); } catch { return ''; } };
  return [get('user.email'), get('user.name')].filter(Boolean);
}

// Lines in these files are generated, not written, so they don't count.
const GENERATED = /(^|\/)(package-lock\.json|yarn\.lock|pnpm-lock\.yaml|bun\.lockb?|Cargo\.lock|Package\.resolved|Podfile\.lock|go\.sum|poetry\.lock|composer\.lock|.*\.min\.(js|css)|.*\.map|.*\.pbxproj|.*\.svg|.*\.snap)$|(^|\/)(node_modules|dist|build|vendor|third_party|\.next|out|coverage)\//;

const LANG = {
  ts: 'TypeScript', tsx: 'TypeScript', js: 'JavaScript', jsx: 'JavaScript', mjs: 'JavaScript', cjs: 'JavaScript',
  swift: 'Swift', m: 'Objective-C', mm: 'Objective-C', c: 'C', h: 'C/C++', cc: 'C++', cpp: 'C++', hpp: 'C++', cxx: 'C++',
  rs: 'Rust', go: 'Go', py: 'Python', rb: 'Ruby', java: 'Java', kt: 'Kotlin', zig: 'Zig', lua: 'Lua',
  css: 'CSS', scss: 'CSS', html: 'HTML', vue: 'Vue', svelte: 'Svelte', sh: 'Shell', zsh: 'Shell', bash: 'Shell',
  md: 'Markdown', mdx: 'Markdown', sql: 'SQL', glsl: 'Shaders', metal: 'Shaders', wgsl: 'Shaders', dart: 'Dart', cs: 'C#',
  cmake: 'CMake',
};
function langOf(file) {
  if (/CMakeLists\.txt$/.test(file)) return 'CMake';
  return LANG[path.extname(file).slice(1).toLowerCase()] || null;
}

/**
 * Commits authored in `year` (author date, local time) on any local branch, with
 * lines added/removed per language. Only your commits (git user.email or user.name)
 * plus any extra `authors`. If none match, the repo counts as zero and a note says so.
 */
export function readGit(paths, year, { allAuthors = false, authors = [] } = {}) {
  const { repos, problems } = resolveRepos(paths);
  const commits = [];
  const perRepo = [];
  const extra = authors.map((a) => a.trim().toLowerCase()).filter(Boolean);
  const global = new Set(); // the same commit in two clones or worktrees counts once
  for (const repo of repos) {
    const name = path.basename(repo);
    const ids = allAuthors ? [] : [...identity(repo), ...extra];
    let raw = '';
    try {
      raw = git(repo, [
        'log', '--all', '--no-merges', '--numstat', '--no-renames',
        `--since=${year - 1}-12-25`, `--until=${year + 1}-01-07`,
        '--format=@@C%x1f%H%x1f%aI%x1f%ae%x1f%an%x1f%s',
      ]);
    } catch {
      problems.push(`${name}: could not read git log (empty repo?)`);
      continue;
    }
    const seen = new Set();
    const all = [];
    let cur = null;
    for (const line of raw.split('\n')) {
      if (line.startsWith('@@C\x1f')) {
        const [, hash, date, email, author, subject] = line.split('\x1f');
        cur = null;
        if (seen.has(hash) || global.has(hash)) continue;
        seen.add(hash);
        const d = new Date(date);
        if (isNaN(d) || d.getFullYear() !== year) continue;
        const mine = ids.includes((email || '').toLowerCase()) || ids.includes((author || '').toLowerCase());
        cur = { repo: name, repoPath: repo, hash, date: d, subject: subject || '', mine, added: 0, removed: 0, langs: {} };
        all.push(cur);
      } else if (cur && line.trim()) {
        const [a, r, file] = line.split('\t');
        if (a === '-' || !file || GENERATED.test(file)) continue;
        const add = Number(a) || 0, rem = Number(r) || 0;
        if (add + rem > 2000) continue; // a vendored drop or generated blob, not a day's work
        cur.added += add; cur.removed += rem;
        const lang = langOf(file);
        if (lang) cur.langs[lang] = (cur.langs[lang] || 0) + add + rem;
      }
    }
    const mine = allAuthors ? all : all.filter((c) => c.mine);
    const scope = allAuthors ? 'all authors' : 'you';
    if (!mine.length && all.some((c) => !global.has(c.hash))) {
      problems.push(`${name}: no ${year} commits match your git name or email, so none were counted. If they're yours, add --author "<name or email>"`);
    }
    let born = null;
    try {
      const roots = git(repo, ['rev-list', '--max-parents=0', '--all']).trim().split('\n').filter(Boolean).slice(0, 5);
      if (roots.length) {
        const dates = git(repo, ['show', '-s', '--format=%aI', ...roots]).trim().split('\n').map((s) => new Date(s)).filter((d) => !isNaN(d));
        if (dates.length) born = new Date(Math.min(...dates));
      }
    } catch {}
    for (const c of mine) {
      delete c.mine;
      global.add(c.hash);
      if (c.added + c.removed > 15000) { c.added = 0; c.removed = 0; c.langs = {}; c.bulk = true; } // an import, not writing
      commits.push(c);
    }
    if (!mine.length && all.length && all.every((c) => global.has(c.hash))) continue; // a clone of a repo already read
    perRepo.push({ name, path: repo, commits: mine.length, scope, born: born ? born.toISOString() : null, newThisYear: !!born && born.getFullYear() === year });
  }
  commits.sort((a, b) => a.date - b.date);
  return { repos: perRepo, commits, problems };
}
