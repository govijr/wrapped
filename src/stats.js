// Deterministic, local-only statistics. Nothing in here talks to the network.
// The output is plain JSON (numbers, strings, ISO dates) for the AXTUI app.
import { dayKey, WEEKDAYS } from './util.js';
import { programOf, subcommandOf } from './sources/shell.js';

function counts(items) {
  const m = new Map();
  for (const i of items) m.set(i, (m.get(i) || 0) + 1);
  return [...m.entries()].sort((a, b) => b[1] - a[1] || String(a[0]).localeCompare(String(b[0])));
}
const hist = (dates, fn, n) => { const h = new Array(n).fill(0); for (const d of dates) h[fn(d)]++; return h; };
const top = (obj, n) => Object.entries(obj).sort((a, b) => b[1] - a[1]).slice(0, n);

function streakOf(dayKeys) {
  const days = [...new Set(dayKeys)].sort();
  let best = { days: 0, start: null, end: null }, prev = null, len = 0, start = null;
  for (const k of days) {
    const d = new Date(k + 'T12:00:00');
    if (prev && Math.round((d - prev) / 86400000) === 1) len++; else { len = 1; start = k; }
    if (len > best.days) best = { days: len, start, end: k };
    prev = d;
  }
  return best;
}

export function persona(hour) {
  if (hour == null) return null;
  if (hour < 5) return { name: 'Night Owl', line: 'Your best ideas showed up after midnight.' };
  if (hour < 9) return { name: 'Early Bird', line: 'You were shipping before most people had coffee.' };
  if (hour < 13) return { name: 'Morning Builder', line: 'You did your deepest work before lunch.' };
  if (hour < 18) return { name: 'Afternoon Engine', line: 'You hit your stride after lunch.' };
  return { name: 'Evening Hacker', line: 'The real work started after dinner.' };
}

