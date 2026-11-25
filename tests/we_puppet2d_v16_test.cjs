'use strict';
const assert = require('assert');
const { decodePuppet2D } = require('../tools/we_puppet2d.cjs');
function fixture({ clips = 1, bones = 2, frames = 1, trailer = 9, flags = 1 } = {}) {
  const parts = [], at = {}; let length = 0;
  const put = b => { const p = length; parts.push(b); length += b.length; return p; };
  const u = n => { const b = Buffer.alloc(4); b.writeUInt32LE(n >>> 0); return put(b); };
  const f = n => { const b = Buffer.alloc(4); b.writeFloatLE(n); return put(b); };
  const s = x => put(Buffer.from(x + '\0'));
  s('MDLV0016'); u(0x01800009); u(flags); u(1); s('material.json'); put(Buffer.alloc(4));
  u(0x01800009); u(3 * 52);
  at.vertices = length;
  for (let i = 0; i < 3; i++) {
    f(i); f(i + 2); f(0);
    u(0); u(bones - 1); u(0); u(0); f(.25); f(.75); f(0); f(0); f(-.1); f(1.1);
  }
  u(6); at.indices = put(Buffer.from([0, 0, 1, 0, 2, 0]));
  at.skeleton = s('MDLS0002'); at.skeletonEnd = u(0); u(bones);
  at.parents = []; at.matrices = [];
  for (let i = 0; i < bones; i++) {
    s(i ? 'child' : 'root'); u(1); at.parents.push(u(i - 1)); u(64); at.matrices.push(length);
    for (const n of [1,0,0,0, 0,1,0,0, 0,0,1,0, i,2,0,1]) f(n);
    s('');
  }
  at.animation = s('MDLA0003'); at.end = u(0); at.clipCount = u(clips); at.clips = []; at.poses = []; at.trackLengths = []; at.timing = []; at.trackCounts = [];
  for (let c = 0; c < clips; c++) {
    at.clips.push(length); u(10 + c); u(0); s('动作 ' + c); s(c ? 'mirror' : 'loop'); at.timing.push(f(30)); u(frames); u(0); at.trackCounts.push(u(bones));
    for (let bone = 0; bone < bones; bone++) {
      u(0); at.trackLengths.push(u((frames + 1) * 36)); at.poses.push(length);
      for (let frame = 0; frame <= frames; frame++) for (const x of [frame + bone * 10,c,0,0,0,.3,1,1,1]) f(x);
    }
    put(Buffer.alloc(trailer));
  }
  const buffer = Buffer.concat(parts); buffer.writeUInt32LE(at.animation, at.skeletonEnd); buffer.writeUInt32LE(length, at.end);
  return { buffer, at };
}
function rejected(change, pattern, options) { const x = fixture(options); change(x.buffer, x.at); assert.throws(() => decodePuppet2D(x.buffer), pattern); }
const warnings = [], x = fixture({ clips: 2 });
const result = decodePuppet2D(x.buffer, { warn: s => warnings.push(s) });
assert.deepStrictEqual(Object.keys(result), ['vertices','indices','bones','clips']);
assert.deepStrictEqual(result.indices, [0,1,2]);
assert.strictEqual(result.vertices.length, 3); assert(result.vertices[0][2] < 0 && result.vertices[0][3] > 1);
assert.deepStrictEqual(result.bones, [{ parent:-1,bind:[1,0,0,1,0,2] },{ parent:0,bind:[1,0,0,1,1,2] }]);
assert.strictEqual(result.clips[0].samples.length, 4);
assert.deepStrictEqual(result.clips[0].samples.map(s => s[0]), [0,10,1,11]);
assert.strictEqual(result.clips[1].name, '动作 1'); assert.strictEqual(warnings.length, 2);
rejected(b => b.write('MDLV0099'), /unsupported section/);
rejected((b,a) => b.writeFloatLE(.1,a.vertices+8), /nonplanar vertex/);
rejected((b,a) => b.writeFloatLE(NaN,a.vertices), /invalid float/);
rejected((b,a) => b.writeFloatLE(-.25,a.vertices+28), /weights/);
rejected((b,a) => b.writeFloatLE(.5,a.vertices+28), /weights/);
rejected((b,a) => b.writeUInt32LE(9,a.vertices+12), /bone index/);
rejected((b,a) => b.writeUInt16LE(3,a.indices), /vertex index/);
rejected((b,a) => b.writeInt32LE(1,a.parents[0]), /cyclic/);
rejected((b,a) => b.writeInt32LE(2,a.parents[0]), /parent/);
rejected((b,a) => b.writeFloatLE(.5,a.matrices[0]+8), /nonplanar bind/);
rejected((b,a) => b.writeFloatLE(2,a.matrices[0]+60), /non-affine/);
rejected((b,a) => b.writeFloatLE(0,a.matrices[0]), /singular/);
rejected((b,a) => b.writeUInt32LE(a.animation+1,a.skeletonEnd), /unsupported section/);
rejected((b,a) => b.writeFloatLE(.1,a.poses[0]+8), /nonplanar animation/);
rejected((b,a) => b.writeFloatLE(.1,a.poses[0]+12), /nonplanar animation/);
rejected((b,a) => b.writeFloatLE(2,a.poses[0]+32), /nonplanar animation/);
rejected((b,a) => b.writeUInt32LE(36,a.trackLengths[0]), /endpoint/);
rejected((b,a) => b.writeUInt32LE(1,a.trackCounts[0]), /track count/);
rejected((b,a) => b.writeFloatLE(0,a.timing[0]), /timing/);
rejected((b,a) => b.writeFloatLE(1001,a.timing[0]), /timing/);
rejected((b,a) => b.writeUInt32LE(4097,a.timing[0]+4), /timing/);
rejected((b,a) => b.writeUInt32LE(33,a.clipCount), /clip count/);
rejected((b,a) => b.writeUInt32LE(129,a.skeletonEnd+4), /bone count/);
rejected((b,a) => b.writeUInt32LE(16385*52,a.vertices-4), /typed vertex block/);
rejected((b,a) => b.writeUInt32LE(32769*6,a.indices-4), /typed vertex block/);
rejected((b,a) => b.writeUInt32LE(10,a.clips[1]), /duplicate/, { clips:2 });
rejected((b,a) => b.writeUInt32LE(1,a.clips[1]+4), /clip metadata tag/, { clips:2 });
rejected(() => {}, /truncated MDLA0003 trailer/, { trailer:8 });
rejected(() => {}, /unsupported model flags/, { flags:2 });
assert.throws(() => decodePuppet2D(Buffer.alloc(16*1024*1024+1)), /16 MiB/);
for (const n of [0,8,30,x.at.vertices+10,x.at.animation+15,x.buffer.length-36]) {
  assert.throws(() => decodePuppet2D(x.buffer.subarray(0,n)), /Puppet2D:/);
}
// Zero influence vertices are admitted without inventing a replacement weight.
const zero = fixture(); for(let k=0;k<4;k++) zero.buffer.writeFloatLE(0,zero.at.vertices+28+k*4);
assert.deepStrictEqual(decodePuppet2D(zero.buffer).vertices[0].slice(8),[0,0,0,0]);
console.log('we_puppet2d V0016 tests passed');

// Exact V0016/0002/0003 pairings and observed nine-zero trailer are required.
rejected((b,a) => b.writeUInt32LE(0x0180000f,a.vertices-8), /typed vertex block/);
rejected((b,a) => b.write('MDLS0004',a.skeleton), /unsupported section/);
rejected((b,a) => b.write('MDLA0006',a.animation), /unsupported section/);
rejected((b,a) => b.writeUInt32LE(0,a.parents[0]-4), /unsupported bone tag/);
rejected(b => { b[b.length-1]=1; }, /MDLA0003 trailer metadata/);
rejected(() => {}, /MDLA0003 trailer length/, { trailer:10 });
rejected((b,a) => b.writeUInt32LE(2,a.clipCount), /truncated record/);
rejected((b,a) => b.writeUInt32LE(1,a.clipCount), /MDLA0003 trailer length/, { clips:2 });
rejected((b,a) => b.writeUInt32LE(0,a.clipCount), /clip count/);
const sentinel=fixture();sentinel.buffer=Buffer.concat([sentinel.buffer,Buffer.from([0])]);
assert.strictEqual(decodePuppet2D(sentinel.buffer).vertices.length,3);
