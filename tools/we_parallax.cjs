'use strict';

function object(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function savedValue(raw, properties, warn, label, scriptSupported = false) {
  if (!object(raw)) return raw;

  if ((!scriptSupported && Object.hasOwn(raw, 'script')) || Object.hasOwn(raw, 'animation')) {
    warn(`${label} uses a script or timeline. Importing its initial value only.`);
  }
  if (Object.hasOwn(raw, 'user')) {
    const user = raw.user;
    if (typeof user === 'string' && user.trim()) {
      const definition = object(properties) && Object.hasOwn(properties, user) ? properties[user] : undefined;
      if (object(definition) && Object.hasOwn(definition, 'value') && definition.value !== undefined) {
        return definition.value;
      }
    } else {
      warn(`${label} uses an unsupported user binding. Importing its saved value only.`);
    }
  }
  return Object.hasOwn(raw, 'value') ? raw.value : undefined;
}

function bounded(value, min, max) {
  return Number.isFinite(value) && value >= min && value <= max;
}

function readParallax(general, properties, warn = () => {}) {
  if (general === undefined) return undefined;
  if (!object(general)) {
    warn('Invalid scene general settings for camera parallax.');
    return undefined;
  }
  const rawEnabled = general.cameraparallax;
  if (rawEnabled === undefined) return undefined;
  const enabled = savedValue(rawEnabled, properties, warn, 'Camera parallax enable');
  if (enabled === false) return undefined;
  if (enabled !== true) {
    warn('Invalid camera parallax enable value. Expected a boolean.');
    return undefined;
  }

  const controls = [
    ['amount', 'cameraparallaxamount', .5, 0, 16],
    ['delay', 'cameraparallaxdelay', .1, 0, 60],
    ['influence', 'cameraparallaxmouseinfluence', .5, -1000, 1000]
  ];
  const settings = {};
  for (const [name, field, fallback, min, max] of controls) {
    const label = `Camera parallax ${name}`;
    const raw = general[field];
    const value = raw === undefined ? fallback : savedValue(raw, properties, warn, label);
    if (!bounded(value, min, max)) {
      warn(`Invalid ${label.toLowerCase()}. Expected a finite number in [${min}, ${max}].`);
      return undefined;
    }
    settings[name] = value;
  }
  return settings;
}

function readDepth(raw, properties, warn = () => {}, label = 'Layer parallax depth') {
  if (raw === undefined) return undefined;
  const value = savedValue(raw, properties, warn, label, true);
  const depth = typeof value === 'string' ? value.trim().split(/\s+/).map(Number) : value;
  if (Array.isArray(depth) && depth.length === 2 &&
      bounded(depth[0], -1000, 1000) && bounded(depth[1], -1000, 1000)) {
    return [depth[0], depth[1]];
  }
  warn(`Invalid ${label}. Expected two finite components in [-1000, 1000].`);
  return undefined;
}

module.exports = { readParallax, readDepth, savedValue };
