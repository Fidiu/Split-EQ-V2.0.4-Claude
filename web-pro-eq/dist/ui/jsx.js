export function h(tag, props, ...children) {
    if (typeof tag === 'function')
        return tag({ ...(props ?? {}), children });
    const el = document.createElement(tag);
    for (const [k, v] of Object.entries(props ?? {})) {
        if (v == null || v === false)
            continue;
        if (k.startsWith('on') && typeof v === 'function')
            el.addEventListener(k.slice(2).toLowerCase(), v);
        else if (k === 'class')
            el.className = v;
        else if (k === 'style' && typeof v === 'object')
            Object.assign(el.style, v);
        else if (k === 'value')
            el.value = v;
        else if (k === 'checked')
            el.checked = !!v;
        else if (v === true)
            el.setAttribute(k, '');
        else
            el.setAttribute(k, String(v));
    }
    const add = (c) => { if (Array.isArray(c))
        c.forEach(add);
    else if (c != null && c !== false)
        el.append(c instanceof Node ? c : String(c)); };
    children.forEach(add);
    return el;
}
export const Fragment = (p) => { const f = document.createDocumentFragment(); const add = (c) => { if (Array.isArray(c))
    c.forEach(add);
else if (c != null && c !== false)
    f.append(c instanceof Node ? c : String(c)); }; p.children.forEach(add); return f; };
