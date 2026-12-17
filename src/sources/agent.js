// Coding-agent sessions, from folders or files the user selects:
//   Claude Code  ~/.claude/projects/<project>/<session>.jsonl
//   Codex        ~/.codex/sessions/YYYY/MM/DD/rollout-*.jsonl
//   other        .json message arrays, or .md / .txt transcripts (undated)
// Only the human's own prompts are kept as text. Assistant replies and tool output are
// never read as text: from those lines only timestamps, model names and token counts
// are taken (with regular expressions, without parsing the whole line).
// Results are cached by file size and modification time in ~/.mac-wrapped/cache/.
import fs from 'node:fs';
import path from 'node:path';
import readline from 'node:readline';
import { expandHome, ensureStateDir } from '../util.js';

const MAX_FILES = 3000;
const CACHE_VERSION = 3;

function walk(dir, depth, out) {
  if (depth > 5 || out.length >= MAX_FILES) return;
  let entries = [];
  try { entries = fs.readdirSync(dir, { withFileTypes: true }); } catch { return; }
  for (const e of entries) {
    if (e.name.startsWith('.') || e.name === 'subagents' || e.name === 'node_modules') continue; // subagent transcripts aren't you
    const p = path.join(dir, e.name);
    if (e.isDirectory()) walk(p, depth + 1, out);
    else if (/\.(jsonl|json)$/i.test(e.name)) out.push(p);
  }
}

const NOISE = /^(<|\[Request interrupted|Caveat:|# AGENTS\.md|<environment_context|<user_instructions|This session is being continued)/;
const clean = (t) => t.replace(/\r/g, '').trim();
function isNoise(t) { return !t || NOISE.test(t) || t.length < 3; }

function textOf(content) {
  if (typeof content === 'string') return content;
  if (Array.isArray(content)) {
    return content.filter((c) => c && (c.type === 'text' || c.type === 'input_text') && typeof c.text === 'string').map((c) => c.text).join('\n');
  }
  return '';
}

const num = (line, key) => { const m = new RegExp(`"${key}":(\\d+)`).exec(line); return m ? Number(m[1]) : 0; };
const str = (line, key) => { const m = new RegExp(`"${key}":"([^"]{1,200})"`).exec(line); return m ? m[1] : null; };

async function readJsonl(file) {
  const res = { tool: null, project: null, prompts: [], events: [], tokens: 0, models: {} };
  const seenMsg = new Set();
  const rl = readline.createInterface({ input: fs.createReadStream(file, { encoding: 'utf8' }), crlfDelay: Infinity });
  for await (const line of rl) {
    if (line.length < 20) continue;
    // ---- Claude Code ----
    if (line.includes('"type":"user"') && line.includes('"sessionId"')) {
      res.tool = 'claude';
      if (line.includes('"isSidechain":true') || line.includes('"isMeta":true') || line.includes('"tool_result"')) continue;
      let o; try { o = JSON.parse(line); } catch { continue; }
      if (o.userType && o.userType !== 'external') continue;
      if (!res.project && o.cwd) res.project = path.basename(o.cwd);
      const text = clean(textOf(o.message?.content));
      if (isNoise(text)) continue;
      res.prompts.push({ t: o.timestamp, text });
      continue;
    }
    if (line.includes('"type":"assistant"') && line.includes('"usage"')) {
      res.tool = res.tool || 'claude';
      const id = str(line, 'id');
      const ts = str(line, 'timestamp');
      if (ts) res.events.push(ts);
      if (id && seenMsg.has(id)) continue;
      if (id) seenMsg.add(id);
      res.tokens += num(line, 'output_tokens');
      const model = str(line, 'model');
      if (model && !model.startsWith('<')) res.models[model] = (res.models[model] || 0) + 1;
      continue;
    }
    // ---- Codex ----
    if (line.startsWith('{"type":"session_meta"') || (line.includes('"type":"session_meta"') && line.length < 200000)) {
      res.tool = 'codex';
      const cwd = str(line, 'cwd');
      if (cwd) res.project = path.basename(cwd);
      continue;
    }
    if (line.includes('"type":"response_item"') && line.includes('"role":"user"') && line.includes('"type":"message"')) {
      res.tool = 'codex';
      let o; try { o = JSON.parse(line); } catch { continue; }
      const text = clean(textOf(o.payload?.content));
      if (isNoise(text)) continue;
      res.prompts.push({ t: o.timestamp, text });
      continue;
    }
    if (line.includes('"type":"token_usage_record"')) {
      res.tool = 'codex';
      const m = /"turn_token_usage":\{[^}]*"output_tokens":(\d+)/.exec(line);
      if (m) res.tokens += Number(m[1]);
      const model = /"model":"([^"]+)"[^{}]*$/.exec(line)?.[1] || str(line, 'model');
      if (model) res.models[model] = (res.models[model] || 0) + 1;
      const ts = str(line, 'timestamp');
      if (ts) res.events.push(ts);
    }
  }
  return res;
}

