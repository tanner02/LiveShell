// Independent, bounded reader for the observed flat image-puppet data subset.
'use strict';
const { TextDecoder } = require('util');
const utf8 = new TextDecoder('utf-8', { fatal: true });
const EPS = 1e-5;
const LEGACY_FOOTER_LIMIT = 65536;
const MODERN_SKELETON = Buffer.from('MDLS0004\0');
function need(ok, message) { if (!ok) throw Error('Puppet2D: ' + message); }

// The observed MDLV0023 footer has two length-prefixed tables and a zero
// terminator. Skip the tables by their exact boundaries; their contents are
// metadata and do not provide playback inputs.
function structuredSkeletonOffset(buffer, meshEnd, vertexCount) {
  const firstBytes = vertexCount * 12;
  const second = meshEnd + 9 + firstBytes;
  if (second + 5 > buffer.length || buffer[meshEnd] !== 1 ||
      buffer.readUInt32LE(meshEnd + 1) !== 1 ||
      buffer.readUInt32LE(meshEnd + 5) !== firstBytes || buffer[second] !== 1) return -1;
  const secondBytes = buffer.readUInt32LE(second + 1);
  if (secondBytes % 16 || secondBytes > LEGACY_FOOTER_LIMIT) return -1;
  const terminator = second + 5 + secondBytes;
  const skeleton = terminator + 4;
  if (skeleton + MODERN_SKELETON.length > buffer.length ||
      buffer.readUInt32LE(terminator) !== 0 ||
      !buffer.subarray(skeleton, skeleton + MODERN_SKELETON.length).equals(MODERN_SKELETON)) return -1;
  return skeleton;
}

