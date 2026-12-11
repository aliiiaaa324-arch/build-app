// Small DOM UI helpers: a contextual USE prompt / button and a menu panel (touch, mouse and keyboard).
const $ = (id) => document.getElementById(id);

export const ui = {
  prompt: null, // { text, action }
  setPrompt(text, action) {
    const el = $('use');
    if (!text) { if (this.prompt) { el.style.display = 'none'; this.prompt = null; } return; }
    if (!this.prompt || this.prompt.text !== text) { el.querySelector('span').textContent = text; el.style.display = 'flex'; }
    this.prompt = { text, action };
  },
  use() { if (this.menuOpen) return; this.prompt?.action?.(); },
  menuOpen: false,
  /** items: [{ label, sub, right, disabled, onClick(close) , keep }] */
  openMenu(title, subtitle, items, onClose) {
    const m = $('menu');
    m.innerHTML = '';
    const h = document.createElement('div'); h.className = 'mh'; h.innerHTML = `<b></b><small></small><i class="x">✕</i>`;
    h.querySelector('b').textContent = title; h.querySelector('small').textContent = subtitle || '';
    m.appendChild(h);
    const list = document.createElement('div'); list.className = 'ml'; m.appendChild(list);
    const close = () => { m.style.display = 'none'; this.menuOpen = false; onClose && onClose(); };
    h.querySelector('.x').onclick = close;
    for (const it of items) {
      const r = document.createElement('div'); r.className = 'mi' + (it.disabled ? ' off' : '') + (it.head ? ' head' : '');
      r.innerHTML = '<div><b></b><small></small></div><span></span>';
      r.querySelector('b').textContent = it.label; r.querySelector('small').textContent = it.sub || ''; r.querySelector('span').textContent = it.right || '';
      if (!it.disabled && it.onClick) r.onclick = (e) => { e.stopPropagation(); it.onClick(close); };
      list.appendChild(r);
    }
    m.style.display = 'flex'; this.menuOpen = true;
    this.closeMenu = close;
  },
  /** tabbed settings panel. tabs: [{ name, items: [{ head } | { label, sub, type: 'choice'|'toggle'|'slider'|'action', options, get, set, min, max, step, fmt, onClick }] }] */
  openPanel(title, subtitle, tabs, tabIndex = 0, onClose) {
    const m = $('menu'); m.innerHTML = '';
    const logo = document.createElement('div'); logo.className = 'logo'; m.appendChild(logo);
    const h = document.createElement('div'); h.className = 'mh'; h.innerHTML = `<b></b><small></small><i class="x">✕</i>`;
    h.querySelector('b').textContent = title; h.querySelector('small').textContent = subtitle || ''; m.appendChild(h);
    const bar = document.createElement('div'); bar.className = 'tabs'; m.appendChild(bar);
    const list = document.createElement('div'); list.className = 'ml'; m.appendChild(list);
    const close = () => { m.style.display = 'none'; this.menuOpen = false; onClose && onClose(); };
    h.querySelector('.x').onclick = close;
    let cur = tabIndex;
    const render = () => {
      bar.innerHTML = ''; list.innerHTML = '';
      tabs.forEach((t, i) => { const b = document.createElement('div'); b.className = 'tab' + (i === cur ? ' sel' : ''); b.textContent = t.name; b.onclick = (e) => { e.stopPropagation(); cur = i; this.panelTab = i; render(); }; bar.appendChild(b); });
      for (const it of tabs[cur].items) {
        const r = document.createElement('div'); r.className = 'mi' + (it.head ? ' head' : '');
        r.innerHTML = '<div><b></b><small></small></div>';
        r.querySelector('b').textContent = it.head || it.label; r.querySelector('small').textContent = it.sub || '';
        if (!it.head) {
          const right = document.createElement('div'); right.style.cssText = 'display:flex;gap:4px;flex-wrap:wrap;justify-content:flex-end;margin-left:10px';
          if (it.type === 'choice') for (const [v, lab] of it.options) {
            const b = document.createElement('div'); b.className = 'tab' + (it.get() === v ? ' sel' : ''); b.textContent = lab;
            b.onclick = (e) => { e.stopPropagation(); it.set(v); render(); }; right.appendChild(b);
          } else if (it.type === 'toggle') {
            const b = document.createElement('div'); b.className = 'tab' + (it.get() ? ' sel' : ''); b.textContent = it.get() ? 'ON' : 'OFF';
            b.onclick = (e) => { e.stopPropagation(); it.set(!it.get()); render(); }; right.appendChild(b);
          } else if (it.type === 'slider') {
            const val = document.createElement('span'); val.style.cssText = 'min-width:44px;text-align:right;font-weight:800;color:#ff8ad8';
            const inp = document.createElement('input'); inp.type = 'range'; inp.min = it.min; inp.max = it.max; inp.step = it.step || 0.01; inp.value = it.get();
            const show = () => { val.textContent = it.fmt ? it.fmt(+inp.value) : (+inp.value).toFixed(2); };
            inp.oninput = (e) => { e.stopPropagation(); it.set(+inp.value); show(); };
            inp.addEventListener('touchstart', e => e.stopPropagation(), { passive: true });
            show(); right.appendChild(inp); right.appendChild(val);
          } else if (it.type === 'action') { r.style.cursor = 'pointer'; r.onclick = (e) => { e.stopPropagation(); it.onClick(close, render); }; if (it.right) { const sp = document.createElement('span'); sp.textContent = it.right; right.appendChild(sp); } }
          r.appendChild(right);
        }
        list.appendChild(r);
      }
    };
    render();
    m.style.display = 'flex'; this.menuOpen = true; this.closeMenu = close;
  },
  big(text, ms = 900, color = '#fff') {
    const el = $('big'); el.textContent = text; el.style.color = color; el.style.opacity = 1; el.style.transform = 'translate(-50%,-50%) scale(1)';
    clearTimeout(this._bh); this._bh = setTimeout(() => { el.style.opacity = 0; el.style.transform = 'translate(-50%,-50%) scale(1.3)'; }, ms);
  },
  progress(label, secs, done) {
    const el = $('prog'); el.style.display = 'block'; el.querySelector('span').textContent = label;
    const bar = el.querySelector('i'); const t0 = performance.now();
    const tick = () => { const k = Math.min(1, (performance.now() - t0) / (secs * 1000)); bar.style.width = (k * 100) + '%'; if (k < 1) requestAnimationFrame(tick); else { el.style.display = 'none'; done(); } };
    tick();
  },
};