function readJson(file) {
  let j; try { j = JSON.parse(fs.readFileSync(file, 'utf8')); } catch { return null; }
  const msgs = Array.isArray(j) ? j : j.messages || j.chat_messages || [];
  const prompts = [];
  for (const m of msgs) {
    const role = m.role || m.sender || m.type;
    if (role !== 'user' && role !== 'human') continue;
    const text = clean(textOf(m.content ?? m.text));
    if (!isNoise(text)) prompts.push({ t: m.timestamp || m.created_at || null, text });
  }
  return { tool: 'other', project: path.basename(file).replace(/\.json$/i, ''), prompts, events: [], tokens: 0, models: {} };
}

function loadCache() {
  try {
    const c = JSON.parse(fs.readFileSync(path.join(ensureStateDir(), 'cache', 'agents.json'), 'utf8'));
    return c.v === CACHE_VERSION ? c : { v: CACHE_VERSION, files: {} };
  } catch { return { v: CACHE_VERSION, files: {} }; }
}
function saveCache(c) {
  const dir = path.join(ensureStateDir(), 'cache');
  fs.mkdirSync(dir, { recursive: true, mode: 0o700 });
  fs.writeFileSync(path.join(dir, 'agents.json'), JSON.stringify(c), { mode: 0o600 });
}

/**
 * Reads every session under the selected paths. onProgress(done, total).
 * Returns { sessions:[{file, tool, project, prompts:[{date,text}], events:[Date], tokens, models}], problems }
 */
export async function readAgents(targets, year, onProgress = () => {}) {
  const problems = [];
  const files = [];
  for (const t of targets) {
    const p = path.resolve(expandHome(t));
    if (!fs.existsSync(p)) { problems.push(`${t}: not found`); continue; }
    if (fs.statSync(p).isDirectory()) walk(p, 0, files);
    else files.push(p);
  }
  const cache = loadCache();
  const sessions = [];
  let done = 0;
  for (const f of files) {
    let st; try { st = fs.statSync(f); } catch { continue; }
    // Skip sessions that ended before the year started: they can't hold anything from it.
    if (st.mtime.getFullYear() < year) { done++; continue; }
    const key = `${st.size}:${st.mtimeMs}`;
    let r = cache.files[f]?.key === key ? cache.files[f].r : null;
    if (!r) {
      r = /\.jsonl$/i.test(f) ? await readJsonl(f) : readJson(f);
      if (r) cache.files[f] = { key, r };
    }
    done++;
    if (done % 10 === 0) onProgress(done, files.length);
    if (!r || !r.tool) continue;
    const toDate = (t) => { const d = t ? new Date(t) : null; return d && !isNaN(d) ? d : null; };
    sessions.push({
      file: f, tool: r.tool, project: r.project || path.basename(path.dirname(f)),
      prompts: r.prompts.map((p) => ({ date: toDate(p.t), text: p.text })),
      events: r.events.map(toDate).filter(Boolean),
      tokens: r.tokens, models: r.models,
    });
  }
  onProgress(files.length, files.length);
  saveCache(cache);
  if (!files.length) problems.push('no session files (.jsonl / .json) found');
  return { sessions, problems, files: files.length };
}
