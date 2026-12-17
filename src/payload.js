// Builds the exact text that would be sent to Landmark, with provenance.
// Shell history is intentionally never part of the payload.
import path from 'node:path';

import { redactText } from './redact.js';
import { tildify, dayKey } from './util.js';

export const SEP = '\n\n* * *\n\n';
export const DEFAULT_MAX_CHARS = 120_000; // total code points sent, across all requests
export const CHUNK_CHARS = 40_000;        // per request; ~10k tokens, far below landmark-1's 131,072
const MAX_COMMITS = 600;      // distinct commit subjects, newest first
const AGENT_BUDGET = 70_000;  // characters of prompts considered for sending

const cps = (s) => Array.from(s);
const TOOL = { claude: 'Claude Code', codex: 'Codex', other: 'agent' };

// Prompts that say something about you or your work make good evidence; pasted logs,
// code and one-word replies don't.
function promptScore(t, projectNames) {
  if (t.length < 30 || t.length > 700) return -1;
  if (/```|^\s*[\/$>]|^https?:\/\/\S+$/.test(t)) return -1;
  const letters = (t.match(/[A-Za-z]/g) || []).length;
  if (letters / t.length < 0.6) return -1;
  let s = 0;
  if (/\b(I|I'm|I've|I'd|my|we|our|me)\b/.test(t)) s += 3;
  if (/\b(build|built|make|made|ship|shipped|launch|launched|create|want|need|idea|plan|goal|love|hate|prefer|like|demo|app|project)\b/i.test(t)) s += 2;
  const lower = t.toLowerCase();
  for (const n of projectNames) if (n.length > 2 && lower.includes(n)) s += 2;
  return s + Math.min(2, t.length / 200);
}

/** Collect candidate documents from the selected sources. */
export function buildDocuments({ year, git, notes, agents }, { includeUndated = true } = {}) {
  const docs = [];
  const skipped = [];
  const projectNames = new Set((git?.repos || []).map((r) => r.name.toLowerCase()));

  if (notes) {
    for (const n of notes.notes) {
      if (n.status === 'other-year') { skipped.push({ label: n.rel, reason: `dated ${dayKey(n.date)} (outside ${year})` }); continue; }
      if (n.status === 'undated' && !includeUndated) { skipped.push({ label: n.rel, reason: 'undated' }); continue; }
      if (!n.text.trim()) continue;
      docs.push({
        kind: 'note', label: n.rel, path: tildify(n.path),
        dateLabel: n.date ? `${dayKey(n.date)} (${n.dateSource})` : 'undated',
        undated: !n.date, raw: n.text, priority: n.date ? 0 : 3,
      });
    }
  }

  if (agents && agents.sessions.length) {
    // One document per project: one prompt per line, so each line keeps its date and session.
    const byProject = new Map();
    let considered = 0, dropped = 0;
    for (const se of agents.sessions) {
      projectNames.add(se.project.toLowerCase());
      if (/^scratch-/.test(se.project)) se.project = 'scratch sessions';
      for (const p of se.prompts) {
        if (!p.date || p.date.getFullYear() !== year) continue;
        considered++;
        const text = p.text.replace(/\s+/g, ' ').trim();
        const score = promptScore(text, projectNames);
        if (score < 0) { dropped++; continue; }
        if (!byProject.has(se.project)) byProject.set(se.project, []);
        byProject.get(se.project).push({ text, score, date: p.date, tool: se.tool, file: se.file });
      }
    }
    // Round-robin over projects, best prompts first, until the budget is used.
    const queues = [...byProject.entries()].map(([proj, ps]) => [proj, ps.sort((a, b) => b.score - a.score)]);
    const picked = new Map();
    const seen = new Set();
    let used = 0, more = true;
    while (used < AGENT_BUDGET && more) {
      more = false;
      for (const [proj, q] of queues) {
        const p = q.shift();
        if (!p) continue;
        more = true;
        const k = p.text.toLowerCase().slice(0, 80);
        if (seen.has(k)) continue;
        seen.add(k);
        if (!picked.has(proj)) picked.set(proj, []);
        picked.get(proj).push(p);
        used += p.text.length + 1;
        if (used >= AGENT_BUDGET) break;
      }
    }
    for (const [proj, ps] of picked) {
      ps.sort((a, b) => a.date - b.date);
      const tools = [...new Set(ps.map((p) => TOOL[p.tool]))].join(' + ');
      docs.push({
        kind: 'agent', label: `${proj} · your prompts (${tools})`, path: `${ps.length} prompts`,
        dateLabel: `${dayKey(ps[0].date)} → ${dayKey(ps[ps.length - 1].date)}`, undated: false,
        raw: ps.map((p) => p.text).join('\n'),
        lineMeta: ps.map((p) => ({ day: dayKey(p.date), tool: TOOL[p.tool], session: path.basename(p.file) })),
        priority: 1, weight: ps.length,
      });
    }
    const leftOut = considered - dropped - [...picked.values()].reduce((a, ps) => a + ps.length, 0);
    if (dropped) skipped.push({ label: `${dropped} prompts`, reason: 'code, logs, pasted text or very short' });
    if (leftOut > 0) skipped.push({ label: `${leftOut} prompts`, reason: 'over the prompt budget' });
  }

  if (git && git.commits.length) {
    const subjects = [];
    const seen = new Set();
    for (let i = git.commits.length - 1; i >= 0 && subjects.length < MAX_COMMITS; i--) {
      const c = git.commits[i];
      const k = c.subject.toLowerCase().trim();
      if (!k || seen.has(k) || /^(merge|wip|bump|update readme|initial commit)\b/i.test(k)) continue;
      seen.add(k);
      subjects.push(c);
    }
    subjects.reverse();
    docs.push({
      kind: 'git', label: `commit messages · ${new Set(subjects.map((c) => c.repo)).size} repos`, path: `${subjects.length} commits`,
      dateLabel: `${year}`, undated: false,
      raw: subjects.map((c) => c.subject).join('\n'),
      lineMeta: subjects.map((c) => ({ hash: c.hash.slice(0, 7), day: dayKey(c.date), repo: c.repo })),
      priority: 2,
    });
  }
  return { docs: docs.sort((a, b) => a.priority - b.priority || (b.weight || 0) - (a.weight || 0)), skipped };
}

/**
 * Redact, budget, and chunk documents. Returns the preview model:
 *  docs[]: { id, kind, label, path, dateLabel, text (exact sent text), trimmed }
 *  chunks[]: { state, parts:[{docId, start, end, docOffset}] } offsets in code points
 */
export function preparePayload(candidates, { maxChars = DEFAULT_MAX_CHARS } = {}) {
  const docs = [];
  const removed = [];
  const excluded = [];
  let budget = maxChars;

  for (const c of candidates) {
    const r = redactText(c.raw, c.label);
    removed.push(...r.removed);
    let chars = cps(r.text);
    if (budget <= 200) { excluded.push({ label: c.label, reason: 'over the send budget' }); continue; }
    let trimmed = false;
    if (chars.length > budget) {
      // cut at a line boundary inside the budget
      let cut = budget;
      while (cut > 0 && chars[cut - 1] !== '\n') cut--;
      chars = chars.slice(0, cut || budget);
      trimmed = true;
    }
    const text = chars.join('').replace(/\s+$/, '');
    if (!text) continue;
    budget -= cps(text).length + SEP.length;
    docs.push({ id: docs.length, kind: c.kind, label: c.label, path: c.path, dateLabel: c.dateLabel, undated: c.undated, text, trimmed, lineMeta: c.lineMeta || null });
  }

  return packReviewed({ docs, removed, excluded });
}

// Filtering must never refill the budget with text the user did not see.
export function packReviewed(preview, exclude = []) {
  const omitted = new Set(exclude);
  const { removed, excluded } = preview;
  const docs = preview.docs.filter(d => !omitted.has(d.id)).map((d, id) => ({ ...d, id }));
  // Split docs into ≤ CHUNK_CHARS pieces on line boundaries, then pack pieces.
  const pieces = [];
  for (const d of docs) {
    const chars = cps(d.text);
    let off = 0;
    while (off < chars.length) {
      let end = Math.min(chars.length, off + CHUNK_CHARS);
      if (end < chars.length) {
        let e = end;
        while (e > off + 1 && chars[e - 1] !== '\n') e--;
        if (e > off + 1) end = e;
      }
      pieces.push({ docId: d.id, docOffset: off, text: chars.slice(off, end).join(''), len: end - off });
      off = end;
    }
  }
  const chunks = [];
  let cur = null;
  for (const p of pieces) {
    if (!cur || cur.len + SEP.length + p.len > CHUNK_CHARS) { cur = { state: '', len: 0, parts: [] }; chunks.push(cur); }
    if (cur.parts.length) { cur.state += SEP; cur.len += SEP.length; }
    cur.parts.push({ docId: p.docId, docOffset: p.docOffset, start: cur.len, end: cur.len + p.len });
    cur.state += p.text;
    cur.len += p.len;
  }
  const totalChars = chunks.reduce((a, c) => a + c.len, 0);
  return { docs, chunks, removed, excluded, totalChars, estTokens: Math.ceil(totalChars / 3.5) };
}
