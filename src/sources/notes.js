// Notes reader: .md / .markdown / .txt files inside one explicitly selected folder.
// A note is "dated" only if its front matter has `date:` or its filename contains
// YYYY-MM-DD. File modification times are NOT treated as reliable dates.
import fs from 'node:fs';
import path from 'node:path';
import { expandHome } from '../util.js';

const EXT = new Set(['.md', '.markdown', '.txt']);
const SKIP_DIRS = new Set(['node_modules', '.git', '.obsidian', '.trash', 'dist', 'build', '.venv']);
const MAX_FILES = 400;
const MAX_FILE_BYTES = 256 * 1024;
const MAX_DEPTH = 4;

function walk(dir, depth, out) {
  if (depth > MAX_DEPTH || out.length >= MAX_FILES) return;
  let entries = [];
  try { entries = fs.readdirSync(dir, { withFileTypes: true }); } catch { return; }
  entries.sort((a, b) => a.name.localeCompare(b.name));
  for (const e of entries) {
    if (out.length >= MAX_FILES) return;
    if (e.name.startsWith('.')) continue;
    const p = path.join(dir, e.name);
    if (e.isDirectory()) { if (!SKIP_DIRS.has(e.name)) walk(p, depth + 1, out); }
    else if (e.isFile() && EXT.has(path.extname(e.name).toLowerCase())) out.push(p);
  }
}

function parseDate(name, text) {
  const fm = /^---\s*\n([\s\S]*?)\n---/.exec(text);
  if (fm) {
    const m = /^(?:date|created)\s*:\s*["']?(\d{4}-\d{2}-\d{2})/mi.exec(fm[1]);
    if (m) return { date: new Date(m[1] + 'T12:00:00'), dateSource: 'front matter' };
  }
  const f = /(\d{4})-(\d{2})-(\d{2})/.exec(name);
  if (f) {
    const d = new Date(`${f[1]}-${f[2]}-${f[3]}T12:00:00`);
    if (!isNaN(d)) return { date: d, dateSource: 'filename' };
  }
  return { date: null, dateSource: null };
}

export function readNotes(folder, year) {
  const root = path.resolve(expandHome(folder));
  if (!fs.existsSync(root) || !fs.statSync(root).isDirectory()) {
    return { root, problems: [`${folder}: folder not found`], notes: [] };
  }
  const files = [];
  walk(root, 0, files);
  const notes = [];
  const problems = [];
  for (const f of files) {
    const st = fs.statSync(f);
    if (st.size > MAX_FILE_BYTES) { problems.push(`${path.relative(root, f)}: skipped (over 256 KB)`); continue; }
    const text = fs.readFileSync(f, 'utf8').replace(/\r\n/g, '\n');
    const { date, dateSource } = parseDate(path.basename(f), text);
    const words = (text.match(/\S+/g) || []).length;
    const status = !date ? 'undated' : date.getFullYear() === year ? 'in-year' : 'other-year';
    notes.push({ path: f, rel: path.relative(root, f), text, date, dateSource, words, status });
  }
  if (files.length >= MAX_FILES) problems.push(`stopped after ${MAX_FILES} files`);
  return { root, problems, notes };
}