function decodePuppet2D(buffer, { warn = () => {} } = {}) {
  need(Buffer.isBuffer(buffer), 'expected Buffer');
  need(buffer.length <= 16 * 1024 * 1024, 'source exceeds 16 MiB');
  need(typeof warn === 'function', 'warn must be a function');
  const b = buffer;
  function reader(start, end = b.length) {
    let p = start;
    function room(n) { need(n >= 0 && p + n <= end, 'truncated record at ' + p); }
    return {
      get pos() { return p; },
      u32() { room(4); const x = b.readUInt32LE(p); p += 4; return x; },
      i32() { room(4); const x = b.readInt32LE(p); p += 4; return x; },
      f32() { room(4); const x = b.readFloatLE(p); p += 4;
        need(Number.isFinite(x) && Math.abs(x) <= 1e9, 'invalid float at ' + (p - 4)); return x; },
      str() { const z = b.indexOf(0, p); need(z >= p && z < end && z - p <= 4096, 'unterminated/oversized string');
        let s; try { s = utf8.decode(b.subarray(p, z)); } catch { need(false, 'invalid UTF-8'); }
        need(!/[\x00-\x1f\x7f]/.test(s), 'control character in string'); p = z + 1; return s; }
    };
  }
  function magic(p, values) {
    need(p >= 0 && p + 9 <= b.length && b[p + 8] === 0 && values.includes(b.toString('ascii', p, p + 8)), 'unsupported section at ' + p);
  }
  function planarMatrix(r, label) {
    const m = Array.from({ length: 16 }, () => r.f32());
    for (const k of [2, 3, 6, 7, 8, 9, 11, 14]) need(Math.abs(m[k]) <= EPS, 'nonplanar ' + label);
    need(Math.abs(m[10] - 1) <= EPS && Math.abs(m[15] - 1) <= EPS, 'non-affine ' + label);
    return m;
  }
  magic(0, ['MDLV0016', 'MDLV0021', 'MDLV0023']);
  const modelVersion = b.toString('ascii', 0, 8);
  const legacy16 = modelVersion === 'MDLV0016';
  const vertexStride = legacy16 ? 52 : 80;
  const vertexTag = legacy16 ? 0x01800009 : 0x0180000f;
  const h = reader(9);
  need(h.u32() === 0x01800009, 'unsupported model tag');
  const flags = h.u32();
  need(flags === 1, 'unsupported model flags ' + flags);
  need(h.u32() === 1, 'unsupported material count');
  h.str();
  // Bounded typed-block discovery, with the observed version-specific layout.
  // V0016 has no normal/tangent payload between position and bone indices.
  const blocks = [];
  for (let p = h.pos; p <= Math.min(h.pos + 160, b.length - 12); p++) {
    if (b.readUInt32LE(p) !== vertexTag) continue;
    const vb = b.readUInt32LE(p + 4), nv = vb / vertexStride, ip = p + 8 + vb;
    if (!vb || vb % vertexStride || nv > 16384 || ip + 4 > b.length) continue;
    const ib = b.readUInt32LE(ip);
    if (!ib || ib % 6 || ib / 6 > 32768 || ip + 4 + ib > b.length) continue;
    blocks.push({ p, nv, ip, ib });
  }
  need(blocks.length === 1, 'missing or ambiguous typed vertex block');
  const mesh = blocks[0], vertices = [], indices = [];
  for (let i = 0; i < mesh.nv; i++) {
    const p = mesh.p + 8 + i * vertexStride, r = reader(p, p + vertexStride);
    const x = r.f32(), y = r.f32(), z = r.f32();
    need(Math.abs(z) <= EPS, 'nonplanar vertex');
    // Validate unused normal/tangent data too, without assigning it semantics.
    if (!legacy16) for (let k = 0; k < 7; k++) r.f32();
    const bone = Array.from({ length: 4 }, () => r.u32());
    const weight = Array.from({ length: 4 }, () => r.f32());
    const sum = weight.reduce((a, x) => a + x, 0);
    need(weight.every(x => x >= 0) && (sum === 0 || Math.abs(sum - 1) <= 1e-3), 'invalid vertex weights');
    const u = r.f32(), v = r.f32();
    vertices.push([x, y, u, v, ...bone, ...weight]);
  }
  for (let p = mesh.ip + 4; p < mesh.ip + 4 + mesh.ib; p += 2) {
    const index = b.readUInt16LE(p); need(index < vertices.length, 'vertex index out of range'); indices.push(index);
  }
  const meshEnd = mesh.ip + 4 + mesh.ib;
  let sp = modelVersion === 'MDLV0023' ? structuredSkeletonOffset(b, meshEnd, mesh.nv) : -1;
  if (sp < 0) {
    const marker = b.subarray(meshEnd, meshEnd + LEGACY_FOOTER_LIMIT + 4).indexOf('MDLS');
    need(marker >= 0, 'missing/bounded skeleton marker');
    sp = meshEnd + marker;
  }
  magic(sp, legacy16 ? ['MDLS0002'] : ['MDLS0003', 'MDLS0004']);
  const skeleton4 = b.toString('ascii', sp, sp + 8) === 'MDLS0004';
  if (sp !== meshEnd) warn('Puppet2D: unsupported mesh footer metadata (' + (sp - meshEnd) + ' bytes)');
  const sh = reader(sp + 9), animationOffset = sh.u32(), boneCount = sh.u32();
  need(boneCount > 0 && boneCount <= 128, 'invalid bone count');
  const staticSkeleton = skeleton4 && animationOffset === b.length - 1 && b[animationOffset] === 0;
  need(animationOffset >= sh.pos && (staticSkeleton || animationOffset <= b.length - 17), 'invalid skeleton end');
  const sr = reader(sh.pos, animationOffset), bones = [];
  let alternateBoneTags = 0;
  for (let i = 0; i < boneCount; i++) {
    sr.str();
    const tag = sr.u32();
    need(tag === 1 || (skeleton4 && tag === 0), 'unsupported bone tag');
    if (tag === 0) alternateBoneTags++;
    const parent = sr.i32();
    need(parent >= -1 && parent < boneCount && parent !== i, 'invalid bone parent');
    need(sr.u32() === 64, 'unsupported bind matrix length');
    const m = planarMatrix(sr, 'bind matrix');
    need(Math.abs(m[0] * m[5] - m[1] * m[4]) > 1e-12, 'singular bind matrix');
    const constraint = sr.str();
    if (constraint) warn('Puppet2D: unsupported bone constraints/metadata for bone ' + i);
    bones.push({ parent, bind: [m[0], m[1], m[4], m[5], m[12], m[13]] });
  }
  if (alternateBoneTags) warn('Puppet2D: decoded ' + alternateBoneTags + ' tag-zero bones as planar transforms; tag behavior is unverified');
  for (let i = 0; i < bones.length; i++) {
    const seen = new Set(); let p = i;
    while (p !== -1) { need(!seen.has(p), 'cyclic bone graph'); seen.add(p); p = bones[p].parent; }
  }
  for (const v of vertices) for (let k = 4; k < 8; k++) need(v[k] < boneCount, 'bone index out of range');
  if (sr.pos < animationOffset) {
    const attachments = b.indexOf(Buffer.from('MDAT0001\0'), sr.pos);
    warn('Puppet2D: unsupported skeleton metadata' + (attachments >= sr.pos && attachments < animationOffset ? '/attachments' : '') + ' (' + (animationOffset - sr.pos) + ' bytes)');
  }
  // A final skeleton can point directly to the file's sentinel. The runtime
  // already evaluates an empty playback list in the model's bind pose.
  if (staticSkeleton) return { vertices, indices, bones, clips: [] };
  magic(animationOffset, legacy16 ? ['MDLA0003'] : ['MDLA0006']);
  const ar = reader(animationOffset + 9), declaredEnd = ar.u32(), clipCount = ar.u32();
  const end = declaredEnd || b.length;
  need(end >= ar.pos && end <= b.length, 'invalid animation section end');
  // The modern animation section can be followed by a separate matrix table.
  // Keep it out of the clip reader's bounds even when the table is recognized.
  if (end !== b.length && !(end === b.length - 1 && b[end] === 0)) {
    need(skeleton4 && b.toString('ascii', end, end + 8) === 'MDLE0002', 'unsupported bytes after animation section');
    magic(end, ['MDLE0002']);
    const extension = reader(end + 9);
    const extensionEnd = extension.u32(), matrixBytes = extension.u32();
    need(matrixBytes === 64 * boneCount && extension.pos + matrixBytes === extensionEnd &&
      extensionEnd === b.length - 1 && b[extensionEnd] === 0, 'invalid MDLE0002 matrix table');
    for (let i = 0; i < boneCount; i++) planarMatrix(extension, 'MDLE0002 matrix');
    warn('Puppet2D: MDLE0002 matrix table is not applied to playback');
  }
  need(clipCount > 0 && clipCount <= 32, 'invalid clip count');
  let totalPoses = 0;
  function clipAt(p, readSamples) {
    const r = reader(p, end), id = r.u32();
    need(id <= 1e9, 'clip ID exceeds runtime limit');
    need(r.u32() === 0, 'unsupported clip metadata tag');
    const name = r.str(), mode = r.str();
    need(['loop', 'mirror', 'single'].includes(mode), 'unsupported playback mode ' + mode);
    const fps = r.f32(), frameCount = r.u32();
    need(fps > 0 && fps <= 1000 && frameCount <= 4096, 'invalid clip timing');
    need(r.u32() === 0, 'unsupported clip channels');
    need(r.u32() === boneCount, 'clip track count differs from skeleton');
    const poseCount = (frameCount + 1) * boneCount;
    need(poseCount <= 65536, 'clip poses exceed limit');
    const samples = readSamples ? new Array(poseCount) : null;
    for (let bone = 0; bone < boneCount; bone++) {
      need(r.u32() === 0, 'unsupported track tag');
      need(r.u32() === (frameCount + 1) * 36, 'track length differs from declared frames plus endpoint');
      for (let frame = 0; frame <= frameCount; frame++) {
        const t = Array.from({ length: 9 }, () => r.f32());
        need([2, 3, 4].every(k => Math.abs(t[k]) <= EPS) && Math.abs(t[8] - 1) <= EPS, 'nonplanar animation pose');
        if (samples) samples[frame * boneCount + bone] = [t[0], t[1], t[5], t[6], t[7]];
      }
    }
    return { clip: { id, name, mode, fps, frameCount, samples }, next: r.pos, poseCount };
  }
  const clips = [], ids = new Set(); let p = ar.pos;
  for (let i = 0; i < clipCount; i++) {
    const parsed = clipAt(p, true);
    need(!ids.has(parsed.clip.id), 'duplicate clip ID'); ids.add(parsed.clip.id);
    totalPoses += parsed.poseCount; need(totalPoses <= 65536, 'total poses exceed limit');
    clips.push(parsed.clip);
    if (legacy16) {
      // Only the observed nine zero bytes are admitted for MDLA0003. Do not
      // reinterpret arbitrary legacy channel metadata or search past corruption.
      need(end - parsed.next >= 9, 'truncated MDLA0003 trailer');
      for (let q = parsed.next; q < parsed.next + 9; q++)
        need(b[q] === 0, 'unsupported MDLA0003 trailer metadata');
      if (i + 1 === clipCount)
        need(end - parsed.next === 9, 'unsupported MDLA0003 trailer length');
      warn('Puppet2D: unsupported animation trailer/opacity/attachment metadata (9 bytes)');
      p = parsed.next + 9;
      continue;
    }
    need(end - parsed.next >= 35, 'truncated MDLA0006 trailer');
    if (i + 1 < clipCount) {
      // Validate full tracks before treating metadata bytes as a next header.
      // Bound scanning separately from the input cap to avoid excessive work.
      let found = -1;
      for (let q = parsed.next + 35; q <= Math.min(end - 35, parsed.next + 262144); q++) {
        if (q + 8 > end || b.readUInt32LE(q + 4) !== 0) continue;
        try { const candidate = clipAt(q, false); if (end - candidate.next >= 35) { found = q; break; } } catch {}
      }
      need(found !== -1, 'next clip header not found within bounded section');
      warn('Puppet2D: unsupported animation trailer/opacity/attachment metadata (' + (found - parsed.next) + ' bytes)');
      p = found;
    } else {
      warn('Puppet2D: unsupported animation trailer/opacity/attachment metadata (' + (end - parsed.next) + ' bytes)');
    }
  }
  return { vertices, indices, bones, clips };
}
module.exports = { decodePuppet2D };
