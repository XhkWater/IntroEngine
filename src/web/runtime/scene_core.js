/* Intro Engine web runtime: scene model, math and material evaluation. */
(function () {
  'use strict';
  const IE = window.IEWeb = window.IEWeb || {};
  const DEG = Math.PI / 180;
  const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
  const V = {
    add: (a, b) => [a[0] + b[0], a[1] + b[1], a[2] + b[2]],
    sub: (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]],
    scale: (a, s) => [a[0] * s, a[1] * s, a[2] * s],
    dot: (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2],
    cross: (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]],
    len: (a) => Math.hypot(a[0], a[1], a[2]),
    norm: (a) => { const l = Math.hypot(a[0], a[1], a[2]); return l > 1e-10 ? [a[0] / l, a[1] / l, a[2] / l] : [0, 0, 1]; },
  };
  IE.V = V;
  IE.clamp = clamp;
  IE.DEG = DEG;

  function mat4Identity() { return new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]); }
  function mat4Multiply(a, b) {
    const o = new Float32Array(16);
    for (let c = 0; c < 4; ++c) for (let r = 0; r < 4; ++r) {
      o[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
    }
    return o;
  }
  function mat4FromTransform(t) {
    const p = t.position || [0, 0, 0], r = t.rotation || [0, 0, 0], s = t.scale || [1, 1, 1];
    const x = r[0] * DEG, y = r[1] * DEG, z = r[2] * DEG;
    const sx = Math.sin(x), cx = Math.cos(x), sy = Math.sin(y), cy = Math.cos(y), sz = Math.sin(z), cz = Math.cos(z);
    return new Float32Array([
      cz * cy * s[0], sz * cy * s[0], -sy * s[0], 0,
      (cz * sy * sx - sz * cx) * s[1], (sz * sy * sx + cz * cx) * s[1], cy * sx * s[1], 0,
      (cz * sy * cx + sz * sx) * s[2], (sz * sy * cx - cz * sx) * s[2], cy * cx * s[2], 0,
      p[0], p[1], p[2], 1,
    ]);
  }
  IE.mat4 = { identity: mat4Identity, multiply: mat4Multiply, fromTransform: mat4FromTransform };

  function mat4InverseAffine(m) {
    const a = [m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]];
    const det = a[0] * (a[4] * a[8] - a[5] * a[7]) - a[1] * (a[3] * a[8] - a[5] * a[6]) + a[2] * (a[3] * a[7] - a[4] * a[6]);
    if (Math.abs(det) < 1e-12) return mat4Identity();
    const inv = [a[4] * a[8] - a[5] * a[7], a[2] * a[7] - a[1] * a[8], a[1] * a[5] - a[2] * a[4],
      a[5] * a[6] - a[3] * a[8], a[0] * a[8] - a[2] * a[6], a[2] * a[3] - a[0] * a[5],
      a[3] * a[7] - a[4] * a[6], a[1] * a[6] - a[0] * a[7], a[0] * a[4] - a[1] * a[3]].map((v) => v / det);
    const o = mat4Identity();
    o[0] = inv[0]; o[1] = inv[1]; o[2] = inv[2]; o[4] = inv[3]; o[5] = inv[4]; o[6] = inv[5]; o[8] = inv[6]; o[9] = inv[7]; o[10] = inv[8];
    o[12] = -(inv[0] * m[12] + inv[1] * m[13] + inv[2] * m[14]);
    o[13] = -(inv[3] * m[12] + inv[4] * m[13] + inv[5] * m[14]);
    o[14] = -(inv[6] * m[12] + inv[7] * m[13] + inv[8] * m[14]);
    return o;
  }
  function decomposeAffine(m) {
    let c0 = [m[0], m[1], m[2]], c1 = [m[4], m[5], m[6]], c2 = [m[8], m[9], m[10]];
    let sx = V.len(c0), sy = V.len(c1), sz = V.len(c2);
    if (V.dot(V.cross(c0, c1), c2) < 0) { sx = -sx; c0 = V.scale(c0, -1); }
    const n0 = V.norm(c0), n1 = V.norm(c1), n2 = V.norm(c2), sinY = clamp(-n0[2], -1, 1);
    let ex, ey, ez;
    if (Math.abs(sinY) < 0.999999) { ey = Math.asin(sinY); ex = Math.atan2(n1[2], n2[2]); ez = Math.atan2(n0[1], n0[0]); }
    else { ey = Math.sign(sinY) * Math.PI / 2; ex = Math.atan2(-n2[1], n1[1]); ez = 0; }
    return { position: [m[12], m[13], m[14]], rotation: [ex / DEG, ey / DEG, ez / DEG], scale: [sx, sy, sz] };
  }
  IE.mat4.inverseAffine = mat4InverseAffine;

  function num(v, fallback) { return Number.isFinite(Number(v)) ? Number(v) : fallback; }
  function vec3(v, fallback) {
    if (Array.isArray(v) && v.length >= 3) return [num(v[0], fallback[0]), num(v[1], fallback[1]), num(v[2], fallback[2])];
    if (v && typeof v === 'object') return [num(v.x, fallback[0]), num(v.y, fallback[1]), num(v.z, fallback[2])];
    return fallback.slice();
  }
  function vec2(v, fallback) {
    if (Array.isArray(v) && v.length >= 2) return [num(v[0], fallback[0]), num(v[1], fallback[1])];
    return fallback.slice();
  }
  IE.num = num; IE.vec3 = vec3; IE.vec2 = vec2;

  const LIGHT_TYPES = { Directional: 0, Point: 1, Spot: 2, Area: 3 };
  const SHADOW_TYPES = { 'No Shadows': 0, NoShadows: 0, 'Hard Shadows': 1, HardShadows: 1, 'Soft Shadows': 2, SoftShadows: 2 };
  const UI_TYPES = { UIImage: 0, UIText: 1, UIButton: 2, UICheckbox: 3, UISlider: 4, UIInputField: 5, UIPanel: 6 };
  IE.LIGHT_TYPES = LIGHT_TYPES; IE.SHADOW_TYPES = SHADOW_TYPES; IE.UI_TYPES = UI_TYPES;

  function normalizeCollider(raw) {
    const c = raw && typeof raw === 'object' ? raw : {};
    const shape = typeof c.shape === 'number' ? c.shape : ({ Auto: 0, Box: 1, Capsule: 2 }[c.shape] ?? 0);
    const dir = typeof c.capsuleDirection === 'number' ? c.capsuleDirection : ({ X: 0, Y: 1, Z: 2 }[c.capsuleDirection] ?? 1);
    return {
      isTrigger: !!c.isTrigger, friction: num(c.friction, 0.5), bounciness: clamp(num(c.bounciness, 0), 0, 1), shape,
      boxPosition: vec3(c.boxPosition, [0, 0, 0]), boxRotation: vec3(c.boxRotation, [0, 0, 0]),
      boxScale: vec3(c.boxScale, [1, 1, 1]), capsulePosition: vec3(c.capsulePosition, [0, 0, 0]),
      capsuleRadius: Math.max(0.001, num(c.capsuleRadius, 0.5)), capsuleHeight: Math.max(0, num(c.capsuleHeight, 2)), capsuleDirection: dir,
    };
  }

  function defaultUi(rawType) {
    const type = typeof rawType === 'number' ? rawType : (UI_TYPES[rawType] ?? 0);
    const size = [[100, 100], [240, 120], [160, 44], [28, 28], [200, 28], [240, 44], [960, 540]][type];
    return {
      type, visible: true, hud: false, hudAnchor: 0, layer: 0, hudDesignSize: [1920, 1080], panelSize: [960, 540],
      textRectTopLeft: [-240, 60], textRectBottomRight: [240, -60], imageFile: '', text: '', placeholder: '', fontFile: '', inputText: '',
      fontSize: 32, backgroundColor: [0, 0, 0, 0], textColor: [245, 247, 250, 255], hoverColor: [59, 130, 246, 255],
      pressedColor: [37, 99, 235, 255], accentColor: [96, 165, 250, 255], cornerRadius: 14, padding: 16, opacity: 1,
      checked: false, value: 0, minValue: 0, maxValue: 1, step: 0, multiline: false, password: false, maxLength: 128, showValue: true,
      _logical: size,
    };
  }

  function normalizeUi(raw) {
    if (!raw || typeof raw !== 'object') return null;
    const ui = Object.assign(defaultUi(raw.type), raw);
    ui.type = typeof ui.type === 'number' ? ui.type : (UI_TYPES[ui.type] ?? 0);
    for (const key of ['backgroundColor', 'textColor', 'hoverColor', 'pressedColor', 'accentColor']) {
      const c = raw[key];
      ui[key] = Array.isArray(c) && c.length >= 4 ? [num(c[0], 0), num(c[1], 0), num(c[2], 0), num(c[3], 255)] : defaultUi(ui.type)[key];
    }
    ui.hudDesignSize = vec2(ui.hudDesignSize, [1920, 1080]);
    ui.panelSize = vec2(ui.panelSize, [960, 540]);
    ui.textRectTopLeft = vec2(ui.textRectTopLeft, [-240, 60]);
    ui.textRectBottomRight = vec2(ui.textRectBottomRight, [240, -60]);
    return ui;
  }

  class SceneModel {
    constructor(projectData) {
      this.projectData = projectData;
      this.project = projectData.project || {};
      this.scene = projectData.scene || {};
      this.objects = [];
      this.objectMap = new Map();
      this.collections = new Map();
      this.actions = Array.isArray(this.scene.actions) ? this.scene.actions : [];
      this.rootCollection = Number.isFinite(this.scene.rootCollection) ? this.scene.rootCollection : 1;
      this.nextObjectId = 1;
      this.nextCollectionId = 1;
      this.geometryRevision = 1;
      this.visibleRevision = 1;
      this.assetRevision = 1;
      this.presentationOverrides = new Map();
      for (const raw of Array.isArray(this.scene.collections) ? this.scene.collections : []) {
        if (!raw || !Number.isFinite(raw.id)) continue;
        this.collections.set(raw.id, raw);
        this.nextCollectionId = Math.max(this.nextCollectionId, raw.id + 1);
      }
      if (!this.collections.has(this.rootCollection)) this.collections.set(this.rootCollection, { id: this.rootCollection, name: '场景集合', parent: null });
      for (const raw of Array.isArray(this.scene.objects) ? this.scene.objects : []) {
        if (!raw || !Number.isFinite(raw.id)) continue;
        this.objects.push(this.normalizeObject(raw));
      }
      for (const o of this.objects) {
        this.objectMap.set(o.id, o);
        this.nextObjectId = Math.max(this.nextObjectId, o.id + 1);
      }
    }

    // Replaces the live document in place so renderer / UI / material objects
    // that hold this model reference follow an IE::Scene::SwitchTo call.
    loadScene(scene) {
      this.scene = scene || {};
      this.objects = [];
      this.objectMap = new Map();
      this.collections = new Map();
      this.actions = Array.isArray(this.scene.actions) ? this.scene.actions : [];
      this.rootCollection = Number.isFinite(this.scene.rootCollection) ? this.scene.rootCollection : 1;
      this.nextObjectId = 1;
      this.nextCollectionId = 1;
      this.presentationOverrides = new Map();
      for (const raw of Array.isArray(this.scene.collections) ? this.scene.collections : []) {
        if (!raw || !Number.isFinite(raw.id)) continue;
        this.collections.set(raw.id, raw);
        this.nextCollectionId = Math.max(this.nextCollectionId, raw.id + 1);
      }
      if (!this.collections.has(this.rootCollection)) this.collections.set(this.rootCollection, { id: this.rootCollection, name: '场景集合', parent: null });
      for (const raw of Array.isArray(this.scene.objects) ? this.scene.objects : []) {
        if (!raw || !Number.isFinite(raw.id)) continue;
        this.objects.push(this.normalizeObject(raw));
      }
      for (const o of this.objects) {
        this.objectMap.set(o.id, o);
        this.nextObjectId = Math.max(this.nextObjectId, o.id + 1);
      }
      this.geometryRevision++;
      this.visibleRevision++;
      this.assetRevision++;
    }

    normalizeObject(raw) {
      const t = raw.transform || {};
      raw.transform = { position: vec3(t.position, [0, 0, 0]), rotation: vec3(t.rotation, [0, 0, 0]), scale: vec3(t.scale, [1, 1, 1]) };
      raw.parent = Number.isFinite(raw.parent) ? raw.parent : null;
      raw.collection = Number.isFinite(raw.collection) ? raw.collection : (raw.parent != null && this.objectMap.get(raw.parent)?.collection) || this.rootCollection;
      raw.components = Array.isArray(raw.components) ? raw.components : ['Transform'];
      raw.visible = raw.visible !== false;
      raw.meshRenderers = Array.isArray(raw.meshRenderers) ? raw.meshRenderers.map((r) => Object.assign({ id: 'Material', materialFile: '', materialMode: 'Realtime', faces: null }, r || {})) : [];
      if (raw.mesh) {
        raw.mesh.vertices = Array.isArray(raw.mesh.vertices) ? raw.mesh.vertices : [];
        raw.mesh.polygons = Array.isArray(raw.mesh.polygons) ? raw.mesh.polygons : [];
        raw.mesh.uvs = Array.isArray(raw.mesh.uvs) ? raw.mesh.uvs : [];
        raw.mesh.smoothShading = !!raw.mesh.smoothShading;
        raw.mesh.autoSmoothAngle = num(raw.mesh.autoSmoothAngle, 180);
      }
      if (raw.light) {
        const l = raw.light;
        l.type = typeof l.type === 'number' ? l.type : (LIGHT_TYPES[l.type] ?? 1);
        l.shadowType = typeof l.shadowType === 'number' ? l.shadowType : (SHADOW_TYPES[l.shadowType] ?? 0);
        l.mode = typeof l.mode === 'number' ? l.mode : ({ Realtime: 0, Mixed: 1, Baked: 2 }[l.mode] ?? 0);
        l.areaShape = typeof l.areaShape === 'number' ? l.areaShape : ({ Rectangle: 0, Disc: 1 }[l.areaShape] ?? 0);
        l.color = vec3(l.color, [1, 1, 1]);
        for (const [k, d] of Object.entries({ intensity: 1, indirectMultiplier: 1, range: 10, spotAngle: 45, innerSpotAngle: 20, areaWidth: 1, areaHeight: 1, areaRadius: 1, shadowStrength: 1, shadowBias: 0.5, shadowNormalBias: 0.5, shadowNearPlane: 0.1 })) l[k] = num(l[k], d);
      }
      if (raw.camera) {
        const c = raw.camera;
        c.projection = typeof c.projection === 'number' ? c.projection : (c.projection === 'Orthographic' ? 1 : 0);
        c.backgroundColor = vec3(c.backgroundColor, [0.192, 0.302, 0.475]);
        for (const [k, d] of Object.entries({ fieldOfView: 60, orthographicSize: 5, nearClipPlane: 0.3, farClipPlane: 1000 })) c[k] = num(c[k], d);
        c.rect = Object.assign({ x: 0, y: 0, width: 1, height: 1 }, c.rect || {});
      }
      if (raw.collider) raw.collider = normalizeCollider(raw.collider);
      raw.extraColliders = Array.isArray(raw.extraColliders) ? raw.extraColliders.map(normalizeCollider) : [];
      if (raw.rigidbody) raw.rigidbody = Object.assign({ mass: 1, drag: 0, angularDrag: 0.05, useGravity: true, interpolate: false }, raw.rigidbody);
      raw.ui = normalizeUi(raw.ui);
      raw.bones = Array.isArray(raw.bones) ? raw.bones.map((b) => ({ name: b.name || '', parent: num(b.parent, -1), head: vec3(b.head, [0, 0, 0]), tail: vec3(b.tail, [0, 0, 1]), rotation: vec3(b.rotation, [0, 0, 0]) })) : [];
      return raw;
    }

    objectById(id) { return this.objectMap.get(Number(id)) || null; }
    collectionSubtree(id) {
      const set = new Set([id]);
      let changed = true;
      while (changed) { changed = false; for (const c of this.collections.values()) if (c.parent != null && set.has(c.parent) && !set.has(c.id)) { set.add(c.id); changed = true; } }
      return set;
    }
    findObject(name, collectionId) {
      const ids = collectionId != null && collectionId >= 0 ? this.collectionSubtree(collectionId) : null;
      return this.objects.find((o) => o.name === name && (!ids || ids.has(o.collection))) || null;
    }
    uniqueObjectName(base) {
      let name = base || 'Object', i = 1;
      while (this.objects.some((o) => o.name === name)) name = `${base} (${++i})`;
      return name;
    }
    isVisible(o) {
      let cur = o, guard = 0;
      while (cur && guard++ < 4096) { if (cur.visible === false) return false; cur = cur.parent != null ? this.objectById(cur.parent) : null; }
      return true;
    }
    worldMatrix(o, usePresentation = true) {
      if (!o) return mat4Identity();
      const transform = usePresentation && this.presentationOverrides.get(o.id) || o.transform;
      let m = mat4FromTransform(transform);
      const parent = o.parent != null ? this.objectById(o.parent) : null;
      if (parent) m = mat4Multiply(this.worldMatrix(parent, usePresentation), m);
      return m;
    }
    defaultCamera() {
      const requested = this.scene.defaultCamera != null ? this.objectById(this.scene.defaultCamera) : null;
      return requested && requested.camera ? requested : (this.objects.find((o) => o.camera) || null);
    }
    deleteObjectRecursive(id) {
      const o = this.objectById(id); if (!o) return false;
      for (const child of this.objects.filter((c) => c.parent === id).map((c) => c.id)) this.deleteObjectRecursive(child);
      this.objectMap.delete(id); const at = this.objects.indexOf(o); if (at >= 0) this.objects.splice(at, 1);
      this.geometryRevision++; this.visibleRevision++; return true;
    }
    createCollection(name, parentId) {
      const id = this.nextCollectionId++; this.collections.set(id, { id, name: name || '集合', parent: parentId != null && parentId >= 0 ? parentId : null }); return id;
    }
    defaultObject(id, name, parentId, collectionId) {
      const parent = parentId >= 0 ? this.objectById(parentId) : null;
      return this.normalizeObject({ id, name: this.uniqueObjectName(name || 'Object'), type: 'Empty', parent: parentId >= 0 ? parentId : null,
        collection: collectionId >= 0 ? collectionId : (parent ? parent.collection : this.rootCollection), components: ['Transform'],
        transform: { position: [0, 0, 0], rotation: [0, 0, 0], scale: [1, 1, 1] }, meshRenderers: [], scripts: [] });
    }
    addObject(o) { this.objects.push(o); this.objectMap.set(o.id, o); this.geometryRevision++; return o; }
    setParent(objectId, parentId, keepWorld = true) {
      const o = this.objectById(objectId); if (!o) return false;
      parentId = Number(parentId) >= 0 ? Number(parentId) : -1; if (parentId === objectId) return false;
      if (parentId >= 0) { let cur = this.objectById(parentId), guard = 0; while (cur && guard++ < 4096) { if (cur.id === objectId) return false; cur = cur.parent != null ? this.objectById(cur.parent) : null; } }
      const before = this.worldMatrix(o);
      o.parent = parentId >= 0 ? parentId : null;
      if (parentId >= 0) o.collection = this.objectById(parentId).collection;
      if (keepWorld) { const parent = parentId >= 0 ? this.objectById(parentId) : null; const local = parent ? mat4Multiply(mat4InverseAffine(this.worldMatrix(parent)), before) : before; o.transform = decomposeAffine(local); }
      this.geometryRevision++; this.visibleRevision++; return true;
    }

    physicsScene(includeActions = false) {
      const objects = this.objects.map((o) => ({
        id: o.id, name: o.name, parent: o.parent, collection: o.collection, transform: o.transform, mesh: o.mesh,
        collider: o.collider || null, extraColliders: o.extraColliders || [], rigidbody: o.rigidbody || null,
        bones: (o.bones || []).map((b) => ({ rotation: b.rotation })),
      }));
      return JSON.stringify({ objects, actions: includeActions ? this.actions : undefined });
    }

    markGeometryChanged() { this.geometryRevision++; this.visibleRevision++; }
  }
  IE.SceneModel = SceneModel;

  // ---------------------------------------------------------------------
  // Material graph evaluation (port of shaders/material/material_eval.comp)
  // ---------------------------------------------------------------------
  const P = {
    in0: 0, in1: 1, in2: 2, in3: 3, in4: 4, colorA: 5, colorB: 8, colorC: 11, mode: 14,
    rampMode: 15, rampStops: 16, rampPos: 17, rampColor: 21, imageInterp: 33,
  };
  function defaultParams(type) {
    const p = new Array(36).fill(0);
    const setColor = (slot, r, g, b) => { p[slot] = r; p[slot + 1] = g; p[slot + 2] = b; };
    if (type === 1) { p[1] = 1; p[2] = 1; }
    else if (type === 2) { p[0] = 2.35; p[1] = 3.6; p[2] = 0.55; p[3] = 0.28; }
    else if (type === 3) { p[0] = 8; p[1] = 0.9; }
    else if (type === 4) { p[0] = 4; p[1] = 1.2; p[2] = 2; }
    else if (type === 5) { p[0] = 8; setColor(5, 0.055, 0.075, 0.105); setColor(8, 0.82, 0.76, 0.66); }
    else if (type === 6) { p[0] = 0.5; p[16] = 4; p[17] = 0.30; p[18] = 0.43; p[19] = 0.56; p[20] = 0.71; setColor(21, 0.035, 0.180, 0.205); setColor(24, 0.060, 0.390, 0.380); setColor(27, 0.720, 0.315, 0.125); setColor(30, 0.980, 0.690, 0.370); }
    else if (type === 7) { p[0] = 0.5; setColor(5, 0.80, 0.30, 0.13); setColor(8, 0.06, 0.34, 0.37); }
    else if (type === 8) { p[0] = 0.5; p[1] = 0.5; }
    else if (type === 9) { p[0] = 0.5; p[1] = 0.42; p[2] = 0.055; }
    else if (type === 10) { setColor(5, 0.78, 0.37, 0.16); p[0] = 0.44; p[1] = 0.36; }
    else if (type === 11) { p[0] = 0.5; }
    return p;
  }
  function defaultGraph() {
    const node = (id, type, x, y, changes) => { const params = defaultParams(type); if (changes) for (const [i, v] of Object.entries(changes)) params[Number(i)] = v; return { id, type, x, y, params }; };
    return { version: 1, nodes: [node(1, 0, 24, 182), node(2, 2, 246, 54), node(3, 6, 468, 48), node(4, 9, 468, 248), node(5, 10, 690, 150), node(6, 11, 912, 262)],
      links: [{ fromNode: 1, fromPin: 0, toNode: 2, toPin: 0 }, { fromNode: 2, fromPin: 0, toNode: 3, toPin: 0 }, { fromNode: 3, fromPin: 0, toNode: 5, toPin: 0 },
        { fromNode: 2, fromPin: 0, toNode: 4, toPin: 0 }, { fromNode: 4, fromPin: 0, toNode: 5, toPin: 5 }, { fromNode: 5, fromPin: 0, toNode: 6, toPin: 0 }] };
  }

  const fract = (x) => x - Math.floor(x);
  function hash21(x, y) { const p = [fract(x * 0.1031), fract(y * 0.1031), fract(x * 0.1031)]; const d = p[0] * (p[1] + 33.33) + p[1] * (p[2] + 33.33) + p[2] * (p[0] + 33.33); p[0] += d; p[1] += d; p[2] += d; return fract((p[0] + p[1]) * p[2]); }
  function hash22(x, y) { let p = [fract(x * 0.1031), fract(y * 0.1030), fract(x * 0.0973)]; const d = p[0] * (p[1] + 33.33) + p[1] * (p[2] + 33.33) + p[2] * (p[0] + 33.33); p = p.map((v) => v + d); return [fract((p[0] + p[0]) * p[2]), fract((p[1] + p[1]) * p[1])]; }
  function valueNoise(x, y) {
    const ix = Math.floor(x), iy = Math.floor(y), fx = x - ix, fy = y - iy;
    const ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
    const a = hash21(ix, iy), b = hash21(ix + 1, iy), c = hash21(ix, iy + 1), d = hash21(ix + 1, iy + 1);
    return (a + (b - a) * ux) + ((c + (d - c) * ux) - (a + (b - a) * ux)) * uy;
  }
  function fbm(x, y, detail, roughness, distortion) {
    let qx = x, qy = y;
    if (distortion > 0.0001) {
      const wx = valueNoise(x * 1.73 + 11.3, y * 1.73 + 5.1) - 0.5;
      const wy = valueNoise(x * 1.73 + 3.7, y * 1.73 + 37.9) - 0.5;
      qx += wx * distortion; qy += wy * distortion;
    }
    let sum = 0, norm = 0, amp = 0.5;
    for (let o = 0; o < 8; ++o) {
      const weight = clamp(detail - o, 0, 1); if (weight <= 0.0001) break;
      sum += weight * amp * valueNoise(qx, qy); norm += weight * amp;
      qx = qx * 2.03 + 17.3; qy = qy * 2.03 + 9.1; amp *= roughness;
    }
    return norm > 0 ? sum / norm : 0;
  }
  const cosinePalette = (t) => [0.5 + 0.5 * Math.cos(2 * Math.PI * t), 0.5 + 0.5 * Math.cos(2 * Math.PI * (t + 0.33)), 0.5 + 0.5 * Math.cos(2 * Math.PI * (t + 0.67))];
  function mix3(a, b, t) { return [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t]; }
  function blendColor(a, b, factor, mode) {
    let c = b;
    if (mode === 1) c = a.map((v, i) => v * b[i]);
    else if (mode === 2) c = a.map((v, i) => v + b[i]);
    else if (mode === 3) c = a.map((v, i) => 1 - (1 - v) * (1 - b[i]));
    else if (mode === 4) c = a.map((v, i) => v < 0.5 ? 2 * v * b[i] : 1 - 2 * (1 - v) * (1 - b[i]));
    return mix3(a, c, clamp(factor, 0, 1));
  }
  function evalMath(a, b, mode) {
    if (mode === 1) return a - b; if (mode === 2) return a * b; if (mode === 3) return Math.abs(b) < 1e-6 ? 0 : a / b;
    if (mode === 4) return Math.pow(Math.max(a, 0), b); if (mode === 5) return Math.min(a, b); if (mode === 6) return Math.max(a, b);
    if (mode === 7) return Math.sin(a); if (mode === 8) return Math.cos(a); if (mode === 9) return Math.abs(a); return a + b;
  }
  function evalRamp(params, factor) {
    const stops = clamp(Math.round(params[P.rampStops] || 4), 2, 4), mode = Math.round(params[P.rampMode] || 0);
    const pos = [params[17], params[18], params[19], params[20]], colors = [0, 1, 2, 3].map((i) => [params[21 + i * 3], params[22 + i * 3], params[23 + i * 3]]);
    const f = clamp(factor, 0, 1);
    if (f <= pos[0]) return colors[0]; if (f >= pos[stops - 1]) return colors[stops - 1];
    for (let i = 1; i < stops; ++i) if (f < pos[i]) { let t = clamp((f - pos[i - 1]) / Math.max(pos[i] - pos[i - 1], 0.0001), 0, 1); if (mode === 1) t = t * t * (3 - 2 * t); else if (mode === 2) t = 0; return mix3(colors[i - 1], colors[i], t); }
    return colors[stops - 1];
  }
  function axisIndex(coord, size, extension) {
    if (extension === 1 || extension === 2) return clamp(coord, 0, size - 1);
    if (extension === 3) { const period = size * 2, m = ((coord % period) + period) % period; return m < size ? m : period - 1 - m; }
    return ((coord % size) + size) % size;
  }
  function sampleImage(img, uv, extension, interpolation) {
    if (!img) return [1, 0, 1, 1];
    const w = img.width, h = img.height, data = img.data;
    if (extension === 2 && (uv[0] < 0 || uv[0] > 1 || uv[1] < 0 || uv[1] > 1)) return [0, 0, 0, 0];
    const fetchTexel = (x, y) => { const i = (y * w + x) * 4; return [data[i] / 255, data[i + 1] / 255, data[i + 2] / 255, data[i + 3] / 255]; };
    const fx = uv[0] * w - 0.5, fy = (1 - uv[1]) * h - 0.5;
    if (interpolation === 2) return fetchTexel(axisIndex(Math.floor(fx + 0.5), w, extension), axisIndex(Math.floor(fy + 0.5), h, extension));
    const x0 = Math.floor(fx), y0 = Math.floor(fy), tx = fx - x0, ty = fy - y0;
    if (interpolation === 1) {
      const wx = [-0.5 * tx ** 3 + tx ** 2 - 0.5 * tx, 1.5 * tx ** 3 - 2.5 * tx ** 2 + 1, -1.5 * tx ** 3 + 2 * tx ** 2 + 0.5 * tx, 0.5 * tx ** 3 - 0.5 * tx ** 2];
      const wy = [-0.5 * ty ** 3 + ty ** 2 - 0.5 * ty, 1.5 * ty ** 3 - 2.5 * ty ** 2 + 1, -1.5 * ty ** 3 + 2 * ty ** 2 + 0.5 * ty, 0.5 * ty ** 3 - 0.5 * ty ** 2];
      const sum = [0, 0, 0, 0];
      for (let j = 0; j < 4; ++j) { const sy = axisIndex(y0 + j - 1, h, extension); for (let k = 0; k < 4; ++k) { const c = fetchTexel(axisIndex(x0 + k - 1, w, extension), sy), wgt = wx[k] * wy[j]; for (let ch = 0; ch < 4; ++ch) sum[ch] += c[ch] * wgt; } }
      return sum.map((v) => clamp(v, 0, 1));
    }
    const c00 = fetchTexel(axisIndex(x0, w, extension), axisIndex(y0, h, extension));
    const c10 = fetchTexel(axisIndex(x0 + 1, w, extension), axisIndex(y0, h, extension));
    const c01 = fetchTexel(axisIndex(x0, w, extension), axisIndex(y0 + 1, h, extension));
    const c11 = fetchTexel(axisIndex(x0 + 1, w, extension), axisIndex(y0 + 1, h, extension));
    const a = c00.map((v, i) => v + (c10[i] - v) * tx), b = c01.map((v, i) => v + (c11[i] - v) * tx);
    return a.map((v, i) => v + (b[i] - v) * ty);
  }

  class GraphEvaluator {
    constructor(graph, images) {
      this.nodes = graph.nodes; this.links = graph.links; this.images = images || {};
      this.byId = new Map(this.nodes.map((n, i) => [n.id, i]));
      this.linkAt = new Map();
      for (const l of this.links) this.linkAt.set(`${this.byId.get(l.toNode)}:${l.toPin}`, l);
      this.outputNode = this.nodes.findIndex((n) => n.type === 11);
      this.surfaceNode = -1; this.bumpNode = -1;
      if (this.outputNode >= 0) {
        const link = this.linkAt.get(`${this.outputNode}:0`);
        if (link) this.surfaceNode = this.byId.get(link.fromNode) ?? -1;
      }
      if (this.surfaceNode >= 0) {
        const bump = this.linkAt.get(`${this.surfaceNode}:5`);
        if (bump) this.bumpNode = this.byId.get(bump.fromNode) ?? -1;
      }
      for (const n of this.nodes) { if (!Array.isArray(n.params) || n.params.length !== 36) { n.params = defaultParams(n.type); } }
    }
    input(i, pin, fallback, outs) {
      const l = this.linkAt.get(`${i}:${pin}`); if (!l) return fallback;
      const fi = this.byId.get(l.fromNode); if (fi == null) return fallback;
      return outs[fi]?.[l.fromPin] || fallback;
    }
    colorFallback(n, slot) { return [n.params[slot], n.params[slot + 1], n.params[slot + 2], 1]; }
    eval(uv) {
      const outs = this.nodes.map(() => Array.from({ length: 6 }, () => [0, 0, 0, 0]));
      const surface = [uv[0], uv[1], 0, 1];
      for (let i = 0; i < this.nodes.length; ++i) {
        const n = this.nodes[i], p = n.params, type = n.type, out = outs[i];
        const get = (pin, fb) => this.input(i, pin, fb, outs);
        if (type === 0) { out[0] = surface.slice(); out[1] = surface.slice(); }
        else if (type === 1) {
          const v = get(0, surface), a = p[0] * DEG, cs = Math.cos(a), sn = Math.sin(a);
          let qx = (v[0] - 0.5) * cs - (v[1] - 0.5) * sn, qy = (v[0] - 0.5) * sn + (v[1] - 0.5) * cs;
          qx = qx * p[1] + 0.5 + p[3]; qy = qy * p[2] + 0.5 + p[4]; out[0] = [qx, qy, v[2], 1]; out[1] = out[0].slice();
        } else if (type === 2) {
          const v = get(0, surface), scale = get(1, [p[0], 0, 0, 0])[0], detail = clamp(get(2, [p[1], 0, 0, 0])[0], 0, 8), rough = clamp(get(3, [p[2], 0, 0, 0])[0], 0, 1), dist = get(4, [p[3], 0, 0, 0])[0];
          const fac = clamp(fbm(v[0] * Math.max(scale, 0.0001), v[1] * Math.max(scale, 0.0001), detail, rough, dist), 0, 1);
          out[0] = [fac, fac, fac, 1]; out[1] = [fac, fac, fac, 1];
        } else if (type === 3) {
          const v = get(0, surface), scale = Math.max(get(1, [p[0], 0, 0, 0])[0], 0.0001), rnd = clamp(get(2, [p[1], 0, 0, 0])[0], 0, 1);
          const x = v[0] * scale, y = v[1] * scale, bx = Math.floor(x), by = Math.floor(y), fx = x - bx, fy = y - by;
          let best = 8, cell = [0.5, 0.5, 0.5];
          for (let oy = -1; oy <= 1; ++oy) for (let ox = -1; ox <= 1; ++ox) {
            const h = hash22(bx + ox, by + oy), dx = ox + 0.5 + rnd * (h[0] - 0.5) - fx, dy = oy + 0.5 + rnd * (h[1] - 0.5) - fy, d = dx * dx + dy * dy;
            if (d < best) { best = d; cell = cosinePalette(hash21(bx + ox + 19.7, by + oy + 71.3)); }
          }
          const dv = clamp(Math.sqrt(best), 0, 1); out[0] = [dv, dv, dv, 1]; out[1] = [cell[0], cell[1], cell[2], 1];
        } else if (type === 4) {
          const v = get(0, surface), scale = Math.max(get(1, [p[0], 0, 0, 0])[0], 0.0001), dist = get(2, [p[1], 0, 0, 0])[0], detail = clamp(get(3, [p[2], 0, 0, 0])[0], 0, 8);
          const coord = Math.round(p[P.mode]) === 1 ? Math.hypot(v[0] - 0.5, v[1] - 0.5) : v[0] + 0.35 * v[1];
          const wob = fbm(v[0] * 2.3 + 3.1, v[1] * 2.3 + 7.7, 2 + detail * 0.5, 0.5, 0) - 0.5;
          const fac = 0.5 + 0.5 * Math.sin(coord * scale * 2 * Math.PI + wob * dist * 4); out[0] = [fac, fac, fac, 1]; out[1] = [fac, fac, fac, 1];
        } else if (type === 5) {
          const v = get(0, surface), scale = Math.max(get(1, [p[0], 0, 0, 0])[0], 0.0001);
          const sum = Math.floor(v[0] * scale) + Math.floor(v[1] * scale) + Math.floor(v[2] * scale), parity = Math.abs(sum) % 2;
          const ca = get(2, this.colorFallback(n, P.colorA)), cb = get(3, this.colorFallback(n, P.colorB)), c = parity < 0.5 ? ca : cb;
          out[0] = [c[0], c[1], c[2], 1]; out[1] = [1 - parity, 1 - parity, 1 - parity, 1];
        } else if (type === 6) {
          const c = evalRamp(p, get(0, [p[0], 0, 0, 0])[0]); out[0] = [c[0], c[1], c[2], 1]; out[1] = out[0].slice();
        } else if (type === 7) {
          const factor = get(0, [p[0], 0, 0, 0])[0], a = get(1, this.colorFallback(n, P.colorA)), b = get(2, this.colorFallback(n, P.colorB)), c = blendColor(a.slice(0, 3), b.slice(0, 3), factor, Math.round(p[P.mode]));
          out[0] = [c[0], c[1], c[2], 1]; out[1] = out[0].slice();
        } else if (type === 8) {
          const r = evalMath(get(0, [p[0], 0, 0, 0])[0], get(1, [p[1], 0, 0, 0])[0], Math.round(p[P.mode])); out[0] = [r, r, r, 1]; out[1] = [r, r, r, 1];
        } else if (type === 12) {
          const img = this.images[n.image];
          if (!img) { out[0] = [1, 0, 1, 1]; out[1] = [0, 0, 0, 1]; out[2] = [1, 1, 1, 1]; out[3] = [0, 0, 0, 1]; out[4] = [1, 1, 1, 1]; out[5] = [0, 0, 0, 1]; }
          else {
            const texel = sampleImage(img, get(0, surface), Math.round(p[P.mode]), Math.round(p[P.imageInterp] || 0));
            const f = texel[0] * 0.2126 + texel[1] * 0.7152 + texel[2] * 0.0722;
            out[0] = [texel[0], texel[1], texel[2], 1]; out[1] = [f, f, f, 1]; out[2] = [texel[0], texel[0], texel[0], 1]; out[3] = [texel[1], texel[1], texel[1], 1]; out[4] = [texel[2], texel[2], texel[2], 1]; out[5] = [texel[3], texel[3], texel[3], 1];
          }
        } else if (type === 9) { out[0] = [0, 0, 1, 1]; out[1] = [0, 0, 1, 1]; }
        else if (type === 10) { out[0] = [1, 1, 1, 1]; out[1] = [1, 1, 1, 1]; }
      }
      return { outs, surface: this.surfaceNode, bump: this.bumpNode };
    }
    surfaceValues(uv, ev) {
      ev = ev || this.eval(uv); const s = ev.surface;
      if (s < 0) return { base: [0.16, 0.17, 0.20], metallic: 0, roughness: 0.45, emission: [0, 0, 0] };
      const n = this.nodes[s], p = n.params, get = (pin, fb) => this.input(s, pin, fb, ev.outs);
      return {
        base: clamp3(get(0, this.colorFallback(n, P.colorA)).slice(0, 3)),
        metallic: clamp(get(1, [p[0], 0, 0, 0])[0], 0, 1),
        roughness: clamp(get(2, [p[1], 0, 0, 0])[0], 0.035, 1),
        emissionColor: clamp3(get(3, this.colorFallback(n, P.colorB)).slice(0, 3)),
        emissionStrength: Math.max(get(4, [p[2], 0, 0, 0])[0], 0),
        bump: ev.bump,
      };
    }
  }
  function clamp3(c) { return [clamp(c[0], 0, 1), clamp(c[1], 0, 1), clamp(c[2], 0, 1)]; }
  IE.GraphEvaluator = GraphEvaluator;
  IE.defaultMaterialGraph = defaultGraph;

  function toByte(v) { return Math.round(clamp(v, 0, 1) * 255); }
  function evaluateMaterialPixels(graph, images, size) {
    const evaluator = new GraphEvaluator(graph, images);
    const maps = { base: new Uint8Array(size * size * 4), roughness: new Uint8Array(size * size * 4), metallic: new Uint8Array(size * size * 4), emission: new Uint8Array(size * size * 4), normal: new Uint8Array(size * size * 4) };
    const sums = { r: 0, m: 0, e: [0, 0, 0], b: [0, 0, 0] };
    for (let y = 0; y < size; ++y) for (let x = 0; x < size; ++x) {
      const uv = [(x + 0.5) / size, 1 - (y + 0.5) / size], i = (y * size + x) * 4, sv = evaluator.surfaceValues(uv);
      maps.base[i] = toByte(sv.base[0]); maps.base[i + 1] = toByte(sv.base[1]); maps.base[i + 2] = toByte(sv.base[2]); maps.base[i + 3] = 255;
      maps.roughness[i] = maps.roughness[i + 1] = maps.roughness[i + 2] = toByte(sv.roughness); maps.roughness[i + 3] = 255;
      maps.metallic[i] = maps.metallic[i + 1] = maps.metallic[i + 2] = toByte(sv.metallic); maps.metallic[i + 3] = 255;
      for (let c = 0; c < 3; ++c) {
        maps.emission[i + c] = toByte(sv.emissionColor[c] * sv.emissionStrength); sums.e[c] += sv.emissionColor[c] * sv.emissionStrength / 255; sums.b[c] += sv.base[c] / 255;
      }
      maps.emission[i + 3] = 255; sums.r += sv.roughness; sums.m += sv.metallic;
      // Normal map from the bump node (if present), matching bakedNormal().
      let nx = 0, ny = 0, nz = 1;
      if (sv.bump >= 0) {
        const ev = evaluator.eval(uv), bn = evaluator.nodes[sv.bump], bp = bn.params, getH = (e) => evaluator.input(sv.bump, 0, [bp[0], 0, 0, 0], e.outs)[0];
        const eps = 1 / size, h0 = getH(ev), hU = getH(evaluator.eval([(x + 1) % size / size + 0.5 / size, uv[1]])), hV = getH(evaluator.eval([uv[0], Math.min(uv[1] + eps, 0.9995)]));
        const strength = evaluator.input(sv.bump, 1, [bp[1], 0, 0, 0], ev.outs)[0], distance = evaluator.input(sv.bump, 2, [bp[2], 0, 0, 0], ev.outs)[0], gain = strength * distance * 6;
        const slope = [clamp((hU - h0) / eps * gain, -4, 4), clamp((hV - h0) / eps * gain, -4, 4)];
        const n = V.norm([-slope[0], -slope[1], 1]); nx = n[0]; ny = n[1]; nz = n[2];
      }
      maps.normal[i] = toByte(nx * 0.5 + 0.5); maps.normal[i + 1] = toByte(ny * 0.5 + 0.5); maps.normal[i + 2] = toByte(nz * 0.5 + 0.5); maps.normal[i + 3] = 255;
    }
    const n = size * size;
    return {
      size, maps, averageRoughness: sums.r / n, averageMetallic: sums.m / n,
      emissionAverage: sums.e.map((v) => v / n), averageBase: sums.b.map((v) => v / n),
    };
  }
  IE.evaluateMaterialPixels = evaluateMaterialPixels;

  // Small procedural preview card used when a renderer names an unavailable
  // material, mirroring the desktop player's UV test card.
  function makePreviewMap(size) {
    const data = new Uint8Array(size * size * 4);
    for (let y = 0; y < size; ++y) for (let x = 0; x < size; ++x) {
      const i = (y * size + x) * 4, u = x / size, v = y / size, grid = ((Math.floor(u * 8) + Math.floor(v * 8)) & 1) ? 0.68 : 0.32;
      data[i] = toByte(grid * (0.55 + 0.45 * u)); data[i + 1] = toByte(grid * (0.55 + 0.45 * v)); data[i + 2] = toByte(grid); data[i + 3] = 255;
    }
    return { width: size, height: size, data };
  }
  IE.makePreviewMap = makePreviewMap;

  // Asset helpers shared by materials and the UI layer.
  class AssetStore {
    constructor(projectData) {
      this.assets = projectData.assets || {};
      this.imageCache = new Map();
      this.fontCache = new Map();
      this.textCache = new Map();
    }
    has(path) { return Object.prototype.hasOwnProperty.call(this.assets, path); }
    text(path) {
      if (this.textCache.has(path)) return this.textCache.get(path);
      const a = this.assets[path]; let text = '';
      if (a) text = a.text != null ? a.text : new TextDecoder().decode(this.bytes(path));
      this.textCache.set(path, text); return text;
    }
    bytes(path) {
      const a = this.assets[path]; if (!a) return new Uint8Array(0);
      if (a._bytes) return a._bytes;
      if (a.text != null) { a._bytes = new TextEncoder().encode(a.text); return a._bytes; }
      const bin = atob(a.base64 || ''), bytes = new Uint8Array(bin.length);
      for (let i = 0; i < bin.length; ++i) bytes[i] = bin.charCodeAt(i);
      a._bytes = bytes; return bytes;
    }
    mime(path) {
      const e = (path.split('.').pop() || '').toLowerCase();
      return { png: 'image/png', jpg: 'image/jpeg', jpeg: 'image/jpeg', webp: 'image/webp', gif: 'image/gif', bmp: 'image/bmp', wav: 'audio/wav', mp3: 'audio/mpeg', ogg: 'audio/ogg', m4a: 'audio/mp4', ttf: 'font/ttf', otf: 'font/otf', woff: 'font/woff', woff2: 'font/woff2' }[e] || 'application/octet-stream';
    }
    async image(path) {
      if (!path) return null;
      path = path.replace(/\\/g, '/').replace(/^\.\//, '');
      if (this.imageCache.has(path)) return this.imageCache.get(path);
      if (!this.has(path)) { this.imageCache.set(path, null); return null; }
      const bytes = this.bytes(path), blob = new Blob([bytes], { type: this.mime(path) });
      let width = 0, height = 0, data = null;
      try {
        const bitmap = await createImageBitmap(blob);
        width = bitmap.width; height = bitmap.height;
        const canvas = typeof OffscreenCanvas !== 'undefined' ? new OffscreenCanvas(width, height) : Object.assign(document.createElement('canvas'), { width, height });
        const ctx = canvas.getContext('2d', { willReadFrequently: true }); ctx.drawImage(bitmap, 0, 0);
        data = ctx.getImageData(0, 0, width, height).data; bitmap.close?.();
      } catch (e) { console.warn('[web] image decode failed', path, e); }
      const result = data ? { width, height, data } : null;
      this.imageCache.set(path, result); return result;
    }
    imageSync(path) { return this.imageCache.get(String(path || '').replace(/\\/g, '/').replace(/^\.\//, '')) || null; }
    async font(path, family) {
      path = String(path || '').replace(/\\/g, '/').replace(/^\.\//, ''); if (!path || !this.has(path)) return false;
      if (this.fontCache.has(path)) return this.fontCache.get(path);
      try { const face = new FontFace(family, this.bytes(path)); await face.load(); document.fonts.add(face); this.fontCache.set(path, true); return true; }
      catch (e) { console.warn('[web] font load failed', path, e); this.fontCache.set(path, false); return false; }
    }
  }
  IE.AssetStore = AssetStore;
})();
