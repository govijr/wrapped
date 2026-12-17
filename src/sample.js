// SAMPLE MODE — fictional data for UI development only.
// Everything here is invented; results are labelled "SAMPLE DATA · NOT A LIVE
// LANDMARK RESULT" everywhere they appear, and no API call is made.
import { FIELDS } from './landmark.js';

function rng(seed) {
  return () => { seed = (seed * 1664525 + 1013904223) % 4294967296; return seed / 4294967296; };
}

const NOTES = {
  '2026-01-04-plans.md': `# Plans for the year\n\nI want to finally ship Lanternfish, the tiny menu-bar timer I keep rewriting.\nPlan to write one blog post a month about building small Mac tools.\nIdea: a terminal Spotify-Wrapped for developers.\n\nI prefer small, sharp tools over big frameworks. I hate dark patterns in onboarding.`,
  '2026-03-18-standup.md': `## Standup notes\n\n- Shipped the onboarding flow for Lanternfish v0.4 (SwiftUI + a little AppKit).\n- Fixed the sync bug in Paperboat where notes duplicated after reconnect.\n- Next: try Bun for the Paperboat CLI build scripts.`,
  '2026-07-02-retro.md': `# Mid-year retro\n\nBuilt a Rust parser for Paperboat's import format; it is 9x faster than the old Python one.\nLaunched Lanternfish 1.0 on June 21st.\nI love working late with lo-fi on; mornings are for email.\nTodo: open source the Tidepool icon set.`,
  'ideas.txt': `random ideas (no date)\n- tidepool: a calm screen saver made of slow gradients\n- keyboard-only kanban in the terminal`,
};

export function sampleSources(year) {
  const r = rng(42);
  const repos = [['lanternfish', 0.45], ['paperboat', 0.35], ['tidepool', 0.2]];
  const subjects = ['Add onboarding step', 'Fix sync race on reconnect', 'Refactor timer state', 'Ship v0.4 onboarding flow', 'Add Rust import parser', 'Polish menu bar icon', 'Bump version to 1.0', 'Write release notes'];
  const commits = [];
  for (let d = 0; d < 350; d++) {
    const day = new Date(year, 0, 1 + d, 10);
    if (r() < 0.38) continue;
    const n = Math.floor(r() * 5) + 1;
    for (let k = 0; k < n; k++) {
      const x = r();
      const repo = x < 0.45 ? 'lanternfish' : x < 0.8 ? 'paperboat' : 'tidepool';
      const hour = r() < 0.55 ? 21 + Math.floor(r() * 4) : 10 + Math.floor(r() * 8);
      const date = new Date(day); date.setHours(hour % 24, Math.floor(r() * 60));
      const added = Math.floor(r() * 200), removed = Math.floor(r() * 80);
      const lang = repo === 'paperboat' ? 'Rust' : repo === 'tidepool' ? 'TypeScript' : 'Swift';
      commits.push({ repo, repoPath: `/sample/${repo}`, hash: Math.floor(r() * 1e12).toString(16).padStart(10, '0'), date, subject: subjects[Math.floor(r() * subjects.length)], added, removed, langs: { [lang]: added + removed } });
    }
  }
  const git = {
    repos: repos.map(([name]) => ({ name, path: `/sample/${name}`, commits: commits.filter((c) => c.repo === name).length, scope: 'you', newThisYear: name === 'tidepool' })),
    commits, problems: [],
  };
  const cmds = ['git status', 'git commit -m wip', 'git push', 'npm run dev', 'bun test', 'cd ~/code', 'ls', 'swift build', 'claude', 'cargo run'];
  const inYear = [];
  for (let i = 0; i < 4200; i++) {
    const c = cmds[Math.floor(Math.pow(r(), 1.8) * cmds.length)];
    inYear.push({ ts: new Date(year, Math.floor(r() * 12), 1 + Math.floor(r() * 27), r() < 0.5 ? 22 : 14), cmd: c });
  }
  const shell = { path: '/sample/.zsh_history', format: 'zsh-extended', total: inYear.length, inYear, undated: [], datedOutsideYear: 0, problems: [] };
  const notes = {
    root: '/sample/notes', problems: [],
    notes: Object.entries(NOTES).map(([rel, text]) => {
      const m = /(\d{4})-(\d{2})-(\d{2})/.exec(rel);
      const date = m ? new Date(`${year}-${m[2]}-${m[3]}T12:00:00`) : null;
      return { path: `/sample/notes/${rel}`, rel, text, date, dateSource: date ? 'filename' : null, words: text.split(/\s+/).length, status: date ? 'in-year' : 'undated' };
    }),
  };
  const PROMPTS = ['I want the Lanternfish timer to feel calm, make the menu bar icon breathe', 'help me ship the Paperboat sync fix before the demo', 'I prefer small, sharp tools over big frameworks', 'build a share card for Tidepool so I can post it'];
  const sessions = [];
  for (let i = 0; i < 40; i++) {
    const project = ['lanternfish', 'paperboat', 'tidepool'][i % 3];
    const day = new Date(year, 6 + Math.floor(r() * 6), 1 + Math.floor(r() * 27), r() < 0.5 ? 23 : 15);
    sessions.push({ file: `/sample/sessions/${i}.jsonl`, tool: i % 4 ? 'claude' : 'codex', project, tokens: Math.floor(r() * 90000), models: { 'sample-model': 3 },
      prompts: PROMPTS.map((text, k) => ({ date: new Date(day.getTime() + k * 600000), text })), events: [] });
  }
  return { git, shell, notes, agents: { sessions, problems: [], files: sessions.length } };
}

const CANNED = {
  projects: ['Lanternfish', 'Paperboat', 'Tidepool'],
  shipped: ['Shipped the onboarding flow for Lanternfish v0.4', 'Built a Rust parser for Paperboat\'s import format', 'Launched Lanternfish 1.0'],
  goals: ['finally ship Lanternfish', 'write one blog post a month', 'a terminal Spotify-Wrapped for developers', 'open source the Tidepool icon set'],
  tools: ['SwiftUI', 'AppKit', 'Bun', 'Rust', 'Python'],
  preferences: ['I prefer small, sharp tools over big frameworks', 'I hate dark patterns in onboarding', 'I love working late with lo-fi on'],
};

/** Fake Landmark output, located with indexOf in the real payload chunks. */
export function sampleLandmark(payload) {
  const fields = {};
  for (const k of Object.keys(FIELDS)) {
    const items = [];
    for (const v of CANNED[k] || []) {
      let mentions = 0, first = null;
      payload.chunks.forEach((c, ci) => {
        const cps = Array.from(c.state);
        const s = c.state;
        let from = 0, idx;
        while ((idx = s.indexOf(v, from)) !== -1) {
          mentions++;
          const start = Array.from(s.slice(0, idx)).length;
          const part = c.parts.find((p) => start >= p.start && start < p.end);
          if (!first && part) first = { docId: part.docId, start: part.docOffset + start - part.start, end: part.docOffset + start - part.start + Array.from(v).length, chunk: ci };
          from = idx + v.length;
        }
        void cps;
      });
      if (first) items.push({ value: v, confidence: null, extractionId: 'sample', ...first, evidence: v, mentions });
    }
    items.sort((a, b) => b.mentions - a.mentions);
    fields[k] = { items, statuses: ['sample'], status: items.length ? 'found' : 'not_found' };
  }
  return { model: 'sample (no API call)', requests: [], errors: [], fields };
}
