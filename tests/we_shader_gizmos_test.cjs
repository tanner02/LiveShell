'use strict';
const assert = require('node:assert/strict');
const { verifyEditorGizmos } = require('../tools/we_shader_gizmos.cjs');

const point = index => ({
  type: 'EffectPointEmitter',
  condition: { POINTEMITTER: { op: 'ge', value: index + 1 } },
  vars: {
    center: 'emitterPos' + index, angle: 'emitterAngle' + index,
    size: 'emitterSize' + index, speed: 'emitterSpeed' + index,
  },
});
const line = index => ({
  type: 'EffectLineEmitter',
  condition: { LINEEMITTER: { op: 'ge', value: index + 1 } },
  vars: {
    p0: 'lineEmitterPosA' + index, p1: 'lineEmitterPosB' + index, angle: 'lineEmitterAngle' + index,
    size: 'lineEmitterSize' + index, speed: 'lineEmitterSpeed' + index,
  },
});
const perspective = {
  type: 'EffectPerspectiveUV',
  condition: { PERSPECTIVE: 1 },
  vars: { p0: 'point0', p1: 'point1', p2: 'point2', p3: 'point3' },
};
const spin = {
  type: 'EffectSpinUV',
  vars: { center: 'center', ratio: 'ratio', angle: 'angle', size: 'size' },
};
const swing = {
  type: 'EffectSwingUV',
  vars: { p0: 'point0', p1: 'point1', center: 'center', size: 'size' },
};

const emitters = [point(0), point(1), point(2), point(3), line(0), line(1), line(2)];
const keys = verifyEditorGizmos([...emitters, perspective]);
assert.equal(keys.size, 31);
assert.deepEqual(keys, new Set(emitters.flatMap(entry => Object.values(entry.vars))));
assert.deepEqual(verifyEditorGizmos(), new Set());
assert.deepEqual(verifyEditorGizmos([spin]), new Set());
assert.deepEqual(verifyEditorGizmos([swing]), new Set());
assert.throws(() => verifyEditorGizmos([swing, spin]), /unsupported effect editor gizmos/);
assert.throws(() => verifyEditorGizmos([{ ...swing, condition: {} }]), /unsupported swing effect editor gizmo/);
assert.throws(() => verifyEditorGizmos([{ ...swing, vars: { ...swing.vars, p0: 'point1' } }]),
  /unsupported swing effect editor gizmo/);
assert.throws(() => verifyEditorGizmos([{ ...swing, vars: { ...swing.vars, amount: 'amount' } }]),
  /unsupported field amount/);
assert.deepEqual(verifyEditorGizmos([{
  ...spin, vars: { center: 'Position', ratio: 'Ratio', angle: 'angle', size: 'Radius' },
}]), new Set());
assert.deepEqual(verifyEditorGizmos([{
  ...spin, vars: { center: 'anchor_2', ratio: 'aspect', angle: 'rotation', size: 'extent' },
}]), new Set());
assert.deepEqual(verifyEditorGizmos([{ ...perspective, condition: undefined }]), new Set());
assert.throws(() => verifyEditorGizmos([spin, perspective]), /unsupported effect editor gizmos/);
assert.throws(() => verifyEditorGizmos([point(0), point(0)]), /duplicate effect editor emitter declaration/);
assert.throws(() => verifyEditorGizmos([...emitters, perspective, spin]), /unsupported effect editor gizmos/);
assert.throws(() => verifyEditorGizmos([point(4)]), /unsupported effect editor emitter comparison/);
assert.throws(() => verifyEditorGizmos([line(3)]), /unsupported effect editor emitter comparison/);
for (const comparison of [{ op: 'gt', value: 1 }, { op: 'ge', value: 0 }, { op: 'ge', value: '1' }]) {
  assert.throws(() => verifyEditorGizmos([{ ...point(0), condition: { POINTEMITTER: comparison } }]),
    /unsupported effect editor emitter comparison/);
}
assert.throws(() => verifyEditorGizmos([{ ...point(0), condition: { LINEEMITTER: { op: 'ge', value: 1 } } }]),
  /unsupported field LINEEMITTER/);
assert.throws(() => verifyEditorGizmos([{ ...point(0), script: 'ignored' }]), /unsupported field script/);
assert.throws(() => verifyEditorGizmos([{ ...point(0), vars: { ...point(0).vars, arbitrary: 'opacity' } }]),
  /unsupported field arbitrary/);
assert.throws(() => verifyEditorGizmos([{ ...point(0), vars: { ...point(0).vars, center: 'emitterPos1' } }]),
  /unsupported effect editor emitter variable center/);
assert.throws(() => verifyEditorGizmos([{ ...point(0), vars: { ...point(0).vars, center: undefined } }]),
  /unsupported effect editor emitter variable center/);
assert.throws(() => verifyEditorGizmos([{ ...point(0), vars: Object.create(point(0).vars) }]),
  /effect editor emitter variables is missing required fields/);
assert.throws(() => verifyEditorGizmos([{ ...perspective, condition: { PERSPECTIVE: 0 } }]),
  /unsupported effect editor gizmo condition/);
assert.throws(() => verifyEditorGizmos([{ ...spin, condition: {} }]), /unsupported spin effect editor gizmo/);
for (const vars of [
  { center: 'center', ratio: 'ratio', angle: 'angle' },
  Object.create(spin.vars),
  { ...spin.vars, size: 'center' },
  { ...spin.vars, size: 'center.x' },
  { ...spin.vars, size: '' },
  { ...spin.vars, size: 4 },
  { ...spin.vars, size: 'x'.repeat(65) },
]) {
  assert.throws(() => verifyEditorGizmos([{ ...spin, vars }]), /unsupported spin effect editor gizmo/);
}
assert.throws(() => verifyEditorGizmos([{ ...spin, vars: { ...spin.vars, scale: 'scale' } }]),
  /unsupported field scale/);
