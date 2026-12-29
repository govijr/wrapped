// Wrapped report model: local stats + Landmark evidence mapped back to sources.
import fs from 'node:fs';
import path from 'node:path';
import { FIELDS, extract, normalize, MODEL } from './landmark.js';
import { ensureStateDir } from './util.js';

/** Map a chunk-level span to {docId, start, end} in the doc's own text (code points). */
function locate(chunk, span) {
  if (!span) return null;
  const [s, e] = span;
  const part = chunk.parts.find((p) => s >= p.start && s < p.end);
  if (!part || e > part.end) return null; // span fell on a separator
  return { docId: part.docId, start: part.docOffset + (s - part.start), end: part.docOffset + e - part.start };
}

/**
 * Runs every chunk through Landmark (max 2 in flight) and merges results.
 * onProgress({done, total, chunk}) is called as requests finish.
 */
export async function runLandmark(payload, { key, onProgress = () => {} } = {}) {
  const requests = [];
  const errors = [];
  const fields = Object.fromEntries(Object.keys(FIELDS).map((k) => [k, { items: [], statuses: [] }]));
  let done = 0;
  const queue = payload.chunks.map((c, i) => ({ c, i }));

  async function worker() {
    while (queue.length) {
      const { c, i } = queue.shift();
      try {
        const resp = await extract(c.state, { key });
        requests.push({ chunk: i, id: resp.id, requestId: resp.requestId, model: resp.model, model_release: resp.model_release, usage: resp.usage, chars: c.len });
        const norm = normalize(resp);
        for (const [name, r] of Object.entries(norm)) {
          fields[name].statuses.push(r.status);
          for (const it of r.items) {
            const loc = locate(c, it.span);
            const doc = loc ? payload.docs[loc.docId] : null;
            const evidence = doc ? Array.from(doc.text).slice(loc.start, loc.end).join('') : null;
            if (!loc || evidence !== it.value) continue;
            fields[name].items.push({ value: it.value, confidence: it.confidence, extractionId: resp.id, chunk: i, ...(loc || {}), evidence });
          }
        }
      } catch (err) {
        if ([401, 402, 403, 409].includes(err.status)) queue.length = 0;
        errors.push({ chunk: i, message: err.message, code: err.code, requestId: err.requestId, extractionId: err.extractionId });
      }
      done++;
      onProgress({ done, total: payload.chunks.length });
    }
  }
  await Promise.all([worker(), worker()]);

  // Dedupe by normalised value, keep the most confident located instance + mention count.
  for (const f of Object.values(fields)) {
    const by = new Map();
    for (const it of f.items) {
      const k = it.value.toLowerCase().replace(/\s+/g, ' ').trim();
      if (!k) continue;
      const prev = by.get(k);
      if (!prev) { by.set(k, { ...it, mentions: 1 }); continue; }
      prev.mentions++;
      const better = (it.docId != null && prev.docId == null) || ((it.confidence ?? 0) > (prev.confidence ?? 0) && it.docId != null);
      if (better) by.set(k, { ...it, mentions: prev.mentions });
    }
    f.items = [...by.values()].sort((a, b) => b.mentions - a.mentions || (b.confidence ?? 0) - (a.confidence ?? 0));
    f.status = f.items.length ? 'found' : errors.length && errors.length === payload.chunks.length ? 'error'
      : f.statuses.some((s) => s === 'ambiguous' || s === 'invalid') ? 'unclear' : 'not_found';
  }
  requests.sort((a, b) => a.chunk - b.chunk);
  return { model: MODEL, requests, errors, fields };
}

export function buildReport({ year, mode, selection, stats, payload, landmark, problems }) {
  return {
    app: 'mac-wrapped',
    version: 1,
    year,
    mode, // 'live' | 'sample' | 'local-only'
    createdAt: new Date().toISOString(),
    selection,
    stats,
    problems,
    sent: payload ? {
      docs: payload.docs.map(({ id, kind, label, path, dateLabel, undated, text, trimmed, lineMeta }) => ({ id, kind, label, path, dateLabel, undated, text, trimmed, lineMeta })),
      removed: payload.removed,
      excluded: payload.excluded,
      totalChars: payload.totalChars,
      chunks: payload.chunks.length,
    } : null,
    landmark: landmark || null,
  };
}

function isLive(file) {
  try { return JSON.parse(fs.readFileSync(file, 'utf8')).mode === 'live'; } catch { return false; }
}

export function saveReport(report) {
  const dir = ensureStateDir();
  const main = path.join(dir, `report-${report.year}.json`);
  // Landmark results cost money to get back, so a local-only run never replaces them.
  const suffix = report.mode === 'sample' ? '-sample' : report.mode === 'local-only' && isLive(main) ? '-local' : '';
  const file = suffix ? path.join(dir, `report-${report.year}${suffix}.json`) : main;
  fs.writeFileSync(file, JSON.stringify(report, null, 2), { mode: 0o600 });
  return file;
}

export function loadReport(file) {
  const r = JSON.parse(fs.readFileSync(file, 'utf8'));
  if (r.app !== 'mac-wrapped') throw new Error('Not a mac-wrapped report file.');
  r.replayed = true;
  return r;
}
