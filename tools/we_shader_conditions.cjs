'use strict';

const comboName = /^[A-Z][A-Za-z0-9_]{0,63}$/;
const comboInteger = value => Number.isInteger(value) && Math.abs(value) <= 1000000;
const maxConditionPredicates = 64;

function readConditions(raw, label) {
  if (raw === undefined) return undefined;
  if (!Array.isArray(raw) || !raw.length || raw.length > maxConditionPredicates)
    throw Error(label + ' has unsupported conditions');
  const predicates = [];
  // Wallpaper Engine requires all keys in every object to match.
  for (const clause of raw) {
    if (!clause || typeof clause !== 'object' || Array.isArray(clause))
      throw Error(label + ' has unsupported conditions');
    const entries = Object.entries(clause);
    if (!entries.length || entries.length > maxConditionPredicates - predicates.length)
      throw Error(label + ' has unsupported conditions');
    for (const [name, value] of entries) {
      if (!comboName.test(name) || !comboInteger(value))
        throw Error(label + ' has invalid condition combo ' + name);
      predicates.push([name, value]);
    }
  }
  return predicates;
}

function conditionNames(conditions) {
  return conditions === undefined ? [] : [...new Set(conditions.map(([name]) => name))];
}

function comboValue(combos, name) {
  if (combos instanceof Map) return combos.get(name);
  if (combos && Object.hasOwn(combos, name)) return combos[name];
  return undefined;
}

function evaluateConditions(conditions, combos, label) {
  if (conditions === undefined) return true;
  let matches = true;
  for (const [name, expected] of conditions) {
    const value = comboValue(combos, name);
    if (value === undefined) throw Error(label + ' has unresolved condition combo ' + name);
    if (!comboInteger(value)) throw Error(label + ' has invalid condition combo ' + name);
    if (value !== expected) matches = false;
  }
  return matches;
}

function resolveConditionCombos(names, candidates, label) {
  const resolved = new Map();
  const referenced = new Set(names);
  for (const candidate of candidates) {
    for (const name of referenced) {
      const value = comboValue(candidate, name);
      if (value === undefined) continue;
      if (!comboInteger(value)) throw Error(label + ' has invalid condition combo ' + name);
      if (resolved.has(name) && resolved.get(name) !== value)
        throw Error(label + ' has conflicting condition combo ' + name);
      resolved.set(name, value);
    }
  }
  for (const name of referenced)
    if (!resolved.has(name)) throw Error(label + ' has unresolved condition combo ' + name);
  return resolved;
}

module.exports = { comboName, readConditions, conditionNames, evaluateConditions, resolveConditionCombos };
