// Landmark API adapter (Landbase). Contract per https://landmark.landbase.com/docs/
//   POST {base}/extractions   Authorization: Bearer <key>
//   body: { model, state, fields }   → { id, model, model_release, answers, usage, extensions }
//   Evidence offsets are Unicode code points, [start, end) into `state`.
// One request = one document/state. There is no batch endpoint, so each chunk is
// its own request; several fields are asked in the same request.
import https from 'node:https';

export const BASE_URL = 'https://api.landbase.com/inference';
export const MODEL = process.env.LANDMARK_MODEL || 'landmark-1';
const TIMEOUT_MS = 330_000; // docs: allow more than 5 minutes

// The extraction questions. Kept small and literal: Landmark returns spans of
// text that answer each one; it does not summarise or infer.
export const FIELDS = {
  projects: {
    label: 'Projects you named',
    type: 'list', items: 'text',
    instructions: 'Names of software projects, apps, products or repositories the writer is working on or mentions by name.',
  },
  shipped: {
    label: 'Things you said you built',
    type: 'list', items: 'text',
    instructions: 'Things the writer says they built, shipped, launched, added, fixed or finished. Copy the phrase that describes what was built.',
  },
  goals: {
    label: 'Goals & ideas you wrote down',
    type: 'list', items: 'text',
    instructions: 'Goals, plans, ideas or intentions the writer states for the future, such as phrases after "I want to", "plan to", "next", "idea:" or "todo".',
  },
  tools: {
    label: 'Tools you mentioned',
    type: 'list', items: 'text',
    instructions: 'Programming languages, frameworks, libraries, services or developer tools the writer mentions using.',
  },
  preferences: {
    label: 'Preferences you stated',
    type: 'list', items: 'text',
    instructions: 'Preferences the writer states about how they like to work, or things they say they like, love, prefer, hate or avoid.',
  },
};

export function fieldSpec() {
  const out = {};
  for (const [k, f] of Object.entries(FIELDS)) out[k] = { type: f.type, items: f.items, instructions: f.instructions };
  return out;
}

export class LandmarkError extends Error {
  constructor(message, { status, code, retryable = false, requestId } = {}) {
    super(message);
    this.status = status; this.code = code; this.retryable = retryable; this.requestId = requestId;
  }
}

function post(url, key, body) {
  return new Promise((resolve, reject) => {
    const data = Buffer.from(JSON.stringify(body));
    const req = https.request(url, {
      method: 'POST',
      headers: {
        Authorization: `Bearer ${key}`,
        'Content-Type': 'application/json',
        'Content-Length': data.length,
        'User-Agent': 'wrapped/1.0',
      },
      timeout: TIMEOUT_MS,
    }, (res) => {
      const bufs = [];
      res.on('error', () => reject(new LandmarkError('Landmark response interrupted. The request may have been charged.')));
      res.on('data', (b) => bufs.push(b));
      res.on('end', () => resolve({ status: res.statusCode, headers: res.headers, text: Buffer.concat(bufs).toString('utf8') }));
    });
    req.on('timeout', () => req.destroy(new LandmarkError('Landmark request timed out (it may still have run and been charged).', { code: 'timeout' })));
    req.on('error', reject);
    req.end(data);
  });
}

function errorCode(json) {
  if (!json) return null;
  if (typeof json.detail === 'string') return json.detail;
  if (json.detail && typeof json.detail === 'object' && !Array.isArray(json.detail)) return json.detail.code;
  if (Array.isArray(json.detail)) return 'validation_error';
  return json.error || null;
}

const HINTS = {
  401: 'The API key was rejected. Run wrapped --login or check LANDMARK_API_KEY.',
  402: 'Your Landbase balance is too low (models_credits_required).',
  403: 'The key lacks permission (needs the "Run extractions" / models.execute scope).',
  413: 'Request body too large.',
};

/** One extraction call. Retries only cases the docs mark as safe (429, 503 "did not run"). */
const BEFORE_EXECUTION = new Set([
  'billing_unavailable', 'models_billing_unavailable', 'membership_check_unavailable',
  'account_policy_unavailable', 'admission_unavailable', 'no_eligible_deployment',
  'routing_state_unavailable', 'backend_not_configured', 'extraction pipeline unavailable',
  'models proxy not configured', 'models delegation unavailable', 'usage_storage_unavailable',
  'dispatch_intent_unavailable',
]);

export async function extract(state, { key, fields = fieldSpec(), model = MODEL, attempts = 3 } = {}) {
  if (!key) throw new LandmarkError('No API key. Set LANDMARK_API_KEY (see README).', { code: 'no_key' });
  let delay = 1000;
  for (let i = 1; ; i++) {
    const res = await post(`${BASE_URL}/extractions`, key, { model, state, fields });
    let json = null;
    try { json = JSON.parse(res.text); } catch {}
    if (res.status === 200) {
      if (!json?.id || !json.answers || !Object.keys(fields).every(name => typeof json.answers[name]?.status === 'string')) {
        throw new LandmarkError('Incomplete Landmark response. The request may have been charged.');
      }
      return json;
    }
    const detail = errorCode(json);
    const code = typeof detail === 'string' && /^[a-z_ ]{1,70}$/.test(detail) ? detail : null;
    const reqId = res.headers['x-request-id'];
    const retryAfter = Number(res.headers['retry-after']);
    const safeRetry = (res.status === 429 && retryAfter !== 0) ||
      (res.status === 503 && BEFORE_EXECUTION.has(code));
    if (safeRetry && i < attempts) {
      await new Promise((r) => setTimeout(r, Math.max(delay, (retryAfter || 0) * 1000) + Math.random() * 250));
      delay *= 2;
      continue;
    }
    throw new LandmarkError(
      `Landmark HTTP ${res.status}${code ? ` (${code})` : ''}. ${HINTS[res.status] || ''}`.trim(),
      { status: res.status, code, requestId: reqId },
    );
  }
}

// The API indexes list values, spans and scores together. Never borrow a
// different occurrence's evidence when a slot is null.
export function normalize(resp) {
  const out = {};
  for (const name of Object.keys(FIELDS)) {
    const a = resp.answers?.[name];
    const items = [];
    if (a?.status === 'bound' && Array.isArray(a.value)) {
      a.value.forEach((value, i) => {
        const span = a.spans?.[i];
        if (typeof value !== 'string' || !value || !Array.isArray(span) || span.length !== 2 ||
            !span.every(Number.isSafeInteger) || span[0] < 0 || span[1] <= span[0]) return;
        const score = a.confidences?.[i];
        items.push({ value, span, confidence: Number.isFinite(score) ? score : null });
      });
    }
    out[name] = { status: a?.status ?? 'absent', items };
  }
  return out;
}
