/* Intro Engine web runtime: standalone browser player.
 *
 * The browser package runs the same project content as the Windows player:
 * WebGPU scene rendering with scene lights, shadows and evaluated materials,
 * C++ components compiled to WebAssembly, the native physics/action code
 * compiled to WebAssembly, runtime UI widgets, audio and window services.
 */
(function () {
  'use strict';
  const IE = window.IEWeb, $ = (id) => document.getElementById(id);
  const projectData = window.__IE_PROJECT_DATA__ || null;
  const canvas = $('view'), uiCanvas = $('ui');
  const decoder = new TextDecoder(), encoder = new TextEncoder();
  let bootErrorShown = false;

  function bootFail(title, detail) {
    bootErrorShown = true;
    console.error('[web] ' + title, detail || '');
    toast(title + (detail ? '：' + detail : ''), true);
  }
  function toast(message, isError = false) {
    const el = $('toast'); if (!el) return; el.textContent = String(message); el.classList.toggle('error', !!isError); el.classList.add('show');
    clearTimeout(toast.timer); toast.timer = setTimeout(() => el.classList.remove('show'), isError ? 4500 : 2300);
  }
  if (!projectData || !projectData.scene) { bootFail('无法启动 Web 包', '缺少 project_data.js。请重新用 Intro Engine 打包项目。'); return; }

  const model = new IE.SceneModel(projectData), assets = new IE.AssetStore(projectData);
  const sceneLookup = (value) => String(value || '').trim().replace(/\\/g, '/').replace(/^\.\//, '').toLowerCase();
  let includedScenes = (Array.isArray(projectData.includedScenes) ? projectData.includedScenes : [])
    .filter((value) => typeof value === 'string' && value.trim())
    .filter((value, index, list) => list.findIndex((other) => sceneLookup(other) === sceneLookup(value)) === index);
  let currentSceneRef = includedScenes.find((value) => sceneLookup(value) === sceneLookup(projectData.defaultScene)) || projectData.defaultScene;
  if (!includedScenes.includes(currentSceneRef)) includedScenes.unshift(currentSceneRef);
  let pendingSceneSwitch = null, sceneSwitchBusy = false;
  function findIncludedScene(name) {
    const lookup = sceneLookup(name);
    if (!lookup) return null;
    const exact = includedScenes.find((value) => sceneLookup(value) === lookup);
    if (exact) return exact;
    const byFileName = includedScenes.filter((value) => sceneLookup(value.split('/').pop()) === lookup);
    return byFileName.length === 1 ? byFileName[0] : null;
  }
  function requestSceneSwitch(name) {
    if (sceneSwitchBusy || pendingSceneSwitch) return false;
    const target = findIncludedScene(name);
    if (!target) return false;
    if (target === currentSceneRef) return true;
    pendingSceneSwitch = target;
    return true;
  }
  function sceneDocumentFor(ref) {
    const entry = (projectData.assets || {})[ref];
    if (entry && typeof entry.text === 'string') return JSON.parse(entry.text);
    if (ref === projectData.defaultScene) return JSON.parse(JSON.stringify(projectData.scene));
    return null;
  }
  const projectName = (projectData.project && projectData.project.name) || 'Intro Engine';
  document.title = projectName; $('exitTitle').textContent = projectName;
  let renderer = null, materials = null, ui = null, runtimeWasm = null, scriptsWasm = null, scriptsMemory = null;
  let scriptsReady = false, runtimeReady = false, running = true, lastFrame = 0, fpsSmoothed = 0, fixedAccumulator = 0, fixedTime = 0, wasmScratch = 0;
  const scriptClasses = [], scripts = [], scriptLogs = [], lastBodies = new Map();
  let audioContext = null, audio = { buffer: null, source: null, gain: null, playing: false, paused: false, volume: 1, startedAt: 0, offset: 0, path: '', duration: 0, loop: false };
  const windowState = { width: Math.max(1, window.innerWidth), height: Math.max(1, window.innerHeight), x: Math.max(0, window.screenX || 0), y: Math.max(0, window.screenY || 0), title: document.title, fullscreen: false, decorated: true, saved: null };
  let pendingChars = [], pendingKeys = [], uiChars = [], uiKeys = [];
  let pointerCaptured = false;

  // ---------------------------------------------------------------------
  // Input
  // ---------------------------------------------------------------------
  const heldKeys = new Set(), mouse = { x: 0, y: 0, buttons: new Set(), pressed: new Set(), released: new Set() };
  const keyAliases = { ' ': 32, Space: 32, Enter: 257, Escape: 256, Tab: 258, Backspace: 259, Insert: 260, Delete: 261, ArrowRight: 262, ArrowLeft: 263, ArrowDown: 264, ArrowUp: 265, PageUp: 266, PageDown: 267, Home: 268, End: 269, CapsLock: 280, ScrollLock: 281, NumLock: 282, PrintScreen: 283, Pause: 284, Shift: 340, Control: 341, Alt: 342, Meta: 343 };
  const functionKey = /^F([1-9]|1[0-9]|2[0-5])$/;
  function glfwKey(e) {
    if (keyAliases[e.key] != null) return keyAliases[e.key];
    if (functionKey.test(e.key)) return 289 + Number(e.key.slice(1));
    if (e.code && e.code.startsWith('Key')) return e.code.charCodeAt(3);
    if (e.code && e.code.startsWith('Digit')) return e.code.charCodeAt(5);
    if (e.key && e.key.length === 1) { const c = e.key.toUpperCase().charCodeAt(0); if (c >= 32 && c <= 126) return c; }
    return -1;
  }
  function unlockAudio() { if (audioContext && audioContext.state === 'suspended') audioContext.resume().catch(() => {}); }
  window.addEventListener('keydown', (e) => {
    const key = glfwKey(e); if (key >= 0) { if (!heldKeys.has(key)) pendingKeys.push(key); heldKeys.add(key); uiKeys.push(key); }
    if (e.key && e.key.length === 1 && !e.ctrlKey && !e.altKey && !e.metaKey) { pendingChars.push(e.key); uiChars.push(e.key); }
    if (['Space', 'Tab', 'ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight'].includes(e.key)) e.preventDefault();
    unlockAudio();
  });
  window.addEventListener('keyup', (e) => { const key = glfwKey(e); if (key >= 0) heldKeys.delete(key); });
  window.addEventListener('blur', () => { heldKeys.clear(); mouse.buttons.clear(); mouse.pressed.clear(); mouse.released.clear(); pointerCaptured = false; });
  window.addEventListener('paste', (e) => {
    if (ui && ui.focusedId >= 0) { const w = ui.widgets.find((q) => q.obj.id === ui.focusedId); if (w) { const text = (e.clipboardData || window.clipboardData)?.getData('text') || ''; for (const ch of text) { uiChars.push(ch); pendingChars.push(ch); } e.preventDefault(); } }
  });
  function pointerPosition(e) { const r = canvas.getBoundingClientRect(); return [r.width > 0 ? (e.clientX - r.left) / r.width * windowState.width : 0, r.height > 0 ? (e.clientY - r.top) / r.height * windowState.height : 0]; }
  function eventButton(e) { return e.button === 1 ? 2 : e.button === 2 ? 1 : e.button; }
  canvas.addEventListener('pointerdown', (e) => {
    const b = eventButton(e); const p = pointerPosition(e); mouse.x = p[0]; mouse.y = p[1]; mouse.buttons.add(b); mouse.pressed.add(b);
    try { canvas.setPointerCapture(e.pointerId); pointerCaptured = true; } catch (_) {}
    e.preventDefault(); unlockAudio();
  });
  canvas.addEventListener('pointermove', (e) => { const p = pointerPosition(e); mouse.x = p[0]; mouse.y = p[1]; });
  function endPointer(e) { const b = eventButton(e); if (!mouse.buttons.has(b)) return; mouse.buttons.delete(b); mouse.released.add(b); try { canvas.releasePointerCapture(e.pointerId); } catch (_) {} pointerCaptured = false; }
  canvas.addEventListener('pointerup', endPointer); canvas.addEventListener('pointercancel', endPointer);
  canvas.addEventListener('contextmenu', (e) => e.preventDefault());
  window.addEventListener('wheel', (e) => { if (e.target === canvas) e.preventDefault(); }, { passive: false });

  // ---------------------------------------------------------------------
  // Camera (matches BuildGpuCamera in the desktop player)
  // ---------------------------------------------------------------------
  function buildCamera() {
    const camObj = model.defaultCamera();
    if (camObj && camObj.camera) {
      const c = camObj.camera, w = model.worldMatrix(camObj);
      let right = IE.V.norm([w[0], w[1], w[2]]), upRaw = [w[4], w[5], w[6]], forward = IE.V.norm([-w[8], -w[9], -w[10]]);
      if (IE.V.dot(forward, forward) < 0.5) forward = [0, 0, -1];
      right = IE.V.norm(IE.V.sub(right, IE.V.scale(forward, IE.V.dot(right, forward))));
      if (IE.V.dot(right, right) < 0.5) right = IE.V.norm(IE.V.cross(forward, upRaw)); if (IE.V.dot(right, right) < 0.5) right = [1, 0, 0];
      let up = IE.V.norm(IE.V.cross(right, forward)); if (IE.V.dot(up, up) < 0.5) up = [0, 1, 0];
      const near = Math.max(IE.num(c.nearClipPlane, 0.05), 1e-4), far = Math.max(IE.num(c.farClipPlane, 1000), near + 1e-4);
      return { eye: [w[12], w[13], w[14]], right, up, forward, perspective: c.projection !== 1, tanHalfFov: Math.max(1e-4, Math.tan(IE.clamp(IE.num(c.fieldOfView, 60), 1, 179) * 0.5 * IE.DEG)), orthoSize: Math.max(1e-4, IE.num(c.orthographicSize, 5)), nearPlane: near, farPlane: far, background: c.backgroundColor };
    }
    return { eye: [0, 0, 0], right: [1, 0, 0], up: [0, 1, 0], forward: [0, 0, -1], perspective: true, tanHalfFov: 1, orthoSize: 5, nearPlane: 0.05, farPlane: 1000, background: [0.19215687, 0.30196078, 0.4745098] };
  }

  // ---------------------------------------------------------------------
  // C++ script module (WASI reactor)
  // ---------------------------------------------------------------------
  function wasmBytes() { return new Uint8Array(scriptsMemory.buffer); }
  function wasmView() { return new DataView(scriptsMemory.buffer); }
  function readCString(ptr) { if (!ptr) return ''; const b = wasmBytes(); let e = ptr; while (e < b.length && b[e] !== 0) ++e; return decoder.decode(b.subarray(ptr, e)); }
  function readWasmUtf8(ptr, len) { return decoder.decode(wasmBytes().subarray(ptr, ptr + len)); }
  function readRuntimeCString(ptr) {
    if (!ptr || !runtimeWasm?.memory) return '';
    const bytes = new Uint8Array(runtimeWasm.memory.buffer); let end = ptr;
    while (end < bytes.length && bytes[end] !== 0) ++end;
    return decoder.decode(bytes.subarray(ptr, end));
  }
  function runtimeCall(name, args) {
    if (!runtimeWasm || typeof runtimeWasm[name] !== 'function') return 0;
    const allocated = [];
    const converted = args.map((arg) => {
      if (typeof arg !== 'string') return arg;
      const bytes = encoder.encode(arg), ptr = runtimeWasm.web_runtime_alloc(bytes.length + 1), view = new Uint8Array(runtimeWasm.memory.buffer);
      view.set(bytes, ptr); view[ptr + bytes.length] = 0; allocated.push(ptr); return ptr;
    });
    try { return runtimeWasm[name](...converted); }
    finally { for (const ptr of allocated) runtimeWasm.web_runtime_free(ptr); }
  }
  function setScratchDoubles(values) { const v = wasmView(); for (let i = 0; i < 4; ++i) v.setFloat64(wasmScratch + i * 8, Number(values[i]) || 0, true); }
  function readScratchDoubles(count) { const v = wasmView(), out = []; for (let i = 0; i < count; ++i) out.push(v.getFloat64(wasmScratch + i * 8, true)); return out; }
  function syncTransformsToWasm() {
    if (!scriptsReady) return; const v = wasmView();
    for (const o of model.objects) { const t = o.transform; for (let i = 0; i < 3; ++i) { v.setFloat64(wasmScratch + i * 8, t.position[i], true); v.setFloat64(wasmScratch + (3 + i) * 8, t.rotation[i], true); v.setFloat64(wasmScratch + (6 + i) * 8, t.scale[i], true); } scriptsWasm.web_set_transform(o.id, wasmScratch); }
  }
  function syncTransformsFromWasm() {
    if (!scriptsReady) return; const v = wasmView();
    for (const o of model.objects) {
      if (!scriptsWasm.web_get_transform(o.id, wasmScratch)) continue;
      const before = o.transform; const pos = [v.getFloat64(wasmScratch, true), v.getFloat64(wasmScratch + 8, true), v.getFloat64(wasmScratch + 16, true)], rot = [v.getFloat64(wasmScratch + 24, true), v.getFloat64(wasmScratch + 32, true), v.getFloat64(wasmScratch + 40, true)], scl = [v.getFloat64(wasmScratch + 48, true), v.getFloat64(wasmScratch + 56, true), v.getFloat64(wasmScratch + 64, true)];
      if (JSON.stringify(before.position) !== JSON.stringify(pos) || JSON.stringify(before.rotation) !== JSON.stringify(rot) || JSON.stringify(before.scale) !== JSON.stringify(scl)) { o.transform = { position: pos, rotation: rot, scale: scl }; if (o.camera || o.light) model.assetRevision++; }
    }
  }
  function setScriptTime(dt, fps) { if (scriptsReady) scriptsWasm.web_set_time(dt, fps, fixedTime); }
  function findClassIndex(name) { return scriptClasses.findIndex((c) => c.name === name); }
  function findScriptInstance(objectId, className) { return scripts.find((s) => s.objectId === Number(objectId) && !s.removed && scriptClasses[s.classIndex]?.name === className) || null; }
  function registerScriptInstance(handle, objectId, classIndex, fields) {
    if (!handle || findScriptInstanceByHandle(handle)) return;
    const inst = { handle, objectId: Number(objectId), classIndex: Number(classIndex), started: false, removed: false };
    scripts.push(inst);
    const cls = scriptClasses[classIndex]; if (!cls) return;
    if (fields) for (let fi = 0; fi < cls.fields.length; ++fi) { const field = cls.fields[fi]; if (!(field.name in fields)) continue; const raw = fields[field.name]; if (field.type === 4) { const ptr = scriptsWasm.web_alloc(encoder.encode(String(raw ?? '')).length + 1); const bytes = encoder.encode(String(raw ?? '')); wasmBytes().set(bytes, ptr); wasmBytes()[ptr + bytes.length] = 0; scriptsWasm.web_component_set_string(handle, fi, ptr); scriptsWasm.web_free(ptr); } else { setScratchDoubles(Array.isArray(raw) ? raw : [raw]); scriptsWasm.web_component_set_field(handle, fi, wasmScratch); } }
  }
  function findScriptInstanceByHandle(handle) { return scripts.find((s) => s.handle === handle) || null; }
  function removeScriptInstanceByHandle(handle) { const s = findScriptInstanceByHandle(handle); if (!s) return false; s.removed = true; const at = scripts.indexOf(s); if (at >= 0) scripts.splice(at, 1); return true; }

  const wasiFiles = new Map(), wasiOpen = new Map(), virtFiles = new Map(); let nextWasiFd = 4, wasiExit = null;
  for (const [path, a] of Object.entries(projectData.assets || {})) { if (a.text != null) virtFiles.set(path, encoder.encode(a.text)); else { const bin = atob(a.base64 || ''), bytes = new Uint8Array(bin.length); for (let i = 0; i < bin.length; ++i) bytes[i] = bin.charCodeAt(i); virtFiles.set(path, bytes); } }
  if (projectData.defaultScene) virtFiles.set(projectData.defaultScene, encoder.encode(JSON.stringify(model.scene)));
  virtFiles.set('project.intro', encoder.encode(JSON.stringify(model.project)));
  function fdEntry(fd) { return wasiOpen.get(fd) || null; }
  function setU32(ptr, value) { wasmView().setUint32(ptr, value >>> 0, true); }
  function setU64(ptr, value) { wasmView().setBigUint64(ptr, BigInt(Math.trunc(value)), true); }
  function iovecBytes(iovs, count) { const v = wasmView(), chunks = []; for (let i = 0; i < count; ++i) { const p = v.getUint32(iovs + i * 8, true), l = v.getUint32(iovs + i * 8 + 4, true); chunks.push(wasmBytes().slice(p, p + l)); } const out = new Uint8Array(chunks.reduce((n, c) => n + c.length, 0)); let at = 0; for (const c of chunks) { out.set(c, at); at += c.length; } return out; }
  const wasi = {
    fd_write(fd, iovs, count, written) { const data = iovecBytes(iovs, count), entry = fdEntry(fd); if (fd === 1 || fd === 2) { const t = decoder.decode(data); if (t) (fd === 1 ? console.log : console.warn)('[script] ' + t.replace(/\n$/, '')); } else if (entry && !entry.dir) { const next = new Uint8Array(Math.max(entry.bytes.length, entry.pos + data.length)); next.set(entry.bytes); next.set(data, entry.pos); entry.bytes = next; entry.pos += data.length; virtFiles.set(entry.path, next); } setU32(written, data.length); return 0; },
    fd_read(fd, iovs, count, readPtr) { const entry = fdEntry(fd); if (!entry || entry.dir) { setU32(readPtr, 0); return 0; } const v = wasmView(), bytes = entry.bytes || virtFiles.get(entry.path) || encoder.encode(''); let total = 0; for (let i = 0; i < count; ++i) { const p = v.getUint32(iovs + i * 8, true), l = v.getUint32(iovs + i * 8 + 4, true), take = Math.max(0, Math.min(l, bytes.length - entry.pos)); if (take) wasmBytes().set(bytes.subarray(entry.pos, entry.pos + take), p); entry.pos += take; total += take; } setU32(readPtr, total); return 0; },
    fd_close(fd) { wasiOpen.delete(fd); return 0; },
    fd_seek(fd, offset, whence, newOffset) { const entry = fdEntry(fd); if (!entry) return 8; const size = entry.bytes ? entry.bytes.length : 0; entry.pos = whence === 0 ? offset : whence === 1 ? entry.pos + offset : size + offset; entry.pos = Math.max(0, Math.min(entry.pos, size)); setU64(newOffset, entry.pos); return 0; },
    fd_fdstat_get(fd, ptr) { const e = fdEntry(fd); wasmView().setUint8(ptr, fd === 3 || e?.dir ? 3 : e ? 4 : 0); wasmView().setUint16(ptr + 2, 0, true); return 0; },
    fd_fdstat_set_flags() { return 0; }, fd_prestat_get(fd, ptr) { if (fd !== 3) return 8; setU32(ptr, 0); setU32(ptr + 4, 1); return 0; }, fd_prestat_dir_name(fd, ptr, len) { if (fd !== 3 || len < 1) return 8; wasmBytes()[ptr] = 46; return 0; },
    fd_sync() { return 0; },
    path_open(dirfd, dirflags, pathPtr, pathLen, oflags, rightsBase, rightsInheriting, fdflags, opened) { const path = readWasmUtf8(pathPtr, pathLen).replace(/^\.\/+/, '').replace(/\\/g, '/'); const wantsDir = (oflags & 2) !== 0 || path.endsWith('/'), isCreate = (oflags & 1) !== 0; if (wantsDir) { const fd = nextWasiFd++; wasiOpen.set(fd, { dir: true, path }); setU32(opened, fd); return 0; } if (!virtFiles.has(path) && !isCreate) return 44; const fd = nextWasiFd++; let bytes = virtFiles.get(path); if (!(bytes instanceof Uint8Array)) bytes = bytes != null ? encoder.encode(String(bytes)) : new Uint8Array(0); if ((oflags & 8) !== 0) bytes = new Uint8Array(0); wasiOpen.set(fd, { path, pos: 0, bytes }); setU32(opened, fd); return 0; },
    path_create_directory() { return 0; }, path_unlink_file() { return 0; }, fd_readdir() { return 8; },
    clock_time_get(id, precision, out) { setU64(out, Date.now() * 1e6); return 0; },
    random_get(ptr, len) { const b = wasmBytes().subarray(ptr, ptr + len); if (globalThis.crypto?.getRandomValues) globalThis.crypto.getRandomValues(b); else for (let i = 0; i < len; ++i) b[i] = Math.random() * 256 | 0; return 0; },
    environ_sizes_get(c, s) { setU32(c, 0); setU32(s, 0); return 0; }, environ_get() { return 0; }, args_sizes_get(c, s) { setU32(c, 0); setU32(s, 0); return 0; }, args_get() { return 0; }, proc_exit(code) { wasiExit = code; return 0; }, sched_yield() { return 0; }, poll_oneoff() { return 52; },
  };
  const wasmImports = { env: {
    host_key(key) { return heldKeys.has(key | 0) ? 1 : 0; },
    host_log(level, ptr, len) { const m = readWasmUtf8(ptr, len); if (scriptLogs.length < 100) scriptLogs.push(String(m).slice(0, 500)); (level === 2 ? console.error : level === 1 ? console.warn : console.log)('[script]', m); },
    host_mouse(op, xPtr, yPtr, px, py, button) { if (op === 0) { if (xPtr) wasmView().setFloat32(xPtr, mouse.x, true); if (yPtr) wasmView().setFloat32(yPtr, mouse.y, true); return 1; } if (op === 1) { mouse.x = px; mouse.y = py; return 1; } if (op === 2) return mouse.buttons.has(button) ? 1 : 0; if (op === 3) return mouse.pressed.has(button) ? 1 : 0; if (op === 4) return mouse.released.has(button) ? 1 : 0; return 0; },
    host_rpc(reqPtr, reqLen, outPtr, cap) { let req; try { req = JSON.parse(readWasmUtf8(reqPtr, reqLen)); } catch (_) { return -2; } const result = JSON.stringify(handleHostRpc(req)); if (result == null) return -1; const bytes = encoder.encode(result); if (bytes.length > cap) return -3; wasmBytes().set(bytes, outPtr); return bytes.length; },
  }, wasi_snapshot_preview1: wasi };

  function decodeBase64(text) { const bin = atob(text), bytes = new Uint8Array(bin.length); for (let i = 0; i < bin.length; ++i) bytes[i] = bin.charCodeAt(i); return bytes; }
  function initScripts() {
    const encoded = window.__IE_SCRIPTS_WASM_BASE64; if (!encoded) return false;
    const mod = new WebAssembly.Module(decodeBase64(encoded)), inst = new WebAssembly.Instance(mod, wasmImports);
    scriptsWasm = inst.exports; scriptsMemory = scriptsWasm.memory; if (!scriptsMemory) throw new Error('WebAssembly 模块没有导出 memory');
    scriptsWasm._initialize?.(); wasmScratch = scriptsWasm.web_alloc(128);
    const count = scriptsWasm.web_script_init(); scriptClasses.length = 0;
    for (let i = 0; i < count; ++i) { const fields = [], fc = scriptsWasm.web_script_field_count(i); for (let f = 0; f < fc; ++f) fields.push({ name: readCString(scriptsWasm.web_script_field_name(i, f)), type: scriptsWasm.web_script_field_type(i, f) }); scriptClasses.push({ name: readCString(scriptsWasm.web_script_class_name(i)), fields }); }
    scriptsReady = true; return true;
  }
  function createScriptInstances() {
    scripts.length = 0;
    for (const obj of model.objects) for (const entry of obj.scripts || []) {
      if (!entry || !entry.class) continue; const ci = findClassIndex(entry.class); if (ci < 0) { console.warn(`[web] 找不到脚本类：${entry.class}`); continue; }
      const handle = scriptsWasm.web_component_create(ci, obj.id); if (!handle) continue;
      registerScriptInstance(handle, obj.id, ci, entry.fields || {});
    }
  }
  function cleanupRemovedScripts() {
    for (let i = scripts.length - 1; i >= 0; --i) { const s = scripts[i]; if (s.removed || !model.objectById(s.objectId)) { try { scriptsWasm.web_component_call_destroy(s.handle); } catch (_) {} try { scriptsWasm.web_component_free(s.handle); } catch (_) {} s.removed = true; scripts.splice(i, 1); } }
  }

  function prepareSceneVisuals() {
    if (!materials) return;
    (async () => {
      try {
        await materials.prepare();
        for (const o of model.objects) if (o.ui && o.ui.fontFile) {
          const path = IE.resolveAsset(assets, o.ui.fontFile), family = 'IE_' + path.split('/').pop().replace(/[^a-zA-Z0-9]/g, '_');
          await assets.font(path, family);
        }
      } catch (e) { console.warn('[web] scene asset preparation failed', e); }
    })();
  }

  // Replaces the live scene only after the requesting C++ callback returned.
  // Destroys every old component, clears WASM-side object state, loads the
  // included scene document and mounts the new scene's components before any
  // further Update / FixedUpdate runs.
  function applySceneSwitch(target) {
    if (sceneSwitchBusy) return false;
    sceneSwitchBusy = true;
    pendingSceneSwitch = null;
    try {
      const scene = sceneDocumentFor(target);
      if (!scene) throw new Error('无法读取包含场景：' + target);
      for (const s of scripts.slice()) {
        try { scriptsWasm?.web_component_call_destroy(s.handle); } catch (_) {}
        try { scriptsWasm?.web_component_free(s.handle); } catch (_) {}
      }
      scripts.length = 0;
      actionPlaybacks.length = 0;
      lastBodies.clear();
      model.loadScene(scene);
      if (ui) ui.reset();
      if (scriptsReady) {
        scriptsWasm.web_reset_scene_state?.();
        createScriptInstances();
        fixedAccumulator = 0; fixedTime = 0; setScriptTime(0, fpsSmoothed);
      }
      currentSceneRef = target;
      prepareSceneVisuals();
      console.log('[web] switched scene', target);
      return true;
    } catch (e) {
      console.error('[web] scene switch failed', e);
      toast('切换场景失败：' + (e?.message || e), true);
      return false;
    } finally {
      sceneSwitchBusy = false;
    }
  }

  // ---------------------------------------------------------------------
  // Native physics + action WASM bridge
  // ---------------------------------------------------------------------
  function initRuntime() {
    const encoded = window.__IE_RUNTIME_WASM_BASE64; if (!encoded) return false;
    const mod = new WebAssembly.Module(decodeBase64(encoded)), inst = new WebAssembly.Instance(mod, { wasi_snapshot_preview1: wasi });
    runtimeWasm = inst.exports; runtimeWasm._initialize?.(); runtimeReady = true; return true;
  }
  function applyPhysicsBody(b) {
    const obj = model.objectById(b.id); if (!obj) return;
    if (Array.isArray(b.position)) obj.transform.position = b.position.slice();
    if (Array.isArray(b.rotation)) obj.transform.rotation = b.rotation.slice();
    if (Array.isArray(b.scale)) obj.transform.scale = b.scale.slice();
    if (obj.rigidbody) { obj.rigidbody._velocity = (b.velocity || [0, 0, 0]).slice(); obj.rigidbody._angularVelocity = (b.angularVelocity || [0, 0, 0]).slice(); }
    lastBodies.set(obj.id, b);
  }
  function physicsEvents(events) {
    if (!scriptsReady || !events || !events.length) return;
    for (const ev of events) {
      for (let side = 0; side < 2; ++side) {
        const colliderId = side === 0 ? ev.a : ev.b, otherId = side === 0 ? ev.b : ev.a;
        const receivers = [colliderId], receiverObj = model.objectById(colliderId);
        if (receiverObj) { let anc = receiverObj, guard = 0; while (anc && guard++ < 4096) { if (anc.rigidbody) { if (anc.id !== colliderId) receivers.push(anc.id); break; } if (anc.parent == null) break; anc = model.objectById(anc.parent); } }
        for (const receiver of receivers) { if (receiver === otherId) continue; for (const inst of scripts.slice()) if (!inst.removed && inst.objectId === receiver) { try { scriptsWasm.web_component_call_physics(inst.handle, ev.type | 0, otherId | 0); } catch (e) { console.error('[web] physics callback failed', e); } } }
      }
    }
  }
  function stepPhysics(dt) {
    if (!runtimeReady) return;
    const interval = scriptsReady ? (scriptsWasm.web_fixed_interval() || 0.02) : 0.02, alpha = interval > 0 ? IE.clamp(fixedAccumulator / interval, 0, 1) : 0;
    let result; try { result = JSON.parse(readRuntimeCString(runtimeCall('web_phys_step', [dt, alpha, model.physicsScene()])) || '{}'); } catch (e) { console.error('[web] physics step failed', e); return; }
    for (const b of result.bodies || []) applyPhysicsBody(b);
    model.presentationOverrides.clear();
    for (const p of result.presentation || []) model.presentationOverrides.set(p.id, { position: p.position, rotation: p.rotation, scale: model.objectById(p.id)?.transform.scale || [1, 1, 1] });
    physicsEvents(result.events || []);
  }
  function physicsCall(op, args) {
    if (!runtimeReady) return false;
    const r = runtimeWasm[op](...args); return r !== 0 && r !== false;
  }
  function refreshPhysicsBody(id) {
    if (!runtimeReady) return; try { const b = JSON.parse(readRuntimeCString(runtimeWasm.web_phys_body(id | 0)) || 'null'); if (b && b.id != null) applyPhysicsBody(b); } catch (_) {}
  }

  // ---------------------------------------------------------------------
  // Action playback
  // ---------------------------------------------------------------------
  const actionPlaybacks = [];
  function actionClip(name) { return model.actions.find((c) => c.name === name) || null; }
  function subtreeIds(id) { const out = [], stack = [id]; while (stack.length) { const cur = stack.pop(); if (!model.objectById(cur)) continue; out.push(cur); for (const o of model.objects) if (o.parent === cur) stack.push(o.id); } return out; }
  function applyActionFrame(playback, frame) {
    if (!runtimeReady) return;
    const sceneJson = JSON.stringify({ objects: JSON.parse(model.physicsScene()).objects, actions: model.actions });
    let res; try { res = JSON.parse(readRuntimeCString(runtimeCall('web_action_apply', [sceneJson, playback.clip.name, frame, playback.targets.join(',')])) || '{}'); } catch (e) { console.error('[web] action failed', e); return; }
    for (const entry of res.objects || []) { const obj = model.objectById(entry.id); if (!obj) continue; obj.transform.position = entry.position; obj.transform.rotation = entry.rotation; obj.transform.scale = entry.scale; if (Array.isArray(entry.bones) && entry.bones.length) { for (let b = 0; b < Math.min(entry.bones.length, obj.bones.length); ++b) obj.bones[b].rotation = entry.bones[b]; model.geometryRevision++; } }
  }
  function playAction(objectId, name, loop = true, recursive = true) {
    const clip = actionClip(name); if (!clip || !model.objectById(objectId)) return false;
    for (let i = actionPlaybacks.length - 1; i >= 0; --i) if (actionPlaybacks[i].objectId === objectId) actionPlaybacks.splice(i, 1);
    const targets = recursive ? subtreeIds(objectId) : [objectId];
    const playback = { objectId, clip, time: 0, loop: !!loop, targets, done: false };
    actionPlaybacks.push(playback); applyActionFrame(playback, 0); return true;
  }
  function updateActions(dt) {
    if (!runtimeReady || !actionPlaybacks.length) return;
    for (let i = actionPlaybacks.length - 1; i >= 0; --i) {
      const p = actionPlaybacks[i]; p.time += dt; const fps = p.clip.fps || 24, end = Math.max(1, p.clip.endFrame || 120);
      let frame = p.time * fps; if (!p.loop && frame >= end) { frame = end; p.done = true; } else if (p.loop) frame = frame % end;
      applyActionFrame(p, frame);
      if (p.done) actionPlaybacks.splice(i, 1);
    }
  }
  function stopAction(objectId) { let removed = false; for (let i = actionPlaybacks.length - 1; i >= 0; --i) if (actionPlaybacks[i].objectId === Number(objectId)) { actionPlaybacks.splice(i, 1); removed = true; } return removed; }
  function collectionObjects(collectionId) { const ids = model.collectionSubtree(collectionId), out = new Set(); for (const o of model.objects) if (ids.has(o.collection)) for (const id of subtreeIds(o.id)) out.add(id); return [...out]; }
  function playActionCollection(collectionId, name, loop) { if (!model.collections.has(Number(collectionId)) || !actionClip(name)) return false; const objs = collectionObjects(Number(collectionId)); if (!objs.length) return false; let any = false; for (const id of objs) if (playAction(id, name, loop, true)) any = true; return any; }
  function stopActionCollection(collectionId) { const ids = new Set(collectionObjects(Number(collectionId))); let any = false; for (let i = actionPlaybacks.length - 1; i >= 0; --i) if (ids.has(actionPlaybacks[i].objectId)) { actionPlaybacks.splice(i, 1); any = true; } return any; }

  // ---------------------------------------------------------------------
  // Audio
  // ---------------------------------------------------------------------
  function ensureAudio() { if (!audioContext) { try { audioContext = new (window.AudioContext || window.webkitAudioContext)(); audio.gain = audioContext.createGain(); audio.gain.connect(audioContext.destination); } catch (_) {} } return audioContext; }
  function audioPath(raw) { return IE.resolveAsset(assets, String(raw || '')); }
  function stopAudioSource() { if (audio.source) { try { audio.source.onended = null; audio.source.stop(); } catch (_) {} try { audio.source.disconnect(); } catch (_) {} audio.source = null; } }
  function wavDuration(bytes) {
    if (!bytes || bytes.length < 44 || bytes[0] !== 82 || bytes[1] !== 73 || bytes[2] !== 70 || bytes[3] !== 70) return 0;
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength); let at = 12, rate = 0, channels = 0, bits = 0, dataBytes = 0;
    while (at + 8 <= bytes.length) {
      const id = String.fromCharCode(bytes[at], bytes[at + 1], bytes[at + 2], bytes[at + 3]), size = view.getUint32(at + 4, true);
      if (id === 'fmt ' && at + 8 + 16 <= bytes.length) { channels = view.getUint16(at + 10, true); rate = view.getUint32(at + 12, true); bits = view.getUint16(at + 22, true); }
      if (id === 'data') { dataBytes = Math.min(size, bytes.length - at - 8); break; }
      at += 8 + size + (size & 1);
    }
    const bytesPerSec = rate * Math.max(1, channels) * Math.max(8, bits) / 8;
    return bytesPerSec > 0 ? dataBytes / bytesPerSec : 0;
  }
  function audioPlay(raw, loop, volume) {
    const path = audioPath(raw), ctx = ensureAudio(); if (!ctx || !assets.has(path)) return false;
    stopAudioSource(); const bytes = assets.bytes(path); audio.playing = true; audio.paused = false; audio.offset = 0; audio.volume = IE.clamp(Number(volume) || 0, 0, 1); audio.path = path; audio.loop = !!loop; audio.startedAt = ctx.currentTime; audio.buffer = null; audio.duration = wavDuration(bytes);
    const finish = (buffer) => { if (audio.path !== path || !audio.playing) return; audio.buffer = buffer; audio.duration = buffer.duration; audio.startAt = ctx.currentTime; if (!audio.paused) startAudioSource(); };
    ctx.decodeAudioData(bytes.slice().buffer).then(finish).catch((e) => { console.warn('[web] audio decode failed', path, e); if (audio.path === path) audio.playing = false; });
    return true;
  }
  function startAudioSource() {
    if (!audio.buffer || !audioContext) return; stopAudioSource();
    const src = audioContext.createBufferSource(); src.buffer = audio.buffer; src.loop = !!audio.loop; audio.gain.gain.value = audio.volume; src.connect(audio.gain);
    src.onended = () => { if (audio.source === src) { audio.playing = false; audio.source = null; } };
    const off = IE.clamp(audio.offset || 0, 0, Math.max(0, audio.buffer.duration - 0.001)); src.start(0, off); audio.source = src; audio.startAt = audioContext.currentTime - off;
  }
  function audioPosition() { const duration = audio.buffer?.duration || audio.duration || 0; if (!audio.buffer || !audioContext || audio.paused || !audio.source) return Math.max(0, Math.min(audio.offset || 0, duration)); let t = (audio.offset || 0) + (audioContext.currentTime - (audio.startAt || audioContext.currentTime)); if (audio.loop && duration > 0) t %= duration; return Math.max(0, Math.min(t, duration)); }
  function audioIsPlaying() { return !!audio.playing && !audio.paused; }
  function audioStop() { stopAudioSource(); audio.playing = false; audio.paused = false; audio.buffer = null; audio.offset = 0; audio.path = ''; audio.duration = 0; }
  function audioPause() { if (!audio.playing || audio.paused) return false; audio.offset = audioPosition(); audio.paused = true; stopAudioSource(); return true; }
  function audioResume() { if (!audio.paused || !audio.playing) return false; audio.paused = false; if (audio.buffer) startAudioSource(); return true; }
  function audioSetPosition(sec) { if (!Number.isFinite(Number(sec))) return false; const duration = audio.buffer?.duration || audio.duration || 0; const t = IE.clamp(Number(sec), 0, duration); audio.offset = t; if (!audio.paused && audio.playing && audio.buffer) startAudioSource(); return true; }

  // ---------------------------------------------------------------------
  // Window + application
  // ---------------------------------------------------------------------
  function requestExit() { if (!running) return true; running = false; try { if (scriptsReady) for (const s of scripts.slice()) { scriptsWasm.web_component_call_destroy(s.handle); scriptsWasm.web_component_free(s.handle); } } catch (_) {} audioStop(); $('exit').hidden = false; return true; }
  function applyWindowLayout() {
    const sw = Math.max(1, window.innerWidth), sh = Math.max(1, window.innerHeight), cw = Math.max(1, windowState.width), ch = Math.max(1, windowState.height);
    const scale = Math.min(sw / cw, sh / ch), w = cw * scale, h = ch * scale, left = (sw - w) / 2, top = (sh - h) / 2;
    for (const c of [canvas, uiCanvas]) { c.style.width = w + 'px'; c.style.height = h + 'px'; c.style.left = left + 'px'; c.style.top = top + 'px'; c.style.right = 'auto'; c.style.bottom = 'auto'; }
  }
  function setWindowFullscreen(value) {
    value = !!value;
    if (value === windowState.fullscreen) return true;
    if (value) {
      windowState.saved = { width: windowState.width, height: windowState.height, x: windowState.x, y: windowState.y };
      windowState.fullscreen = true; windowState.width = Math.max(window.screen.width || window.innerWidth, windowState.saved.width); windowState.height = Math.max(window.screen.height || window.innerHeight, windowState.saved.height); windowState.x = 0; windowState.y = 0;
      try { document.documentElement.requestFullscreen?.().catch(() => {}); } catch (_) {}
    } else {
      const saved = windowState.saved; windowState.fullscreen = false;
      if (saved) { windowState.width = saved.width; windowState.height = saved.height; windowState.x = saved.x; windowState.y = saved.y; }
      windowState.saved = null; try { if (document.fullscreenElement) document.exitFullscreen?.().catch(() => {}); } catch (_) {}
    }
    applyWindowLayout(); return true;
  }
  window.addEventListener('resize', applyWindowLayout);

  // ---------------------------------------------------------------------
  // Host RPC used by the C++ script bridge
  // ---------------------------------------------------------------------
  const UI_NAMES = ['UIImage', 'UIText', 'UIButton', 'UICheckbox', 'UISlider', 'UIInputField', 'UIPanel'];
  function builtinFieldType(component, field) {
    if (component === 'Transform') return ['position', 'rotation', 'scale'].includes(field) ? 3 : -1;
    if (component === 'Mesh') { if (field === 'smoothShading') return 2; if (field === 'autoSmoothAngle') return 0; if (['shapeKind', 'vertexCount', 'polygonCount'].includes(field)) return 1; return -1; }
    if (component === 'MeshRenderer') return field === 'id' || field === 'materialFile' ? 4 : field === 'materialMode' ? 1 : -1;
    if (component === 'Light') { if (field === 'color') return 3; if (['type', 'mode', 'areaShape', 'shadowType'].includes(field)) return 1; if (['intensity', 'indirectMultiplier', 'range', 'spotAngle', 'innerSpotAngle', 'areaWidth', 'areaHeight', 'areaRadius', 'shadowStrength', 'shadowBias', 'shadowNormalBias', 'shadowNearPlane'].includes(field)) return 0; return -1; }
    if (component === 'Camera') { if (field === 'backgroundColor') return 3; if (field === 'projection') return 1; if (['fieldOfView', 'orthographicSize', 'nearClipPlane', 'farClipPlane'].includes(field)) return 0; return -1; }
    if (component === 'Collider') { if (field === 'isTrigger') return 2; if (['shape', 'capsuleDirection'].includes(field)) return 1; if (['boxPosition', 'boxRotation', 'boxScale', 'capsulePosition'].includes(field)) return 3; if (['friction', 'bounciness', 'capsuleRadius', 'capsuleHeight'].includes(field)) return 0; return -1; }
    if (component === 'Rigidbody') { if (['useGravity', 'interpolate'].includes(field)) return 2; if (['position', 'rotation', 'velocity', 'angularVelocity'].includes(field)) return 3; if (['mass', 'drag', 'angularDrag'].includes(field)) return 0; return -1; }
    return -1;
  }
  function uiFieldType(field) {
    if (['visible', 'hud', 'checked', 'multiline', 'password', 'showValue'].includes(field)) return 2;
    if (field === 'maxLength') return 1;
    if (['imageFile', 'text', 'placeholder', 'fontFile', 'inputText'].includes(field)) return 4;
    if (['hudDesignSize', 'panelSize', 'textRectTopLeft', 'textRectBottomRight'].includes(field)) return 5;
    if (['backgroundColor', 'textColor', 'hoverColor', 'pressedColor', 'accentColor'].includes(field)) return 6;
    if (['fontSize', 'cornerRadius', 'padding', 'opacity', 'value', 'minValue', 'maxValue', 'step'].includes(field)) return 0;
    return -1;
  }
  function uiOf(obj, component) { return obj && obj.ui && UI_NAMES[obj.ui.type] === component ? obj.ui : null; }
  function getFieldType(obj, component, field) { if (!obj) return -1; const ui = uiOf(obj, component); if (ui) return uiFieldType(field); const b = builtinFieldType(component, field); if (b >= 0) return b; return scriptFieldType(obj.id, component, field); }
  function getUiValue(ui, field) {
    if (field === 'visible' || field === 'hud' || field === 'checked' || field === 'multiline' || field === 'password' || field === 'showValue') return [ui[field] ? 1 : 0];
    if (field === 'maxLength') return [ui.maxLength];
    if (['hudDesignSize', 'panelSize', 'textRectTopLeft', 'textRectBottomRight'].includes(field)) return ui[field].slice();
    if (['backgroundColor', 'textColor', 'hoverColor', 'pressedColor', 'accentColor'].includes(field)) return ui[field].slice();
    if (['fontSize', 'cornerRadius', 'padding', 'opacity', 'value', 'minValue', 'maxValue', 'step'].includes(field)) return [ui[field]];
    return null;
  }
  function getFieldValue(obj, component, field) {
    if (!obj) return null;
    if (component === 'Transform' && ['position', 'rotation', 'scale'].includes(field)) return obj.transform[field].slice();
    if (component === 'Mesh' && obj.mesh) { if (field === 'smoothShading') return [obj.mesh.smoothShading ? 1 : 0]; if (field === 'autoSmoothAngle') return [obj.mesh.autoSmoothAngle || 0]; if (field === 'shapeKind') return [-1]; if (field === 'vertexCount') return [obj.mesh.vertices.length]; if (field === 'polygonCount') return [obj.mesh.polygons.length]; }
    if (component === 'MeshRenderer') return field === 'materialMode' && obj.meshRenderers.length ? [Number(obj.meshRenderers[0].materialMode === 'Baked' ? 1 : 0)] : null;
    if (component === 'Light' && obj.light) { if (field === 'color') return obj.light.color.slice(); return typeof obj.light[field] === 'number' ? [obj.light[field]] : null; }
    if (component === 'Camera' && obj.camera) { if (field === 'backgroundColor') return obj.camera.backgroundColor.slice(); return typeof obj.camera[field] === 'number' ? [obj.camera[field]] : null; }
    if (component === 'Collider' && obj.collider) { if (field === 'isTrigger') return [obj.collider.isTrigger ? 1 : 0]; const v = obj.collider[field]; if (Array.isArray(v)) return v.slice(); if (typeof v === 'number') return [v]; return null; }
    if (component === 'Rigidbody' && obj.rigidbody) { const rb = obj.rigidbody; if (field === 'position' || field === 'rotation') return obj.transform[field].slice(); if (field === 'velocity') return (rb._velocity || [0, 0, 0]).slice(); if (field === 'angularVelocity') return (rb._angularVelocity || [0, 0, 0]).slice(); if (['useGravity', 'interpolate'].includes(field)) return [rb[field] ? 1 : 0]; if (['mass', 'drag', 'angularDrag'].includes(field)) return [rb[field]]; return null; }
    const ui = uiOf(obj, component); if (ui) return getUiValue(ui, field);
    const inst = findScriptInstance(obj.id, component); if (inst) { const cls = scriptClasses[inst.classIndex], fi = cls.fields.findIndex((f) => f.name === field); if (fi >= 0) { if (cls.fields[fi].type === 4) return null; const raw = componentFieldValue(inst, fi); return Array.isArray(raw) ? raw : [raw]; } }
    return null;
  }
  function componentFieldValue(inst, fieldIndex) { const field = scriptClasses[inst.classIndex].fields[fieldIndex]; if (field.type === 4) return readCString(scriptsWasm.web_component_get_string(inst.handle, fieldIndex)); scriptsWasm.web_component_get_field(inst.handle, fieldIndex, wasmScratch); return readScratchDoubles(field.type === 3 ? 3 : field.type === 5 ? 2 : field.type === 6 ? 4 : 1); }
  function scriptFieldType(objectId, component, fieldName) { const inst = findScriptInstance(objectId, component); if (!inst) return -1; const fi = scriptClasses[inst.classIndex].fields.findIndex((f) => f.name === fieldName); return fi >= 0 ? scriptClasses[inst.classIndex].fields[fi].type : -1; }
  function setFieldValue(obj, component, field, values) {
    if (!obj) return false; const v = values.map((x) => Number(x) || 0);
    if (component === 'Transform') { if (!['position', 'rotation', 'scale'].includes(field)) return false; if (obj.rigidbody && (field === 'position' || field === 'rotation')) return false; obj.transform[field] = [v[0], v[1], v[2]]; if (obj.camera || obj.light) model.assetRevision++; return true; }
    if (component === 'Mesh' && obj.mesh) { if (field === 'smoothShading') { obj.mesh.smoothShading = !!v[0]; model.markGeometryChanged(); return true; } if (field === 'autoSmoothAngle') { obj.mesh.autoSmoothAngle = v[0]; model.markGeometryChanged(); return true; } return false; }
    if (component === 'MeshRenderer' && obj.meshRenderers.length && field === 'materialMode') { if (v[0] !== 0 && v[0] !== 1) return false; obj.meshRenderers[0].materialMode = v[0] === 1 ? 'Baked' : 'Realtime'; model.geometryRevision++; return true; }
    if (component === 'Light' && obj.light) { const l = obj.light; if (field === 'color') { l.color = v.slice(0, 3); return true; } if (['type', 'mode', 'areaShape', 'shadowType'].includes(field)) { const max = field === 'type' ? 3 : field === 'shadowType' ? 2 : 1; if (v[0] < 0 || v[0] > max) return false; l[field] = Math.round(v[0]); return true; } if (typeof l[field] === 'number') { l[field] = v[0]; return true; } return false; }
    if (component === 'Camera' && obj.camera) { const c = obj.camera; if (field === 'backgroundColor') { c.backgroundColor = v.slice(0, 3); return true; } if (field === 'projection') { if (v[0] !== 0 && v[0] !== 1) return false; c.projection = Math.round(v[0]); return true; } if (typeof c[field] === 'number') { c[field] = v[0]; return true; } return false; }
    if (component === 'Collider' && obj.collider) { const c = obj.collider; if (field === 'isTrigger') { c.isTrigger = !!v[0]; return true; } if (field === 'shape') { if (v[0] < 0 || v[0] > 2) return false; c.shape = Math.round(v[0]); return true; } if (field === 'capsuleDirection') { if (v[0] < 0 || v[0] > 2) return false; c.capsuleDirection = Math.round(v[0]); return true; } if (field === 'friction') { if (v[0] < 0) return false; c.friction = Math.min(v[0], 10); return true; } if (field === 'bounciness') { c.bounciness = IE.clamp(v[0], 0, 1); return true; } if (field === 'capsuleRadius') { if (v[0] <= 0) return false; c.capsuleRadius = v[0]; return true; } if (field === 'capsuleHeight') { if (v[0] < 0) return false; c.capsuleHeight = v[0]; return true; } if (Array.isArray(c[field])) { c[field] = v.slice(0, 3); return true; } return false; }
    if (component === 'Rigidbody' && obj.rigidbody) { const rb = obj.rigidbody; if (field === 'position') { if (physicsCall('web_phys_set_position', [obj.id, v[0], v[1], v[2]])) { refreshPhysicsBody(obj.id); return true; } return false; } if (field === 'rotation') { if (physicsCall('web_phys_set_rotation', [obj.id, v[0], v[1], v[2]])) { refreshPhysicsBody(obj.id); return true; } return false; } if (field === 'velocity') { if (physicsCall('web_phys_set_velocity', [obj.id, v[0], v[1], v[2]])) { rb._velocity = v.slice(0, 3); return true; } return false; } if (field === 'angularVelocity') { if (physicsCall('web_phys_set_angular_velocity', [obj.id, v[0], v[1], v[2]])) { rb._angularVelocity = v.slice(0, 3); return true; } return false; } if (['useGravity', 'interpolate'].includes(field)) { rb[field] = !!v[0]; return true; } if (field === 'mass') { if (v[0] <= 0) return false; rb.mass = v[0]; return true; } if (field === 'drag' || field === 'angularDrag') { if (v[0] < 0) return false; rb[field] = v[0]; return true; } return false; }
    const ui = uiOf(obj, component); if (ui) {
      if (['visible', 'hud', 'checked', 'multiline', 'password', 'showValue'].includes(field)) { ui[field] = !!v[0]; return true; }
      if (field === 'maxLength') { ui.maxLength = Math.round(v[0]); return true; }
      if (['hudDesignSize', 'panelSize', 'textRectTopLeft', 'textRectBottomRight'].includes(field)) { ui[field] = v.slice(0, 2); return true; }
      if (['backgroundColor', 'textColor', 'hoverColor', 'pressedColor', 'accentColor'].includes(field)) { ui[field] = v.slice(0, 4).map((x) => IE.clamp(Math.round(x), 0, 255)); return true; }
      if (['fontSize', 'cornerRadius', 'padding', 'opacity', 'value', 'minValue', 'maxValue', 'step'].includes(field)) { ui[field] = v[0]; return true; }
      return false;
    }
    const inst = findScriptInstance(obj.id, component); if (inst) { const cls = scriptClasses[inst.classIndex], fi = cls.fields.findIndex((f) => f.name === field); if (fi >= 0 && cls.fields[fi].type !== 4) { setScratchDoubles(values); scriptsWasm.web_component_set_field(inst.handle, fi, wasmScratch); return true; } }
    return false;
  }
  function getFieldString(obj, component, field) {
    if (!obj) return '';
    if (component === 'MeshRenderer' && obj.meshRenderers.length && (field === 'id' || field === 'materialFile')) return String(obj.meshRenderers[0][field] ?? '');
    const ui = uiOf(obj, component); if (ui) { if (field === 'text') return ui.type === 5 ? ui.inputText : ui.text; if (['imageFile', 'placeholder', 'fontFile', 'inputText'].includes(field)) return String(ui[field] ?? ''); }
    const inst = findScriptInstance(obj.id, component); if (inst) { const cls = scriptClasses[inst.classIndex], fi = cls.fields.findIndex((f) => f.name === field); if (fi >= 0 && cls.fields[fi].type === 4) return readCString(scriptsWasm.web_component_get_string(inst.handle, fi)); }
    return '';
  }
  function setFieldString(obj, component, field, value) {
    if (!obj) return false; value = String(value ?? '');
    if (component === 'MeshRenderer' && obj.meshRenderers.length && (field === 'id' || field === 'materialFile')) { obj.meshRenderers[0][field] = value; model.geometryRevision++; return true; }
    const ui = uiOf(obj, component); if (ui) { if (field === 'text') { if (ui.type === 5) ui.inputText = value; else ui.text = value; return true; } if (['imageFile', 'placeholder', 'fontFile', 'inputText'].includes(field)) { ui[field] = value; if (field === 'imageFile') assets.image(IE.resolveAsset(assets, value)); return true; } }
    const inst = findScriptInstance(obj.id, component); if (inst) { const cls = scriptClasses[inst.classIndex], fi = cls.fields.findIndex((f) => f.name === field); if (fi >= 0 && cls.fields[fi].type === 4) { const ptr = scriptsWasm.web_alloc(encoder.encode(value).length + 1), bytes = encoder.encode(value); wasmBytes().set(bytes, ptr); wasmBytes()[ptr + bytes.length] = 0; scriptsWasm.web_component_set_string(inst.handle, fi, ptr); scriptsWasm.web_free(ptr); return true; } }
    return false;
  }
  function addBuiltin(obj, type) {
    if (!obj || type === 0) return type === 0; const name = ['Transform', 'Mesh', 'MeshRenderer', 'Light', 'Camera', 'UIImage', 'UIText', 'UIButton', 'UICheckbox', 'UISlider', 'UIInputField', 'UIPanel', 'Collider', 'Rigidbody'][type]; if (!name) return false;
    if (!obj.components.includes(name)) obj.components.push(name);
    if (type === 1 && !obj.mesh) obj.mesh = { vertices: [], polygons: [], uvs: [], smoothShading: false, autoSmoothAngle: 180 };
    if (type === 2 && !obj.meshRenderers.length) obj.meshRenderers.push({ id: 'Material', materialFile: '', materialMode: 'Realtime', faces: null });
    if (type === 3 && !obj.light) obj.light = model.normalizeObject({ light: { intensity: 1, color: [1, 1, 1], type: 'Point', range: 10, shadowType: 'No Shadows' } }).light;
    if (type === 4 && !obj.camera) obj.camera = model.normalizeObject({ camera: {} }).camera;
    if (type >= 5 && type <= 11) { obj.ui = model.normalizeObject({ ui: { type: UI_NAMES[type - 5] } }).ui; }
    if (type === 12) { if (!obj.collider) obj.collider = { isTrigger: false, friction: 0.5, bounciness: 0, shape: 0, boxPosition: [0, 0, 0], boxRotation: [0, 0, 0], boxScale: [1, 1, 1], capsulePosition: [0, 0, 0], capsuleRadius: 0.5, capsuleHeight: 2, capsuleDirection: 1 }; else obj.extraColliders.push({ isTrigger: false, friction: 0.5, bounciness: 0, shape: 0, boxPosition: [0, 0, 0], boxRotation: [0, 0, 0], boxScale: [1, 1, 1], capsulePosition: [0, 0, 0], capsuleRadius: 0.5, capsuleHeight: 2, capsuleDirection: 1 }); }
    if (type === 13 && !obj.rigidbody) obj.rigidbody = { mass: 1, drag: 0, angularDrag: 0.05, useGravity: true, interpolate: false };
    model.markGeometryChanged(); return true;
  }
  function removeBuiltin(obj, type) {
    if (!obj || type === 0) return false; const name = ['Transform', 'Mesh', 'MeshRenderer', 'Light', 'Camera', 'UIImage', 'UIText', 'UIButton', 'UICheckbox', 'UISlider', 'UIInputField', 'UIPanel', 'Collider', 'Rigidbody'][type]; if (!name || !obj.components.includes(name)) return false;
    obj.components.splice(obj.components.indexOf(name), 1);
    if (type === 1) delete obj.mesh; else if (type === 2) obj.meshRenderers = []; else if (type === 3) delete obj.light; else if (type === 4) delete obj.camera;
    else if (type >= 5 && type <= 11) delete obj.ui; else if (type === 12) { if (obj.extraColliders.length) obj.extraColliders.pop(); else delete obj.collider; } else if (type === 13) delete obj.rigidbody;
    model.markGeometryChanged(); return true;
  }
  function duplicateObject(sourceId, parentId, collectionId) {
    const src = model.objectById(sourceId); if (!src) return -1;
    const ids = subtreeIds(src.id), mapping = new Map(); for (const id of ids) mapping.set(id, model.nextObjectId++);
    for (const id of ids) {
      const old = model.objectById(id), copy = JSON.parse(JSON.stringify(old)); copy.id = mapping.get(id);
      copy.name = id === src.id ? model.uniqueObjectName(src.name + ' Copy') : old.name;
      copy.parent = id === src.id ? (Number(parentId) >= 0 ? Number(parentId) : src.parent) : mapping.get(old.parent);
      copy.collection = id === src.id && Number(collectionId) >= 0 ? Number(collectionId) : (copy.parent != null && model.objectById(copy.parent) ? model.objectById(copy.parent).collection : old.collection);
      model.addObject(model.normalizeObject(copy));
    }
    return mapping.get(src.id);
  }

  function handleHostRpc(req) {
    try {
      const op = req.op, obj = req.id != null ? model.objectById(req.id) : null;
      switch (op) {
        case 'scene_is_included': return !!findIncludedScene(req.scene);
        case 'scene_current': return currentSceneRef;
        case 'scene_switch': return requestSceneSwitch(req.scene);
        case 'scene_get_camera': { const cam = model.defaultCamera(); return cam ? cam.id : -1; }
        case 'scene_set_camera': { const cam = model.objectById(Number(req.objectId)); if (!cam || !cam.camera) return false; model.scene.defaultCamera = cam.id; return true; }
        case 'find_object': return model.findObject(String(req.name ?? ''), req.collectionId)?.id ?? -1;
        case 'create_object': { const id = model.nextObjectId++, o = model.defaultObject(id, req.name || 'Object', Number(req.parentId), Number(req.collectionId)); model.addObject(o); return id; }
        case 'duplicate_object': return duplicateObject(Number(req.id), Number(req.parentId), Number(req.collectionId));
        case 'is_object': return !!obj;
        case 'get_object_name': return obj ? obj.name : '';
        case 'set_object_name': if (!obj) return false; obj.name = String(req.name ?? ''); return true;
        case 'get_object_parent': return obj && obj.parent != null ? obj.parent : -1;
        case 'set_object_parent': return obj ? model.setParent(obj.id, req.parentId, req.keepWorldTransform !== false) : false;
        case 'get_object_collection': return obj ? obj.collection : -1;
        case 'set_object_collection': if (!obj) return false; obj.collection = Number(req.collectionId); return true;
        case 'delete_object': if (!obj) return false; return model.deleteObjectRecursive(obj.id);
        case 'get_root_collection': return model.rootCollection;
        case 'find_collection': { const n = String(req.name ?? '').toLocaleLowerCase(); for (const c of model.collections.values()) if (String(c.name || '').toLocaleLowerCase() === n && (req.parentId == null || req.parentId < 0 || c.parent === req.parentId)) return c.id; return -1; }
        case 'create_collection': return model.createCollection(String(req.name ?? '集合'), Number(req.parentId));
        case 'get_collection_name': return model.collections.get(Number(req.id))?.name || '';
        case 'get_transform': { const t = obj?.transform || { position: [0, 0, 0], rotation: [0, 0, 0], scale: [1, 1, 1] }; return { position: t.position.slice(), rotation: t.rotation.slice(), scale: t.scale.slice() }; }
        case 'get_all_transforms': { const all = {}; for (const o of model.objects) all[o.id] = { position: o.transform.position.slice(), rotation: o.transform.rotation.slice(), scale: o.transform.scale.slice() }; return all; }
        case 'has_builtin': return !!obj && (req.type === 0 || (req.type === 1 && !!obj.mesh) || (req.type === 2 && obj.meshRenderers.length > 0) || (req.type === 3 && !!obj.light) || (req.type === 4 && !!obj.camera) || (req.type === 12 && !!obj.collider) || (req.type === 13 && !!obj.rigidbody) || (req.type >= 5 && req.type <= 11 && !!obj.ui && obj.ui.type === req.type - 5));
        case 'add_builtin': return addBuiltin(obj, Number(req.type));
        case 'remove_builtin': return removeBuiltin(obj, Number(req.type));
        case 'get_object_visible': return obj ? obj.visible !== false : false;
        case 'set_object_visible': if (!obj) return false; obj.visible = !!req.visible; model.visibleRevision++; return true;
        case 'get_field_type': return obj ? getFieldType(obj, req.component, req.field) : -1;
        case 'get_field_value': return obj ? getFieldValue(obj, req.component, req.field) : null;
        case 'set_field_value': return obj ? setFieldValue(obj, req.component, req.field, Array.isArray(req.values) ? req.values : []) : false;
        case 'get_field_string': return obj ? getFieldString(obj, req.component, req.field) : '';
        case 'set_field_string': return obj ? setFieldString(obj, req.component, req.field, req.value) : false;
        case 'get_renderer_count': return obj?.meshRenderers?.length || 0;
        case 'get_face_renderer': { const rs = obj?.meshRenderers || [], n = obj?.mesh?.polygons?.length || 0; if (!rs.length || req.face < 0 || req.face >= n) return -1; for (let i = 1; i < rs.length; ++i) if (Array.isArray(rs[i].faces) && rs[i].faces.includes(req.face)) return i; return 0; }
        case 'set_face_renderer': return handleHostRpc(Object.assign({}, req, { op: 'set_face_renderers', faces: [req.face] }));
        case 'set_face_renderers': { const rs = obj?.meshRenderers || [], n = obj?.mesh?.polygons?.length || 0; if (!rs.length || req.renderer < 0 || req.renderer >= rs.length || !Array.isArray(req.faces) || req.faces.some((f) => !Number.isInteger(f) || f < 0 || f >= n)) return false; const set = new Set(req.faces); for (const r of rs) if (Array.isArray(r.faces)) r.faces = r.faces.filter((f) => !set.has(f)); if (req.renderer !== 0) { if (!Array.isArray(rs[req.renderer].faces)) rs[req.renderer].faces = []; rs[req.renderer].faces.push(...req.faces); } model.geometryRevision++; return true; }
        case 'get_ui_component': return !!uiOf(obj, UI_NAMES[Number(req.type) - 5]);
        case 'ui_was_clicked': return ui ? ui.wasClicked(Number(req.id)) : false;
        case 'ui_is_dragging': return ui ? ui.isDragging(Number(req.id)) : false;
        case 'physics_apply': return runtimeReady ? physicsCall('web_phys_apply', [Number(req.id), Number(req.kind), ...(req.value || [0, 0, 0]), ...(req.position || [0, 0, 0]), Number(req.radius) || 0, Number(req.upward) || 0, Number(req.mode) || 0]) : false;
        case 'physics_move': { if (!runtimeReady) return false; const v = req.rotation ? [Number(req.id), 1, ...(req.value || [0, 0, 0])] : [Number(req.id), 0, ...(req.value || [0, 0, 0])]; const ok = physicsCall('web_phys_move', v); if (ok) refreshPhysicsBody(req.id); return ok; }
        case 'play_action': return playAction(Number(req.id), String(req.name ?? ''), req.loop !== false, req.recursive !== false);
        case 'stop_action': return stopAction(req.id);
        case 'is_action_playing': return actionPlaybacks.some((p) => p.objectId === Number(req.id));
        case 'has_action': return !!actionClip(String(req.name ?? ''));
        case 'stop_all_actions': actionPlaybacks.length = 0; return true;
        case 'play_action_collection': return playActionCollection(Number(req.collectionId), String(req.name ?? ''), req.loop !== false);
        case 'stop_action_collection': return stopActionCollection(Number(req.collectionId));
        case 'audio_play': return audioPlay(req.path, req.loop, req.volume);
        case 'audio_stop': audioStop(); return true;
        case 'audio_pause': return audioPause();
        case 'audio_resume': return audioResume();
        case 'audio_is_playing': return audioIsPlaying();
        case 'audio_is_paused': return !!audio.paused;
        case 'audio_set_volume': if (req.volume == null || typeof req.volume === 'boolean' || !Number.isFinite(Number(req.volume))) return false; audio.volume = IE.clamp(Number(req.volume), 0, 1); if (audio.gain) audio.gain.gain.value = audio.volume; return true;
        case 'audio_get_volume': return audio.volume;
        case 'audio_get_duration': return audio.buffer?.duration || audio.duration || 0;
        case 'audio_get_position': return audioPosition();
        case 'audio_set_position': return audioSetPosition(req.seconds);
        case 'window_get_size': return { width: windowState.width, height: windowState.height };
        case 'window_get_position': return { x: windowState.x, y: windowState.y };
        case 'window_get_title': return document.title;
        case 'window_set_size': { const w = Number(req.width) | 0, h = Number(req.height) | 0; if (w <= 0 || h <= 0) return false; if (!windowState.fullscreen) { windowState.width = w; windowState.height = h; applyWindowLayout(); } return true; }
        case 'window_set_position': windowState.x = Number(req.x) | 0; windowState.y = Number(req.y) | 0; return true;
        case 'window_set_title': windowState.title = String(req.title ?? ''); document.title = windowState.title; return true;
        case 'window_is_fullscreen': return windowState.fullscreen;
        case 'window_set_fullscreen': return setWindowFullscreen(!!req.fullscreen);
        case 'window_is_decorated': return windowState.decorated;
        case 'window_set_decorated': windowState.decorated = !!req.decorated; return true;
        case 'window_request_close': return requestExit();
        case 'script_class_index': return findClassIndex(String(req.name ?? ''));
        case 'register_script_instance': registerScriptInstance(Number(req.handle), Number(req.objectId), Number(req.classIndex), null); return true;
        case 'unregister_script_instance': return removeScriptInstanceByHandle(Number(req.handle));
        default: return null;
      }
    } catch (error) { console.warn('[web host] RPC failed', req?.op, error); return null; }
  }

  // ---------------------------------------------------------------------
  // Frame loop (same ordering as RunPlayer)
  // ---------------------------------------------------------------------
  function uiInputNow() { return { mouseX: mouse.x, mouseY: mouse.y, mouseDown: mouse.buttons.has(0), mousePressed: mouse.pressed.has(0), mouseReleased: mouse.released.has(0), chars: uiChars.slice(), keys: uiKeys.slice(), ctrl: heldKeys.has(341) || heldKeys.has(345), shift: heldKeys.has(340) || heldKeys.has(344), alt: heldKeys.has(342) || heldKeys.has(346) }; }
  function clearFrameInput() { pendingChars.length = 0; pendingKeys.length = 0; uiChars.length = 0; uiKeys.length = 0; mouse.pressed.clear(); mouse.released.clear(); }

  function tick(dt, fps) {
    const camera = buildCamera(), viewport = [Math.max(1, windowState.width), Math.max(1, windowState.height)];
    if (ui) ui.update(viewport, camera, uiInputNow(), dt);
    if (scriptsReady) {
      fixedAccumulator = Math.min(fixedAccumulator + dt, 0.25); syncTransformsToWasm();
      if (runtimeReady) { try { runtimeCall('web_phys_step', [0, 0, model.physicsScene()]); } catch (e) { console.warn('[web] physics init failed', e); } }
      let guard = 0, interval = scriptsWasm.web_fixed_interval() || IE.num(projectData.project?.fixedTimestep, 0.02);
      while (fixedAccumulator + 1e-6 >= interval && guard++ < 8 && !pendingSceneSwitch) {
        fixedAccumulator -= interval; if (fixedAccumulator < 0) fixedAccumulator = 0; fixedTime += interval; setScriptTime(dt, fps);
        for (const s of scripts.slice()) { if (s.removed) continue; try { if (!s.started) { s.started = true; scriptsWasm.web_component_call_start(s.handle); } if (!s.removed) scriptsWasm.web_component_call_fixed(s.handle); } catch (e) { console.error('[web] FixedUpdate failed', e); } if (pendingSceneSwitch) break; }
        if (pendingSceneSwitch) break;
        cleanupRemovedScripts(); syncTransformsFromWasm(); stepPhysics(interval); syncTransformsToWasm();
        interval = scriptsWasm.web_fixed_interval() || interval;
      }
      if (pendingSceneSwitch && applySceneSwitch(pendingSceneSwitch)) { fixedAccumulator = 0; setScriptTime(dt, fps); syncTransformsToWasm(); }
      setScriptTime(dt, fps);
      for (const s of scripts.slice()) { if (s.removed) continue; try { if (!s.started) { s.started = true; scriptsWasm.web_component_call_start(s.handle); } if (!s.removed) scriptsWasm.web_component_call_update(s.handle); } catch (e) { console.error('[web] Update failed', e); } if (pendingSceneSwitch) break; }
      if (pendingSceneSwitch) applySceneSwitch(pendingSceneSwitch);
      cleanupRemovedScripts(); syncTransformsFromWasm();
      // Rigidbody owns position/rotation: discard direct Transform writes.
      for (const o of model.objects) { const b = lastBodies.get(o.id); if (o.rigidbody && b) { o.transform.position = b.position.slice(); o.transform.rotation = b.rotation.slice(); } }
    } else stepPhysics(dt);
    updateActions(dt);
    const frameCamera = buildCamera();
    if (renderer) renderer.render(model, frameCamera, Math.max(1, Math.floor(windowState.width * Math.min(devicePixelRatio || 1, 2))), Math.max(1, Math.floor(windowState.height * Math.min(devicePixelRatio || 1, 2))), fixedAccumulator);
    if (ui) ui.draw(viewport, frameCamera);
    model.presentationOverrides.clear();
    clearFrameInput();
  }

  function frame(now) {
    if (!running) return;
    const rawDt = lastFrame > 0 ? (now - lastFrame) / 1000 : 0; lastFrame = now; const dt = IE.clamp(rawDt, 0, 0.1);
    const instant = rawDt > 0.0001 ? 1 / rawDt : 60; fpsSmoothed = fpsSmoothed > 0 ? fpsSmoothed * 0.92 + instant * 0.08 : instant;
    try { tick(dt, fpsSmoothed); } catch (e) { console.error(e); if (!bootErrorShown) toast('运行时错误：' + (e?.message || e), true); }
    requestAnimationFrame(frame);
  }

  window.__IE_WEB_DEBUG__ = {
    state() { return { scriptsReady, runtimeReady, currentScene: currentSceneRef, includedScenes: includedScenes.slice(), scriptClasses: scriptClasses.map((c) => c.name), scriptCount: scripts.length, objectCount: model.objects.length, gpuBatches: renderer?.batchBuffers?.length || 0, uiPanels: ui?.panels?.length || 0, uiWidgets: ui?.widgets?.length || 0, lightCount: model.objects.filter((o) => o.light).length, shadowLayers: renderer?.shadow?.layers || 0, status: running ? 'running' : 'exited', logs: scriptLogs.slice(-20), transforms: model.objects.slice(0, 8).map((o) => ({ name: o.name, transform: o.transform })) }; },
    model, assets, get renderer() { return renderer; }, get ui() { return ui; }, get audio() { return audio; }, get runtimeWasm() { return runtimeWasm; }, get scriptsWasm() { return scriptsWasm; }, playAction, stopAction, handleHostRpc,
  };

  async function start() {
    try {
      renderer = new IE.WebGPURenderer(canvas); await renderer.init(); materials = new IE.MaterialLibrary(model, assets); renderer.materials = materials;
      await materials.prepare(); ui = new IE.UIRuntime(model, assets, uiCanvas);
    } catch (e) { bootFail('WebGPU 无法启动', e?.message || String(e)); return; }
    try { if (initScripts()) createScriptInstances(); } catch (e) { console.error(e); toast('C++ 脚本初始化失败：' + (e?.message || e), true); }
    try { initRuntime(); } catch (e) { console.error(e); toast('物理/动作运行时初始化失败：' + (e?.message || e), true); }
    // Load custom fonts named by UI widgets.
    for (const o of model.objects) if (o.ui && o.ui.fontFile) { const path = IE.resolveAsset(assets, o.ui.fontFile); const family = 'IE_' + path.split('/').pop().replace(/[^a-zA-Z0-9]/g, '_'); await assets.font(path, family); }
    applyWindowLayout();
    try { tick(0, 0); } catch (e) { console.error(e); }
    lastFrame = performance.now(); requestAnimationFrame((now) => { lastFrame = now; requestAnimationFrame(frame); });
  }
  start();
})();
