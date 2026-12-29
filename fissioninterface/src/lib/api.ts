// One place that talks to the controller. The browser simulator replaces the
// transport and runs the same firmware core inside the page.
export type Transport = (method: string, path: string, body: string, token: string) => Promise<{ code: number; body: string }>;
declare global { interface Window { neurogrowTransport?: Transport; neurogrowSim?: any; neurogrowToken?: (t: string) => void } }

const KEY = 'neurogrow_token';
let token = '';
try { token = localStorage.getItem(KEY) || ''; } catch { /* private mode */ }
export const setToken = (t: string) => { token = t; try { t ? localStorage.setItem(KEY, t) : localStorage.removeItem(KEY); } catch { /* private mode */ } };
window.neurogrowToken = setToken;
export const getToken = () => token;

const http: Transport = async (method, path, body, tok) => {
  const ctl = new AbortController();
  const timer = setTimeout(() => ctl.abort(), 20000);
  try {
    const r = await fetch('/api/v1/' + path, { method, body: body || undefined, signal: ctl.signal, headers: { ...(body ? { 'Content-Type': 'application/json' } : {}), ...(tok ? { Authorization: 'Bearer ' + tok } : {}) } });
    return { code: r.status, body: await r.text() };
  } finally { clearTimeout(timer); }
};

export class ApiError extends Error { code: number; constructor(code: number, m: string) { super(m); this.code = code; } }
let onSignedOut = () => {};
export const whenSignedOut = (f: () => void) => { onSignedOut = f; };

export async function call<T = any>(method: 'GET' | 'POST' | 'DELETE', path: string, body?: any): Promise<T> {
  let r;
  try { r = await (window.neurogrowTransport || http)(method, path, body === undefined ? '' : JSON.stringify(body), token); }
  catch { throw new ApiError(0, 'The controller does not answer. Check that you are on the same Wi-Fi.'); }
  let j: any = {};
  try { j = r.body ? JSON.parse(r.body) : {}; } catch { throw new ApiError(r.code, 'The controller sent an answer this page does not understand.'); }
  if (r.code >= 400) {
    if (r.code === 401 && path !== 'login' && path !== 'setup') onSignedOut();
    throw new ApiError(r.code, j.error || 'Something went wrong (' + r.code + ')');
  }
  return j;
}
export const get = <T = any>(p: string) => call<T>('GET', p);
export const post = <T = any>(p: string, b: any = {}) => call<T>('POST', p, b);
export const del = <T = any>(p: string) => call<T>('DELETE', p);
