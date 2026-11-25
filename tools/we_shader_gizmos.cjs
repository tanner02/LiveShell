'use strict';

const emitterGizmos = new Map([
  ['EffectPointEmitter', {
    combo: 'POINTEMITTER',
    limit: 4,
    names: { center: 'emitterPos', angle: 'emitterAngle', size: 'emitterSize', speed: 'emitterSpeed' },
  }],
  ['EffectLineEmitter', {
    combo: 'LINEEMITTER',
    limit: 3,
    names: {
      p0: 'lineEmitterPosA', p1: 'lineEmitterPosB', angle: 'lineEmitterAngle',
      size: 'lineEmitterSize', speed: 'lineEmitterSpeed',
    },
  }],
]);
const maxGizmos = 1 + [...emitterGizmos.values()].reduce((count, { limit }) => count + limit, 0);

function check(ok, why) { if (!ok) throw Error(why); }
function record(value, allowed, label) {
  check(value !== null && typeof value === 'object' && !Array.isArray(value), label + ' must be an object');
  for (const key of Object.keys(value)) check(allowed.includes(key), label + ' has unsupported field ' + key);
  return value;
}

function emitterRecord(value, required, label) {
  record(value, required, label);
  check(required.every(key => Object.hasOwn(value, key)), label + ' is missing required fields');
  return value;
}

function verifyEmitterGizmo(entry, { combo, limit, names }, materialKeys) {
  const condition = emitterRecord(entry.condition, [combo], 'effect editor emitter condition');
  const comparison = emitterRecord(condition[combo], ['op', 'value'], 'effect editor emitter comparison');
  check(comparison.op === 'ge' && Number.isInteger(comparison.value) &&
    comparison.value >= 1 && comparison.value <= limit, 'unsupported effect editor emitter comparison');
  const index = comparison.value - 1;
  const vars = emitterRecord(entry.vars, Object.keys(names), 'effect editor emitter variables');
  for (const [field, prefix] of Object.entries(names)) {
    const name = prefix + index;
    check(vars[field] === name, 'unsupported effect editor emitter variable ' + field);
    check(!materialKeys.has(name), 'duplicate effect editor emitter declaration for ' + name);
    materialKeys.add(name);
  }
}

function verifyEditorGizmos(gizmos) {
  const materialKeys = new Set();
  if (gizmos === undefined) return materialKeys;
  check(Array.isArray(gizmos) && gizmos.length <= maxGizmos, 'unsupported effect editor gizmos');
  let usesUvGizmo = false;
  for (const entry of gizmos) {
    record(entry, ['type', 'vars', 'condition'], 'effect editor gizmo');
    const emitter = emitterGizmos.get(entry.type);
    if (emitter) {
      verifyEmitterGizmo(entry, emitter, materialKeys);
      continue;
    }
    check(!usesUvGizmo, 'unsupported effect editor gizmos');
    usesUvGizmo = true;
    if (entry.type === 'EffectSwingUV') {
      const names = { p0: 'point0', p1: 'point1', center: 'center', size: 'size' };
      const vars = record(entry.vars, Object.keys(names), 'effect editor gizmo variables');
      check(entry.condition === undefined && Object.entries(names).every(([field, name]) =>
        Object.hasOwn(vars, field) && vars[field] === name),
      'unsupported swing effect editor gizmo variables or condition');
      // The stock Swing handles edit ordinary shader uniforms on the material pass.
      continue;
    }
    if (entry.type === 'EffectSpinUV') {
      const names = ['center', 'ratio', 'angle', 'size'];
      const vars = record(entry.vars, names, 'effect editor gizmo variables');
      const values = names.map(name => Object.hasOwn(vars, name) ? vars[name] : undefined);
      check(entry.condition === undefined && new Set(values).size === names.length &&
        values.every(name => typeof name === 'string' && /^[A-Za-z_][A-Za-z_0-9]{0,63}$/.test(name)),
        'unsupported spin effect editor gizmo variables or condition');
      // Spin names describe editor controls. Runtime material bindings are validated by shader reflection.
      continue;
    }
    check(entry.type === 'EffectPerspectiveUV', 'unsupported effect editor gizmo type');
    const names = ['p0', 'p1', 'p2', 'p3'];
    const vars = record(entry.vars, names, 'effect editor gizmo variables');
    check(names.every((name, index) => vars[name] === 'point' + index), 'unsupported effect editor gizmo variables');
    if (entry.condition !== undefined) {
      const condition = record(entry.condition, ['PERSPECTIVE'], 'effect editor gizmo condition');
      check(condition.PERSPECTIVE === 1, 'unsupported effect editor gizmo condition');
    }
  }
  return materialKeys;
}

module.exports = { verifyEditorGizmos };
