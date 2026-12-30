/* Intro Engine web runtime: WebGPU scene renderer and material library. */
(function () {
  'use strict';
  const IE = window.IEWeb;
  const { V, clamp, DEG, vec3, num } = IE;
  const P = { in0: 0, in1: 1, in2: 2, colorA: 5, colorB: 8, mode: 14, rampMode: 15, rampStops: 16, rampPos: 17, rampColor: 21, imageInterp: 33 };

  function resolveAsset(assets, raw) {
    const path = String(raw || '').replace(/\\/g, '/').replace(/^\.\//, '').replace(/^\/+/, '');
    if (!path) return '';
    if (assets.has(path)) return path;
    for (const prefix of ['Materials/', 'Assets/', 'Textures/', 'Audio/', 'Fonts/']) if (assets.has(prefix + path)) return prefix + path;
    return path;
  }
  IE.resolveAsset = resolveAsset;
  function resolveMaterialPath(assets, raw) {
    let path = String(raw || '').trim().replace(/\\/g, '/').replace(/^\.\//, '').replace(/^\/+/, '');
    if (!path) return '';
    if (!/\.imaterial$/i.test(path)) path += '.imaterial';
    if (assets.has(path)) return path;
    if (!path.startsWith('Materials/') && assets.has('Materials/' + path)) return 'Materials/' + path;
    return path;
  }

  class MaterialLibrary {
    constructor(model, assets) {
      this.model = model; this.assets = assets; this.cache = new Map(); this.graphCache = new Map();
      this.preview = IE.makePreviewMap(128); this.solid = { width: 1, height: 1, data: new Uint8Array([255, 255, 255, 255]) };
    }
    materialPaths() {
      const set = new Set();
      for (const o of this.model.objects) for (const r of (o.meshRenderers || [])) if (r.materialFile && String(r.materialFile).trim()) set.add(resolveMaterialPath(this.assets, r.materialFile) + '|' + (r.materialMode || 'Realtime'));
      return [...set];
    }
    async prepare() {
      // Decode UI images and material image nodes up front so rendering never
      // waits on image decoding in the middle of a frame.
      const images = new Set();
      for (const o of this.model.objects) if (o.ui && o.ui.imageFile) images.add(resolveAsset(this.assets, o.ui.imageFile));
      for (const key of this.materialPaths()) {
        const [path, mode] = key.split('|');
        if (mode === 'Baked') { const stem = path.split('/').pop().replace(/\.imaterial$/i, ''); for (const suffix of ['BaseColor', 'Roughness', 'Metallic', 'Emission', 'Normal']) images.add(`Textures/Baked/${stem}_${suffix}.png`); continue; }
        const graph = this.loadGraph(path); if (!graph) continue;
        for (const n of graph.nodes) if (n.type === 12 && n.image) images.add(resolveAsset(this.assets, n.image));
      }
      await Promise.all([...images].filter(Boolean).map((p) => this.assets.image(p)));
      for (const key of this.materialPaths()) this.build(key);
    }
    loadGraph(path) {
      if (this.graphCache.has(path)) return this.graphCache.get(path);
      let graph = null;
      if (this.assets.has(path)) { try { graph = JSON.parse(this.assets.text(path)); } catch (e) { console.warn('[web] invalid material', path, e); } }
      else if (/(^|\/)forge_copper\.imaterial$/i.test(path)) graph = IE.defaultMaterialGraph();
      this.graphCache.set(path, graph); return graph;
    }
    build(key) {
      if (this.cache.has(key)) return this.cache.get(key);
      const [path, mode] = key.split('|'); let runtime = { valid: false, base: null, averageMetallic: 0, smoothness: 0.5, emissionAverage: [0, 0, 0] };
      if (mode === 'Baked') {
        const stem = path.split('/').pop().replace(/\.imaterial$/i, '');
        const base = this.assets.imageSync(`Textures/Baked/${stem}_BaseColor.png`);
        if (base) {
          runtime.valid = true; runtime.base = base; runtime.averageMetallic = 0; runtime.smoothness = 0.5;
          const rough = this.assets.imageSync(`Textures/Baked/${stem}_Roughness.png`), metal = this.assets.imageSync(`Textures/Baked/${stem}_Metallic.png`), emission = this.assets.imageSync(`Textures/Baked/${stem}_Emission.png`);
          if (rough) runtime.smoothness = 1 - clamp(averageChannel(rough, 0), 0.035, 1);
          if (metal) runtime.averageMetallic = clamp(averageChannel(metal, 0), 0, 1);
          if (emission) runtime.emissionAverage = [averageChannel(emission, 0), averageChannel(emission, 1), averageChannel(emission, 2)];
        }
      } else {
        const graph = this.loadGraph(path);
        if (graph) {
          const imgs = {}; for (const n of graph.nodes) if (n.type === 12 && n.image) imgs[n.image] = this.assets.imageSync(resolveAsset(this.assets, n.image));
          try {
            const ev = IE.evaluateMaterialPixels(graph, imgs, 128);
            runtime = { valid: true, base: { width: ev.size, height: ev.size, data: ev.maps.base }, averageMetallic: ev.averageMetallic, smoothness: 1 - clamp(ev.averageRoughness, 0.035, 1), emissionAverage: ev.emissionAverage };
          } catch (e) { console.warn('[web] material evaluation failed', path, e); }
        }
      }
      this.cache.set(key, runtime); return runtime;
    }
    styleFor(renderer) {
      const raw = String(renderer.materialFile || '').trim();
      if (!raw) return { valid: false, bound: false, base: this.solid, tint: [0.84, 0.86, 0.90], metallic: 0, smoothness: 0.5, emission: [0, 0, 0], key: 'solid' };
      const key = resolveMaterialPath(this.assets, raw) + '|' + (renderer.materialMode || 'Realtime');
      const runtime = this.build(key);
      if (runtime.valid) return { valid: true, bound: true, base: runtime.base, tint: [1, 1, 1], metallic: clamp(runtime.averageMetallic, 0, 1), smoothness: clamp(runtime.smoothness, 0, 1), emission: runtime.emissionAverage, key: 'mat:' + key };
      return { valid: false, bound: true, base: this.preview, tint: [1, 1, 1], metallic: 0, smoothness: 0.5, emission: [0, 0, 0], key: 'preview' };
    }
  }
  function averageChannel(img, channel) {
    let sum = 0; const d = img.data, n = img.width * img.height;
    for (let i = 0; i < n; ++i) sum += d[i * 4 + channel] / 255;
    return sum / Math.max(1, n);
  }
  IE.MaterialLibrary = MaterialLibrary;

  // ---------------------------------------------------------------------
  // Geometry: ear clipping, normals, UVs, batches
  // ---------------------------------------------------------------------
  function planarPoint(p, ax, ay, az) {
    if (az >= ax && az >= ay) return [p[0], p[1]];
    if (ay >= ax) return [p[0], p[2]];
    return [p[1], p[2]];
  }
  function cross2(a, b, c) { return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]); }
  function insideTri(p, a, b, c, orientation) {
    const c1 = cross2(a, b, p) * orientation, c2 = cross2(b, c, p) * orientation, c3 = cross2(c, a, p) * orientation;
    return c1 >= -1e-9 && c2 >= -1e-9 && c3 >= -1e-9;
  }
  function triangulate(vertices, polygon) {
    const count = polygon.length; if (count < 3) return [];
    for (const c of polygon) if (c < 0 || c >= vertices.length) return [];
    let nx = 0, ny = 0, nz = 0;
    for (let i = 0; i < count; ++i) { const a = vertices[polygon[i]], b = vertices[polygon[(i + 1) % count]]; nx += (a[1] - b[1]) * (a[2] + b[2]); ny += (a[2] - b[2]) * (a[0] + b[0]); nz += (a[0] - b[0]) * (a[1] + b[1]); }
    const ax = Math.abs(nx), ay = Math.abs(ny), az = Math.abs(nz); if (ax * ax + ay * ay + az * az < 1e-20) return [];
    const pts = polygon.map((i) => planarPoint(vertices[i], ax, ay, az));
    let area = 0; for (let i = 0; i < count; ++i) { const a = pts[i], b = pts[(i + 1) % count]; area += a[0] * b[1] - b[0] * a[1]; }
    if (Math.abs(area) < 1e-12) return [];
    if (count === 3) return [polygon[0], polygon[1], polygon[2]];
    const orientation = area > 0 ? 1 : -1, remaining = pts.map((_, i) => i), result = [];
    while (remaining.length > 3) {
      let clipped = false; const m = remaining.length;
      for (let i = 0; i < m; ++i) {
        const ia = remaining[(i + m - 1) % m], ib = remaining[i], ic = remaining[(i + 1) % m];
        if (cross2(pts[ia], pts[ib], pts[ic]) * orientation <= 1e-9) continue;
        let blocked = false;
        for (const other of remaining) { if (other === ia || other === ib || other === ic) continue; if (insideTri(pts[other], pts[ia], pts[ib], pts[ic], orientation)) { blocked = true; break; } }
        if (blocked) continue;
        result.push(polygon[ia], polygon[ib], polygon[ic]); remaining.splice(i, 1); clipped = true; break;
      }
      if (!clipped) break;
    }
    if (remaining.length === 3) result.push(polygon[remaining[0]], polygon[remaining[1]], polygon[remaining[2]]);
    return result;
  }
  function faceNormal(vertices, polygon) {
    let n = [0, 0, 0];
    for (let i = 0; i < polygon.length; ++i) { const a = vertices[polygon[i]], b = vertices[polygon[(i + 1) % polygon.length]]; n = [n[0] + (a[1] - b[1]) * (a[2] + b[2]), n[1] + (a[2] - b[2]) * (a[0] + b[0]), n[2] + (a[0] - b[0]) * (a[1] + b[1])]; }
    return V.norm(n);
  }
  function defaultFaceUVs(vertices, polygon) {
    let minX = Infinity, maxX = -Infinity, minY = Infinity, maxY = -Infinity;
    for (const i of polygon) { const p = vertices[i]; minX = Math.min(minX, p[0]); maxX = Math.max(maxX, p[0]); minY = Math.min(minY, p[1]); maxY = Math.max(maxY, p[1]); }
    const sx = maxX - minX > 1e-9 ? 1 / (maxX - minX) : 1, sy = maxY - minY > 1e-9 ? 1 / (maxY - minY) : 1;
    return polygon.map((i) => [(vertices[i][0] - minX) * sx, (vertices[i][1] - minY) * sy]);
  }
  function buildSmoothNormals(mesh, faceNormals) {
    const byVertex = new Map();
    for (let pi = 0; pi < mesh.polygons.length; ++pi) for (const vi of mesh.polygons[pi]) { if (!byVertex.has(vi)) byVertex.set(vi, []); byVertex.get(vi).push(pi); }
    const threshold = Math.cos(clamp(num(mesh.autoSmoothAngle, 180), 0, 180) * DEG);
    return mesh.polygons.map((polygon, pi) => polygon.map((vi) => {
      const fn = faceNormals[pi]; let sum = [0, 0, 0];
      for (const pj of byVertex.get(vi) || []) { const other = faceNormals[pj]; if (V.dot(fn, other) >= threshold - 1e-6) sum = V.add(sum, other); }
      return V.len(sum) > 1e-8 ? V.norm(sum) : fn;
    }));
  }
  function rendererOwners(obj) {
    const count = obj.mesh.polygons.length, owners = new Array(count).fill(0), claimed = new Array(count).fill(false);
    for (let r = 0; r < obj.meshRenderers.length; ++r) for (const f of (obj.meshRenderers[r].faces || [])) if (Number.isInteger(f) && f >= 0 && f < count && !claimed[f]) { claimed[f] = true; owners[f] = r; }
    return owners;
  }
  function deformedVertices(obj) {
    const mesh = obj.mesh, bones = obj.bones || [];
    if (!mesh || !bones.length) return mesh.vertices;
    const poses = new Array(bones.length), visiting = new Array(bones.length).fill(0);
    const visit = (i) => {
      if (i < 0 || i >= bones.length || visiting[i] === 2 || visiting[i] === 1) return;
      visiting[i] = 1; let parentPose = IE.mat4.identity(); const parent = bones[i].parent;
      if (parent >= 0 && parent < bones.length && parent !== i) { visit(parent); if (visiting[parent] === 2) parentPose = poses[parent]; }
      const b = bones[i], r = IE.mat4.fromTransform({ position: [0, 0, 0], rotation: b.rotation, scale: [1, 1, 1] }), head = b.head || [0, 0, 0];
      r[12] = head[0] - (r[0] * head[0] + r[4] * head[1] + r[8] * head[2]);
      r[13] = head[1] - (r[1] * head[0] + r[5] * head[1] + r[9] * head[2]);
      r[14] = head[2] - (r[2] * head[0] + r[6] * head[1] + r[10] * head[2]);
      poses[i] = IE.mat4.multiply(parentPose, r); visiting[i] = 2;
    };
    for (let i = 0; i < bones.length; ++i) visit(i);
    return mesh.vertices.map((vertex) => {
      let nearest = 0, best = Infinity;
      for (let i = 0; i < bones.length; ++i) {
        const b = bones[i], h = b.head || [0, 0, 0], t = b.tail || [0, 0, 0], sx = t[0] - h[0], sy = t[1] - h[1], sz = t[2] - h[2], l2 = sx * sx + sy * sy + sz * sz;
        let u = l2 > 1e-12 ? ((vertex[0] - h[0]) * sx + (vertex[1] - h[1]) * sy + (vertex[2] - h[2]) * sz) / l2 : 0; u = clamp(u, 0, 1);
        const dx = vertex[0] - (h[0] + sx * u), dy = vertex[1] - (h[1] + sy * u), dz = vertex[2] - (h[2] + sz * u), d = dx * dx + dy * dy + dz * dz;
        if (d < best) { best = d; nearest = i; }
      }
      const p = poses[nearest];
      return [p[0] * vertex[0] + p[4] * vertex[1] + p[8] * vertex[2] + p[12], p[1] * vertex[0] + p[5] * vertex[1] + p[9] * vertex[2] + p[13], p[2] * vertex[0] + p[6] * vertex[1] + p[10] * vertex[2] + p[14]];
    });
  }
  IE.buildBatches = function (model, materials) {
    const batches = [];
    for (const obj of model.objects) {
      if (!model.isVisible(obj) || !obj.mesh || !obj.meshRenderers || !obj.meshRenderers.length) continue;
      const mesh = obj.mesh, vertices = deformedVertices(obj), polygons = mesh.polygons;
      if (!Array.isArray(vertices) || !vertices.length || !Array.isArray(polygons) || !polygons.length) continue;
      const faceNormals = polygons.map((p) => faceNormal(vertices, p)), smooth = mesh.smoothShading ? buildSmoothNormals(mesh, faceNormals) : null;
      const owners = rendererOwners(obj), ownerData = new Map();
      for (let pi = 0; pi < polygons.length; ++pi) {
        const polygon = polygons[pi]; if (!Array.isArray(polygon) || polygon.length < 3) continue;
        const fn = faceNormals[pi]; if (V.len(fn) < 0.5) continue;
        const tris = triangulate(vertices, polygon); if (!tris.length) continue;
        const uvs = Array.isArray(mesh.uvs?.[pi]) && mesh.uvs[pi].length === polygon.length ? mesh.uvs[pi] : defaultFaceUVs(vertices, polygon);
        const uvAt = (vi) => { const k = polygon.indexOf(vi); return k >= 0 && uvs[k] ? uvs[k] : [0, 0]; };
        const normalAt = (vi) => { if (!smooth) return fn; const k = polygon.indexOf(vi); return smooth[pi]?.[k] || fn; };
        const owner = owners[pi]; if (!ownerData.has(owner)) ownerData.set(owner, []);
        const out = ownerData.get(owner);
        for (let t = 0; t + 2 < tris.length; t += 3) {
          const ia = tris[t], ib = tris[t + 1], ic = tris[t + 2]; if (ia === ib || ib === ic || ia === ic) continue;
          const a = vertices[ia], b = vertices[ib], c = vertices[ic], cr = V.cross(V.sub(b, a), V.sub(c, a)); if (V.dot(cr, cr) < 1e-16) continue;
          for (const [vi, pos] of [[ia, a], [ib, b], [ic, c]]) { const n = normalAt(vi), uv = uvAt(vi); out.push(pos[0], pos[1], pos[2], n[0], n[1], n[2], uv[0], uv[1], 1, 1, 1); }
        }
      }
      for (const [owner, data] of ownerData) {
        if (!data.length) continue;
        const r = obj.meshRenderers[owner]; const style = materials.styleFor(r);
        const arr = new Float32Array(data), tint = style.tint;
        for (let i = 0; i < arr.length; i += 11) { arr[i + 8] = tint[0]; arr[i + 9] = tint[1]; arr[i + 10] = tint[2]; }
        batches.push({ objectId: obj.id, vertices: arr, vertexCount: arr.length / 11, style, metallic: style.metallic, smoothness: style.smoothness, emission: style.emission });
      }
    }
    return batches;
  };

  // ---------------------------------------------------------------------
  // WGSL
  // ---------------------------------------------------------------------
  const SCENE_WGSL = `
struct DrawUniform {
  viewProj: mat4x4f,
  model: mat4x4f,
  camera: vec4f,      // xyz eye (perspective) or toward-viewer (ortho), w = perspective
  material: vec4f,    // metallic, smoothness, emission.r, emission.g
  material2: vec4f,   // emission.b, reserved
};
@group(0) @binding(0) var<uniform> u: DrawUniform;
@group(0) @binding(1) var albedoSampler: sampler;
@group(0) @binding(2) var albedoTex: texture_2d<f32>;

struct Light {
  colorIntensity: vec4f,
  positionType: vec4f,
  forwardShadow: vec4f,
  lightParams: vec4f,
  areaParams: vec4f,
  shadowParams: vec4f,
  areaRight: vec4f,
  areaUp: vec4f,
  shadowMatrices: array<mat4x4f, 6>,
  shadowDepth: vec4f,
};
struct LightSet { lights: array<Light, 16> };
@group(1) @binding(0) var<uniform> lightSet: LightSet;
@group(1) @binding(1) var shadowMaps: texture_depth_2d_array;
@group(1) @binding(2) var shadowSampler: sampler_comparison;

struct VIn {
  @location(0) position: vec3f,
  @location(1) normal: vec3f,
  @location(2) uv: vec2f,
  @location(3) tint: vec3f,
};
struct VOut {
  @builtin(position) clip: vec4f,
  @location(0) world: vec3f,
  @location(1) normal: vec3f,
  @location(2) uv: vec2f,
  @location(3) tint: vec3f,
};
@vertex fn vs(input: VIn) -> VOut {
  var out: VOut;
  let world = u.model * vec4f(input.position, 1.0);
  out.clip = u.viewProj * world;
  out.world = world.xyz;
  out.normal = (u.model * vec4f(input.normal, 0.0)).xyz;
  out.uv = input.uv;
  out.tint = input.tint;
  return out;
}

const PI = 3.141592653589793;
const SHADOW_DISC = array<vec2f, 16>(
  vec2f(0.176777, 0.0), vec2f(-0.225772, 0.206826), vec2f(0.034558, -0.393771),
  vec2f(0.284571, 0.371173), vec2f(-0.522223, -0.092374), vec2f(0.494695, -0.314685),
  vec2f(-0.165466, 0.615525), vec2f(-0.315561, -0.607594), vec2f(0.684642, 0.250030),
  vec2f(-0.712256, 0.294009), vec2f(0.343355, -0.733729), vec2f(0.253730, 0.808932),
  vec2f(-0.764746, -0.443186), vec2f(0.897134, -0.197232), vec2f(-0.547507, 0.778772),
  vec2f(-0.126487, -0.976090));

fn safeNormalize(v: vec3f) -> vec3f {
  let l = dot(v, v);
  return select(vec3f(0.0, 0.0, 1.0), v * inverseSqrt(l), l > 1e-12);
}
fn normalizeOrZero(v: vec3f) -> vec3f {
  let l = dot(v, v);
  return select(vec3f(0.0), v * inverseSqrt(l), l > 1e-12);
}
fn rangeAttenuation(d: f32, range: f32) -> f32 {
  if (!(range > 0.0) || !(d >= 0.0)) { return 0.0; }
  let ratio = d / (range * range);
  if (ratio >= 1.0) { return 0.0; }
  let window = 1.0 - ratio * ratio;
  return (window * window) / (1.0 + 25.0 * ratio);
}
fn shadowRotation(x: u32, y: u32, li: u32) -> u32 {
  var h = ((x * 0x9E3779B1u) ^ (y * 0x85EBCA77u) ^ ((li + 1u) * 0xC2B2AE3Du));
  h ^= h >> 15u; h *= 0x2C1B3C6Du; h ^= h >> 12u; h *= 0x297A2D39u; h ^= h >> 15u;
  return h & 63u;
}
fn sampleShadow(uv: vec2f, layer: f32, reference: f32) -> f32 {
  if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) { return 1.0; }
  return textureSampleCompareLevel(shadowMaps, shadowSampler, uv, i32(layer + 0.5), reference);
}
fn shadowVisibility(light: Light, lightIndex: i32, worldPosition: vec3f, normal: vec3f, frag: vec4f) -> f32 {
  let strength = clamp(light.shadowParams.x, 0.0, 1.0);
  let shadowType = i32(light.forwardShadow.w + 0.5);
  let layerBase = i32(light.areaRight.w + 0.5);
  let kind = i32(light.positionType.w + 0.5);
  if (shadowType < 1 || layerBase < 0 || kind == 3 || !(strength > 0.0)) { return 1.0; }
  let normalOffset = max(0.0, light.shadowParams.z) * 0.01;
  let tMin = max(0.0005, max(0.0, light.shadowParams.y) * 0.01);
  let origin = worldPosition + normal * normalOffset;
  let nearPlane = light.shadowParams.w;
  let farPlane = light.shadowDepth.x;
  let directional = kind == 0;
  var face = 0;
  if (!directional && kind == 1) {
    let rel = origin - light.positionType.xyz; let mag = abs(rel);
    if (mag.x >= mag.y && mag.x >= mag.z) { face = select(1, 0, rel.x >= 0.0); }
    else if (mag.y >= mag.z) { face = select(3, 2, rel.y >= 0.0); }
    else { face = select(5, 4, rel.z >= 0.0); }
  }
  let clip = light.shadowMatrices[face] * vec4f(origin, 1.0);
  if (!(clip.w > 0.0)) { return 1.0; }
  let ndc = clip.xyz / clip.w;
  if (ndc.z <= 0.0 || ndc.z >= 1.0) { return 1.0; }
  let shadowUv = ndc.xy * 0.5 + vec2f(0.5);
  var bias: f32;
  if (directional) { bias = light.shadowDepth.y; }
  else { let pn = max(0.0001, nearPlane); bias = tMin * farPlane * pn / ((farPlane - pn) * clip.w * clip.w); }
  let layer = f32(layerBase + face);
  var visibility: f32;
  if (shadowType < 2) { visibility = sampleShadow(shadowUv, layer, ndc.z - bias); }
  else {
    var filterRadius: vec2f;
    if (directional) {
      let viewDepth = nearPlane + ndc.z * (farPlane - nearPlane);
      let lm = light.shadowMatrices[0];
      let ps = vec2f(length(vec3f(lm[0][0], lm[1][0], lm[2][0])), length(vec3f(lm[0][1], lm[1][1], lm[2][1])));
      filterRadius = vec2f(0.03) * ps * max(viewDepth, 0.0);
    } else {
      let lm = light.shadowMatrices[face];
      let ps = length(vec3f(lm[0][1], lm[1][1], lm[2][1]));
      filterRadius = vec2f(0.03 * ps);
    }
    let reference = ndc.z - bias;
    let rotation = shadowRotation(u32(frag.x), u32(frag.y), u32(lightIndex));
    let angle = f32(rotation) * (2.0 * PI / 64.0);
    let cs = cos(angle); let sn = sin(angle);
    var sum = 0.0;
    for (var si = 0; si < 16; si++) {
      let disc = SHADOW_DISC[si];
      let rotated = vec2f(disc.x * cs - disc.y * sn, disc.x * sn + disc.y * cs);
      sum += sampleShadow(shadowUv + rotated * filterRadius, layer, reference);
    }
    visibility = sum / 16.0;
  }
  return 1.0 - (1.0 - visibility) * strength;
}
fn accumulateLight(light: Light, toLight: vec3f, attenuation: f32, visibility: f32, normal: vec3f, viewDir: vec3f, shininess: f32, diffuseSum: ptr<function, vec3f>, specularSum: ptr<function, vec3f>) {
  if (!(attenuation > 0.0) || !(visibility > 0.0) || !(light.colorIntensity.w > 0.0)) { return; }
  let nDotL = dot(normal, toLight);
  if (nDotL <= 0.0) { return; }
  let power = light.colorIntensity.w * attenuation * visibility;
  *diffuseSum += light.colorIntensity.rgb * (power * nDotL);
  let halfVector = normalizeOrZero(toLight + viewDir);
  let nDotH = max(dot(normal, halfVector), 0.0);
  if (nDotH > 0.0) { *specularSum += light.colorIntensity.rgb * (power * pow(nDotH, shininess)); }
}
fn accumulateAreaLight(light: Light, worldPosition: vec3f, normal: vec3f, viewDir: vec3f, shininess: f32, diffuseSum: ptr<function, vec3f>, specularSum: ptr<function, vec3f>) {
  let right = light.areaRight.xyz; let up = light.areaUp.xyz; let forward = safeNormalize(light.forwardShadow.xyz);
  let shape = i32(light.areaParams.w + 0.5);
  if (shape == 0) {
    let nodes = array<f32, 3>(-0.7745966692, 0.0, 0.7745966692);
    let weights = array<f32, 3>(0.5555555556, 0.8888888889, 0.5555555556);
    let halfW = max(0.0, light.areaParams.x) * 0.5; let halfH = max(0.0, light.areaParams.y) * 0.5;
    for (var iy = 0; iy < 3; iy++) {
      for (var ix = 0; ix < 3; ix++) {
        let weight = weights[ix] * weights[iy];
        let samplePos = light.positionType.xyz + right * (halfW * nodes[ix]) + up * (halfH * nodes[iy]);
        let toward = samplePos - worldPosition; let dsq = dot(toward, toward);
        let attenuation = (1.0 / (1.0 + dsq)) * weight / 4.0;
        let toLight = normalizeOrZero(toward);
        if (dot(toLight, toLight) < 0.5 || dot(forward, -toLight) <= 0.0) { continue; }
        accumulateLight(light, toLight, attenuation, 1.0, normal, viewDir, shininess, diffuseSum, specularSum);
      }
    }
  } else {
    let radii = array<f32, 2>(0.4597008434, 0.8185567014);
    let weights = array<f32, 2>(0.1259391805, 0.1323941528);
    let radius = max(0.0, light.areaParams.z); let center = light.positionType.xyz;
    for (var si = 0; si < 7; si++) {
      var offset = vec2f(0.0); var weight = 0.225;
      if (si > 0) { let ring = (si - 1) / 3; let spoke = (si - 1) % 3; let angle = 2.0 * PI * f32(spoke) / 3.0; offset = vec2f(cos(angle), sin(angle)) * (radius * radii[ring]); weight = weights[ring]; }
      let samplePos = center + right * offset.x + up * offset.y;
      let toward = samplePos - worldPosition; let dsq = dot(toward, toward);
      let attenuation = (1.0 / (1.0 + dsq)) * weight;
      let toLight = normalizeOrZero(toward);
      if (dot(toLight, toLight) < 0.5 || dot(forward, -toLight) <= 0.0) { continue; }
      accumulateLight(light, toLight, attenuation, 1.0, normal, viewDir, shininess, diffuseSum, specularSum);
    }
  }
}

@fragment fn fs(input: VOut, @builtin(front_facing) front: bool) -> @location(0) vec4f {
  let base = textureSample(albedoTex, albedoSampler, vec2f(input.uv.x, 1.0 - input.uv.y)).rgb * input.tint;
  var normal = safeNormalize(input.normal);
  if (!front) { normal = -normal; }
  let view = select(safeNormalize(u.camera.xyz), safeNormalize(u.camera.xyz - input.world), u.camera.w > 0.5);
  let metallic = clamp(u.material.x, 0.0, 1.0);
  let smoothness = clamp(u.material.y, 0.0, 1.0);
  let emission = vec3f(u.material.z, u.material.w, u.material2.x);
  var lit: vec3f;
  let shininess = 4.0 + smoothness * smoothness * 150.0;
  let diffuseScale = 0.66 * (1.0 - 0.24 * metallic);
  let specularScale = (0.10 + 0.62 * smoothness) * (0.40 + 0.60 * metallic);
  let rim = pow(1.0 - max(dot(normal, view), 0.0), 3.0) * (0.045 + 0.075 * smoothness);
  let ambient = 0.12 + 0.035 * max(normal.z, 0.0);
  var diffuseSum = vec3f(0.0); var specularSum = vec3f(0.0); var indirectFill = vec3f(0.0);
  var count = 0;
  for (var li = 0; li < 16; li++) {
    let light = lightSet.lights[li];
    // Lights with an unset intensity are skipped.  Scene zero-light fallback
    // is selected by the host passing lightCount via light 15's unused slot.
    if (li == 15) { count = i32(light.colorIntensity.w + 0.5); break; }
    if (!(light.colorIntensity.w > 0.0)) { continue; }
    if (light.lightParams.w > 0.0) { indirectFill += light.colorIntensity.rgb * (light.colorIntensity.w * light.lightParams.w * 0.025); }
    let kind = i32(light.positionType.w + 0.5);
    if (kind == 0) {
      let toLight = -safeNormalize(light.forwardShadow.xyz);
      if (dot(normal, toLight) <= 0.0) { continue; }
      let visibility = shadowVisibility(light, li, input.world, normal, input.clip);
      accumulateLight(light, toLight, 1.0, visibility, normal, view, shininess, &diffuseSum, &specularSum);
    } else if (kind == 1 || kind == 2) {
      let offset = light.positionType.xyz - input.world; let dsq = dot(offset, offset);
      var attenuation = rangeAttenuation(dsq, light.lightParams.x);
      if (attenuation <= 0.0) { continue; }
      let toLight = normalizeOrZero(offset);
      if (dot(toLight, toLight) < 0.5) { continue; }
      if (kind == 2) {
        let cosTheta = clamp(dot(-toLight, safeNormalize(light.forwardShadow.xyz)), -1.0, 1.0);
        let outerHalf = clamp(light.lightParams.y, 1.0, 179.0) * 0.5 * PI / 180.0;
        let innerHalf = clamp(light.lightParams.z, 0.0, light.lightParams.y) * 0.5 * PI / 180.0;
        let cosOuter = cos(outerHalf); let cosInner = cos(innerHalf); var cone: f32;
        if (cosInner > cosOuter + 1e-6) { let t = clamp((cosTheta - cosOuter) / (cosInner - cosOuter), 0.0, 1.0); cone = t * t * (3.0 - 2.0 * t); }
        else { cone = select(0.0, 1.0, cosTheta >= cosOuter); }
        attenuation *= cone;
      }
      if (attenuation <= 0.0 || dot(normal, toLight) <= 0.0) { continue; }
      let visibility = shadowVisibility(light, li, input.world, normal, input.clip);
      accumulateLight(light, toLight, attenuation, visibility, normal, view, shininess, &diffuseSum, &specularSum);
    } else if (kind == 3) {
      accumulateAreaLight(light, input.world, normal, view, shininess, &diffuseSum, &specularSum);
    }
  }
  if (count <= 0) {
    let lightDir = safeNormalize(vec3f(-0.35, -0.55, 0.78));
    let diffuse = 0.66 * max(dot(normal, lightDir), 0.0) * (1.0 - 0.24 * metallic);
    let amb = 0.36 + 0.05 * max(normal.z, 0.0);
    let halfVector = safeNormalize(lightDir + view);
    let spec = pow(max(dot(normal, halfVector), 0.0), shininess) * (0.10 + 0.62 * smoothness) * (0.40 + 0.60 * metallic);
    let studioRim = pow(1.0 - max(dot(normal, view), 0.0), 3.0) * (0.045 + 0.075 * smoothness);
    lit = base * (amb + diffuse + studioRim + spec * metallic) + vec3f(spec * (1.0 - metallic)) + emission;
  } else {
    let channel = base * (ambient + rim + indirectFill + diffuseSum * diffuseScale) + specularSum * specularScale * (base * metallic + vec3f(1.0 - metallic));
    lit = clamp(channel, vec3f(0.0), vec3f(1.0)) + emission;
  }
  return vec4f(clamp(lit, vec3f(0.0), vec3f(1.0)), 1.0);
}`;

  const SHADOW_WGSL = `
struct ShadowUniform { lightViewProj: mat4x4f };
@group(0) @binding(0) var<uniform> su: ShadowUniform;
@vertex fn vs(@location(0) position: vec3f) -> @builtin(position) vec4f {
  return su.lightViewProj * vec4f(position, 1.0);
}`;

  // ---------------------------------------------------------------------
  // WebGPU renderer
  // ---------------------------------------------------------------------
  class WebGPURenderer {
    constructor(canvas) { this.canvas = canvas; this.device = null; this.context = null; this.format = 'bgra8unorm'; this.batches = []; this.batchBuffers = []; this.textureCache = new Map(); this.shadow = null; this.lastGeometryRevision = -1; }
    async init() {
      if (!navigator.gpu) throw new Error('浏览器未提供 WebGPU。请使用最新版 Chrome / Edge，并开启 WebGPU。');
      const adapter = await navigator.gpu.requestAdapter({ powerPreference: 'high-performance' });
      if (!adapter) throw new Error('找不到可用的 WebGPU 适配器（显卡驱动可能不受支持）。');
      const device = await adapter.requestDevice();
      this.device = device; this.adapterInfo = adapter.info || {};
      device.addEventListener('uncapturederror', (event) => console.error('[webgpu]', event.error?.message || event.error));
      device.lost.then((info) => { window.dispatchEvent(new CustomEvent('ie-gpu-lost', { detail: info })); });
      this.canvas.width = Math.max(1, Math.floor(window.innerWidth * Math.min(devicePixelRatio || 1, 2)));
      this.canvas.height = Math.max(1, Math.floor(window.innerHeight * Math.min(devicePixelRatio || 1, 2)));
      this.context = this.canvas.getContext('webgpu');
      if (!this.context) throw new Error('无法创建 WebGPU 画布上下文。');
      this.format = navigator.gpu.getPreferredCanvasFormat();
      this.context.configure({ device, format: this.format, alphaMode: 'opaque' });
      const sceneModule = device.createShaderModule({ code: SCENE_WGSL });
      const info = await sceneModule.getCompilationInfo?.();
      const errors = (info?.messages || []).filter((m) => m.type === 'error'); if (errors.length) throw new Error('WebGPU 着色器编译失败：' + errors.map((m) => m.message).join('; '));
      this.scenePipeline = await device.createRenderPipelineAsync({
        layout: 'auto',
        vertex: { module: sceneModule, entryPoint: 'vs', buffers: [{ arrayStride: 44, attributes: [
          { shaderLocation: 0, offset: 0, format: 'float32x3' }, { shaderLocation: 1, offset: 12, format: 'float32x3' },
          { shaderLocation: 2, offset: 24, format: 'float32x2' }, { shaderLocation: 3, offset: 32, format: 'float32x3' }] }] },
        fragment: { module: sceneModule, entryPoint: 'fs', targets: [{ format: this.format }] },
        primitive: { topology: 'triangle-list', cullMode: 'none' },
        depthStencil: { format: 'depth24plus', depthWriteEnabled: true, depthCompare: 'less' },
      });
      this.sceneLayouts = { draw: this.scenePipeline.getBindGroupLayout(0), lights: this.scenePipeline.getBindGroupLayout(1) };
      const shadowModule = device.createShaderModule({ code: SHADOW_WGSL });
      this.shadowPipeline = await device.createRenderPipelineAsync({
        layout: 'auto', vertex: { module: shadowModule, entryPoint: 'vs', buffers: [{ arrayStride: 44, attributes: [{ shaderLocation: 0, offset: 0, format: 'float32x3' }] }] },
        primitive: { topology: 'triangle-list', cullMode: 'none' },
        depthStencil: { format: 'depth32float', depthWriteEnabled: true, depthCompare: 'less', depthBias: 2, depthBiasSlopeScale: 2.0 },
      });
      this.shadowDrawLayout = this.shadowPipeline.getBindGroupLayout(0);
      this.sampler = device.createSampler({ magFilter: 'linear', minFilter: 'linear', addressModeU: 'repeat', addressModeV: 'repeat' });
      this.shadowSampler = device.createSampler({ compare: 'less-equal', magFilter: 'linear', minFilter: 'linear', addressModeU: 'clamp-to-edge', addressModeV: 'clamp-to-edge' });
      this.depthTexture = null; this.depthView = null; this.depthSize = [0, 0];
      this.lightBuffer = device.createBuffer({ size: 16 * 528, usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST });
      this.lightsBindGroup = device.createBindGroup({ layout: this.sceneLayouts.lights, entries: [
        { binding: 0, resource: { buffer: this.lightBuffer } }, { binding: 1, resource: this.getShadowView() }, { binding: 2, resource: this.shadowSampler }] });
    }
    getShadowView() {
      if (!this.shadow || this.shadow.layers < 1) {
        if (this.shadow?.texture) { this.shadow.texture.destroy(); }
        const texture = this.device.createTexture({ size: [1, 1, 1], format: 'depth32float', usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.RENDER_ATTACHMENT });
        this.shadow = { texture, layers: 1, views: [], depthView: texture.createView({ dimension: '2d', baseArrayLayer: 0, arrayLayerCount: 1 }), size: 1 };
      }
      return this.shadow.texture.createView({ dimension: '2d-array', arrayLayerCount: this.shadow.layers });
    }
    ensureShadow(layers) {
      layers = Math.max(1, layers);
      if (this.shadow && this.shadow.layers === layers && this.shadow.views.length === layers) return;
      if (this.shadow?.texture) this.shadow.texture.destroy();
      const size = 2048, texture = this.device.createTexture({ size: [size, size, layers], format: 'depth32float', usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.RENDER_ATTACHMENT });
      const views = []; for (let i = 0; i < layers; ++i) views.push(texture.createView({ dimension: '2d', baseArrayLayer: i, arrayLayerCount: 1 }));
      this.shadow = { texture, layers, views, size, depthView: views[0] };
      this.lightsBindGroup = this.device.createBindGroup({ layout: this.sceneLayouts.lights, entries: [
        { binding: 0, resource: { buffer: this.lightBuffer } }, { binding: 1, resource: texture.createView({ dimension: '2d-array', arrayLayerCount: layers }) }, { binding: 2, resource: this.shadowSampler }] });
    }
    ensureDepth(w, h) {
      if (this.depthTexture && this.depthSize[0] === w && this.depthSize[1] === h) return;
      if (this.depthTexture) this.depthTexture.destroy();
      this.depthTexture = this.device.createTexture({ size: [w, h], format: 'depth24plus', usage: GPUTextureUsage.RENDER_ATTACHMENT });
      this.depthView = this.depthTexture.createView(); this.depthSize = [w, h];
    }
    textureFor(style) {
      if (this.textureCache.has(style.key)) return this.textureCache.get(style.key);
      const image = style.base, texture = this.device.createTexture({ size: [image.width, image.height, 1], format: style.key === 'solid' ? 'rgba8unorm' : 'rgba8unorm-srgb', usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST });
      this.device.queue.writeTexture({ texture }, image.data, { bytesPerRow: image.width * 4, rowsPerImage: image.height }, [image.width, image.height, 1]);
      const entry = { texture, view: texture.createView() }; this.textureCache.set(style.key, entry); return entry;
    }
    rebuild(model, materials) {
      for (const b of this.batchBuffers) { b.vertex.destroy(); b.uniform.destroy(); }
      this.batchBuffers = [];
      this.batches = IE.buildBatches(model, materials);
      for (const batch of this.batches) {
        const vertex = this.device.createBuffer({ size: batch.vertices.byteLength, usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST });
        this.device.queue.writeBuffer(vertex, 0, batch.vertices);
        const uniform = this.device.createBuffer({ size: 176, usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST });
        const tex = this.textureFor(batch.style);
        const bindGroup = this.device.createBindGroup({ layout: this.sceneLayouts.draw, entries: [
          { binding: 0, resource: { buffer: uniform } }, { binding: 1, resource: this.sampler }, { binding: 2, resource: tex.view }] });
        this.batchBuffers.push({ vertex, uniform, bindGroup, vertexCount: batch.vertexCount, batch });
      }
      this.lastGeometryRevision = model.geometryRevision;
    }
    shadowCasterBuffer(batch) {
      // The scene vertex buffer already starts with position (stride 44), so
      // the shadow pipeline reuses it with the same vertex buffer layout.
      return null;
    }
    render(model, camera, width, height, fixedAlpha) {
      if (!this.device) return;
      if (this.lastGeometryRevision !== model.geometryRevision) this.rebuild(model, this.materials);
      if (this.canvas.width !== width || this.canvas.height !== height) { this.canvas.width = width; this.canvas.height = height; this.context.configure({ device: this.device, format: this.format, alphaMode: 'opaque' }); }
      const device = this.device, aspect = Math.max(1, width) / Math.max(1, height);
      this.ensureDepth(width, height);
      const eye = camera.eye, forward = camera.forward, up = camera.up, right = camera.right;
      const view = [right[0], up[0], forward[0], 0, right[1], up[1], forward[1], 0, right[2], up[2], forward[2], 0, -V.dot(right, eye), -V.dot(up, eye), -V.dot(forward, eye), 1];
      const near = Math.max(camera.nearPlane, 1e-4), far = Math.max(camera.farPlane, near + 1e-4), proj = new Float32Array(16);
      if (camera.perspective) { const th = Math.max(camera.tanHalfFov, 1e-4); proj[0] = 1 / (th * aspect); proj[5] = 1 / th; proj[10] = far / (far - near); proj[11] = 1; proj[14] = -(far * near) / (far - near); }
      else { proj[0] = 1 / (camera.orthoSize * aspect); proj[5] = 1 / camera.orthoSize; proj[10] = 1 / (far - near); proj[14] = -near / (far - near); proj[15] = 1; }
      const viewProj = IE.mat4.multiply(proj, view);

      // ---- Lights + shadow matrices ----------------------------------
      const lights = [], lightRecords = [];
      for (const obj of model.objects) {
        if (!obj.light || !model.isVisible(obj)) continue;
        if (lights.length >= 15) break;
        const l = obj.light, w = model.worldMatrix(obj), pos = [w[12], w[13], w[14]];
        const r = V.norm([w[0], w[1], w[2]]), u = V.norm([w[4], w[5], w[6]]), f = V.norm([-w[8], -w[9], -w[10]]);
        lights.push({ l, pos, r, u, f }); lightRecords.push(obj);
      }
      const lightBytes = new ArrayBuffer(16 * 528), lf = new Float32Array(lightBytes), lu = new Uint32Array(lightBytes);
      let shadowLayers = 0; const shadowJobs = [];
      const casterPoints = [];
      for (const obj of model.objects) { if (model.isVisible(obj) && obj.mesh && obj.meshRenderers?.length) { const w = model.worldMatrix(obj); for (const p of obj.mesh.vertices || []) casterPoints.push([w[0] * p[0] + w[4] * p[1] + w[8] * p[2] + w[12], w[1] * p[0] + w[5] * p[1] + w[9] * p[2] + w[13], w[2] * p[0] + w[6] * p[1] + w[10] * p[2] + w[14]]); } }
      for (let i = 0; i < lights.length; ++i) {
        const { l, pos, r, u, f } = lights[i], base = i * 132;
        lf.set([l.color[0], l.color[1], l.color[2], l.intensity], base + 0);
        lf.set([pos[0], pos[1], pos[2], l.type], base + 4);
        lf.set([f[0], f[1], f[2], l.shadowType], base + 8);
        lf.set([l.range, l.spotAngle, l.innerSpotAngle, l.indirectMultiplier], base + 12);
        lf.set([l.areaWidth, l.areaHeight, l.areaRadius, l.areaShape], base + 16);
        lf.set([l.shadowStrength, l.shadowBias, l.shadowNormalBias, l.shadowNearPlane], base + 20);
        lf.set([r[0], r[1], r[2], -1], base + 24); lf.set([u[0], u[1], u[2], 0], base + 28);
        // Zero the six shadow matrices first.
        for (let k = 0; k < 96; ++k) lf[base + 32 + k] = 0;
        lf.set([l.shadowNearPlane, 0, 0, 0], base + 128);
        if (!(l.intensity > 0) || l.type === 3 || l.shadowType === 0 || !(l.shadowStrength > 0) || !casterPoints.length) continue;
        let layers = l.type === 1 ? 6 : 1, matrices = [], built = false, nearPlane = 0, farPlane = 0, tMin = 0;
        if (l.type === 0) {
          const basis = lightBasis(f); let minX = Infinity, maxX = -Infinity, minY = Infinity, maxY = -Infinity, minZ = Infinity, maxZ = -Infinity;
          for (const p of casterPoints) { const x = V.dot(basis.right, p), y = V.dot(basis.up, p), z = V.dot(f, p); minX = Math.min(minX, x); maxX = Math.max(maxX, x); minY = Math.min(minY, y); maxY = Math.max(maxY, y); minZ = Math.min(minZ, z); maxZ = Math.max(maxZ, z); }
          if (Number.isFinite(minX) && maxX > minX && maxY > minY) {
            const cx = (minX + maxX) / 2, cy = (minY + maxY) / 2, pad = Math.max(0.02, 0.02 * Math.max(maxX - minX, maxY - minY)), hw = (maxX - minX) / 2 + pad, hh = (maxY - minY) / 2 + pad, dp = Math.max(0.05, 0.05 * (maxZ - minZ));
            nearPlane = minZ - dp; farPlane = maxZ + dp;
            if (farPlane > nearPlane + 0.001) {
              const p = [1 / hw, 0, 0, -cx / hw, 0, -1 / hh, 0, cy / hh, 0, 0, 1 / (farPlane - nearPlane), -nearPlane / (farPlane - nearPlane), 0, 0, 0, 1];
              matrices = [shadowViewProj([0, 0, 0], basis.right, basis.up, f, p)]; tMin = Math.max(0.0005, Math.max(0, l.shadowBias) * 0.01); built = true;
            }
          }
        } else {
          nearPlane = Math.max(0.01, l.shadowNearPlane); farPlane = l.range;
          if (farPlane > nearPlane + 0.001) {
            const p = new Array(16).fill(0);
            if (l.type === 2) {
              const th = Math.tan(clamp(l.spotAngle, 1, 179) * 0.5 * DEG); if (th > 1e-5) { p[0] = 1 / th; p[5] = -1 / th; p[10] = farPlane / (farPlane - nearPlane); p[11] = -farPlane * nearPlane / (farPlane - nearPlane); p[14] = 1; matrices = [shadowViewProj(pos, r, u, f, p)]; built = true; }
            } else if (l.type === 1) {
              p[0] = 1; p[5] = -1; p[10] = farPlane / (farPlane - nearPlane); p[11] = -farPlane * nearPlane / (farPlane - nearPlane); p[14] = 1;
              const dirs = [[1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]];
              matrices = dirs.map((d) => { const b = lightBasis(d); return shadowViewProj(pos, b.right, b.up, d, p); }); built = true;
            }
            if (built) { tMin = 0; }
          }
        }
        if (!built) continue;
        const layerBase = shadowLayers; lf[base + 24 + 3] = layerBase; lf[base + 28 + 3] = layers; lf[base + 20 + 3] = nearPlane; lf[base + 128] = farPlane; lf[base + 129] = l.type === 0 ? tMin / (farPlane - nearPlane) : 0;
        for (let fce = 0; fce < layers; ++fce) lf.set(matrices[fce], base + 32 + fce * 16);
        for (let fce = 0; fce < layers; ++fce) shadowJobs.push({ matrix: matrices[fce], layer: layerBase + fce });
        shadowLayers += layers;
      }
      lf[15 * 132 + 3] = lights.length; // light count marker read by the fragment shader
      this.device.queue.writeBuffer(this.lightBuffer, 0, lightBytes);
      this.ensureShadow(shadowLayers);

      const encoder = device.createCommandEncoder();
      // ---- Shadow pass ----------------------------------------------
      if (shadowJobs.length) {
        const shadowUniforms = [];
        for (const job of shadowJobs) {
          const view = this.shadow.views[job.layer], pass = encoder.beginRenderPass({ colorAttachments: [], depthStencilAttachment: { view, depthClearValue: 1, depthLoadOp: 'clear', depthStoreOp: 'store' } });
          pass.setPipeline(this.shadowPipeline);
          for (const b of this.batchBuffers) {
            const uniform = device.createBuffer({ size: 64, usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST });
            device.queue.writeBuffer(uniform, 0, new Float32Array(job.matrix));
            shadowUniforms.push(uniform);
            const bg = device.createBindGroup({ layout: this.shadowDrawLayout, entries: [{ binding: 0, resource: { buffer: uniform } }] });
            pass.setBindGroup(0, bg); pass.setVertexBuffer(0, b.vertex); pass.draw(b.vertexCount);
          }
          pass.end();
        }
      }
      // ---- Main pass -------------------------------------------------
      const pass = encoder.beginRenderPass({ colorAttachments: [{ view: this.context.getCurrentTexture().createView(), clearValue: { r: camera.background[0], g: camera.background[1], b: camera.background[2], a: 1 }, loadOp: 'clear', storeOp: 'store' }], depthStencilAttachment: { view: this.depthView, depthClearValue: 1, depthLoadOp: 'clear', depthStoreOp: 'store' } });
      pass.setPipeline(this.scenePipeline); pass.setBindGroup(1, this.lightsBindGroup);
      for (const b of this.batchBuffers) {
        const batch = b.batch, obj = model.objectById(batch.objectId), modelMatrix = model.worldMatrix(obj);
        const data = new Float32Array(44); data.set(viewProj, 0); data.set(modelMatrix, 16);
        data.set([eye[0], eye[1], eye[2], camera.perspective ? 1 : 0], 32);
        data.set([batch.metallic, batch.smoothness, batch.emission[0], batch.emission[1]], 36);
        data.set([batch.emission[2], 0, 0, 0], 40);
        device.queue.writeBuffer(b.uniform, 0, data);
        pass.setBindGroup(0, b.bindGroup); pass.setVertexBuffer(0, b.vertex); pass.draw(b.vertexCount);
      }
      pass.end(); device.queue.submit([encoder.finish()]);
    }
  }

  function lightBasis(forward) {
    const reference = Math.abs(forward[2]) < 0.999 ? [0, 0, 1] : [0, 1, 0];
    let right = V.norm(V.cross(forward, reference));
    if (V.dot(right, right) < 0.5) right = V.norm(V.cross(forward, [1, 0, 0]));
    let up = V.norm(V.cross(right, forward)); if (V.dot(up, up) < 0.5) up = [0, 0, 1];
    return { right, up };
  }
  function mulRow(a, b) { const o = new Array(16).fill(0); for (let r = 0; r < 4; ++r) for (let c = 0; c < 4; ++c) for (let k = 0; k < 4; ++k) o[r * 4 + c] += a[r * 4 + k] * b[k * 4 + c]; return o; }
  function shadowViewProj(eye, right, up, forward, projection) {
    const view = [right[0], right[1], right[2], -V.dot(right, eye), up[0], up[1], up[2], -V.dot(up, eye), forward[0], forward[1], forward[2], -V.dot(forward, eye), 0, 0, 0, 1];
    const rm = mulRow(projection, view), out = new Array(16);
    for (let r = 0; r < 4; ++r) for (let c = 0; c < 4; ++c) out[c * 4 + r] = rm[r * 4 + c];
    return out;
  }
  IE.WebGPURenderer = WebGPURenderer;
})();
