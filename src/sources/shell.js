// Shell history reader for one explicitly selected history file.
// Supports zsh extended history, bash with HISTTIMEFORMAT timestamps, fish, and
// plain (undated) history. Shell commands are only used for LOCAL stats and are
// never sent to Landmark.
import fs from 'node:fs';
import path from 'node:path';
import { expandHome } from '../util.js';

export function readShell(file, year) {
  const p = path.resolve(expandHome(file));
  if (!fs.existsSync(p)) return { path: p, problems: [`${file}: not found`], entries: [], format: null };
  const text = fs.readFileSync(p, 'latin1'); // zsh "metafied" bytes survive latin1
  const lines = text.split('\n');
  const all = [];
  let format = 'plain';

  if (lines.some((l) => /^: \d{9,11}:\d+;/.test(l))) {
    format = 'zsh-extended';
    let cur = null;
    for (const l of lines) {
      const m = /^: (\d{9,11}):\d+;(.*)$/.exec(l);
      if (m) {
        if (cur) all.push(cur);
        cur = { ts: new Date(Number(m[1]) * 1000), cmd: m[2] };
      } else if (cur && cur.cmd.endsWith('\\')) {
        cur.cmd = cur.cmd.slice(0, -1) + '\n' + l;
      } else if (l.trim()) {
        if (cur) all.push(cur);
        cur = { ts: null, cmd: l };
      }
    }
    if (cur) all.push(cur);
  } else if (lines.some((l) => /^- cmd: /.test(l))) {
    format = 'fish';
    let cur = null;
    for (const l of lines) {
      const c = /^- cmd: (.*)$/.exec(l);
      const w = /^\s+when: (\d+)/.exec(l);
      if (c) { if (cur) all.push(cur); cur = { ts: null, cmd: c[1] }; }
      else if (w && cur) cur.ts = new Date(Number(w[1]) * 1000);
    }
    if (cur) all.push(cur);
  } else if (lines.some((l) => /^#\d{9,11}$/.test(l))) {
    format = 'bash-timestamped';
    let ts = null;
    for (const l of lines) {
      const m = /^#(\d{9,11})$/.exec(l);
      if (m) { ts = new Date(Number(m[1]) * 1000); continue; }
      if (l.trim()) { all.push({ ts, cmd: l }); ts = null; }
    }
  } else {
    for (const l of lines) if (l.trim()) all.push({ ts: null, cmd: l });
  }

  const dated = all.filter((e) => e.ts && !isNaN(e.ts));
  const inYear = dated.filter((e) => e.ts.getFullYear() === year);
  const undated = all.filter((e) => !e.ts || isNaN(e.ts));
  return {
    path: p,
    format,
    problems: [],
    total: all.length,
    inYear,
    undated,
    datedOutsideYear: dated.length - inYear.length,
  };
}

// First "real" program of a command line: skips env assignments and sudo/time etc.
export function programOf(cmd) {
  const tokens = cmd.trim().split(/\s+/);
  let i = 0;
  while (i < tokens.length && (/^[A-Za-z_][A-Za-z0-9_]*=/.test(tokens[i]) || ['sudo', 'time', 'nohup', 'exec', 'command', 'noglob', 'builtin'].includes(tokens[i]))) i++;
  const t = tokens[i] || '';
  return t.replace(/^[('"]+/, '').replace(/[;|&)]+$/, '').split('/').pop();
}

export function subcommandOf(cmd) {
  const prog = programOf(cmd);
  if (!['git', 'npm', 'pnpm', 'yarn', 'bun', 'docker', 'brew', 'cargo', 'go', 'kubectl', 'gh', 'swift', 'xcodebuild', 'uv', 'pip', 'claude'].includes(prog)) return prog;
  const tokens = cmd.trim().split(/\s+/);
  const idx = tokens.findIndex((t) => t.split('/').pop() === prog);
  const sub = tokens.slice(idx + 1).find((t) => !t.startsWith('-'));
  return sub && /^[a-z][\w:-]*$/.test(sub) ? `${prog} ${sub}` : prog;
}
