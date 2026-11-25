'use strict';
const { properties: gradientProperties } = require('./we_gradient_color.cjs');
const shaderTimelineTypes = Object.freeze({ float: 1, vec2: 2, vec3: 3, vec4: 4 });
const shaderUniformLimit = 16;
const shaderMaterialPassLimit = 8;
const reservedMaterialNames = new Set(['getAnimation', 'constructor', 'prototype', '__proto__']);
function shaderMaterialName(name) {
 return typeof name === 'string' && name.length > 0 && name.length <= 128 &&
  name.isWellFormed() && !reservedMaterialNames.has(name);
}
function shaderScript(setting) {
 return typeof setting.script === 'string' && setting.script.trim() !== '' &&
  (setting.scriptproperties == null || (typeof setting.scriptproperties === 'object' && !Array.isArray(setting.scriptproperties)));
}
function shaderTimeline(setting, type) {
 return setting.animation != null && Object.hasOwn(shaderTimelineTypes, type);
}
function savedEffectUser(setting, properties, type, label) {
 const matches = type === 'bool' ? value => typeof value === 'boolean' : Number.isFinite;
 const data = (object, key) => Object.getOwnPropertyDescriptor(object, key)?.value;
 if (!setting || typeof setting !== 'object' ||
     ![Object.prototype, null].includes(Object.getPrototypeOf(setting)) ||
     Reflect.ownKeys(setting).length !== 2)
  throw Error(label + ' requires a direct saved user setting');
 const name = data(setting, 'user');
 if (typeof name !== 'string' || !name.trim() || !matches(data(setting, 'value')))
  throw Error(label + ' requires a direct saved user setting');
 const definition = properties && data(properties, name);
 if (!definition || data(definition, 'type') !== type || !matches(data(definition, 'value')))
  throw Error(label + ' requires a declared ' + type + ' user setting');
 return data(definition, 'value');
}
// Inert source association only. Never serialized into the normalized manifest.
const records = new WeakMap();
const sourceIndices = new WeakMap();
const hiddenEffects = new WeakMap();
const effectSlotLimit = 128;
const stockVisibilityTypes = Object.freeze(['foliagesway', 'waterflow', 'godrays']);
function effectVisibilityScript(setting) {
 return setting && typeof setting === 'object' && !Array.isArray(setting) &&
  Object.keys(setting).every(key => ['value', 'script', 'scriptproperties', 'user', 'animation'].includes(key)) &&
  setting.user == null && setting.animation == null && typeof setting.value === 'boolean' &&
  shaderScript(setting);
}
function initialUserVisibility(setting, properties) {
 const plain = value => value && typeof value === 'object' &&
  [Object.prototype, null].includes(Object.getPrototypeOf(value));
 const exact = (value, keys) => plain(value) && Reflect.ownKeys(value).length === keys.length &&
  keys.every(key => Object.hasOwn(value, key));
 const token = value => {
  const string = typeof value === 'number' && Number.isSafeInteger(value) ? String(value) : value;
  return typeof string === 'string' && /^(0|[1-9]\d{0,9})$/.test(string) ? string : undefined;
 };
 if (!exact(setting, ['value', 'user']) || typeof setting.value !== 'boolean') return;
 const { user } = setting;
 const direct = typeof user === 'string';
 if (!direct && !exact(user, ['name', 'condition'])) return;
 const name = direct ? user : user.name;
 if (typeof name !== 'string' || !name.trim() || name.length > 128 || !name.isWellFormed() || name.includes('\0')) return;
 const definition = properties && Object.hasOwn(properties, name) && properties[name];
 if (!plain(definition) || !Object.hasOwn(definition, 'type') || !Object.hasOwn(definition, 'value')) return;
 if (direct) return definition.type === 'bool' && typeof definition.value === 'boolean' ? definition.value : undefined;
 if (definition.type !== 'combo' || !Object.hasOwn(definition, 'options') ||
     !Array.isArray(definition.options) || definition.options.length > 128 ||
     typeof user.condition !== 'string' || token(user.condition) === undefined || token(definition.value) === undefined) return;
 const options = new Set(definition.options.filter(option => plain(option) && Object.hasOwn(option, 'value'))
  .map(option => token(option.value)));
 const selected = token(definition.value);
 if (options.has(user.condition) && options.has(selected)) return user.condition === selected;
}
const shaderMaterials = new WeakMap();
function rememberShaderMaterial(effect, pass, properties) {
 if ((effect.type !== 'shadergraph' && !(effect.type === 'sourceshader' && pass === 0)) ||
     !Number.isInteger(pass) || pass < 0 || pass >= shaderMaterialPassLimit || !properties.length || properties.length > 48)
  throw Error('Invalid normalized shader material association');
 let materials = shaderMaterials.get(effect);
 if (!materials) shaderMaterials.set(effect, materials = new Map());
 if (materials.has(pass)) throw Error('Duplicate normalized shader material association');
 materials.set(pass, properties);
}
function remember(effect, record) {
 if (!effect || !record || !Number.isSafeInteger(record.objectID) || !Number.isSafeInteger(record.sourceIndex) ||
     record.sourceIndex < 0 || !record.setting || typeof record.setting !== 'object' || Array.isArray(record.setting))
  throw Error('Invalid normalized effect source association');
 const opacity = effect.type === 'opacity' && effect.mask === undefined && effect.maskFrames === undefined &&
  record.property === 'alpha' && ['alpha', 'ui_editor_properties_alpha'].includes(record.key);
 const gradientControl = Object.hasOwn(gradientProperties, record.key) && gradientProperties[record.key] === record.property;
 const gradientVisibility = record.key === 'visible' && record.property === 'visible' &&
  typeof effect.visible === 'boolean' && record.setting.value === effect.visible;
 const gradient = effect.type === 'gradientcolor' && (gradientControl || gradientVisibility);
 const blend = effect.type === 'textureblend' && record.key === 'multiply' && record.property === 'multiply';
 const scriptVisibility = ['textureblend', 'sourceshader', 'shadergraph'].includes(effect.type) &&
  record.key === 'visible' && record.property === 'effectVisible' && record.sourceIndex < effectSlotLimit &&
  effectVisibilityScript(record.setting);
 const shaderUniform = record.property === 'shaderUniform' &&
  (effect.type === 'shadergraph' || (effect.type === 'sourceshader' && record.pass === 0)) &&
  Number.isInteger(record.pass) && record.pass >= 0 && record.pass < shaderMaterialPassLimit &&
  Number.isInteger(record.uniform) && record.uniform >= 0 && record.uniform < 48 &&
  typeof record.key === 'string' && (shaderScript(record.setting) || shaderTimeline(record.setting, record.valueType));
 const userVisibility = (stockVisibilityTypes.includes(effect.type) ||
  ['tint', 'waterripple', 'blur', 'sourceshader', 'shadergraph'].includes(effect.type)) &&
  record.key === 'visible' && record.property === 'effectVisible' && record.sourceIndex < effectSlotLimit &&
  initialUserVisibility(record.setting, record.properties) !== undefined;
 const tint = effect.type === 'tint' && record.sourceIndex < effectSlotLimit &&
  (record.key === 'color' && record.property === 'tintColor' || record.key === 'alpha' && record.property === 'tintAlpha') &&
  (shaderScript(record.setting) || typeof record.setting.user === 'string' && record.setting.user.length > 0);
 const shakeStrength = effect.type === 'shake' && record.key === 'strength' &&
  record.property === 'shakeStrength' && record.setting.animation && !record.setting.script && record.setting.user == null;
 if (!opacity && !gradient && !blend && !shaderUniform && !scriptVisibility && !userVisibility && !tint && !shakeStrength)
  throw Error('Invalid normalized effect property source association');
 const bindings = records.get(effect) || [];
 bindings.push(Object.freeze(record));
 records.set(effect, bindings);
}
module.exports = {
 effectSlotLimit, effectVisibilityScript, initialUserVisibility, stockVisibilityTypes,
 rememberHiddenEffects: (effects, load) => hiddenEffects.set(effects, load),
 lookupHiddenEffects: effects => hiddenEffects.get(effects),
 rememberSourceIndex: (effect, sourceIndex) => sourceIndices.set(effect, sourceIndex),
 lookupSourceIndex: effect => sourceIndices.get(effect),
 remember,
 savedEffectUser,
 rememberShaderMaterial,
 shaderMaterialPassLimit,
 lookupShaderMaterials: effect => shaderMaterials.get(effect),
 shaderScript, shaderTimeline, shaderTimelineTypes, shaderUniformLimit, shaderMaterialName,
 lookupShaderMaterial: (effect, pass) => shaderMaterials.get(effect)?.get(pass),
 lookup: effect => records.get(effect)?.[0],
 lookupAll: effect => records.get(effect) || []
};
