'use strict';

const assert = require('node:assert/strict');
const { test } = require('node:test');
const {
  readConditions, conditionNames, evaluateConditions, resolveConditionCombos,
} = require('../tools/we_shader_conditions.cjs');

test('stock effect conditions compare one combo against an integer', () => {
  const label = 'effect sampler';
  const lighting = readConditions([{ LIGHTING: 1 }], label);
  const rendering = readConditions([{ RENDERING: 3 }], label);
  const mixedCase = readConditions([{ Render_Mode: 3 }], label);
  const absent = readConditions(undefined, label);
  assert.deepEqual(conditionNames(absent), []);
  assert.deepEqual(conditionNames(lighting), ['LIGHTING']);
  assert.equal(evaluateConditions(absent, undefined, label), true);
  assert.equal(evaluateConditions(lighting, new Map([['LIGHTING', 0]]), label), false);
  assert.equal(evaluateConditions(lighting, { LIGHTING: 1 }, label), true);
  assert.equal(evaluateConditions(rendering, { RENDERING: 3 }, label), true);
  assert.equal(evaluateConditions(rendering, { RENDERING: 1 }, label), false);
  assert.equal(evaluateConditions(mixedCase, { Render_Mode: 3 }, label), true);
  assert.throws(() => evaluateConditions(mixedCase, { RENDER_MODE: 3 }, label), /unresolved condition combo Render_Mode/);
  assert.throws(() => evaluateConditions(lighting, Object.create({ LIGHTING: 1 }), label),
    /effect sampler has unresolved condition combo LIGHTING/);
  assert.throws(() => evaluateConditions(lighting, { LIGHTING: true }, label),
    /invalid condition combo LIGHTING/);
});

test('unknown predicate forms fail explicitly', () => {
  const label = 'effect pass';
  for (const raw of [
    null, { LIGHTING: 1 }, [], [{}], [null], [[1]], [{ LIGHTING: 1 }, null],
  ]) {
    assert.throws(() => readConditions(raw, label), /effect pass has unsupported conditions/);
  }
  for (const raw of [
    [{ lighting: 1 }], [{ LIGHTING: true }], [{ LIGHTING: '1' }],
    [{ LIGHTING: { eq: 1 } }], [{ LIGHTING: 1.5 }], [{ LIGHTING: 1000001 }],
    [{ LIGHTING: 1, RENDERING: { op: 'ge', value: 3 } }],
  ]) {
    assert.throws(() => readConditions(raw, label), /effect pass has invalid condition combo/);
  }
});

test('compound conditions require every key in every clause to match', () => {
  const label = 'effect pass';
  const conditions = readConditions([
    { LIGHTING: 1, RENDERING: 3 },
    { DETAIL: -1, LIGHTING: 1 },
  ], label);
  assert.deepEqual(conditionNames(conditions), ['LIGHTING', 'RENDERING', 'DETAIL']);
  assert.equal(evaluateConditions(conditions, { LIGHTING: 1, RENDERING: 3, DETAIL: -1 }, label), true);
  assert.equal(evaluateConditions(conditions, { LIGHTING: 1, RENDERING: 0, DETAIL: -1 }, label), false);
  assert.equal(evaluateConditions(conditions, { LIGHTING: 1, RENDERING: 3, DETAIL: 0 }, label), false);
  assert.throws(() => evaluateConditions(conditions, { LIGHTING: 0, RENDERING: 3 }, label),
    /effect pass has unresolved condition combo DETAIL/);
  assert.throws(() => evaluateConditions(conditions, { LIGHTING: 0, RENDERING: 3, DETAIL: true }, label),
    /effect pass has invalid condition combo DETAIL/);

  const conflicting = readConditions([{ LIGHTING: 1 }, { LIGHTING: 0 }], label);
  assert.deepEqual(conditionNames(conflicting), ['LIGHTING']);
  assert.equal(evaluateConditions(conflicting, new Map([['LIGHTING', 1]]), label), false);
  assert.equal(evaluateConditions(conflicting, new Map([['LIGHTING', 0]]), label), false);
});

test('a condition list accepts up to 64 equality predicates in total', () => {
  const label = 'effect pass';
  const entries = Array.from({ length: 64 }, (_, index) => ['COMBO_' + index, index]);
  const clause = Object.fromEntries(entries);
  assert.equal(conditionNames(readConditions([clause], label)).length, 64);
  assert.throws(() => readConditions([clause, { ANOTHER: 0 }], label), /has unsupported conditions/);
  assert.throws(() => readConditions(Array(65).fill({ LIGHTING: 1 }), label), /has unsupported conditions/);
});

test('an effect needs a consistent explicit integer for every referenced combo', () => {
  const label = 'effect';
  const names = new Set(['LIGHTING', 'RENDERING']);
  const candidates = [
    { LIGHTING: 0, UNUSED: 'irrelevant' },
    new Map([['LIGHTING', 0], ['RENDERING', -1]]),
    { RENDERING: -1 },
  ];
  const resolved = resolveConditionCombos(names, candidates, label);
  assert.deepEqual(resolved, new Map([['LIGHTING', 0], ['RENDERING', -1]]));
  assert.throws(() => resolveConditionCombos(names, [{ LIGHTING: 0 }], label),
    /effect has unresolved condition combo RENDERING/);
  assert.throws(() => resolveConditionCombos(names, [...candidates, { LIGHTING: 1 }], label),
    /effect has conflicting condition combo LIGHTING/);
  assert.throws(() => resolveConditionCombos(names, [...candidates, { LIGHTING: null }], label),
    /effect has invalid condition combo LIGHTING/);
});