export function computeStats({ year, git, shell, notes, agents }) {
  const s = { year };
  const dayCounts = {};
  const allDates = [];
  const bump = (d) => { const k = dayKey(d); dayCounts[k] = (dayCounts[k] || 0) + 1; allDates.push(d); };

  if (git) {
    const cs = git.commits;
    cs.forEach((c) => bump(c.date));
    const byRepo = new Map();
    const langs = {};
    let added = 0, removed = 0;
    for (const c of cs) {
      const r = byRepo.get(c.repo) || { name: c.repo, commits: 0, added: 0, removed: 0, days: new Set() };
      r.commits++; r.added += c.added; r.removed += c.removed; r.days.add(dayKey(c.date));
      byRepo.set(c.repo, r);
      added += c.added; removed += c.removed;
      for (const [l, n] of Object.entries(c.langs)) langs[l] = (langs[l] || 0) + n;
    }
    const meta = Object.fromEntries(git.repos.map((r) => [r.name, r]));
    const repos = [...byRepo.values()].map((r) => ({ name: r.name, commits: r.commits, added: r.added, removed: r.removed, days: r.days.size, newThisYear: !!meta[r.name]?.newThisYear }))
      .sort((a, b) => b.commits - a.commits);
    const byDay = counts(cs.map((c) => dayKey(c.date)));
    const wd = hist(cs.map((c) => c.date), (d) => d.getDay(), 7);
    s.git = {
      total: cs.length, scanned: git.repos.length, active: repos.length, repos: repos.slice(0, 12),
      newRepos: git.repos.filter((r) => r.newThisYear && r.commits).map((r) => r.name),
      added, removed, langs: top(langs, 8),
      byMonth: hist(cs.map((c) => c.date), (d) => d.getMonth(), 12),
      byHour: hist(cs.map((c) => c.date), (d) => d.getHours(), 24),
      busiestDay: byDay[0] ? { day: byDay[0][0], count: byDay[0][1] } : null,
      topWeekday: cs.length ? WEEKDAYS[wd.indexOf(Math.max(...wd))] : null,
      streak: streakOf(cs.map((c) => dayKey(c.date))),
      allAuthorsRepos: git.repos.filter((r) => r.scope === 'all authors' && r.commits).map((r) => r.name),
    };
  }

  if (agents && agents.sessions.length) {
    const inYear = (d) => d && d.getFullYear() === year;
    const tools = {};
    const projects = {};
    const models = {};
    const promptDates = [];
    let prompts = 0, words = 0, tokens = 0, sessions = 0, longest = null;
    for (const se of agents.sessions) {
      const ps = se.prompts.filter((p) => inYear(p.date));
      const evs = se.events.filter(inYear);
      if (!ps.length && !evs.length) continue;
      sessions++;
      const t = (tools[se.tool] ||= { sessions: 0, prompts: 0, tokens: 0 });
      t.sessions++; t.prompts += ps.length; t.tokens += se.tokens;
      tokens += se.tokens;
      prompts += ps.length;
      const pname = /^scratch-/.test(se.project) ? 'scratch sessions' : se.project;
      projects[pname] = (projects[pname] || 0) + ps.length;
      for (const [m, n] of Object.entries(se.models)) models[m] = (models[m] || 0) + n;
      for (const p of ps) { promptDates.push(p.date); bump(p.date); words += p.text.split(/\s+/).length; }
      if (!longest || ps.length > longest.prompts) longest = { project: se.project, prompts: ps.length, tool: se.tool };
    }
    const byDay = counts(promptDates.map(dayKey));
    s.agents = {
      prompts, sessions, tokens, words, tools,
      projects: top(projects, 8).filter((p) => p[1] > 0),
      models: top(models, 5),
      byHour: hist(promptDates, (d) => d.getHours(), 24),
      byMonth: hist(promptDates, (d) => d.getMonth(), 12),
      longest, busiestDay: byDay[0] ? { day: byDay[0][0], count: byDay[0][1] } : null,
      avgWords: prompts ? Math.round(words / prompts) : 0,
    };
  }

  if (shell && shell.total) {
    const dated = shell.inYear.length > 0;
    const pool = dated ? shell.inYear : shell.undated;
    if (dated) shell.inYear.forEach((e) => bump(e.ts));
    s.shell = {
      dated, format: shell.format, count: pool.length, undatedCount: shell.undated.length,
      topPrograms: counts(pool.map((e) => programOf(e.cmd)).filter(Boolean)).slice(0, 8),
      topSubcommands: counts(pool.map((e) => subcommandOf(e.cmd)).filter(Boolean)).slice(0, 8),
    };
  }

  if (notes) {
    const inYear = notes.notes.filter((n) => n.status === 'in-year');
    inYear.forEach((n) => { dayCounts[dayKey(n.date)] = (dayCounts[dayKey(n.date)] || 0) + 1; });
    s.notes = {
      total: notes.notes.length, inYear: inYear.length,
      undated: notes.notes.filter((n) => n.status === 'undated').length,
      otherYear: notes.notes.filter((n) => n.status === 'other-year').length,
      wordsInYear: inYear.reduce((a, n) => a + n.words, 0),
    };
  }

  // Combined activity: every timestamped commit, prompt and command in the year.
  if (allDates.length) {
    const byHour = hist(allDates, (d) => d.getHours(), 24);
    const byMonth = hist(allDates, (d) => d.getMonth(), 12);
    const peakHour = byHour.indexOf(Math.max(...byHour));
    const peakMonth = byMonth.indexOf(Math.max(...byMonth));
    const busiest = Object.entries(dayCounts).sort((a, b) => b[1] - a[1])[0];
    s.activity = {
      total: allDates.length, byDay: dayCounts, activeDays: Object.keys(dayCounts).length,
      streak: streakOf(Object.keys(dayCounts)), byHour, byMonth, peakHour, peakMonth,
      persona: persona(peakHour), busiestDay: busiest ? { day: busiest[0], count: busiest[1] } : null,
      lateNight: allDates.filter((d) => d.getHours() < 5).length,
    };
  }

  // Your projects, ranked by local evidence: commits + agent prompts, matched by folder name.
  const proj = {};
  const key = (n) => n.toLowerCase();
  for (const r of s.git?.repos || []) (proj[key(r.name)] ||= { name: r.name, commits: 0, prompts: 0 }).commits += r.commits;
  for (const [n, c] of s.agents?.projects || []) (proj[key(n)] ||= { name: n, commits: 0, prompts: 0 }).prompts += c;
  s.projects = Object.values(proj).map((p) => ({ ...p, score: p.commits * 3 + p.prompts })).sort((a, b) => b.score - a.score).slice(0, 8);
  return s;
}
