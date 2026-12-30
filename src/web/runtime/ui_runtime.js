/* Intro Engine web runtime: runtime UI panels and widgets (Canvas 2D overlay). */
(function () {
  'use strict';
  const IE = window.IEWeb, { V, clamp, DEG, num } = IE;
  const LOGICAL = [[100, 100], [240, 120], [160, 44], [28, 28], [200, 28], [240, 44], [960, 540]];
  const T = { Image: 0, Text: 1, Button: 2, Checkbox: 3, Slider: 4, InputField: 5, Panel: 6 };
  const rgba = (c, opacity = 1) => `rgba(${Math.round(c[0])},${Math.round(c[1])},${Math.round(c[2])},${clamp((c[3] ?? 255) / 255 * opacity, 0, 1)})`;
  const pointInQuad = (q, x, y) => { let pos = false, neg = false; for (let i = 0; i < 4; ++i) { const a = q[i], b = q[(i + 1) % 4], cr = (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]); if (cr > 0.001) pos = true; if (cr < -0.001) neg = true; } return !(pos && neg); };
  const quadRect = (q) => { const xs = q.map((p) => p[0]), ys = q.map((p) => p[1]); return { x: Math.min(...xs), y: Math.min(...ys), w: Math.max(...xs) - Math.min(...xs), h: Math.max(...ys) - Math.min(...ys) }; };
  const center = (q) => [(q[0][0] + q[2][0]) * 0.5, (q[0][1] + q[2][1]) * 0.5];

  function project(camera, viewport, world) {
    const rel = V.sub(world, camera.eye), x = V.dot(rel, camera.right), y = V.dot(rel, camera.up), z = V.dot(rel, camera.forward);
    if (!(z > camera.nearPlane) || z > camera.farPlane) return null;
    const halfH = viewport[1] * 0.5;
    let sx, sy;
    if (camera.perspective) { const focal = halfH / Math.max(1e-5, camera.tanHalfFov); sx = viewport[0] * 0.5 + x / z * focal; sy = viewport[1] * 0.5 - y / z * focal; }
    else { const s = halfH / Math.max(0.05, camera.orthoSize); sx = viewport[0] * 0.5 + x * s; sy = viewport[1] * 0.5 - y * s; }
    return Number.isFinite(sx) && Number.isFinite(sy) ? { x: sx, y: sy, depth: z } : null;
  }

  class UIRuntime {
    constructor(model, assets, canvas) {
      this.model = model; this.assets = assets; this.canvas = canvas; this.ctx = canvas.getContext('2d');
      this.states = new Map(); this.geometries = new Map(); this.panels = []; this.widgets = [];
      this.hoverId = -1; this.pressedId = -1; this.focusedId = -1; this.draggingId = -1; this.clicked = new Set();
      this.time = 0; this.mouse = [0, 0]; this.caretBlink = 0;
    }
    state(id) { if (!this.states.has(id)) this.states.set(id, { caret: 0, anchor: 0, dragging: false, mouseSelecting: false }); return this.states.get(id); }
    reset() { this.states.clear(); this.focusedId = -1; this.pressedId = -1; this.draggingId = -1; this.clicked.clear(); }
    nearestPanel(o) { let cur = o, guard = 0; while (cur && guard++ < 4096) { if (cur.ui && cur.ui.type === T.Panel) return cur; cur = cur.parent != null ? this.model.objectById(cur.parent) : null; } return null; }
    panelGeometry(panel, viewport, camera) {
      const ui = panel.ui, t = panel.transform;
      if (!ui || ui.type !== T.Panel || !ui.visible || !this.model.isVisible(panel)) return null;
      const corners = new Array(4);
      if (ui.hud) {
        const fit = Math.min(viewport[0] / Math.max(1, ui.hudDesignSize[0]), viewport[1] / Math.max(1, ui.hudDesignSize[1]));
        const sx = Math.max(0.001, Math.abs(t.scale[0])), sy = Math.max(0.001, Math.abs(t.scale[1]));
        const w = ui.panelSize[0] * fit * sx, h = ui.panelSize[1] * fit * sy, ox = t.position[0] * fit, oy = t.position[1] * fit;
        let left = 0, top = 0;
        const anchor = clamp(Math.round(ui.hudAnchor || 0), 0, 6);
        if (anchor === 0) { left = ox; top = -oy; } else if (anchor === 1) { left = viewport[0] / 2 + ox - w / 2; top = -oy; }
        else if (anchor === 2) { left = viewport[0] + ox - w; top = -oy; } else if (anchor === 3) { left = ox; top = viewport[1] - oy - h; }
        else if (anchor === 4) { left = viewport[0] / 2 + ox - w / 2; top = viewport[1] - oy - h; } else if (anchor === 5) { left = viewport[0] + ox - w; top = viewport[1] - oy - h; }
        else { left = viewport[0] / 2 + ox - w / 2; top = viewport[1] / 2 - oy - h / 2; }
        const a = (t.rotation[2] || 0) * DEG, cs = Math.cos(a), sn = Math.sin(a), hw = ui.panelSize[0] * 0.5 * sx, hh = ui.panelSize[1] * 0.5 * sy, cx = left + w / 2, cy = top + h / 2;
        [[-hw, hh], [hw, hh], [hw, -hh], [-hw, -hh]].forEach((p, i) => { const rx = p[0] * cs - p[1] * sn, ry = p[0] * sn + p[1] * cs; corners[i] = [cx + rx * fit, cy - ry * fit]; });
        return { panel, ui, hud: true, layer: ui.layer || 0, fit, corners, depth: -1e30, valid: w > 0.01 && h > 0.01 };
      }
      const w = ui.panelSize[0] * 0.01 * Math.max(0.0001, Math.abs(t.scale[0])), h = ui.panelSize[1] * 0.01 * Math.max(0.0001, Math.abs(t.scale[2]));
      const world = this.model.worldMatrix(panel), local = [[-w / 2, 0, h / 2], [w / 2, 0, h / 2], [w / 2, 0, -h / 2], [-w / 2, 0, -h / 2]];
      let depth = 0;
      for (let i = 0; i < 4; ++i) { const p = local[i], wp = [world[0] * p[0] + world[4] * p[1] + world[8] * p[2] + world[12], world[1] * p[0] + world[5] * p[1] + world[9] * p[2] + world[13], world[2] * p[0] + world[6] * p[1] + world[10] * p[2] + world[14]], pr = project(camera, viewport, wp); if (!pr) return null; corners[i] = [pr.x, pr.y]; depth += pr.depth; }
      return { panel, ui, hud: false, layer: 0, fit: 1, corners, depth: depth / 4, valid: true };
    }
    widgetGeometry(obj, panel, pg, viewport, camera) {
      const ui = obj.ui;
      if (!ui || ui.type === T.Panel || !ui.visible || !this.model.isVisible(obj) || !pg || !pg.valid) return null;
      let logical = ui.type === T.Text || ui.type === T.InputField ? [Math.max(1, ui.textRectBottomRight[0] - ui.textRectTopLeft[0]), Math.max(1, ui.textRectTopLeft[1] - ui.textRectBottomRight[1])] : LOGICAL[ui.type];
      let offset = [obj.transform.position[0], obj.transform.position[1]], parent = obj.parent, guard = 0;
      while (parent != null && parent !== panel.id && guard++ <= this.model.objects.length) { const node = this.model.objectById(parent); if (!node) break; offset[0] += node.transform.position[0]; offset[1] += node.transform.position[1]; parent = node.parent; }
      const sx = Math.max(0.0001, Math.abs(obj.transform.scale[0])), sy = Math.max(0.0001, Math.abs(obj.transform.scale[1]));
      let left = -logical[0] / 2, right = logical[0] / 2, top = logical[1] / 2, bottom = -logical[1] / 2;
      if (ui.type === T.Text || ui.type === T.InputField) { left = ui.textRectTopLeft[0]; right = ui.textRectBottomRight[0]; top = ui.textRectTopLeft[1]; bottom = ui.textRectBottomRight[1]; }
      const a = (obj.transform.rotation[2] || 0) * DEG, cs = Math.cos(a), sn = Math.sin(a);
      const mapLocal = (lx, ly) => { const x = lx * sx, y = ly * sy; return [offset[0] + x * cs - y * sn, offset[1] + x * sn + y * cs]; };
      const design = [mapLocal(left, top), mapLocal(right, top), mapLocal(right, bottom), mapLocal(left, bottom)], corners = new Array(4);
      if (pg.hud) {
        const c = center(pg.corners), pxs = Math.max(0.001, Math.abs(panel.transform.scale[0])), pys = Math.max(0.001, Math.abs(panel.transform.scale[1])), pa = (panel.transform.rotation[2] || 0) * DEG, pc = Math.cos(pa), ps = Math.sin(pa);
        for (let i = 0; i < 4; ++i) { const x = design[i][0] * pxs, y = design[i][1] * pys, rx = x * pc - y * ps, ry = x * ps + y * pc; corners[i] = [c[0] + rx * pg.fit, c[1] - ry * pg.fit]; }
        return { obj, ui, panel, hud: true, corners, fit: pg.fit, depth: -1e30, valid: (right - left) * sx * pg.fit * pxs > 0.01 && (top - bottom) * sy * pg.fit * pys > 0.01 };
      }
      const world = this.model.worldMatrix(panel); let depth = 0;
      for (let i = 0; i < 4; ++i) { const x = design[i][0] * 0.01, z = design[i][1] * 0.01, wp = [world[0] * x + world[8] * z + world[12], world[1] * x + world[9] * z + world[13], world[2] * x + world[10] * z + world[14]], pr = project(camera, viewport, wp); if (!pr) return null; corners[i] = [pr.x, pr.y]; depth += pr.depth; }
      return { obj, ui, panel, hud: false, corners, fit: 1, depth: depth / 4, valid: true };
    }
    layout(viewport, camera) {
      this.panels = []; this.widgets = []; this.geometries.clear();
      for (const panel of this.model.objects) { const pg = this.panelGeometry(panel, viewport, camera); if (pg && pg.valid) { this.panels.push(pg); this.geometries.set(panel.id, { corners: pg.corners, hud: pg.hud, isPanel: true, layer: pg.layer, depth: pg.depth }); } }
      const panelMap = new Map(this.panels.map((p) => [p.panel.id, p]));
      for (const obj of this.model.objects) { if (!obj.ui || obj.ui.type === T.Panel) continue; const panel = this.nearestPanel(obj), pg = panel ? panelMap.get(panel.id) : null; if (!pg) continue; const wg = this.widgetGeometry(obj, panel, pg, viewport, camera); if (wg && wg.valid) { this.widgets.push(wg); this.geometries.set(obj.id, { corners: wg.corners, hud: wg.hud, isPanel: false, layer: pg.layer, depth: wg.depth }); } }
    }
    hitTest(x, y) {
      const huds = this.widgets.filter((w) => w.hud).sort((a, b) => a.panel.ui.layer - b.panel.ui.layer || b.obj.id - a.obj.id);
      for (const w of huds) if (w.ui.type >= T.Button && w.ui.type <= T.InputField && pointInQuad(w.corners, x, y)) return w.obj.id;
      for (const p of this.panels.filter((p) => p.hud).sort((a, b) => a.layer - b.layer)) if (pointInQuad(p.corners, x, y)) return p.panel.id;
      const worlds = [...this.widgets.filter((w) => !w.hud)].sort((a, b) => a.depth - b.depth);
      for (const w of worlds) if (w.ui.type >= T.Button && w.ui.type <= T.InputField && pointInQuad(w.corners, x, y)) return w.obj.id;
      for (const p of this.panels.filter((p) => !p.hud).sort((a, b) => a.depth - b.depth)) if (pointInQuad(p.corners, x, y)) return p.panel.id;
      return -1;
    }
    setSlider(w, x) {
      const r = quadRect(w.corners), pad = Math.max(0, w.ui.padding * w.fit) + 8, left = r.x + pad, right = r.x + r.w - pad, t = clamp((x - left) / Math.max(1, right - left), 0, 1);
      let value = w.ui.minValue + (w.ui.maxValue - w.ui.minValue) * t;
      if (w.ui.step > 0) value = Math.round((value - w.ui.minValue) / w.ui.step) * w.ui.step + w.ui.minValue;
      w.ui.value = clamp(value, Math.min(w.ui.minValue, w.ui.maxValue), Math.max(w.ui.minValue, w.ui.maxValue));
      this.model.assetRevision++;
    }
    update(viewport, camera, input, dt) {
      this.time += dt; this.clicked.clear(); this.mouse = [input.mouseX, input.mouseY];
      this.layout(viewport, camera);
      const hover = this.hitTest(input.mouseX, input.mouseY), hoverWidget = this.widgets.find((w) => w.obj.id === hover);
      this.hoverId = hoverWidget ? hover : -1;
      if (input.mousePressed) {
        this.pressedId = this.hoverId; this.draggingId = -1;
        if (this.hoverId >= 0) { const w = this.widgets.find((q) => q.obj.id === this.hoverId); this.focusedId = w.ui.type === T.InputField ? w.obj.id : -1; this.state(w.obj.id).caret = String(w.ui.inputText || '').length; this.caretBlink = this.time; }
      }
      if (this.pressedId >= 0 && input.mouseDown) {
        const w = this.widgets.find((q) => q.obj.id === this.pressedId);
        if (w && w.ui.type === T.Slider) { this.draggingId = w.obj.id; this.setSlider(w, input.mouseX); }
      }
      if (input.mouseReleased) {
        if (this.pressedId >= 0 && this.pressedId === this.hoverId) {
          const w = this.widgets.find((q) => q.obj.id === this.pressedId);
          if (w) { this.clicked.add(w.obj.id); if (w.ui.type === T.Checkbox) { w.ui.checked = !w.ui.checked; this.model.assetRevision++; } }
        }
        this.pressedId = -1; this.draggingId = -1;
      }
      if (this.focusedId >= 0) {
        const w = this.widgets.find((q) => q.obj.id === this.focusedId);
        if (!w || !w.ui.visible) { this.focusedId = -1; }
        else {
          const st = this.state(w.obj.id); let text = String(w.ui.inputText || ''), caret = clamp(st.caret, 0, text.length);
          for (const ch of input.chars || []) { if (text.length < (w.ui.maxLength || 128)) { text = text.slice(0, caret) + ch + text.slice(caret); caret += ch.length; } }
          for (const key of input.keys || []) {
            if (key === 259) { if (caret > 0) { text = text.slice(0, caret - 1) + text.slice(caret); caret--; } }
            else if (key === 261) { if (caret < text.length) text = text.slice(0, caret) + text.slice(caret + 1); }
            else if (key === 263) caret = Math.max(0, caret - 1); else if (key === 262) caret = Math.min(text.length, caret + 1);
            else if (key === 268) caret = 0; else if (key === 269) caret = text.length;
            else if (key === 257) { if (w.ui.multiline) { if (text.length < (w.ui.maxLength || 128)) { text = text.slice(0, caret) + '\n' + text.slice(caret); caret++; } } else this.focusedId = -1; }
            else if (key === 256) this.focusedId = -1;
          }
          if (input.ctrl && (input.keys || []).includes(65)) st.selectAll = true;
          if (input.ctrl && (input.keys || []).includes(67)) { navigator.clipboard?.writeText(text).catch(() => {}); }
          if (input.ctrl && (input.keys || []).includes(86)) { /* Clipboard paste is handled by the host paste event. */ }
          w.ui.inputText = text; st.caret = clamp(caret, 0, text.length);
        }
      }
      return { hoverId: this.hoverId, clicked: [...this.clicked] };
    }
    wasClicked(id) { return this.clicked.has(Number(id)); }
    isDragging(id) { return this.draggingId === Number(id); }
    font(ui, size) { const file = String(ui.fontFile || '').split('/').pop(); return `${size}px ${file ? '"IE_' + file.replace(/[^a-zA-Z0-9]/g, '_') + '", ' : ''}"Segoe UI", "Microsoft YaHei UI", sans-serif`; }
    roundRect(ctx, x, y, w, h, r) { r = Math.max(0, Math.min(r, w / 2, h / 2)); ctx.beginPath(); ctx.roundRect ? ctx.roundRect(x, y, w, h, r) : ctx.rect(x, y, w, h); }
    drawTextBlock(ctx, text, ui, rect, color, scale, align = 'center') {
      const size = Math.max(6, ui.fontSize * scale), pad = Math.max(0, ui.padding * scale), x = rect.x + pad, y = rect.y + pad, w = Math.max(1, rect.w - pad * 2), h = Math.max(1, rect.h - pad * 2);
      ctx.save(); ctx.beginPath(); ctx.rect(rect.x, rect.y, rect.w, rect.h); ctx.clip(); ctx.fillStyle = rgba(color, ui.opacity); ctx.font = this.font(ui, size); ctx.textBaseline = 'middle';
      const lines = []; for (const raw of String(text ?? '').split('\n')) { let line = ''; for (const ch of raw) { if (ctx.measureText(line + ch).width > w && line) { lines.push(line); line = ch; } else line += ch; } lines.push(line); }
      const lineH = size * 1.25, maxLines = Math.max(1, Math.floor(h / lineH)), startY = align === 'center' ? y + h / 2 - (Math.min(lines.length, maxLines) - 1) * lineH / 2 : y + lineH / 2;
      for (let i = 0; i < Math.min(lines.length, maxLines); ++i) { let line = lines[i]; if (i === maxLines - 1 && lines.length > maxLines) line = line.slice(0, Math.max(0, line.length - 1)) + '…'; const tw = ctx.measureText(line).width; ctx.fillText(line, align === 'center' ? x + (w - tw) / 2 : x, startY + i * lineH); }
      ctx.restore();
    }
    drawWidget(ctx, w) {
      const ui = w.ui, r = quadRect(w.corners), scale = (w.hud ? w.fit : w.corners[0][1] !== w.corners[3][1] ? Math.abs(w.corners[3][1] - w.corners[0][1]) / Math.max(1, LOGICAL[ui.type][1]) : 1);
      const hovered = this.hoverId === w.obj.id, pressed = this.pressedId === w.obj.id && hovered, focused = this.focusedId === w.obj.id;
      ctx.save(); ctx.globalAlpha = clamp(ui.opacity, 0, 1);
      if (ui.type === T.Image) {
        const img = this.assets.imageSync(IE.resolveAsset(this.assets, ui.imageFile));
        if (img) { const c = document.createElement('canvas'); c.width = img.width; c.height = img.height; c.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(img.data), img.width, img.height), 0, 0); ctx.drawImage(c, r.x, r.y, r.w, r.h); }
      } else if (ui.type === T.Text) {
        this.drawTextBlock(ctx, ui.text, ui, r, ui.textColor, scale, 'left');
      } else if (ui.type === T.Button) {
        const bg = pressed ? ui.pressedColor : (hovered ? ui.hoverColor : ui.backgroundColor); this.roundRect(ctx, r.x, r.y, r.w, r.h, ui.cornerRadius * scale); ctx.fillStyle = rgba(bg, 1); ctx.fill();
        this.drawTextBlock(ctx, ui.text, ui, r, ui.textColor, scale, 'center');
      } else if (ui.type === T.Checkbox) {
        const s = Math.min(r.h, 24 * scale), x = r.x + (r.w - s) / 2, y = r.y + (r.h - s) / 2;
        this.roundRect(ctx, x, y, s, s, Math.min(5 * scale, s / 4)); ctx.fillStyle = rgba(ui.checked ? ui.accentColor : ui.backgroundColor, 1); ctx.fill(); ctx.strokeStyle = rgba(ui.textColor, 0.6); ctx.lineWidth = Math.max(1, 1.5 * scale); ctx.stroke();
        if (ui.checked) { ctx.strokeStyle = '#fff'; ctx.lineWidth = Math.max(1.5, 2.5 * scale); ctx.beginPath(); ctx.moveTo(x + s * 0.22, y + s * 0.52); ctx.lineTo(x + s * 0.43, y + s * 0.72); ctx.lineTo(x + s * 0.8, y + s * 0.28); ctx.stroke(); }
        if (ui.text) { ctx.save(); ctx.font = this.font(ui, Math.max(8, ui.fontSize * scale)); ctx.fillStyle = rgba(ui.textColor, 1); ctx.textBaseline = 'middle'; ctx.fillText(ui.text, x + s + 8 * scale, y + s / 2); ctx.restore(); }
      } else if (ui.type === T.Slider) {
        const pad = Math.max(4, ui.padding * scale), show = ui.showValue !== false, valueW = show ? Math.min(r.w * 0.3, Math.max(34, ui.fontSize * scale * 2.4)) : 0;
        const x0 = r.x + pad, x1 = r.x + r.w - pad - valueW, cy = r.y + r.h / 2, lo = Math.min(ui.minValue, ui.maxValue), hi = Math.max(ui.minValue, ui.maxValue), t = hi > lo ? clamp((ui.value - lo) / (hi - lo), 0, 1) : 0;
        this.roundRect(ctx, x0, cy - 3 * scale, Math.max(1, x1 - x0), 6 * scale, 3 * scale); ctx.fillStyle = rgba(ui.backgroundColor, 1); ctx.fill();
        this.roundRect(ctx, x0, cy - 3 * scale, Math.max(1, (x1 - x0) * t), 6 * scale, 3 * scale); ctx.fillStyle = rgba(ui.accentColor, 1); ctx.fill();
        ctx.beginPath(); ctx.arc(x0 + (x1 - x0) * t, cy, Math.max(5, 8 * scale), 0, Math.PI * 2); ctx.fillStyle = pressed || hovered ? rgba(ui.hoverColor, 1) : '#f4f7fb'; ctx.fill();
        if (show) { ctx.save(); ctx.font = this.font(ui, Math.max(8, ui.fontSize * 0.8 * scale)); ctx.fillStyle = rgba(ui.textColor, 1); ctx.textAlign = 'right'; ctx.textBaseline = 'middle'; ctx.fillText(ui.step > 0 ? ui.value.toFixed(2) : String(Math.round(ui.value * 100) / 100), r.x + r.w - pad, cy); ctx.restore(); }
      } else if (ui.type === T.InputField) {
        this.roundRect(ctx, r.x, r.y, r.w, r.h, ui.cornerRadius * scale); ctx.fillStyle = rgba(ui.backgroundColor, 1); ctx.fill();
        if (focused) { ctx.strokeStyle = rgba(ui.accentColor, 1); ctx.lineWidth = Math.max(1, 2 * scale); ctx.stroke(); }
        const text = String(ui.inputText ?? ''), shown = ui.password ? '•'.repeat([...text].length) : text;
        if (shown) this.drawTextBlock(ctx, shown, ui, r, ui.textColor, scale, 'left'); else this.drawTextBlock(ctx, ui.placeholder || '', ui, r, [150, 160, 175, 180], scale, 'left');
        if (focused && Math.floor((this.time - this.caretBlink) * 2) % 2 === 0) { const st = this.state(w.obj.id), before = (ui.password ? '•'.repeat(st.caret) : text.slice(0, st.caret)); ctx.save(); ctx.font = this.font(ui, Math.max(6, ui.fontSize * scale)); const tw = ctx.measureText(before).width; const x = r.x + Math.max(0, ui.padding * scale) + Math.min(tw, Math.max(0, r.w - 2 * ui.padding * scale - 2)); ctx.fillStyle = rgba(ui.textColor, 1); ctx.fillRect(x, r.y + r.h * 0.2, Math.max(1, 1.5 * scale), r.h * 0.6); ctx.restore(); }
      }
      ctx.restore();
    }
    draw(viewport, camera) {
      const ctx = this.ctx, dpr = Math.min(window.devicePixelRatio || 1, 2), cw = Math.max(1, Math.round(viewport[0] * dpr)), ch = Math.max(1, Math.round(viewport[1] * dpr));
      if (this.canvas.width !== cw || this.canvas.height !== ch) { this.canvas.width = cw; this.canvas.height = ch; }
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0); ctx.clearRect(0, 0, viewport[0], viewport[1]);
      if (!this.panels.length && !this.widgets.length) return;
      const drawPanel = (p) => {
        const r = quadRect(p.corners), ui = p.ui; this.roundRect(ctx, r.x, r.y, r.w, r.h, ui.cornerRadius * p.fit); ctx.fillStyle = rgba(ui.backgroundColor, clamp(ui.opacity, 0, 1)); ctx.fill();
        if (ui.imageFile) { const img = this.assets.imageSync(IE.resolveAsset(this.assets, ui.imageFile)); if (img) { const c = document.createElement('canvas'); c.width = img.width; c.height = img.height; c.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(img.data), img.width, img.height), 0, 0); ctx.save(); this.roundRect(ctx, r.x, r.y, r.w, r.h, ui.cornerRadius * p.fit); ctx.clip(); ctx.drawImage(c, r.x, r.y, r.w, r.h); ctx.restore(); } }
      };
      // Draw each panel together with its own widgets. Painting every panel
      // background before every widget would let a widget from a back panel
      // (for example a Text widget's display text) show through an opaque
      // panel in front of it.
      const paintPanel = (p) => {
        drawPanel(p);
        for (const w of this.widgets.filter((w) => w.panel.id === p.panel.id).sort((a, b) => a.obj.id - b.obj.id)) this.drawWidget(ctx, w);
      };
      const worldPanels = this.panels.filter((p) => !p.hud).sort((a, b) => b.depth - a.depth || a.panel.id - b.panel.id);
      for (const p of worldPanels) paintPanel(p);
      const hudPanels = this.panels.filter((p) => p.hud).sort((a, b) => b.layer - a.layer || a.panel.id - b.panel.id);
      for (const p of hudPanels) paintPanel(p);
    }
  }
  IE.UIRuntime = UIRuntime;
})();
