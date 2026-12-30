/* Intro Engine web runtime: WebGPU renderer + JS host + WASI/WebAssembly script bridge. */
(() => {
  'use strict';

  const $ = (id) => document.getElementById(id);
  const projectData = window.__IE_PROJECT_DATA__ || null;
  const boot = $('boot');
  const bootTitle = $('bootTitle');
  const bootText = $('bootText');
  const canvas = $('view');
  let bootErrorShown = false;

  function bootFail(title, detail) {
    bootErrorShown = true;
    bootTitle.textContent = title;
    bootText.textContent = detail;
    boot.classList.remove('hide');
    $('status').textContent = title;
  }

  function toast(message, isError = false) {
    const el = $('toast');
    if (!el) return;
    el.textContent = String(message);
    el.classList.toggle('error', !!isError);
    el.classList.add('show');
    clearTimeout(toast.timer);
    toast.timer = setTimeout(() => el.classList.remove('show'), isError ? 4200 : 2300);
  }

  if (!projectData || !projectData.scene) {
    bootFail('无法启动 Web 包', '缺少 project_data.js。请重新用 Intro Engine 打包项目。');
    return;
  }

  const scene = projectData.scene;
  const project = projectData.project || {};
  const projectName = project.name || 'Intro Engine';
  document.title = `${projectName} · Intro Engine Web`;
  $('projectName').textContent = projectName;
  $('bootTitle').textContent = projectName;
  $('sceneName').textContent = projectData.defaultScene || '';
  const DEG = Math.PI / 180;
  const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
  const vec3 = {
    add: (a, b) => [a[0] + b[0], a[1] + b[1], a[2] + b[2]],
    sub: (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]],
    scale: (a, s) => [a[0] * s, a[1] * s, a[2] * s],
    dot: (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2],
    cross: (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]],
    len: (a) => Math.hypot(a[0], a[1], a[2]),
    norm: (a) => {
      const l = Math.hypot(a[0], a[1], a[2]);
      return l > 1e-8 ? [a[0] / l, a[1] / l, a[2] / l] : [0, 0, 1];
    },
  };

  // -----------------------------------------------------------------------
  // Minimal column-major mat4 math (WebGPU clip space depth [0, 1]).
  // -----------------------------------------------------------------------
  function mat4Identity() {
    return new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);
  }

  function mat4Multiply(a, b) {
    const o = new Float32Array(16);
    for (let c = 0; c < 4; ++c) {
      for (let r = 0; r < 4; ++r) {
        o[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] +
                       a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
      }
    }
    return o;
  }

  function mat4FromTransform(t) {
    const p = t.position || [0, 0, 0];
    const r = t.rotation || [0, 0, 0];
    const s = t.scale || [1, 1, 1];
    const x = r[0] * DEG, y = r[1] * DEG, z = r[2] * DEG;
    const sx = Math.sin(x), cx = Math.cos(x);
    const sy = Math.sin(y), cy = Math.cos(y);
    const sz = Math.sin(z), cz = Math.cos(z);
    const r00 = cz * cy;
    const r10 = sz * cy;
    const r20 = -sy;
    const r01 = cz * sy * sx - sz * cx;
    const r11 = sz * sy * sx + cz * cx;
    const r21 = cy * sx;
    const r02 = cz * sy * cx + sz * sx;
    const r12 = sz * sy * cx - cz * sx;
    const r22 = cy * cx;
    return new Float32Array([
      r00 * s[0], r10 * s[0], r20 * s[0], 0,
      r01 * s[1], r11 * s[1], r21 * s[1], 0,
      r02 * s[2], r12 * s[2], r22 * s[2], 0,
      p[0], p[1], p[2], 1,
    ]);
  }

  function mat4LookAt(eye, forward, up) {
    const z = vec3.norm([-forward[0], -forward[1], -forward[2]]);
    const x = vec3.norm(vec3.cross(up, z));
    const y = vec3.cross(z, x);
    return new Float32Array([
      x[0], y[0], z[0], 0,
      x[1], y[1], z[1], 0,
      x[2], y[2], z[2], 0,
      -vec3.dot(x, eye), -vec3.dot(y, eye), -vec3.dot(z, eye), 1,
    ]);
  }

  function mat4Perspective(fovDegrees, aspect, near, far) {
    const f = 1 / Math.tan(clamp(fovDegrees, 1, 170) * DEG * 0.5);
    const nf = 1 / (near - far);
    const o = new Float32Array(16);
    o[0] = f / Math.max(0.001, aspect);
    o[5] = f;
    o[10] = far * nf;
    o[11] = -1;
    o[14] = far * near * nf;
    return o;
  }

  // -----------------------------------------------------------------------
  // Scene model shared by the JS host, script RPC and the GPU renderer.
  // -----------------------------------------------------------------------
  const objects = [];
  const objectMap = new Map();
  const collections = new Map();
  const rootCollectionId = Number.isFinite(scene.rootCollection) ? scene.rootCollection : 1;
  let nextObjectId = 1;
  let nextCollectionId = 1;
  let sceneDirty = true;

  function normalizeTransform(raw) {
    const t = raw || {};
    const norm3 = (v, fallback) => Array.isArray(v) && v.length >= 3
      ? [Number(v[0]) || 0, Number(v[1]) || 0, Number(v[2]) || 0]
      : fallback.slice();
    return {
      position: norm3(t.position, [0, 0, 0]),
      rotation: norm3(t.rotation, [0, 0, 0]),
      scale: norm3(t.scale, [1, 1, 1]),
    };
  }

  function registerScene() {
    for (const raw of Array.isArray(scene.objects) ? scene.objects : []) {
      if (!raw || !Number.isFinite(raw.id)) continue;
      raw.transform = normalizeTransform(raw.transform);
      raw.components = Array.isArray(raw.components) ? raw.components : ['Transform'];
      raw.parent = Number.isFinite(raw.parent) ? raw.parent : null;
      if (!Array.isArray(raw.meshRenderers)) raw.meshRenderers = [];
      objects.push(raw);
      objectMap.set(raw.id, raw);
      nextObjectId = Math.max(nextObjectId, raw.id + 1);
    }
    for (const raw of Array.isArray(scene.collections) ? scene.collections : []) {
      if (!raw || !Number.isFinite(raw.id)) continue;
      collections.set(raw.id, raw);
      nextCollectionId = Math.max(nextCollectionId, raw.id + 1);
    }
    if (!collections.has(rootCollectionId)) {
      collections.set(rootCollectionId, { id: rootCollectionId, name: '场景集合', parent: null });
    }
  }
  registerScene();

  let worldCache = new Map();
  function worldMatrix(obj) {
    if (!obj) return mat4Identity();
    const cached = worldCache.get(obj);
    if (cached) return cached;
    let m = mat4FromTransform(obj.transform || {});
    const parent = obj.parent != null ? objectMap.get(obj.parent) : null;
    if (parent) m = mat4Multiply(worldMatrix(parent), m);
    worldCache.set(obj, m);
    return m;
  }

  function objectById(id) { return objectMap.get(Number(id)) || null; }
  function collectionSubtree(id) {
    const result = new Set([id]);
    let changed = true;
    while (changed) {
      changed = false;
      for (const c of collections.values()) {
        if (c.parent != null && result.has(c.parent) && !result.has(c.id)) {
          result.add(c.id);
          changed = true;
        }
      }
    }
    return result;
  }

  function findObject(name, collectionId) {
    const ids = collectionId != null && collectionId >= 0 ? collectionSubtree(collectionId) : null;
    for (const obj of objects) {
      if (obj.name === name && (!ids || ids.has(obj.collection))) return obj;
    }
    return null;
  }

  function uniqueObjectName(base) {
    let name = base || 'Object';
    let suffix = 1;
    while (objects.some((o) => o.name === name)) name = `${base} (${++suffix})`;
    return name;
  }

  function defaultObject(id, name, parentId, collectionId, typeName = 'Empty') {
    return {
      id, name, type: typeName, parent: parentId >= 0 ? parentId : null,
      collection: collectionId >= 0 ? collectionId : (parentId >= 0 && objectById(parentId)?.collection) || rootCollectionId,
      components: ['Transform'], transform: normalizeTransform(), meshRenderers: [], scripts: [],
    };
  }

  function deleteObjectRecursive(id) {
    const obj = objectById(id);
    if (!obj) return false;
    const children = objects.filter((o) => o.parent === id).map((o) => o.id);
    for (const child of children) deleteObjectRecursive(child);
    objectMap.delete(id);
    const at = objects.indexOf(obj);
    if (at >= 0) objects.splice(at, 1);
    return true;
  }

  function createCollection(name, parentId) {
    const id = nextCollectionId++;
    collections.set(id, { id, name: name || '集合', parent: parentId != null && parentId >= 0 ? parentId : null });
    return id;
  }

  const builtinNames = ['Transform', 'Mesh', 'MeshRenderer', 'Light', 'Camera', 'UIImage', 'UIText',
    'UIButton', 'UICheckbox', 'UISlider', 'UIInputField', 'UIPanel', 'Collider', 'Rigidbody'];

  function hasBuiltin(obj, type) {
    if (!obj) return false;
    switch (type) {
      case 0: return true;
      case 1: return !!obj.mesh;
      case 2: return Array.isArray(obj.meshRenderers) && obj.meshRenderers.length > 0;
      case 3: return !!obj.light;
      case 4: return !!obj.camera;
      default: return Array.isArray(obj.components) && obj.components.includes(builtinNames[type]);
    }
  }

  function addBuiltin(obj, type) {
    if (!obj || type === 0) return type === 0;
    const name = builtinNames[type];
    if (!name) return false;
    if (!obj.components.includes(name)) obj.components.push(name);
    if (type === 2 && !obj.meshRenderers.length) obj.meshRenderers.push({ id: 'Material', faces: null });
    if (type === 3 && !obj.light) obj.light = { intensity: 1, color: [1, 1, 1], type: 'Point' };
    if (type === 4 && !obj.camera) obj.camera = { fieldOfView: 60, nearClipPlane: 0.3, farClipPlane: 1000, backgroundColor: [0.1, 0.13, 0.18] };
    if (type === 1 && !obj.mesh) obj.mesh = { vertices: [], polygons: [] };
    sceneDirty = true;
    return true;
  }

  function removeBuiltin(obj, type) {
    if (!obj || type === 0) return false;
    const name = builtinNames[type];
    const at = obj.components.indexOf(name);
    if (at < 0) return false;
    obj.components.splice(at, 1);
    if (type === 2) obj.meshRenderers = [];
    if (type === 3) delete obj.light;
    if (type === 4) delete obj.camera;
    sceneDirty = true;
    return true;
  }

  // -----------------------------------------------------------------------
  // WebGPU renderer.
  // -----------------------------------------------------------------------
  let gpu = null;
  const gpuObjects = [];
  let depthTexture = null;
  let depthView = null;

  const wgsl = `
struct Uniforms {
  viewProj: mat4x4<f32>,
  model: mat4x4<f32>,
  color: vec4<f32>,
};
@group(0) @binding(0) var<uniform> u: Uniforms;
struct VIn { @location(0) position: vec3<f32>, @location(1) normal: vec3<f32> };
struct VOut {
  @builtin(position) position: vec4<f32>,
  @location(0) normal: vec3<f32>,
  @location(1) world: vec3<f32>,
};
@vertex
fn vs(input: VIn) -> VOut {
  var out: VOut;
  let world = u.model * vec4<f32>(input.position, 1.0);
  out.position = u.viewProj * world;
  out.normal = normalize((u.model * vec4<f32>(input.normal, 0.0)).xyz);
  out.world = world.xyz;
  return out;
}
@fragment
fn fs(input: VOut) -> @location(0) vec4<f32> {
  let key = normalize(vec3<f32>(0.35, 0.48, 0.80));
  let fill = normalize(vec3<f32>(-0.55, -0.25, 0.30));
  let diffuse = max(dot(normalize(input.normal), key), 0.0);
  let rim = 0.22 * max(dot(normalize(input.normal), fill), 0.0);
  let lit = 0.34 + 0.66 * diffuse + rim;
  let color = u.color.rgb * lit;
  return vec4<f32>(pow(color, vec3<f32>(1.0 / 1.06)), 1.0);
}`;

  async function initWebGPU() {
    if (!navigator.gpu) {
      throw new Error('浏览器未提供 WebGPU。请使用最新版 Chrome / Edge，并开启 WebGPU。');
    }
    const adapter = await navigator.gpu.requestAdapter({ powerPreference: 'high-performance' });
    if (!adapter) throw new Error('找不到可用的 WebGPU 适配器（显卡驱动可能不受支持）。');
    const device = await adapter.requestDevice();
    device.lost.then((info) => {
      if (!bootErrorShown) toast(`WebGPU 设备断开：${info.message || '未知原因'}`, true);
    });
    const context = canvas.getContext('webgpu');
    if (!context) throw new Error('无法创建 WebGPU 画布上下文。');
    const format = navigator.gpu.getPreferredCanvasFormat();
    context.configure({ device, format, alphaMode: 'opaque' });
    const shader = device.createShaderModule({ code: wgsl });
    if (shader.getCompilationInfo) {
      const info = await shader.getCompilationInfo();
      const errors = (info.messages || []).filter((m) => m.type === 'error');
      if (errors.length) throw new Error('WebGPU 着色器编译失败：' + errors.map((m) => m.message).join('; '));
    }
    const pipeline = await device.createRenderPipelineAsync({
      layout: 'auto',
      vertex: {
        module: shader,
        entryPoint: 'vs',
        buffers: [{
          arrayStride: 24,
          attributes: [
            { shaderLocation: 0, offset: 0, format: 'float32x3' },
            { shaderLocation: 1, offset: 12, format: 'float32x3' },
          ],
        }],
      },
      fragment: { module: shader, entryPoint: 'fs', targets: [{ format }] },
      primitive: { topology: 'triangle-list', cullMode: 'none' },
      depthStencil: { format: 'depth24plus', depthWriteEnabled: true, depthCompare: 'less' },
    });
    gpu = { device, context, format, pipeline, bindGroupLayout: pipeline.getBindGroupLayout(0) };
  }

  const palette = [
    [0.40, 0.64, 0.94], [0.52, 0.78, 0.62], [0.92, 0.63, 0.35], [0.78, 0.50, 0.83],
    [0.92, 0.50, 0.55], [0.35, 0.75, 0.80], [0.86, 0.78, 0.43], [0.63, 0.67, 0.82],
  ];

  function hashColor(obj) {
    const text = String(obj.name || '') + ':' + String(obj.id);
    let hash = 2166136261;
    for (let i = 0; i < text.length; ++i) {
      hash ^= text.charCodeAt(i);
      hash = Math.imul(hash, 16777619);
    }
    return palette[Math.abs(hash) % palette.length];
  }

  function releaseGpuObjects() {
    for (const item of gpuObjects) {
      item.vertexBuffer.destroy();
      item.uniformBuffer.destroy();
    }
    gpuObjects.length = 0;
  }

  function buildGpuObjects() {
    releaseGpuObjects();
    if (!gpu) return;
    const device = gpu.device;
    for (const obj of objects) {
      if (!obj.mesh || !Array.isArray(obj.mesh.vertices) || !obj.mesh.vertices.length) continue;
      if (!Array.isArray(obj.meshRenderers) || obj.meshRenderers.length === 0) continue;
      const vertices = obj.mesh.vertices;
      const polygons = Array.isArray(obj.mesh.polygons) ? obj.mesh.polygons : [];
      const data = [];
      for (const polygon of polygons) {
        if (!Array.isArray(polygon) || polygon.length < 3) continue;
        const p0 = vertices[polygon[0]];
        if (!Array.isArray(p0)) continue;
        for (let i = 1; i + 1 < polygon.length; ++i) {
          const p1 = vertices[polygon[i]];
          const p2 = vertices[polygon[i + 1]];
          if (!Array.isArray(p1) || !Array.isArray(p2)) continue;
          const a = [p0[0], p0[1], p0[2]], b = [p1[0], p1[1], p1[2]], c = [p2[0], p2[1], p2[2]];
          let n = vec3.cross(vec3.sub(b, a), vec3.sub(c, a));
          if (vec3.len(n) < 1e-10) continue;
          n = vec3.norm(n);
          for (const p of [a, b, c]) data.push(p[0], p[1], p[2], n[0], n[1], n[2]);
        }
      }
      if (!data.length) continue;
      const vertexBuffer = device.createBuffer({
        size: data.length * 4,
        usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
        mappedAtCreation: true,
      });
      new Float32Array(vertexBuffer.getMappedRange()).set(data);
      vertexBuffer.unmap();
      const uniformBuffer = device.createBuffer({
        size: 144, usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
      });
      const bindGroup = device.createBindGroup({
        layout: gpu.bindGroupLayout,
        entries: [{ binding: 0, resource: { buffer: uniformBuffer } }],
      });
      gpuObjects.push({ object: obj, vertexBuffer, uniformBuffer, bindGroup, vertexCount: data.length / 6, color: hashColor(obj) });
    }
    sceneDirty = false;
  }

  const orbit = { active: false, dragging: false, target: [0, 0, 0], yaw: 0, pitch: 0, distance: 10, lastX: 0, lastY: 0 };

  function sceneCameraPose() {
    const requested = scene.defaultCamera != null ? objectById(scene.defaultCamera) : null;
    const camObj = requested && requested.camera ? requested : objects.find((o) => o.camera);
    if (camObj) {
      const w = worldMatrix(camObj);
      const eye = [w[12], w[13], w[14]];
      // Engine cameras look along local -Z (the Camera/Unity convention),
      // while Transform::forward() for gameplay objects is local +Y.
      const forward = vec3.norm([-w[8], -w[9], -w[10]]);
      const up = vec3.norm([w[8], w[9], w[10]]);
      const cam = camObj.camera || {};
      return { eye, forward, up, cam };
    }
    const eye = [6.5, -9, 6];
    const forward = vec3.norm(vec3.sub([0, 0, 0], eye));
    return { eye, forward, up: [0, 0, 1], cam: { fieldOfView: 55, nearClipPlane: 0.1, farClipPlane: 1000, backgroundColor: [0.055, 0.075, 0.105] } };
  }

  function activeCameraPose() {
    if (!orbit.active) return sceneCameraPose();
    const cp = Math.cos(orbit.pitch), sp = Math.sin(orbit.pitch);
    const dir = [Math.sin(orbit.yaw) * cp, Math.cos(orbit.yaw) * cp, sp];
    const eye = vec3.add(orbit.target, vec3.scale(dir, orbit.distance));
    const forward = vec3.norm(vec3.sub(orbit.target, eye));
    return { eye, forward, up: [0, 0, 1], cam: sceneCameraPose().cam };
  }

  function enableOrbitFromScene() {
    if (orbit.active) return;
    const pose = sceneCameraPose();
    const distance = 10;
    const target = vec3.add(pose.eye, vec3.scale(pose.forward, distance));
    const toEye = vec3.norm(vec3.sub(pose.eye, target));
    orbit.active = true;
    orbit.target = target;
    orbit.distance = distance;
    orbit.pitch = Math.asin(clamp(toEye[2], -0.98, 0.98));
    orbit.yaw = Math.atan2(toEye[0], toEye[1]);
  }

  function resetCamera() {
    orbit.active = false;
    orbit.dragging = false;
  }

  function pickCameraPoseForFrame() {
    const pose = activeCameraPose();
    const cam = pose.cam || {};
    const aspect = Math.max(1, canvas.width) / Math.max(1, canvas.height);
    const near = Number(cam.nearClipPlane) > 0 ? cam.nearClipPlane : 0.1;
    const far = Number(cam.farClipPlane) > near ? cam.farClipPlane : 1000;
    const fov = Number(cam.fieldOfView) > 0 ? cam.fieldOfView : 60;
    return {
      viewProj: mat4Multiply(mat4Perspective(fov, aspect, near, far), mat4LookAt(pose.eye, pose.forward, pose.up)),
      background: Array.isArray(cam.backgroundColor) && cam.backgroundColor.length >= 3
        ? cam.backgroundColor : [0.055, 0.075, 0.105],
    };
  }

  function ensureDepth(device, width, height) {
    if (depthTexture && depthTexture.width === width && depthTexture.height === height) return;
    if (depthTexture) depthTexture.destroy();
    depthTexture = device.createTexture({
      size: [width, height], format: 'depth24plus', usage: GPUTextureUsage.RENDER_ATTACHMENT,
    });
    depthView = depthTexture.createView();
  }

  function resizeCanvas() {
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = Math.max(1, Math.floor(canvas.clientWidth * dpr));
    const h = Math.max(1, Math.floor(canvas.clientHeight * dpr));
    if (canvas.width !== w || canvas.height !== h) {
      canvas.width = w;
      canvas.height = h;
    }
  }

  function renderFrame() {
    if (!gpu) return;
    resizeCanvas();
    if (sceneDirty) buildGpuObjects();
    const { device, context, format, pipeline } = gpu;
    const width = canvas.width, height = canvas.height;
    ensureDepth(device, width, height);
    worldCache = new Map();
    const camera = pickCameraPoseForFrame();
    const uniforms = new Float32Array(36);
    for (const item of gpuObjects) {
      const model = worldMatrix(item.object);
      const color = item.object.visible === false ? [0.2, 0.2, 0.2] : item.color;
      uniforms.set(camera.viewProj, 0);
      uniforms.set(model, 16);
      uniforms[32] = color[0]; uniforms[33] = color[1]; uniforms[34] = color[2]; uniforms[35] = 1;
      device.queue.writeBuffer(item.uniformBuffer, 0, uniforms);
    }
    const encoder = device.createCommandEncoder();
    const pass = encoder.beginRenderPass({
      colorAttachments: [{
        view: context.getCurrentTexture().createView(),
        clearValue: { r: camera.background[0], g: camera.background[1], b: camera.background[2], a: 1 },
        loadOp: 'clear', storeOp: 'store',
      }],
      depthStencilAttachment: { view: depthView, depthClearValue: 1, depthLoadOp: 'clear', depthStoreOp: 'store' },
    });
    pass.setPipeline(pipeline);
    for (const item of gpuObjects) {
      if (item.object.visible === false) continue;
      pass.setBindGroup(0, item.bindGroup);
      pass.setVertexBuffer(0, item.vertexBuffer);
      pass.draw(item.vertexCount);
    }
    pass.end();
    device.queue.submit([encoder.finish()]);
    $('objects').textContent = `${objects.length} 对象`;
  }

  // -----------------------------------------------------------------------
  // Input (GLFW-compatible key codes) and orbit controls.
  // -----------------------------------------------------------------------
  const heldKeys = new Set();
  const mouse = { x: 0, y: 0, buttons: new Set(), pressed: new Set(), released: new Set() };
  const keyAliases = {
    ' ': 32, Space: 32, Enter: 257, Escape: 256, Tab: 258, Backspace: 259, Insert: 260, Delete: 261,
    ArrowRight: 262, ArrowLeft: 263, ArrowDown: 264, ArrowUp: 265, PageUp: 266, PageDown: 267,
    Home: 268, End: 269, CapsLock: 280, ScrollLock: 281, NumLock: 282, PrintScreen: 283, Pause: 284,
    Shift: 340, Control: 341, Alt: 342, Meta: 343,
  };
  const functionKey = /^F([1-9]|1[0-9]|2[0-5])$/;
  function glfwKey(event) {
    if (keyAliases[event.key] != null) return keyAliases[event.key];
    if (functionKey.test(event.key)) return 289 + Number(event.key.slice(1));
    if (event.key && event.key.length === 1) {
      const c = event.key.charCodeAt(0);
      if (c >= 97 && c <= 122) return c - 32;
      if (c <= 127) return c;
    }
    if (event.code && event.code.startsWith('Key')) return event.code.charCodeAt(3);
    if (event.code && event.code.startsWith('Digit')) return event.code.charCodeAt(5);
    return -1;
  }

  window.addEventListener('keydown', (event) => {
    const target = event.target;
    if (target && (target.tagName === 'INPUT' || target.tagName === 'TEXTAREA')) return;
    const key = glfwKey(event);
    if (key >= 0) heldKeys.add(key);
    if (event.key === 'r' || event.key === 'R') resetCamera();
    if (event.key === 'f' || event.key === 'F') {
      if (document.fullscreenElement) document.exitFullscreen?.();
      else document.documentElement.requestFullscreen?.();
    }
    if (['Space', 'Tab', 'ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight'].includes(event.key) &&
        !(target && target.tagName === 'BUTTON')) event.preventDefault();
  });
  window.addEventListener('keyup', (event) => {
    const key = glfwKey(event);
    if (key >= 0) heldKeys.delete(key);
  });
  window.addEventListener('blur', () => { heldKeys.clear(); mouse.buttons.clear(); orbit.dragging = false; });

  function eventButton(event) {
    if (event.button === 1) return 2;
    if (event.button === 2) return 1;
    return event.button;
  }
  canvas.addEventListener('pointerdown', (event) => {
    const btn = eventButton(event);
    mouse.buttons.add(btn);
    mouse.pressed.add(btn);
    mouse.x = event.clientX; mouse.y = event.clientY;
    orbit.dragging = event.pointerType === 'mouse' || event.pointerType === 'pen';
    orbit.lastX = event.clientX; orbit.lastY = event.clientY;
    canvas.setPointerCapture?.(event.pointerId);
    event.preventDefault();
  });
  canvas.addEventListener('pointermove', (event) => {
    mouse.x = event.clientX; mouse.y = event.clientY;
    if (orbit.dragging) {
      const dx = event.clientX - orbit.lastX, dy = event.clientY - orbit.lastY;
      orbit.lastX = event.clientX; orbit.lastY = event.clientY;
      if (Math.abs(dx) + Math.abs(dy) > 0) {
        enableOrbitFromScene();
        orbit.yaw -= dx * 0.006;
        orbit.pitch = clamp(orbit.pitch + dy * 0.006, -1.45, 1.45);
      }
    }
  });
  function endPointer(event) {
    const btn = eventButton(event);
    mouse.buttons.delete(btn);
    mouse.released.add(btn);
    orbit.dragging = false;
  }
  canvas.addEventListener('pointerup', endPointer);
  canvas.addEventListener('pointercancel', endPointer);
  canvas.addEventListener('contextmenu', (event) => event.preventDefault());
  canvas.addEventListener('wheel', (event) => {
    enableOrbitFromScene();
    orbit.distance = clamp(orbit.distance * Math.exp(event.deltaY * 0.001), 1.5, 300);
    event.preventDefault();
  }, { passive: false });

  $('resetCamera').addEventListener('click', (event) => {
    resetCamera();
    event.currentTarget.blur();
  });
  $('toggleHelp').addEventListener('click', (event) => {
    $('help').hidden = !$('help').hidden;
    event.currentTarget.blur();
  });

  // -----------------------------------------------------------------------
  // C++ script module (WASI reactor WebAssembly).
  // -----------------------------------------------------------------------
  let wasm = null;
  let wasmMemory = null;
  let scriptClasses = [];
  let scripts = [];
  let fixedAccumulator = 0;
  let fixedTime = 0;
  let wasmScratch = 0;
  let scriptsReady = false;
  const scriptLogs = [];

  const decoder = new TextDecoder();
  const encoder = new TextEncoder();
  function wasmBytes() {
    if (!wasmMemory) return new Uint8Array(0);
    return new Uint8Array(wasmMemory.buffer);
  }
  function wasmView() { return new DataView(wasmMemory.buffer); }
  function readCString(ptr) {
    if (!ptr) return '';
    const bytes = wasmBytes();
    let end = ptr;
    while (end < bytes.length && bytes[end] !== 0) ++end;
    return decoder.decode(bytes.subarray(ptr, end));
  }
  function readWasmUtf8(ptr, len) {
    return decoder.decode(wasmBytes().subarray(ptr, ptr + len));
  }

  function setScratchDoubles(values) {
    const view = wasmView();
    for (let i = 0; i < 4; ++i) view.setFloat64(wasmScratch + i * 8, Number(values[i]) || 0, true);
  }
  function readScratchDoubles(count) {
    const view = wasmView();
    const out = [];
    for (let i = 0; i < count; ++i) out.push(view.getFloat64(wasmScratch + i * 8, true));
    return out;
  }

  function syncTransformsToWasm() {
    if (!scriptsReady) return;
    const view = wasmView();
    for (const obj of objects) {
      const t = obj.transform;
      for (let i = 0; i < 3; ++i) {
        view.setFloat64(wasmScratch + i * 8, t.position[i], true);
        view.setFloat64(wasmScratch + (3 + i) * 8, t.rotation[i], true);
        view.setFloat64(wasmScratch + (6 + i) * 8, t.scale[i], true);
      }
      wasm.web_set_transform(obj.id, wasmScratch);
    }
  }

  function syncTransformsFromWasm() {
    if (!scriptsReady) return;
    const view = wasmView();
    for (const obj of objects) {
      if (!wasm.web_get_transform(obj.id, wasmScratch)) continue;
      obj.transform.position = [view.getFloat64(wasmScratch, true), view.getFloat64(wasmScratch + 8, true), view.getFloat64(wasmScratch + 16, true)];
      obj.transform.rotation = [view.getFloat64(wasmScratch + 24, true), view.getFloat64(wasmScratch + 32, true), view.getFloat64(wasmScratch + 40, true)];
      obj.transform.scale = [view.getFloat64(wasmScratch + 48, true), view.getFloat64(wasmScratch + 56, true), view.getFloat64(wasmScratch + 64, true)];
    }
  }

  function setScriptTime(dt, fps) {
    if (!scriptsReady) return;
    wasm.web_set_time(dt, fps, fixedTime);
  }

  function findClassIndex(name) {
    return scriptClasses.findIndex((c) => c.name === name);
  }

  function findScriptInstance(objectId, className) {
    return scripts.find((s) => s.objectId === objectId && scriptClasses[s.classIndex]?.name === className) || null;
  }

  function componentFieldValue(inst, fieldIndex) {
    const cls = scriptClasses[inst.classIndex];
    const field = cls.fields[fieldIndex];
    if (!field) return null;
    if (field.type === 4) return wasm.web_component_get_string(inst.handle, fieldIndex) | 0;
    wasm.web_component_get_field(inst.handle, fieldIndex, wasmScratch);
    return readScratchDoubles(field.type === 3 ? 3 : field.type === 5 ? 2 : field.type === 6 ? 4 : 1);
  }

  function scriptFieldType(objectId, component, fieldName) {
    const inst = findScriptInstance(objectId, component);
    if (!inst) return -1;
    const cls = scriptClasses[inst.classIndex];
    const fi = cls.fields.findIndex((f) => f.name === fieldName);
    return fi >= 0 ? cls.fields[fi].type : -1;
  }

  function builtinFieldType(component, field) {
    if (component === 'Transform') return ['position', 'rotation', 'scale'].includes(field) ? 3 : -1;
    if (component === 'Mesh') {
      if (field === 'smoothShading') return 2;
      if (field === 'autoSmoothAngle') return 0;
      if (['shapeKind', 'vertexCount', 'polygonCount'].includes(field)) return 1;
      return -1;
    }
    if (component === 'MeshRenderer') {
      if (field === 'id' || field === 'materialFile') return 4;
      if (field === 'materialMode') return 1;
      return -1;
    }
    if (component === 'Light') {
      if (field === 'color') return 3;
      if (['type', 'mode', 'areaShape', 'shadowType'].includes(field)) return 1;
      if (['intensity', 'indirectMultiplier', 'range', 'spotAngle', 'innerSpotAngle', 'areaWidth', 'areaHeight', 'areaRadius', 'shadowStrength', 'shadowBias', 'shadowNormalBias', 'shadowNearPlane'].includes(field)) return 0;
      return -1;
    }
    if (component === 'Camera') {
      if (field === 'backgroundColor') return 3;
      if (field === 'projection') return 1;
      if (['fieldOfView', 'orthographicSize', 'nearClipPlane', 'farClipPlane'].includes(field)) return 0;
      return -1;
    }
    return -1;
  }

  function readPath(obj, path) {
    const parts = path.split('.');
    let v = obj;
    for (const p of parts) v = v?.[p];
    return v;
  }

  function getFieldTypeForHost(obj, component, field) {
    const builtin = builtinFieldType(component, field);
    if (builtin >= 0) return builtin;
    return scriptFieldType(obj.id, component, field);
  }

  function getFieldValueForHost(obj, component, field) {
    if (component === 'Transform' && ['position', 'rotation', 'scale'].includes(field)) return obj.transform[field].slice();
    if (component === 'Mesh') {
      if (field === 'smoothShading') return [obj.mesh?.smoothShading ? 1 : 0];
      if (field === 'autoSmoothAngle') return [obj.mesh?.autoSmoothAngle || 0];
      if (field === 'vertexCount') return [obj.mesh?.vertices?.length || 0];
      if (field === 'polygonCount') return [obj.mesh?.polygons?.length || 0];
      return null;
    }
    if (component === 'MeshRenderer' && field === 'materialMode') return [Number(obj.meshRenderers?.[0]?.materialMode) || 0];
    if (component === 'Light' && obj.light) {
      if (field === 'color') return obj.light.color || [1, 1, 1];
      const value = obj.light[field];
      return value == null ? null : [Number(value) || 0];
    }
    if (component === 'Camera' && obj.camera) {
      if (field === 'backgroundColor') return obj.camera.backgroundColor || [0, 0, 0];
      const value = obj.camera[field];
      return value == null ? null : [Number(value) || 0];
    }
    const inst = findScriptInstance(obj.id, component);
    if (inst) {
      const fi = scriptClasses[inst.classIndex].fields.findIndex((f) => f.name === field);
      if (fi >= 0) {
        const value = componentFieldValue(inst, fi);
        if (scriptClasses[inst.classIndex].fields[fi].type === 4) return null;
        return value;
      }
    }
    return null;
  }

  function setFieldValueForHost(obj, component, field, values) {
    if (component === 'Transform' && ['position', 'rotation', 'scale'].includes(field)) {
      obj.transform[field] = [Number(values[0]) || 0, Number(values[1]) || 0, Number(values[2]) || 0];
      return true;
    }
    if (component === 'Mesh' && obj.mesh) {
      if (field === 'smoothShading') { obj.mesh.smoothShading = !!values[0]; return true; }
      if (field === 'autoSmoothAngle') { obj.mesh.autoSmoothAngle = Number(values[0]) || 0; return true; }
      return false;
    }
    if (component === 'MeshRenderer' && field === 'materialMode') {
      if (!obj.meshRenderers?.length) obj.meshRenderers.push({ faces: null });
      obj.meshRenderers[0].materialMode = Number(values[0]) || 0;
      return true;
    }
    if (component === 'Light' && obj.light) {
      if (field === 'color') obj.light.color = [values[0], values[1], values[2]];
      else obj.light[field] = Number(values[0]) || 0;
      return true;
    }
    if (component === 'Camera' && obj.camera) {
      if (field === 'backgroundColor') obj.camera.backgroundColor = [values[0], values[1], values[2]];
      else obj.camera[field] = Number(values[0]) || 0;
      return true;
    }
    const inst = findScriptInstance(obj.id, component);
    if (inst) {
      const cls = scriptClasses[inst.classIndex];
      const fi = cls.fields.findIndex((f) => f.name === field);
      if (fi >= 0 && cls.fields[fi].type !== 4) {
        setScratchDoubles(values);
        wasm.web_component_set_field(inst.handle, fi, wasmScratch);
        return true;
      }
    }
    return false;
  }

  function getFieldStringForHost(obj, component, field) {
    if (component === 'MeshRenderer') {
      const value = obj.meshRenderers?.[0]?.[field];
      if (typeof value === 'string') return value;
    }
    const inst = findScriptInstance(obj.id, component);
    if (inst) {
      const cls = scriptClasses[inst.classIndex];
      const fi = cls.fields.findIndex((f) => f.name === field);
      if (fi >= 0 && cls.fields[fi].type === 4) {
        return readCString(wasm.web_component_get_string(inst.handle, fi));
      }
    }
    return '';
  }

  function setFieldStringForHost(obj, component, field, value) {
    if (component === 'MeshRenderer') {
      if (!obj.meshRenderers?.length) return false;
      if (field === 'id' || field === 'materialFile') { obj.meshRenderers[0][field] = String(value ?? ''); return true; }
    }
    const inst = findScriptInstance(obj.id, component);
    if (inst) {
      const cls = scriptClasses[inst.classIndex];
      const fi = cls.fields.findIndex((f) => f.name === field);
      if (fi >= 0 && cls.fields[fi].type === 4) {
        const ptr = wasm.web_alloc(value.length * 4 + 1);
        const bytes = encoder.encode(String(value ?? ''));
        wasmBytes().set(bytes, ptr);
        wasmBytes()[ptr + bytes.length] = 0;
        wasm.web_component_set_string(inst.handle, fi, ptr);
        wasm.web_free(ptr);
        return true;
      }
    }
    return false;
  }

  function handleHostRpc(req) {
    try {
      const op = req.op;
      const obj = req.id != null ? objectById(req.id) : null;
      switch (op) {
        case 'find_object': return findObject(String(req.name ?? ''), req.collectionId)?.id ?? -1;
        case 'create_object': {
          const parentId = Number(req.parentId);
          const id = nextObjectId++;
          const newObj = defaultObject(id, uniqueObjectName(req.name || 'Object'), parentId, Number(req.collectionId), 'Empty');
          objects.push(newObj); objectMap.set(id, newObj); sceneDirty = true;
          return id;
        }
        case 'duplicate_object': {
          const src = objectById(req.id);
          if (!src) return -1;
          const id = nextObjectId++;
          const copy = JSON.parse(JSON.stringify(src));
          copy.id = id;
          copy.name = uniqueObjectName(src.name + ' Copy');
          copy.parent = Number(req.parentId) >= 0 ? Number(req.parentId) : src.parent;
          if (Number(req.collectionId) >= 0) copy.collection = Number(req.collectionId);
          copy.transform = normalizeTransform(copy.transform);
          objects.push(copy); objectMap.set(id, copy); sceneDirty = true;
          return id;
        }
        case 'is_object': return !!obj;
        case 'get_object_name': return obj ? obj.name : '';
        case 'set_object_name': if (!obj) return false; obj.name = String(req.name ?? ''); return true;
        case 'get_object_parent': return obj && obj.parent != null ? obj.parent : -1;
        case 'set_object_parent': if (!obj) return false; obj.parent = Number(req.parentId) >= 0 ? Number(req.parentId) : null; return true;
        case 'get_object_collection': return obj ? (obj.collection ?? rootCollectionId) : -1;
        case 'set_object_collection': if (!obj) return false; obj.collection = Number(req.collectionId); return true;
        case 'delete_object': if (!obj) return false; sceneDirty = true; return deleteObjectRecursive(obj.id);
        case 'get_root_collection': return rootCollectionId;
        case 'find_collection': {
          const name = String(req.name ?? '').toLocaleLowerCase();
          for (const c of collections.values()) {
            if (String(c.name || '').toLocaleLowerCase() === name && (req.parentId == null || req.parentId < 0 || c.parent === req.parentId)) return c.id;
          }
          return -1;
        }
        case 'create_collection': return createCollection(String(req.name ?? '集合'), Number(req.parentId));
        case 'get_collection_name': return collections.get(req.id)?.name || '';
        case 'get_transform': {
          const t = obj?.transform || { position: [0, 0, 0], rotation: [0, 0, 0], scale: [1, 1, 1] };
          return { position: t.position.slice(), rotation: t.rotation.slice(), scale: t.scale.slice() };
        }
        case 'has_builtin': return hasBuiltin(obj, Number(req.type));
        case 'add_builtin': return addBuiltin(obj, Number(req.type));
        case 'remove_builtin': return removeBuiltin(obj, Number(req.type));
        case 'get_object_visible': return obj ? obj.visible !== false : false;
        case 'set_object_visible': if (!obj) return false; obj.visible = !!req.visible; return true;
        case 'get_field_type': return obj ? getFieldTypeForHost(obj, req.component, req.field) : -1;
        case 'get_field_value': {
          if (!obj) return null;
          return getFieldValueForHost(obj, req.component, req.field);
        }
        case 'set_field_value': {
          if (!obj) return false;
          return setFieldValueForHost(obj, req.component, req.field, Array.isArray(req.values) ? req.values : []);
        }
        case 'get_field_string': return obj ? getFieldStringForHost(obj, req.component, req.field) : '';
        case 'set_field_string': return obj ? setFieldStringForHost(obj, req.component, req.field, req.value) : false;
        case 'get_renderer_count': return obj?.meshRenderers?.length || 0;
        case 'get_face_renderer': {
          const renderers = obj?.meshRenderers || [];
          if (!renderers.length) return -1;
          if (req.face < 0 || req.face >= (obj.mesh?.polygons?.length || 0)) return -1;
          for (let i = 1; i < renderers.length; ++i) {
            if (Array.isArray(renderers[i].faces) && renderers[i].faces.includes(req.face)) return i;
          }
          return 0;
        }
        case 'set_face_renderer': {
          const renderers = obj?.meshRenderers || [];
          const polygonCount = obj?.mesh?.polygons?.length || 0;
          if (!renderers.length || req.renderer < 0 || req.renderer >= renderers.length ||
              !Number.isInteger(req.face) || req.face < 0 || req.face >= polygonCount) return false;
          for (const r of renderers) if (Array.isArray(r.faces)) r.faces = r.faces.filter((f) => f !== req.face);
          if (req.renderer !== 0) { if (!Array.isArray(renderers[req.renderer].faces)) renderers[req.renderer].faces = []; renderers[req.renderer].faces.push(req.face); }
          return true;
        }
        case 'set_face_renderers': {
          const renderers = obj?.meshRenderers || [];
          if (!renderers.length || req.renderer < 0 || req.renderer >= renderers.length || !Array.isArray(req.faces)) return false;
          const polygonCount = obj?.mesh?.polygons?.length || 0;
          if (req.faces.some((f) => !Number.isInteger(f) || f < 0 || f >= polygonCount)) return false;
          const faceSet = new Set(req.faces);
          for (const r of renderers) if (Array.isArray(r.faces)) r.faces = r.faces.filter((f) => !faceSet.has(f));
          if (req.renderer !== 0) { if (!Array.isArray(renderers[req.renderer].faces)) renderers[req.renderer].faces = []; renderers[req.renderer].faces.push(...req.faces); }
          return true;
        }
        default: return null;
      }
    } catch (error) {
      console.warn('[Intro web host] RPC failed', error);
      return null;
    }
  }

  // -----------------------------------------------------------------------
  // Minimal WASI preview1 shim: stdio, time, randomness and an in-memory FS.
  // This keeps <chrono>, <fstream> and friends usable in browser C++ scripts.
  // -----------------------------------------------------------------------
  const wasiFiles = new Map();
  const wasiOpen = new Map();
  let nextWasiFd = 4;
  let wasiExit = null;
  const virtFiles = new Map();
  if (projectData.defaultScene) {
    virtFiles.set(projectData.defaultScene, JSON.stringify(scene));
  }
  virtFiles.set('project.intro', JSON.stringify(project));
  function fdEntry(fd) { return wasiOpen.get(fd) || null; }
  function setU32(ptr, value, _offset) { wasmView().setUint32(ptr, value >>> 0, true); }
  function setU64(ptr, value) { wasmView().setBigUint64(ptr, BigInt(value), true); }
  function iovecBytes(iovs, count) {
    const view = wasmView();
    const chunks = [];
    for (let i = 0; i < count; ++i) {
      const ptr = view.getUint32(iovs + i * 8, true);
      const len = view.getUint32(iovs + i * 8 + 4, true);
      chunks.push(wasmBytes().slice(ptr, ptr + len));
    }
    const total = chunks.reduce((n, c) => n + c.length, 0);
    const out = new Uint8Array(total);
    let at = 0;
    for (const c of chunks) { out.set(c, at); at += c.length; }
    return out;
  }
  const wasi = {
    fd_write(fd, iovs, count, writtenPtr) {
      const data = iovecBytes(iovs, count);
      const entry = fdEntry(fd);
      if (fd === 1 || fd === 2) {
        const text = decoder.decode(data);
        if (text) (fd === 1 ? console.log : console.warn)('[script] ' + text.replace(/\n$/, ''));
      } else if (entry && !entry.dir) {
        if (!entry.bytes) entry.bytes = new Uint8Array(0);
        const next = new Uint8Array(Math.max(entry.bytes.length, entry.pos + data.length));
        next.set(entry.bytes); next.set(data, entry.pos);
        entry.bytes = next; entry.pos += data.length; virtFiles.set(entry.path, next);
      }
      setU32(writtenPtr, data.length, 0);
      return 0;
    },
    fd_read(fd, iovs, count, readPtr) {
      const entry = fdEntry(fd);
      if (!entry || entry.dir) { setU32(readPtr, 0, 0); return 0; }
      const view = wasmView();
      const bytes = entry.bytes || (virtFiles.get(entry.path) instanceof Uint8Array ? virtFiles.get(entry.path) : null) || encoder.encode(String(virtFiles.get(entry.path) || ''));
      let total = 0;
      for (let i = 0; i < count; ++i) {
        const ptr = view.getUint32(iovs + i * 8, true);
        const len = view.getUint32(iovs + i * 8 + 4, true);
        const take = Math.max(0, Math.min(len, bytes.length - entry.pos));
        if (take > 0) wasmBytes().set(bytes.subarray(entry.pos, entry.pos + take), ptr);
        entry.pos += take; total += take;
      }
      setU32(readPtr, total, 0);
      return 0;
    },
    fd_close(fd) { wasiOpen.delete(fd); return 0; },
    fd_seek(fd, offset, whence, newOffsetPtr) {
      const entry = fdEntry(fd);
      if (!entry) return 8;
      const size = entry.bytes ? entry.bytes.length : (entry.size || 0);
      if (whence === 0) entry.pos = offset;
      else if (whence === 1) entry.pos += offset;
      else entry.pos = size + offset;
      entry.pos = Math.max(0, Math.min(entry.pos, Math.max(size, 0)));
      setU64(newOffsetPtr, entry.pos);
      return 0;
    },
    fd_fdstat_get(fd, ptr) {
      const entry = fdEntry(fd);
      wasmView().setUint8(ptr, fd === 3 || entry?.dir ? 3 : entry ? 4 : 0);
      wasmView().setUint16(ptr + 2, 0, true);
      return 0;
    },
    fd_fdstat_set_flags() { return 0; },
    fd_prestat_get(fd, ptr) {
      if (fd !== 3) return 8;
      setU32(ptr, 0, 0); // preopentype::dir
      setU32(ptr + 4, 1, 0);
      return 0;
    },
    fd_prestat_dir_name(fd, ptr, len) {
      if (fd !== 3 || len < 1) return 8;
      wasmBytes()[ptr] = 46;
      return 0;
    },
    fd_sync() { return 0; },
    path_open(dirfd, dirflags, pathPtr, pathLen, oflags, rightsBase, rightsInheriting, fdflags, openedFdPtr) {
      const path = readWasmUtf8(pathPtr, pathLen).replace(/^\.\/+/, '').replace(/\\/g, '/');
      const wantsDir = (oflags & 2) !== 0 || path.endsWith('/');
      const isCreate = (oflags & 1) !== 0;
      if (wantsDir) {
        const fd = nextWasiFd++;
        wasiOpen.set(fd, { dir: true, path });
        setU32(openedFdPtr, fd, 0);
        return 0;
      }
      if (!virtFiles.has(path) && !isCreate) return 44;
      const fd = nextWasiFd++;
      let bytes = virtFiles.get(path);
      if (!(bytes instanceof Uint8Array)) bytes = bytes != null ? encoder.encode(String(bytes)) : new Uint8Array(0);
      if ((oflags & 8) !== 0) bytes = new Uint8Array(0);
      wasiOpen.set(fd, { path, pos: 0, bytes, size: bytes.length });
      setU32(openedFdPtr, fd, 0);
      return 0;
    },
    path_create_directory() { return 0; },
    path_unlink_file() { return 0; },
    fd_readdir() { return 8; },
    clock_time_get(clockId, precision, outPtr) {
      const now = Date.now() * 1e6;
      setU64(outPtr, now);
      return 0;
    },
    random_get(ptr, len) {
      const bytes = wasmBytes().subarray(ptr, ptr + len);
      if (globalThis.crypto?.getRandomValues) globalThis.crypto.getRandomValues(bytes);
      else for (let i = 0; i < len; ++i) bytes[i] = (Math.random() * 256) | 0;
      return 0;
    },
    environ_sizes_get(countPtr, sizePtr) { setU32(countPtr, 0, 0); setU32(sizePtr, 0, 0); return 0; },
    environ_get() { return 0; },
    args_sizes_get(countPtr, sizePtr) { setU32(countPtr, 0, 0); setU32(sizePtr, 0, 0); return 0; },
    args_get() { return 0; },
    proc_exit(code) { wasiExit = code; return 0; },
    sched_yield() { return 0; },
    poll_oneoff() { return 52; },
  };

  // -----------------------------------------------------------------------
  // WASM imports and initialization.
  // -----------------------------------------------------------------------
  const wasmImports = {
    env: {
      host_key(key) { return heldKeys.has(key | 0) ? 1 : 0; },
      host_log(level, ptr, len) {
        const message = readWasmUtf8(ptr, len);
        if (scriptLogs.length < 80) scriptLogs.push(String(message).slice(0, 500));
        if (level === 2) console.error('[script]', message);
        else if (level === 1) console.warn('[script]', message);
        else console.log('[script]', message);
      },
      host_mouse(op, xPtr, yPtr, px, py, button) {
        if (op === 0) {
          if (xPtr) wasmView().setFloat32(xPtr, mouse.x, true);
          if (yPtr) wasmView().setFloat32(yPtr, mouse.y, true);
          return 1;
        }
        if (op === 1) { mouse.x = px; mouse.y = py; return 1; }
        if (op === 2) return mouse.buttons.has(button) ? 1 : 0;
        if (op === 3) return mouse.pressed.has(button) ? 1 : 0;
        if (op === 4) return mouse.released.has(button) ? 1 : 0;
        return 0;
      },
      host_rpc(requestPtr, requestLen, outputPtr, capacity) {
        let request = null;
        try { request = JSON.parse(readWasmUtf8(requestPtr, requestLen)); } catch (_) { return -2; }
        const result = JSON.stringify(handleHostRpc(request));
        if (result == null) return -1;
        const bytes = encoder.encode(result);
        if (bytes.length > capacity) return -3;
        wasmBytes().set(bytes, outputPtr);
        return bytes.length;
      },
    },
    wasi_snapshot_preview1: wasi,
  };

  function initScriptModule() {
    const encoded = window.__IE_SCRIPTS_WASM_BASE64;
    if (!encoded) { console.warn('[web] scripts data is missing'); return false; }
    const binary = atob(encoded);
    const bytes = new Uint8Array(binary.length);
    for (let i = 0; i < binary.length; ++i) bytes[i] = binary.charCodeAt(i);
    const module = new WebAssembly.Module(bytes);
    const instance = new WebAssembly.Instance(module, wasmImports);
    wasm = instance.exports;
    wasmMemory = wasm.memory;
    if (!wasmMemory) throw new Error('WebAssembly 模块没有导出 memory');
    wasm._initialize?.();
    wasmScratch = wasm.web_alloc(128);
    const classCount = wasm.web_script_init();
    scriptClasses = [];
    for (let i = 0; i < classCount; ++i) {
      const name = readCString(wasm.web_script_class_name(i));
      const fields = [];
      const fieldCount = wasm.web_script_field_count(i);
      for (let f = 0; f < fieldCount; ++f) {
        fields.push({ name: readCString(wasm.web_script_field_name(i, f)), type: wasm.web_script_field_type(i, f) });
      }
      scriptClasses.push({ name, fields });
    }
    scriptsReady = true;
    return true;
  }

  function createScriptInstances() {
    scripts = [];
    for (const obj of objects) {
      if (!Array.isArray(obj.scripts) || !obj.scripts.length) continue;
      for (const entry of obj.scripts) {
        if (!entry || !entry.class) continue;
        const classIndex = findClassIndex(entry.class);
        if (classIndex < 0) {
          console.warn(`[web] 场景中找不到脚本类：${entry.class}（对象 ${obj.name}）`);
          continue;
        }
        const handle = wasm.web_component_create(classIndex, obj.id);
        if (!handle) continue;
        const inst = { handle, objectId: obj.id, classIndex };
        scripts.push(inst);
        const fields = entry.fields && typeof entry.fields === 'object' ? entry.fields : {};
        for (let fi = 0; fi < scriptClasses[classIndex].fields.length; ++fi) {
          const field = scriptClasses[classIndex].fields[fi];
          if (!(field.name in fields)) continue;
          const raw = fields[field.name];
          if (field.type === 4) {
            wasm.web_component_set_string(handle, fi, String(raw ?? ''));
          } else {
            const values = Array.isArray(raw) ? raw : [raw];
            setScratchDoubles(values);
            wasm.web_component_set_field(handle, fi, wasmScratch);
          }
        }
      }
    }
    if (!scripts.length) return;
    setScriptTime(0, 0);
    syncTransformsToWasm();
    for (const inst of scripts) wasm.web_component_call_start(inst.handle);
    syncTransformsFromWasm();
  }

  function stepScripts(dt, fps) {
    if (!scriptsReady) return;
    fixedAccumulator = Math.min(fixedAccumulator + dt, 0.25);
    syncTransformsToWasm();
    let guard = 0;
    let interval = wasm.web_fixed_interval() || 0.02;
    while (fixedAccumulator >= interval && guard++ < 8) {
      fixedAccumulator -= interval;
      fixedTime += interval;
      setScriptTime(dt, fps);
      for (const inst of scripts) {
        try { wasm.web_component_call_fixed(inst.handle); }
        catch (error) { console.error('[web] FixedUpdate failed', error); fixedAccumulator = 0; break; }
      }
      interval = wasm.web_fixed_interval() || interval;
    }
    setScriptTime(dt, fps);
    for (const inst of scripts) {
      try { wasm.web_component_call_update(inst.handle); }
      catch (error) { console.error('[web] Update failed', error); }
    }
    syncTransformsFromWasm();
    mouse.pressed.clear();
    mouse.released.clear();
  }

  // -----------------------------------------------------------------------
  // Main loop.
  // -----------------------------------------------------------------------
  let lastTime = 0;
  let fpsSmoothed = 0;
  let fpsUiAt = 0;
  function frame(now) {
    const rawDt = lastTime > 0 ? (now - lastTime) / 1000 : 0;
    lastTime = now;
    const dt = clamp(rawDt, 0, 0.1);
    const instantFps = rawDt > 0.0001 ? 1 / rawDt : 60;
    fpsSmoothed = fpsSmoothed > 0 ? fpsSmoothed * 0.92 + instantFps * 0.08 : instantFps;
    try {
      if (scriptsReady) stepScripts(dt, fpsSmoothed);
      renderFrame();
    } catch (error) {
      console.error(error);
      if (!bootErrorShown) {
        $('status').textContent = '运行时错误：' + (error?.message || error);
      }
    }
    if (now - fpsUiAt > 250) {
      fpsUiAt = now;
      $('fps').textContent = `${Math.round(fpsSmoothed)} FPS`;
    }
    requestAnimationFrame(frame);
  }

  // Small read-only diagnostics hook used by the packaging smoke tests and
  // useful in DevTools when checking whether the Wasm script runtime started.
  window.__IE_WEB_DEBUG__ = {
    state() {
      return {
        scriptsReady,
        scriptClasses: scriptClasses.map((c) => c.name),
        scriptCount: scripts.length,
        objectCount: objects.length,
        gpuObjects: gpuObjects.length,
        status: $('status').textContent,
        bootHidden: boot.classList.contains('hide'),
        logs: scriptLogs.slice(-20),
        transforms: objects.slice(0, 8).map((o) => ({ name: o.name, transform: o.transform })),
      };
    },
  };

  async function start() {
    try {
      await initWebGPU();
      $('gpuBadge').textContent = 'WebGPU · ' + (navigator.gpu ? '就绪' : '不可用');
    } catch (error) {
      bootFail('WebGPU 无法启动', error?.message || String(error));
      return;
    }
    try {
      if (initScriptModule()) {
        createScriptInstances();
        $('status').textContent = `脚本已启动 · ${scriptClasses.length} 个组件类`;
      } else {
        $('status').textContent = '未包含脚本运行时';
      }
    } catch (error) {
      console.error(error);
      $('status').textContent = '脚本运行时错误：' + (error?.message || error);
      toast('C++ 脚本初始化失败：' + (error?.message || error), true);
    }
    try { renderFrame(); } catch (error) { console.error(error); }
    boot.classList.add('hide');
    lastTime = performance.now();
    requestAnimationFrame((now) => { lastTime = now; requestAnimationFrame(frame); });
  }

  start();
})();
