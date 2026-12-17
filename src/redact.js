// Best-effort secret filter applied before anything is shown as "will be sent".
// Any line that looks like it holds a credential is replaced, whole, with a
// placeholder so line numbers stay aligned with the original file.
// This is a heuristic: it reduces risk, it does not guarantee nothing sensitive is sent.

const RULES = [
  ['private key', /-----BEGIN [A-Z ]*PRIVATE KEY-----/],
  ['OpenAI/Anthropic-style key', /\bsk-(?:ant-|proj-)?[A-Za-z0-9_-]{20,}/],
  ['GitHub token', /\b(?:gh[pousr]_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,})/],
  ['AWS access key', /\b(?:AKIA|ASIA)[0-9A-Z]{16}\b/],
  ['Slack token', /\bxox[abprs]-[A-Za-z0-9-]{10,}/],
  ['Google API key', /\bAIza[0-9A-Za-z_-]{30,}/],
  ['Stripe key', /\b[rs]k_(?:live|test)_[A-Za-z0-9]{16,}/],
  ['JWT', /\beyJ[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]{8,}/],
  ['bearer token', /\bBearer\s+[A-Za-z0-9._~+\/-]{16,}/i],
  ['credentials in URL', /[a-z][a-z0-9+.-]*:\/\/[^\s:@\/]+:[^\s@\/]+@/i],
  ['secret assignment', /\b[A-Za-z0-9_]*(?:password|passwd|pwd|secret|token|api[_-]?key|apikey|access[_-]?key|private[_-]?key|client[_-]?secret)[A-Za-z0-9_]*\s*[:=]\s*["']?[^\s"']{6,}/i],
  ['high-entropy string', /(?<![A-Za-z0-9+\/_-])(?=[A-Za-z0-9+\/_-]{36,})(?=[^\s]*[0-9])(?=[^\s]*[a-z])(?=[^\s]*[A-Z])[A-Za-z0-9+\/_-]{36,}={0,2}/],
];

export function redactText(text, docLabel) {
  const lines = text.split('\n');
  const removed = [];
  let inKey = false;
  for (let i = 0; i < lines.length; i++) {
    const l = lines[i];
    if (inKey) {
      if (/-----END [A-Z ]*PRIVATE KEY-----/.test(l)) inKey = false;
      lines[i] = '[line removed: private key]';
      continue;
    }
    for (const [kind, re] of RULES) {
      if (re.test(l)) {
        if (kind === 'private key') inKey = !/-----END [A-Z ]*PRIVATE KEY-----/.test(l);
        lines[i] = `[line removed: possible ${kind}]`;
        removed.push({ doc: docLabel, line: i + 1, kind });
        break;
      }
    }
  }
  return { text: lines.join('\n'), removed };
}
