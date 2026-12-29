#!/usr/bin/env node
// The data engine behind the AXTUI app. It speaks JSON: a request on stdin, one JSON
// event per line on stdout. Nothing is sent to Landmark except by `extract`, which the
// app only runs after the user confirms the preview.
//
//   engine.js scan     stdin {year, git:[paths], authors:[names or emails], history, notes, agents:[paths], allAuthors, excludeUndated, maxChars, sample}
//                      → progress events, then {"event":"scanned", stats, preview, problems}
//   engine.js extract  stdin {scan,exclude:[document ids],key}   → {"event":"landmark",done,total} … {"event":"done",report}
//   engine.js local    stdin {scan}                            → {"event":"done",report}   (no network)
import { readGit } from './sources/git.js';
import { readShell } from './sources/shell.js';
import { readNotes } from './sources/notes.js';
import { readAgents } from './sources/agent.js';
import { computeStats } from './stats.js';
import { CHUNK_CHARS, SEP, buildDocuments, preparePayload, packReviewed, DEFAULT_MAX_CHARS } from './payload.js';
import { BASE_URL, MODEL, FIELDS } from './landmark.js';
import { runLandmark, buildReport, saveReport } from './report.js';
import { sampleSources, sampleLandmark } from './sample.js';
import { fmtInt } from './util.js';

const emit = (o) => process.stdout.write(JSON.stringify(o) + '\n');

async function readStdin() {
  process.stdin.setEncoding('utf8');
  let s = '';
  for await (const c of process.stdin) s += c;
  return s.trim() ? JSON.parse(s) : {};
}

function previewOf(p) {
  return {
    docs: p.docs,
    chunkLimit: CHUNK_CHARS, separatorLength: Array.from(SEP).length,
    pieces: p.chunks.flatMap(c => c.parts.map(part => ({doc: part.docId, length: part.end - part.start}))),
    removed: p.removed, excluded: p.excluded, totalChars: p.totalChars, estTokens: p.estTokens, requests: p.chunks.length,
  };
}

async function scan(req) {
  const year = Number(req.year) || new Date().getFullYear();
  const step = (id, label, detail = '') => emit({ event: 'progress', id, label, detail });
  const problems = [];
  let src;
  if (req.sample) {
    src = sampleSources(year);
    step('git', 'Read git history (sample)', `${fmtInt(src.git.commits.length)} commits`);
    step('agents', 'Read agent sessions (sample)', `${src.agents.sessions.length} sessions`);
  } else {
    src = {};
    if (req.git?.length) {
      step('git', 'Reading git history…');
      src.git = readGit(req.git, year, { allAuthors: req.allAuthors, authors: req.authors });
      problems.push(...src.git.problems);
      step('git', `Read git history · ${src.git.repos.length} repos`, `${fmtInt(src.git.commits.length)} commits in ${year}`);
    }
    if (req.agents?.length) {
      step('agents', 'Reading agent sessions…');
      src.agents = await readAgents(req.agents, year, (d, n) => step('agents', `Reading agent sessions… ${d}/${n}`));
      problems.push(...src.agents.problems);
      const prompts = src.agents.sessions.reduce((a, s) => a + s.prompts.filter((p) => p.date && p.date.getFullYear() === year).length, 0);
      step('agents', `Read agent sessions · ${src.agents.files} files`, `${fmtInt(prompts)} prompts in ${year}`);
    }
    if (req.history) {
      src.shell = readShell(req.history, year);
      problems.push(...src.shell.problems);
      if (src.shell.total) step('shell', 'Read shell history', src.shell.inYear.length ? `${fmtInt(src.shell.inYear.length)} commands in ${year}` : `${fmtInt(src.shell.undated.length)} undated commands`);
    }
    if (req.notes) {
      src.notes = readNotes(req.notes, year);
      problems.push(...src.notes.problems);
      step('notes', 'Read notes', `${src.notes.notes.length} files`);
    }
  }
  const stats = computeStats({ year, ...src });
  step('stats', 'Computed local stats', 'on this Mac');

  const { docs: candidates, skipped } = buildDocuments({ year, ...src }, { includeUndated: !req.excludeUndated });
  const maxChars = req.maxChars || DEFAULT_MAX_CHARS;
  const payload = preparePayload(candidates, { maxChars });
  const notSent = [];
  if (src.shell) notSent.push('shell history (local stats only)');
  if (src.git) notSent.push('diffs, file contents, author emails');
  if (src.agents) notSent.push('assistant replies, tool output, token counts');
  emit({
    event: 'scanned', year, stats, problems, skipped, notSent, sample: !!req.sample,
    endpoint: `${BASE_URL}/extractions`, model: MODEL,
    fields: Object.fromEntries(Object.entries(FIELDS).map(([k, f]) => [k, { label: f.label, instructions: f.instructions }])),
    preview: previewOf(payload),
  });
}

async function extract(req, local = false) {
  const se = req.scan;
  if (se?.event !== 'scanned') throw new Error('Review your sources before continuing.');
  const payload = packReviewed(se.preview, req.exclude);
  let landmark = null;
  let mode = se.sample ? 'sample' : 'local-only';
  if (!local && payload.docs.length) {
    emit({ event: 'landmark', done: 0, total: payload.chunks.length });
    if (se.sample) {
      await new Promise((r) => setTimeout(r, 1500));
      landmark = sampleLandmark(payload);
    } else {
      const key = req.key;
      if (!key) { emit({ event: 'error', message: 'No LANDMARK_API_KEY set (see README).' }); return; }
      landmark = await runLandmark(payload, { key, onProgress: (p) => emit({ event: 'landmark', ...p }) });
      mode = landmark.requests.length ? 'live' : 'local-only';
      if (!landmark.requests.length) throw new Error(landmark.errors[0]?.message || 'Landmark returned no results.');
    }
  }
  const report = buildReport({ year: se.year, mode, stats: se.stats, problems: se.problems, selection: {}, payload: landmark ? payload : null, landmark });
  const file = saveReport(report);
  emit({ event: 'done', report: file, mode });
}

const cmd = process.argv[2];
try {
  const req = await readStdin();
  if (cmd === 'scan') await scan(req);
  else if (cmd === 'extract') await extract(req);
  else if (cmd === 'local') await extract(req, true);
  else { emit({ event: 'error', message: `unknown command ${cmd}` }); process.exit(2); }
} catch (e) {
  emit({ event: 'error', message: e.message });
  process.exit(1);
}

