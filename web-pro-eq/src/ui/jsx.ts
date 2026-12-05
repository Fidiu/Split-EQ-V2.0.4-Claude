// Minimal JSX factory (no React: the build must work offline). h() returns real DOM nodes.
type Child = Node | string | number | null | undefined | false | Child[];
export function h(tag: string | ((p: any) => Node), props: Record<string, any> | null, ...children: Child[]): Node {
  if (typeof tag === 'function') return tag({ ...(props ?? {}), children });
  const el = document.createElement(tag);
  for (const [k, v] of Object.entries(props ?? {})) {
    if (v == null || v === false) continue;
    if (k.startsWith('on') && typeof v === 'function') el.addEventListener(k.slice(2).toLowerCase(), v);
    else if (k === 'class') el.className = v; else if (k === 'style' && typeof v === 'object') Object.assign(el.style, v);
    else if (k === 'value') (el as any).value = v; else if (k === 'checked') (el as any).checked = !!v; else if (v === true) el.setAttribute(k, ''); else el.setAttribute(k, String(v));
  }
  const add = (c: Child) => { if (Array.isArray(c)) c.forEach(add); else if (c != null && c !== false) el.append(c instanceof Node ? c : String(c)); };
  children.forEach(add); return el;
}
export const Fragment = (p: { children: Child[] }): Node => { const f = document.createDocumentFragment(); const add = (c: Child) => { if (Array.isArray(c)) c.forEach(add); else if (c != null && c !== false) f.append(c instanceof Node ? c : String(c)); }; p.children.forEach(add); return f; };
declare global { namespace JSX { type Element = Node; interface IntrinsicElements { [tag: string]: any } } }
