'use strict';

const { createHash } = require('node:crypto');
const { validatePlanarTransform } = require('./we_particle_sprite.cjs');

const sourceLimit = 65536;
const extentLimit = 1000000;
const maxDuration = 60;
const legacyMaxLifetimeUs = 60_000_000;
const maxLifetimeUs = 120_000_000;
const maxRadialAxis = 4;
const expandedRangeVersion = 144;
const legacyAppearanceVersion = 145;
const legacyParticleShaders = [
  ['shaders/particle.frag', 'f5e094f15d7f48c4cbb0b1ba7ce4bba77e5a2f0a17fc82dee03d8855dd5d24a9'],
  ['shaders/particle.vert', '2f1284e360c9824f18cd9f7b758c413eb49aefd788c86780508816bfc1db1327']
];
const maxEmitterTime = 1000000000;
const maxSprites = 256;
const maxDenseSprites = 512;
const maxAnalyticalSprites = 1280;
const analyticalSpriteVersion = 147;
const eventFollowPlaybackVersion = 148;
const independentVariableAnalyticalSpriteVersion = 160;
const maxDenseTrailSprites = 1024;
const maxLargeTrailSprites = 4096;
const maxLargeVortexSprites = 1024;
const maxLargeVortexTicks = 1_000_000;
const largeVortexVersion = 164;
const particleTiltVersion = 165;
const composedParticleTiltVersion = 174;
const extendedSpawnLifetimeVersion = 175;
const particleProjectionVersion = 176;
const worldSpaceSpawnVersion = 177;
const eventDeathVersion = 178;
const legacyMaxTrailLength = 64;
const maxTrailLength = 1024;
const longTrailVersion = 134;
const captureOnlyRefractionVersion = 135;
const maxTurbulenceTicks = 32768;
const maxDenseMotionTicks = 131072;
const maxFollowReplay = 32768;
const maxRopePoints = 4096;
const definitions = new WeakSet();
const zero3 = [0, 0, 0];
const white = [1, 1, 1];
const controlPointOverrides = Array.from({ length: 8 }, (_, id) => 'controlpoint' + id);

function need(condition, message) {
  if (!condition) throw Error('sprite2d recipe: ' + message);
}

function record(value, keys, label) {
  need(value !== null && typeof value === 'object' &&
    [Object.prototype, null].includes(Object.getPrototypeOf(value)), label + ' must be a plain record');
  for (const key of Reflect.ownKeys(value)) {
    need(keys.includes(key), label + ' has unsupported field ' + String(key));
    need(Object.hasOwn(Object.getOwnPropertyDescriptor(value, key), 'value'), label + ' has an accessor');
  }
}

function array(value, min, max, label) {
  need(Array.isArray(value) && Object.getPrototypeOf(value) === Array.prototype &&
    value.length >= min && value.length <= max, label + ' must have ' +
      (min === max ? min : min + ' to ' + max) + ' entries');
  need(Reflect.ownKeys(value).length === value.length + 1, label + ' has extra fields');
  for (let i = 0; i < value.length; i++) {
    const descriptor = Object.getOwnPropertyDescriptor(value, String(i));
    need(descriptor && Object.hasOwn(descriptor, 'value'), label + ' has an accessor or missing entry');
  }
  return value;
}

function field(record, key, fallback) {
  return Object.hasOwn(record, key) ? record[key] : fallback;
}

function number(value, min, max, label) {
  need(typeof value === 'number' && Number.isFinite(value) && value >= min && value <= max,
    label + ' is outside supported bounds');
  return value;
}

function integer(value, min, max, label) {
  need(Number.isInteger(value), label + ' must be an integer');
  return number(value, min, max, label);
}

function vector(value, size, min, max, label) {
  if (typeof value === 'string') {
    need(value.length <= 256, label + ' is too long');
    const components = value.trim().split(/\s+/);
    need(components.every(component => /^[+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?$/i.test(component)),
      label + ' contains an invalid numeric component');
    value = components.map(Number);
  }
  return array(value, size, size, label).map(component => number(component, min, max, label));
}

function instanceSize(value) {
  return number(value, 0, 1000, 'instanceoverride size');
}

function instanceColor(value) {
  return vector(value, 3, 0, 1, 'instanceoverride colorn');
}

function planar(value, min, max, label) {
  const coordinates = vector(value, 3, min, max, label);
  need(coordinates[2] === 0, label + ' must be planar');
  return coordinates.slice(0, 2);
}

function pathName(safeName, name, label) {
  need(typeof name === 'string' && name.length <= 1024 && safeName(name) === name, label + ' must be a canonical asset name');
  return name;
}

function json({ read, safeName }, name) {
  const file = pathName(safeName, name, 'source file');
  let raw;
  try {
    raw = read(file, sourceLimit);
  } catch (error) {
    if (error.code !== 'ENOENT') throw error;
    throw Object.assign(new Error('Missing particle source file: ' + file, { cause: error }), { code: error.code });
  }
  need(raw instanceof Uint8Array && raw.byteLength <= sourceLimit, 'missing or oversized source ' + name);
  return JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(raw));
}

function operations(entries, schemas, min, max, label, repeatLimits = {}) {
  const result = Object.create(null);
  for (const entry of array(entries, min, max, label)) {
    need(entry && typeof entry === 'object', label + ' entry must be a record');
    const name = Object.getOwnPropertyDescriptor(entry, 'name')?.value;
    need(typeof name === 'string' && Object.hasOwn(schemas, name), label + ' has unsupported operation ' + String(name));
    record(entry, ['id', 'name', ...schemas[name]], label + ' ' + name);
    if (Object.hasOwn(entry, 'id')) integer(entry.id, 0, 0xffffffff, label + ' ' + name + ' id');
    if (Object.hasOwn(repeatLimits, name)) {
      const repeated = result[name] ??= [];
      need(repeated.length < repeatLimits[name], label + ' repeats ' + name + ' too many times');
      repeated.push(entry);
    } else {
      need(!Object.hasOwn(result, name), label + ' repeats ' + name);
      result[name] = entry;
    }
  }
  return result;
}

function controlPoints(entries) {
  const points = new Map();
  for (const entry of array(entries, 0, 8, 'controlpoint')) {
    record(entry, ['id', 'offset', 'flags', 'locktopointer'], 'controlpoint');
    const id = integer(entry.id, 0, 7, 'controlpoint id');
    need(!points.has(id), 'controlpoint repeats id ' + id);
    const flags = integer(field(entry, 'flags', 0), 0, 3, 'controlpoint flags');
    const lock = field(entry, 'locktopointer', !!(flags & 1));
    need(typeof lock === 'boolean' && (!(flags & 1) || lock) && (!(flags & 2) || !lock),
      'conflicting controlpoint pointer and world flags');
    const offset = planar(field(entry, 'offset', zero3), -extentLimit, extentLimit, 'controlpoint offset');
    points.set(id, { space: lock ? 'pointer' : flags & 2 ? 'world' : 'local', offset });
  }
  return points;
}

const commonEmitterFields = ['origin', 'directions', 'distancemin', 'distancemax', 'rate',
  'flags', 'instantaneous', 'delay', 'duration', 'speedmin', 'speedmax', 'controlpoint', 'audioprocessingmode',
  'audioprocessingfrequencystart', 'audioprocessingfrequencyend', 'audioprocessingbounds', 'audioprocessingexponent'];

function emitterAudio(source) {
  const mode = integer(field(source, 'audioprocessingmode', 0), 0, 3, 'emitter audio processing mode');
  if (!mode) return;
  const frequencyMin = integer(field(source, 'audioprocessingfrequencystart', 0), 0, 15, 'emitter audio frequency min');
  const frequencyMax = integer(field(source, 'audioprocessingfrequencyend', 15), 0, 15, 'emitter audio frequency max');
  const bounds = vector(field(source, 'audioprocessingbounds', [0, 1]), 2, 0, 1, 'emitter audio bounds');
  const exponent = number(field(source, 'audioprocessingexponent', 1), 0, 64, 'emitter audio exponent');
  need(frequencyMin <= frequencyMax, 'emitter audio frequency range is reversed');
  need(bounds[0] < bounds[1], 'emitter audio bounds must be increasing');
  need(exponent > 0, 'emitter audio exponent must be positive');
  return { mode, frequencyMin, frequencyMax, bounds, exponent };
}

function emission(entries, velocityLimit, points, usedControlPoints, perspective, legacyAppearance) {
  const { boxrandom, sphererandom } = operations(entries, {
    boxrandom: [...commonEmitterFields, 'sign'], sphererandom: [...commonEmitterFields, 'sign']
  }, 1, 1, 'emitter');
  const source = boxrandom || sphererandom;
  const particleAudio = emitterAudio(source);
  const timeUs = key => {
    const seconds = number(field(source, key, 0), 0, maxEmitterTime, 'emitter ' + key);
    return seconds === 0 ? 0 : number(Math.round(seconds * 1e6), 1, maxEmitterTime * 1e6, 'emitter ' + key);
  };
  const delayUs = timeUs('delay'), durationUs = timeUs('duration');
  const flags = field(source, 'flags', 0);
  need(flags === 0 || flags === 2, 'unsupported emitter flags');
  const controlIndex = integer(field(source, 'controlpoint', 0), -1, 7, 'emitter controlpoint');
  if (controlIndex >= 0) usedControlPoints.add(controlIndex);
  const point = points.get(controlIndex);
  const controlOrigin = point && (point.space !== 'local' || point.offset.some(Boolean)) ? point : undefined;
  const coordinates = (value, min, max, label) => perspective ? vector(value, 3, min, max, label) :
    planar(value, min, max, label);
  const origin = coordinates(field(source, 'origin', zero3), -extentLimit, extentLimit, 'emitter origin');
  const axes = vector(field(source, 'directions', [1, 1, 0]), 3, 0, maxRadialAxis, 'emitter directions');
  // Directions only affect depth for projected and legacy spherical emitters.
  if (!perspective && !(legacyAppearance && sphererandom)) axes[2] = 0;
  const rate = number(field(source, 'rate', 10), 0, 1000000, 'emitter rate');
  const burst = integer(field(source, 'instantaneous', 0), 0, maxSprites, 'emitter instantaneous');
  need(flags !== 2 || burst === 0, 'emitter limit per frame with instantaneous emission is unsupported');
  const timing = { rate, burst, delayUs, durationUs, limitPerFrame: flags === 2, controlOrigin,
    ...(particleAudio ? { particleAudio } : {}) };
  if (boxrandom) {
    for (const key of ['speedmin', 'speedmax'])
      need(field(source, key, 0) === 0, 'unsupported emitter ' + key);
    vector(field(source, 'sign', zero3), 3, 0, 0, 'emitter sign');
    const inner = vector(field(source, 'distancemin', zero3), 3, 0, perspective ? extentLimit : 0, 'box distancemin');
    const distances = coordinates(field(source, 'distancemax', [256, 256, 0]), 0, extentLimit, 'box distancemax');
    need(distances.every((distance, axis) => inner[axis] <= distance), 'box distances are reversed');
    const halfExtents = distances.map((distance, axis) => distance * axes[axis]);
    const box = [-1, 1].map(sign => origin.map((center, axis) =>
      number(center + sign * halfExtents[axis], -extentLimit, extentLimit, 'box extent')));
    return { ...timing, box: box.map(point => point.slice(0, 2)), radius: [0, 0], radialAxes: [1, 1],
      ...(perspective ? { depth: { position: box.map(point => point[2]),
        inset: inner.map((distance, axis) => distance * axes[axis]), radialAxis: 0, radialSign: 0 } } : {}) };
  }
  const radius = [number(field(source, 'distancemin', 0), 0, extentLimit, 'sphere distancemin'),
    number(source.distancemax, 0, extentLimit, 'sphere distancemax')];
  need(radius[0] <= radius[1], 'sphere distances are reversed');
  const speed = [number(field(source, 'speedmin', 0), -velocityLimit, velocityLimit, 'sphere speedmin'),
    number(field(source, 'speedmax', 0), -velocityLimit, velocityLimit, 'sphere speedmax')];
  need(speed[0] <= speed[1], 'sphere speeds are reversed');
  need(!speed.some(Boolean) || axes.some(Boolean), perspective ? 'nonzero sphere speed requires an active direction' :
    'nonzero sphere speed requires a planar direction');
  const sign = coordinates(field(source, 'sign', zero3), -1, 1, 'emitter sign');
  need(sign.every(Number.isInteger), 'emitter sign must use -1, 0 or 1');
  need(!legacyAppearance || (!speed.some(Boolean) && !sign.some(Boolean)),
    'legacy particle sphere speed and sign are unsupported');
  const xy = origin.slice(0, 2);
  const emitting = { ...timing, box: [xy, xy], radius, radialAxes: axes.slice(0, 2) };
  if (legacyAppearance) emitting.legacyRadialAxis = axes[2];
  if (speed.some(Boolean) || sign.slice(0, 2).some(Boolean)) emitting.radialEmission = { speed, sign: sign.slice(0, 2) };
  if (perspective) emitting.depth = { position: [origin[2], origin[2]], inset: [...zero3],
    radialAxis: axes[2], radialSign: sign[2] };
  return emitting;
}

function scalarRange(entry, fallback, min, max, label, unordered = false) {
  if (!entry) return fallback;
  const range = [number(field(entry, 'min', fallback[0]), min, max, label + ' min'),
    number(field(entry, 'max', fallback[1]), min, max, label + ' max')];
  if (unordered && range[0] > range[1]) range.reverse();
  need(range[0] <= range[1], label + ' endpoints are reversed');
  return range;
}

function vectorRange(entry, fallbacks, parse, label) {
  if (!entry) return fallbacks;
  const range = [parse(field(entry, 'min', fallbacks[0]), label + ' min'),
    parse(field(entry, 'max', fallbacks[1]), label + ' max')];
  // Each component is a uniform sample between its endpoints, including
  // saved ranges with negative directions or reversed colors.
  return [Math.min, Math.max].map(bound => range[0].map((endpoint, index) => bound(endpoint, range[1][index])));
}

function rotation(value, label) {
  const euler = typeof value === 'number'
    ? [0, 0, number(value, -2 * Math.PI, 2 * Math.PI, label)]
    : vector(value, 3, -2 * Math.PI, 2 * Math.PI, label);
  // Dividing before scaling preserves the inclusive full-turn limit.
  return euler.map(radians => radians / Math.PI * 180);
}

function angularComponents(value, label) {
  return vector(value, 3, -10000, 10000, label)
    .map(radians => number(radians / Math.PI * 180, -10000, 10000, label));
}

const turbulenceFields = ['speedmin', 'speedmax', 'phasemin', 'phasemax', 'scale', 'timescale'];

function turbulenceParameters(entry, defaults, scaleLimit) {
  const value = (key, fallback, min, max) => number(field(entry, key, fallback), min, max, entry.name + ' ' + key);
  const range = (key, [low, high], min, max) => {
    const endpoints = [value(key + 'min', low, min, max), value(key + 'max', high, min, max)];
    need(endpoints[0] <= endpoints[1], entry.name + ' ' + key + ' endpoints are reversed');
    return endpoints;
  };
  return {
    speed: range('speed', defaults.speed, 0, 10000),
    phase: range('phase', defaults.phase, -10000, 10000),
    scale: value('scale', defaults.scale, 0, scaleLimit),
    timeScale: value('timescale', defaults.timeScale, -10000, 10000)
  };
}

function turbulentLaunch(entry) {
  const basis = (key, expected) => {
    const direction = vector(field(entry, key, expected), 3, -1, 1, entry.name + ' ' + key);
    need(direction.every((component, axis) => component === expected[axis]),
      entry.name + ' requires the canonical ' + key + ' axis');
  };
  basis('right', [0, 0, 1]);
  basis('up', [1, 0, 0]);
  const forward = planar(field(entry, 'forward', [0, 1, 0]), -1, 1, entry.name + ' forward');
  need(forward.some(Boolean), entry.name + ' forward must be nonzero');
  return {
    ...turbulenceParameters(entry, { speed: [100, 250], phase: [0, 0.1], scale: 1, timeScale: 1 }, 2),
    offset: number(field(entry, 'offset', 0), -2 * Math.PI, 2 * Math.PI, entry.name + ' offset'),
    forward
  };
}

function circleSequence(entry) {
  const axis = vector(field(entry, 'axis', [0, 0, 1]), 3, -1, 1, entry.name + ' axis');
  need(axis[0] === 0 && axis[1] === 0 && axis[2] === 1, entry.name + ' requires the positive Z axis');
  need(field(entry, 'limitbehavior', 'repeat') === 'repeat', entry.name + ' requires repeat limitbehavior');
  const bounds = vector(field(entry, 'bounds', [0, 1]), 2, 0, 1, entry.name + ' bounds');
  need(bounds[0] <= bounds[1], entry.name + ' bounds are reversed');
  const speeds = ['speedmin', 'speedmax'].map(key =>
    planar(field(entry, key, zero3), -7000, 7000, entry.name + ' ' + key));
  return {
    controlIndex: integer(field(entry, 'controlpoint', 0), 0, 7, entry.name + ' controlpoint'),
    count: integer(field(entry, 'count', 1), 1, 4096, entry.name + ' count'),
    bounds,
    speedMin: speeds[0].map((component, axis) => Math.min(component, speeds[1][axis])),
    speedMax: speeds[0].map((component, axis) => Math.max(component, speeds[1][axis]))
  };
}

function initializers(entries, velocityLimit, radialSpeed, perspective) {
  const { lifetimerandom, sizerandom, velocityrandom, colorrandom, alpharandom, rotationrandom = [], angularvelocityrandom,
    turbulentvelocityrandom, mapsequencearoundcontrolpoint } =
    operations(entries, {
      lifetimerandom: ['min', 'max', 'exponent'], sizerandom: ['min', 'max', 'exponent'], velocityrandom: ['min', 'max'],
      colorrandom: ['min', 'max'], alpharandom: ['min', 'max', 'exponent'], rotationrandom: ['min', 'max'],
      angularvelocityrandom: ['min', 'max', 'exponent'],
      turbulentvelocityrandom: [...turbulenceFields, 'offset', 'forward', 'right', 'up'],
      mapsequencearoundcontrolpoint: ['count', 'bounds', 'axis', 'speedmin', 'speedmax', 'limitbehavior', 'controlpoint']
    }, 0, 12, 'initializer', { rotationrandom: 4 });
  need(perspective || !radialSpeed || !velocityrandom, 'sphere speed with velocityrandom is unsupported');
  if (mapsequencearoundcontrolpoint) need(!velocityrandom && !turbulentvelocityrandom,
    'mapsequencearoundcontrolpoint with velocityrandom or turbulentvelocityrandom is unsupported');
  const exponent = (entry, label) => number(entry ? field(entry, 'exponent', 1) : 1,
    Number.MIN_VALUE, 64, label + ' exponent');
  const lifetimeExponent = exponent(lifetimerandom, 'lifetimerandom');
  const sizeExponent = exponent(sizerandom, 'sizerandom');
  const alphaExponent = exponent(alpharandom, 'alpharandom');
  const lifetime = lifetimerandom ? scalarRange(lifetimerandom, [0, 1], 0.000001, maxLifetimeUs / 1e6, 'lifetime') : [1, 1];
  const size = sizerandom ? scalarRange(sizerandom, [0, 20], 0.000001, 4096, 'size') : [20, 20];
  const launch = velocityrandom ? vectorRange(velocityrandom, [undefined, undefined],
    (value, label) => perspective ? vector(value, 3, -velocityLimit, velocityLimit, label) :
      planar(value, -velocityLimit, velocityLimit, label), 'velocity') : [zero3, zero3];
  const velocity = launch.map(endpoint => endpoint.slice(0, 2));
  const color = colorrandom ? vectorRange(colorrandom, [zero3, [255, 255, 255]],
    (value, label) => vector(value, 3, 0, 255, label).map(channel => channel / 255), 'color') : [white, white];
  const alpha = alpharandom ? scalarRange(alpharandom, [0.05, 1], 0, 1, 'alpha', true) : [1, 1];
  let angles = [zero3, zero3];
  // Initializers run in source order and each rotationrandom assigns the whole rotation.
  for (const entry of rotationrandom) {
    angles = [rotation(field(entry, 'min', 0), 'rotation min'),
      rotation(field(entry, 'max', 2 * Math.PI), 'rotation max')];
    need(angles[0].every((angle, axis) => angle <= angles[1][axis]), 'rotation endpoints are reversed');
  }
  let angularRates = [zero3, zero3];
  if (angularvelocityrandom) {
    need(field(angularvelocityrandom, 'exponent', 1) === 1, 'angularvelocityrandom requires a uniform exponent');
    angularRates = vectorRange(angularvelocityrandom, [[0, 0, -5], [0, 0, 5]], angularComponents, 'angular velocity');
  }
  const rotationDegrees = angles.map(angle => angle[2]);
  const tiltDegrees = angles.map(angle => angle.slice(0, 2));
  const angularVelocity = angularRates.map(rate => rate[2]);
  const tiltVelocity = angularRates.map(rate => rate.slice(0, 2));
  const turbulentVelocity = turbulentvelocityrandom && turbulentLaunch(turbulentvelocityrandom);
  return { lifetime, lifetimeExponent, size, sizeExponent, velocity, color, alpha, alphaExponent, rotationDegrees, angularVelocity,
    tiltDegrees, tiltVelocity,
    turbulentVelocity, circleSequence: mapsequencearoundcontrolpoint && circleSequence(mapsequencearoundcontrolpoint),
    ...(perspective ? { depthVelocity: launch.map(endpoint => endpoint[2]) } : {}) };
}

const oscillatorFields = ['frequencymin', 'frequencymax', 'scalemin', 'scalemax', 'phasemin', 'phasemax'];
const vortexFields = ['controlpoint', 'axis', 'offset', 'distanceinner', 'distanceouter', 'speedinner', 'speedouter',
  'centerforce', 'flags', 'audioprocessingmode'];

function oscillation(entry, frequency, scale, scaleMin, scaleMax) {
  const range = (key, defaults, min, max) => {
    const label = entry.name + ' ' + key;
    const low = number(field(entry, key + 'min', defaults[0]), min, max, label + 'min');
    const high = number(field(entry, key + 'max', defaults[1]), min, max, label + 'max');
    need(low <= high, label + ' endpoints are reversed');
    return [low, high];
  };
  const turn = 2 * Math.PI;
  return {
    frequency: range('frequency', frequency, 0, 100),
    scale: range('scale', scale, scaleMin, scaleMax),
    phase: range('phase', [0, turn], -turn, turn)
  };
}

function operators(entries, { velocity, depthVelocity, angularVelocity, tiltVelocity, turbulentVelocity }, radialSpeed, points,
  circleSpeed, usedControlPoints) {
  const transitionFields = ['starttime', 'endtime', 'startvalue', 'endvalue'];
  const { movement, angularmovement, alphafade, oscillateposition, oscillatealpha, oscillatesize,
    sizechange = [], alphachange, colorchange, turbulence: turbulenceEntry, controlpointattract = [],
    vortex: legacyVortex, vortex_v2: revisedVortex } = operations(entries, {
    movement: ['drag', 'gravity'], angularmovement: ['drag', 'force'], alphafade: ['fadeintime', 'fadeouttime'],
    oscillateposition: [...oscillatorFields, 'mask'],
    oscillatealpha: oscillatorFields, oscillatesize: oscillatorFields,
    sizechange: transitionFields, alphachange: transitionFields, colorchange: transitionFields,
    turbulence: [...turbulenceFields, 'mask', 'audioprocessingmode'],
    controlpointattract: ['controlpoint', 'origin', 'scale', 'threshold', 'flags'],
    vortex: vortexFields, vortex_v2: vortexFields
  }, 0, 18, 'operator', { sizechange: 4, controlpointattract: 4 });
  if (alphafade && oscillatealpha) {
    need(entries.indexOf(alphafade) < entries.indexOf(oscillatealpha),
      'oscillatealpha must follow alphafade when both are declared');
  }
  const lastSizeChange = sizechange.at(-1);
  for (const [change, oscillate] of [[lastSizeChange, oscillatesize], [alphachange, oscillatealpha]]) {
    if (change && oscillate)
      need(entries.indexOf(change) < entries.indexOf(oscillate), change.name + ' must precede ' + oscillate.name);
  }
  function transition(entry, color, maximum) {
    if (!entry) return undefined;
    const startTime = number(field(entry, 'starttime', 0), 0, 1, entry.name + ' starttime');
    const endTime = number(field(entry, 'endtime', 1), startTime, 4, entry.name + ' endtime');
    const read = (key, fallback) => color ? vector(field(entry, key, white), 3, 0, 1, entry.name + ' ' + key)
      : [number(field(entry, key, fallback), 0, maximum, entry.name + ' ' + key)];
    return { time: [startTime, endTime], start: read('startvalue', 1), end: read('endvalue', 0) };
  }
  if (!movement) {
    need(velocity.flat().every(component => component === 0), 'nonzero velocity requires an explicit movement operator');
    need(!depthVelocity?.some(Boolean), 'nonzero depth velocity requires an explicit movement operator');
    need(!radialSpeed, 'nonzero sphere speed requires an explicit movement operator');
    need(!turbulentVelocity?.speed[1], 'turbulentvelocityrandom requires an explicit movement operator');
    need(!circleSpeed, 'nonzero mapsequencearoundcontrolpoint speed requires an explicit movement operator');
  }
  const positionMask = oscillateposition ?
    vector(field(oscillateposition, 'mask', [1, 1, 0]), 3, -1, 1, 'oscillateposition mask') : zero3;
  const positionWaveDepth = positionMask[2];
  need(depthVelocity || !positionWaveDepth, 'oscillateposition mask must be planar');
  const oscillatePosition = oscillateposition ? {
    ...oscillation(oscillateposition, [0, 5], [0, 10], -10000, 10000), mask: positionMask.slice(0, 2)
  } : undefined;
  const activePositionOscillation = oscillatePosition?.frequency[1] &&
    oscillatePosition.scale.some(Boolean) && positionMask.some(Boolean);
  let turbulence;
  if (turbulenceEntry) {
    need(movement && entries.indexOf(movement) < entries.indexOf(turbulenceEntry),
      'turbulence requires a preceding movement operator');
    need(field(turbulenceEntry, 'audioprocessingmode', 0) === 0, 'turbulence audio processing is unsupported');
    turbulence = {
      ...turbulenceParameters(turbulenceEntry, { speed: [500, 1000], phase: [0, 0], scale: 0.005, timeScale: 0.01 }, 16),
      mask: planar(field(turbulenceEntry, 'mask', [1, 1, 0]), -1, 1, 'turbulence mask')
    };
    if (oscillateposition && turbulence.speed[1] && turbulence.mask.some(Boolean))
      need(entries.indexOf(turbulenceEntry) < entries.indexOf(oscillateposition),
        'oscillateposition must follow active turbulence');
  }
  const controlForces = controlpointattract.map(entry => {
    const index = integer(field(entry, 'controlpoint', 0), 0, 7, 'controlpointattract controlpoint');
    usedControlPoints.add(index);
    const origin = planar(field(entry, 'origin', zero3), -extentLimit, extentLimit, 'controlpointattract origin');
    const strength = number(field(entry, 'scale', 100), -Number.MAX_VALUE, Number.MAX_VALUE, 'controlpointattract scale');
    const distance = number(field(entry, 'threshold', 1000), Number.MIN_VALUE * 2, 2 * extentLimit,
      'controlpointattract threshold') / 2;
    need(field(entry, 'flags', 0) === 0, 'unsupported controlpointattract flags');
    need(movement && entries.indexOf(movement) < entries.indexOf(entry),
      'controlpointattract requires a preceding movement operator');
    const force = { target: points.get(index) ?? { space: 'local', offset: [0, 0] }, origin, strength, distance };
    if (strength && activePositionOscillation && entries.indexOf(oscillateposition) < entries.indexOf(entry)) {
      need(entries.indexOf(movement) < entries.indexOf(oscillateposition),
        'oscillateposition before active controlpointattract requires a preceding movement operator');
      force.afterOscillation = true;
    }
    return force;
  });
  const acceleration = movement ? (depthVelocity ? vector(field(movement, 'gravity', zero3), 3, -10000, 10000,
    'movement gravity') : planar(field(movement, 'gravity', zero3), -10000, 10000, 'movement gravity')) : zero3;
  const gravity = acceleration.slice(0, 2);
  const drag = movement ? number(field(movement, 'drag', 0), -10000, 10000, 'movement drag') : 0;
  need(!(legacyVortex && revisedVortex), 'operator repeats vortex');
  const vortexEntry = revisedVortex ?? legacyVortex;
  let vortex;
  if (vortexEntry) {
    need(movement && entries.indexOf(movement) < entries.indexOf(vortexEntry),
      'vortex requires a preceding movement operator');
    need(drag >= 0, 'vortex with negative movement drag is unsupported');
    need(!oscillateposition, 'vortex with oscillateposition is unsupported');
    need(field(vortexEntry, 'audioprocessingmode', 0) === 0, 'vortex audio processing is unsupported');
    const axis = vector(field(vortexEntry, 'axis', [0, 0, 1]), 3, -extentLimit, extentLimit, 'vortex axis');
    need(axis[0] === 0 && axis[1] === 0 && axis[2] !== 0, 'vortex axis must point along Z');
    const direction = Math.sign(axis[2]);
    const index = integer(field(vortexEntry, 'controlpoint', 0), 0, 7, 'vortex controlpoint');
    usedControlPoints.add(index);
    const flags = integer(field(vortexEntry, 'flags', 0), 0, 3, 'vortex flags');
    const inner = number(field(vortexEntry, 'distanceinner', 500), 0, extentLimit, 'vortex distanceinner');
    const outer = number(field(vortexEntry, 'distanceouter', 650), 0, extentLimit, 'vortex distanceouter');
    need(inner <= outer, 'vortex distance endpoints are reversed');
    const readSpeed = (key, fallback) => direction * number(field(vortexEntry, key, fallback),
      -Number.MAX_VALUE, Number.MAX_VALUE, 'vortex ' + key) || 0;
    const centerForce = number(field(vortexEntry, 'centerforce', 1), 0, Number.MAX_VALUE, 'vortex centerforce');
    vortex = {
      target: points.get(index) ?? { space: 'local', offset: [0, 0] },
      offset: planar(field(vortexEntry, 'offset', zero3), -extentLimit, extentLimit, 'vortex offset'),
      distance: [inner, outer],
      speed: [readSpeed('speedinner', 2500), readSpeed('speedouter', 0)],
      centerForce: flags & 2 ? centerForce : 0
    };
  }
  if (!angularmovement) {
    need(angularVelocity.every(component => component === 0) && tiltVelocity.every(rate => rate.every(component => component === 0)),
      'nonzero angular velocity requires an explicit angularmovement operator');
  }
  const angularForce = angularmovement ?
    angularComponents(field(angularmovement, 'force', zero3), 'angularmovement force') : zero3;
  const angularAcceleration = angularForce[2], tiltAcceleration = angularForce.slice(0, 2);
  const angularDrag = angularmovement ?
    number(field(angularmovement, 'drag', 0), -10000, 10000, 'angularmovement drag') : 0;
  const oscillateAlpha = oscillatealpha ? oscillation(oscillatealpha, [0, 10], [0, 1], 0, 1) : undefined;
  const oscillateSize = oscillatesize ? oscillation(oscillatesize, [0, 10], [0.8, 1.2], 0, 4096) : undefined;
  const fadeIn = alphafade ? number(field(alphafade, 'fadeintime', 0.5), 0, 1, 'fadeintime') : 0;
  const fadeOutStart = alphafade ? number(field(alphafade, 'fadeouttime', 0.5), 0, 1, 'fadeouttime') : 1;
  need(fadeIn <= fadeOutStart, 'alpha fade intervals overlap');
  const [sizeChange, ...additionalSizeChanges] = sizechange.map(entry => transition(entry, false, 4096));
  const motion = { gravity, drag, angularAcceleration, tiltAcceleration, angularDrag, turbulence, controlForces, vortex,
    lifetimeFade: [fadeIn, 1 - fadeOutStart], oscillatePosition, oscillateAlpha, oscillateSize,
    sizeChange, alphaChange: transition(alphachange, false, 1), colorChange: transition(colorchange, true, 1),
    ...(depthVelocity ? { depthGravity: acceleration[2], positionWaveDepth } : {}) };
  if (additionalSizeChanges.length) {
    const chronological = [sizeChange, ...additionalSizeChanges].sort((left, right) =>
      left.time[0] - right.time[0] || left.time[1] - right.time[1]);
    for (let index = 1; index < chronological.length; index++) {
      const previous = chronological[index - 1], next = chronological[index];
      need(previous.time[1] <= next.time[0], 'size change windows overlap');
      need(previous.end[0] === 1 && next.start[0] === 1, 'adjacent size changes must meet at scale 1');
    }
    motion.additionalSizeChanges = additionalSizeChanges;
  }
  return motion;
}

function legacyParticlePalette(io, pass) {
  record(pass.combos, ['USERCOLORBLEND', 'WORLDBLUR'], 'legacy particle combos');
  need(pass.combos.USERCOLORBLEND === 1, 'legacy particle requires USERCOLORBLEND 1');
  need(field(pass.combos, 'WORLDBLUR', 0) === 0, 'legacy particle WORLDBLUR is unsupported');
  need(pass.constantshadervalues == null, 'legacy particle material constants are unsupported');
  const bindings = pass.usershadervalues;
  record(bindings, Object.keys(bindings ?? {}), 'legacy particle user shader values');
  const pairs = Object.entries(bindings);
  need(pairs.length === 2 && new Set(pairs.map(([, target]) => target)).size === 2 &&
    pairs.every(([, target]) => target === 'color1' || target === 'color2'),
  'legacy particle requires user shader values for color1 and color2');
  const palette = ['color1', 'color2'].map(target => {
    const [name] = pairs.find(([, value]) => value === target);
    const property = io.properties && Object.hasOwn(io.properties, name) && io.properties[name];
    need(property?.type === 'color' && Object.hasOwn(property, 'value'),
      'legacy particle shader target ' + target + ' requires a project color property');
    return vector(property.value, 3, 0, 1, 'legacy particle shader target ' + target);
  });
  for (const [name, digest] of legacyParticleShaders) {
    const raw = io.read(pathName(io.safeName, name, 'legacy particle shader'), sourceLimit);
    need(raw instanceof Uint8Array && raw.byteLength <= sourceLimit &&
      createHash('sha256').update(raw).digest('hex') === digest, 'unsupported legacy particle shader source ' + name);
  }
  return palette;
}

function materialPass(io, file) {
  need(typeof file === 'string' && file.startsWith('materials/') && file.endsWith('.json'),
    'material must reference a materials JSON file');
  const material = json(io, file);
  record(material, ['passes'], 'material');
  const [pass] = array(material.passes, 1, 1, 'material passes');
  const legacy = pass != null && Object.getOwnPropertyDescriptor(pass, 'shader')?.value === 'particle';
  record(pass, ['shader', 'depthtest', 'depthwrite', 'blending', 'cullmode', 'textures', 'combos',
    'constantshadervalues', 'alphawriting', ...(legacy ? ['usershadervalues'] : [])], 'material pass');
  need(field(pass, 'alphawriting', 'default') === 'default', 'particle alpha writing must use the default mode');
  const cullMode = field(pass, 'cullmode', 'nocull');
  need((legacy || pass.shader === 'genericparticle') && field(pass, 'depthtest', 'disabled') === 'disabled' &&
    pass.depthwrite === 'disabled' && (cullMode === 'nocull' || (!legacy && cullMode === 'normal')),
  'material requires a supported particle shader with depth testing and depth writes disabled and supported culling');
  function textureFile(name) {
    pathName(io.safeName, name, 'texture');
    need(!/^_rt_|^render(?:target)?[:/]/i.test(name), 'render-target textures are unsupported');
    return pathName(io.safeName, 'materials/' + name + (/\.tex$/i.test(name) ? '' : '.tex'), 'texture file');
  }
  if (legacy) {
    need(pass.blending === 'additive', 'legacy particle requires additive blending');
    const [texture] = array(pass.textures, 1, 1, 'legacy particle material textures');
    textureFile(texture);
    return { texture, blend: 'lighter', overbright: 1, legacyPalette: legacyParticlePalette(io, pass) };
  }
  if (pass.combos != null) record(pass.combos, ['REFRACT'], 'material combos');
  const refract = pass.combos == null ? 0 : field(pass.combos, 'REFRACT', 0);
  need(refract === 0 || refract === 1, 'material REFRACT must be 0 or 1');
  need(!refract || cullMode === 'nocull', 'refractive particles require culling disabled');
  let overbright = 1;
  let amount = 0.05;
  if (pass.constantshadervalues != null) {
    const constants = pass.constantshadervalues;
    record(constants, ['ui_editor_properties_overbright', 'ui_editor_properties_refract_amount'], 'material constants');
    overbright = number(field(constants, 'ui_editor_properties_overbright', 1), 0, 16, 'material overbright');
    const limit = refract ? 2 : Number.MAX_VALUE;
    const savedAmount = number(field(constants, 'ui_editor_properties_refract_amount', amount),
      -limit, limit, 'material refraction amount');
    if (refract) amount = savedAmount;
  }
  need(pass.blending === 'additive' || pass.blending === 'translucent', 'material blend is unsupported');
  const textures = array(pass.textures, 1, 2, 'material textures');
  const [texture, normal] = textures;
  need(refract || textures.length === 1 || normal === null, 'material textures require a null unused slot');
  textureFile(texture);
  const result = { texture, blend: pass.blending === 'additive' ? 'lighter' : 'source-over', overbright };
  if (cullMode === 'normal') result.frontFaceOnly = true;
  if (refract) {
    let normalMap = false;
    if (normal != null && normal !== '') {
      // The stock shader selects NORMALMAP from the secondary texture's metadata.
      const sidecar = json(io, textureFile(normal) + '-json');
      record(sidecar, ['format', 'clampuvs', 'nomip', 'nonpoweroftwo'], 'refraction normal metadata');
      need(['rgba8888n', 'rgba8888'].includes(sidecar.format) && field(sidecar, 'clampuvs', true) === true &&
        ['nomip', 'nonpoweroftwo'].every(key => typeof field(sidecar, key, false) === 'boolean'),
      'refraction normal requires rgba8888n or rgba8888 metadata and clamp sampling');
      normalMap = sidecar.format === 'rgba8888n';
    }
    result.refraction = normalMap ? { normal, amount } : { normal: null, amount: 0 };
  }
  return result;
}

function freeze(value) {
  if (value !== null && typeof value === 'object') {
    Object.values(value).forEach(freeze);
    Object.freeze(value);
  }
  return value;
}

function loadChildren(io, children, trailRenderer) {
  const ids = new Set();
  return array(children, 0, 4, 'children').map(link => {
    record(link, ['id', 'name', 'type', 'maxcount', 'scale', 'origin', 'angles', 'flags', 'probability',
      'controlpointstartindex'], 'children entry');
    // Older authored links omit the static type and the default event capacity.
    const mode = field(link, 'type', 'static');
    need(['eventspawn', 'eventfollow', 'eventdeath', 'static'].includes(mode),
      'children must use an eventspawn, eventfollow, eventdeath or static type');
    need(!trailRenderer || mode !== 'eventspawn', trailRenderer + ' emitter children must be static or eventfollow');
    need(!trailRenderer || mode !== 'eventdeath', 'Event Death requires a sprite or rendererless parent');
    const id = integer(link.id, 0, 0xffffffff, 'child link id');
    need(!ids.has(id), 'children repeat id ' + id);
    ids.add(id);
    const maxCount = mode === 'static' ? undefined :
      integer(field(link, 'maxcount', 20), 0, 0xffffffff, 'child link maxcount');
    const scale = vector(field(link, 'scale', white), 3, 0, 64, 'child scale');
    need(scale[0] > 0 && scale[1] > 0 && scale[2] === 1, 'child scale must be positive and planar');
    const offset = planar(field(link, 'origin', zero3), -extentLimit, extentLimit, 'child origin');
    const [pitch, yaw, angle] = vector(field(link, 'angles', zero3), 3, -360, 360, 'child angles');
    need(pitch === 0 && yaw === 0, 'child angles must be planar');
    need(field(link, 'flags', 0) === 0 && field(link, 'probability', 1) === 1,
      'child requires default flags and probability');
    need(field(link, 'controlpointstartindex', 0) === 0, 'child requires default control point start index');
    const definition = loadSpriteRecipe(io, link.name, mode);
    return { id, mode, maxCount, scale: scale.slice(0, 2), offset, angle, definition };
  });
}

function loadSpriteRecipe(io, file, childMode) {
  need(typeof file === 'string' && file.startsWith('particles/') && file.endsWith('.json'),
    'particle must reference a particles JSON file');
  const graph = json(io, file);
  record(graph, ['children', 'controlpoint', 'emitter', 'initializer', 'material', 'maxcount', 'operator',
    'renderer', 'starttime', 'flags', 'animationmode', 'sequencemultiplier'], 'graph');
  const childrenOnly = Array.isArray(graph.renderer) && graph.renderer.length === 0;
  need(!childrenOnly || !childMode, 'a child emitter requires a renderer');
  const material = childrenOnly ? { blend: 'source-over', overbright: 1 } : materialPass(io, graph.material);
  // Older plain particle files omit the renderer and use the default sprite.
  // An explicitly empty renderer has a distinct meaning and fails admission.
  const ropeFields = ['subdivision', 'uvscale', 'uvscrolling', 'uvsmoothing'];
  const { sprite, spritetrail, rope: ropeEntry, ropetrail } = operations(field(graph, 'renderer', [{ name: 'sprite' }]), {
    sprite: ['axis', 'orientation', 'flags'],
    spritetrail: ['axis', 'orientation', 'length', 'minlength', 'maxlength', 'flags'],
    rope: ropeFields,
    ropetrail: [...ropeFields, 'length', 'segments', 'fadealpha', 'fadesize']
  }, childrenOnly ? 0 : 1, 1, 'renderer');
  let trail;
  let rope;
  if (ropeEntry || ropetrail) {
    need(!childMode, 'a child emitter cannot use a rope renderer');
    need(!material.refraction, 'rope refraction is unsupported');
    const entry = ropeEntry ?? ropetrail;
    const trailSeconds = ropetrail ? number(field(entry, 'length', 1), 0, 16, 'rope trail length') : 0;
    const uvScale = number(field(entry, 'uvscale', 1), 0, 64, 'rope UV scale');
    need((!ropetrail || Math.fround(trailSeconds) > 0) && Math.fround(uvScale) > 0,
      'rope trail length and UV scale must be positive when applicable');
    const scroll = field(entry, 'uvscrolling', false);
    const smooth = field(entry, 'uvsmoothing', true);
    const fadeAlpha = field(entry, 'fadealpha', false);
    const fadeSize = field(entry, 'fadesize', false);
    need([scroll, smooth, fadeAlpha, fadeSize].every(value => typeof value === 'boolean'),
      'rope scroll, smoothing and fade fields must be boolean');
    rope = { trailSeconds, segments: integer(field(entry, 'segments', 4), 1, 32, 'rope segments'),
      subdivision: integer(field(entry, 'subdivision', ropetrail ? 1 : 4), 0, 7, 'rope subdivision') + 1,
      uvScale, scroll, smooth, fadeAlpha, fadeSize, repeat: true };
  } else if (spritetrail) {
    need(field(spritetrail, 'flags', 0) === 0, 'active sprite trail renderer flags are unsupported');
    vector(field(spritetrail, 'axis', zero3), 3, 0, 0, 'sprite trail axis');
    need(field(spritetrail, 'orientation', 'screen') === 'screen', 'sprite trail orientation must be screen');
    // The official sprite sheet tutorial shows these values on a newly added Sprite Trail.
    const length = number(field(spritetrail, 'length', 0.05), 0, 16, 'sprite trail length');
    const minLength = number(spritetrail.minlength ?? 0, 0, maxTrailLength, 'sprite trail minlength');
    const maxLength = number(field(spritetrail, 'maxlength', 10), minLength, maxTrailLength, 'sprite trail maxlength');
    trail = { length, minLength, maxLength };
  } else if (sprite) {
    need(field(sprite, 'flags', 0) === 0, 'active sprite renderer flags are unsupported');
    vector(field(sprite, 'axis', zero3), 3, 0, 0, 'sprite axis');
    need(field(sprite, 'orientation', 'screen') === 'screen', 'sprite orientation must be screen');
  }
  need(!material.frontFaceOnly || sprite, 'normal particle culling requires a screen-facing sprite');
  if (material.refraction) {
    need(!childMode, 'a child emitter cannot use refraction');
  }
  if (childMode && graph.children != null) array(graph.children, 0, 0, 'child descendants');
  const trailRenderer = trail ? 'sprite trail' : rope ? 'rope' : undefined;
  const children = !childMode && graph.children != null ? loadChildren(io, graph.children, trailRenderer) : [];
  need(!childrenOnly || children.length, 'rendererless particle groups require children');
  const points = controlPoints(graph.controlpoint ?? []);
  const usedControlPoints = new Set(children.flatMap(child => child.definition.usedControlPoints));
  const flags = graph.flags ?? 0;
  if (material.legacyPalette)
    need(sprite && !childMode && !children.length && flags === 0,
      'legacy particle requires an independent planar root sprite without children or active flags');
  const perspective = flags === 4 || flags === 6;
  const usesWorldSpace = flags === 1 || flags === 3;
  const worldSpaceRoot = !childMode && usesWorldSpace;
  const worldSpace = ['eventfollow', 'eventspawn', 'eventdeath'].includes(childMode) && usesWorldSpace;
  need(flags === 0 || flags === 2 || worldSpaceRoot || worldSpace || perspective,
    'active particle flags are unsupported');
  need(!perspective || ((!childMode || childMode === 'static') && !childrenOnly && !rope && !material.refraction),
    'perspective particles require an independent root sprite or sprite trail');
  need(children.every(child => perspective ? child.mode === 'static' && child.definition.depth : !child.definition.depth),
    'perspective particle groups require a projected root and projected Static children');
  const noFrameBlending = flags === 2 || flags === 3 || flags === 6;
  const animationMode = graph.animationmode ?? 'sequence';
  need(animationMode === 'sequence' || animationMode === 'randomframe', 'unsupported particle animation mode');
  const sequenceMultiplier = number(graph.sequencemultiplier ?? 1, Number.MIN_VALUE, 64,
    'particle sequence multiplier');
  const velocityLimit = trail ? 20000 : 10000;
  const emptyEmitter = childrenOnly && (graph.emitter == null || (Array.isArray(graph.emitter) && !graph.emitter.length));
  need(!emptyEmitter || children.every(child => child.mode === 'static'),
    'an empty parent emitter requires Static children');
  const emitters = emptyEmitter ? [{ name: 'sphererandom', distancemax: 0, rate: 0, controlpoint: -1 }] : graph.emitter;
  const emitting = emission(emitters, velocityLimit, points, usedControlPoints, perspective, !!material.legacyPalette);
  const initial = initializers(field(graph, 'initializer', []), velocityLimit,
    emitting.radialEmission?.speed.some(Boolean), perspective);
  const circle = initial.circleSequence;
  const circleSpeed = circle && (circle.speedMin.some(Boolean) || circle.speedMax.some(Boolean));
  if (circle) {
    usedControlPoints.add(circle.controlIndex);
    const [source] = emitters;
    need(!childMode, 'mapsequencearoundcontrolpoint requires a root emitter');
    need(!perspective, 'mapsequencearoundcontrolpoint with perspective is unsupported');
    need(!material.legacyPalette, 'mapsequencearoundcontrolpoint with legacy particle is unsupported');
    need(source.name === 'sphererandom' && emitting.radialAxes.every(axis => axis === 1) &&
      emitting.box[0].every(component => component === 0) && !emitting.radialEmission?.sign.some(Boolean),
      'mapsequencearoundcontrolpoint requires an unfolded isotropic sphererandom emitter at the origin');
    const center = points.get(circle.controlIndex);
    emitting.controlOrigin = center && (center.space !== 'local' || center.offset.some(Boolean)) ? center : undefined;
    // The circle initializer replaces the spherical launch velocity.
    if (circleSpeed) delete emitting.radialEmission;
  }
  const motion = operators(field(graph, 'operator', []), initial,
    emitting.radialEmission?.speed.some(Boolean), points, circleSpeed, usedControlPoints);
  need(!perspective || !emitting.controlOrigin || emitting.controlOrigin.space === 'local',
    'perspective with an external emission control point is unsupported');
  if (worldSpaceRoot) {
    need(!rope || rope.trailSeconds > 0, 'Worldspace requires independent sprites or rope trails');
    need(!emitting.controlOrigin || emitting.controlOrigin.space === 'local',
      'Worldspace with an external emission control point is unsupported');
    need(motion.controlForces.every(force => force.target.space === 'local') &&
      (!motion.vortex || motion.vortex.target.space === 'local'),
      'Worldspace with external particle forces is unsupported');
  }
  need(!circle || motion.drag >= 0, 'mapsequencearoundcontrolpoint with negative movement drag is unsupported');
  need(childMode !== 'eventspawn' || !motion.turbulence,
    'turbulence is unsupported for Event Spawn child emitters');
  need(childMode !== 'eventdeath' || !motion.turbulence,
    'turbulence is unsupported for Event Death child emitters');
  need(!childMode || childMode === 'static' || !motion.controlForces.some(force => force.strength),
    'controlpointattract requires a root or static child emitter');
  need(!childMode || childMode === 'static' || !motion.vortex,
    'vortex requires a root or static child emitter');
  need(!childMode || childMode === 'static' || !emitting.controlOrigin || emitting.controlOrigin.space === 'local',
    'world and pointer emitter control points require a root or static child emitter');
  need(!trail || !motion.oscillatePosition, 'sprite trails with oscillateposition are unsupported');
  const maxCount = integer(field(graph, 'maxcount', 100), 0, 0xffffffff, 'maxcount');
  const startTime = number(field(graph, 'starttime', 0), 0, maxDuration, 'starttime');
  const warmupUs = Math.round(startTime * 1e6);
  if (childMode === 'eventspawn' || childMode === 'eventdeath')
    need(startTime === 0 && emitting.rate === 0 && emitting.burst > 0,
      childMode + ' child requires a one-shot burst without prewarm');
  if (childMode === 'eventfollow') need(emitting.rate > 0 || emitting.burst > 0,
    'eventfollow child requires emission');
  const ordinarySprite = !!sprite && !material.legacyPalette && !material.refraction;
  need(!emitting.particleAudio || (ordinarySprite && !childMode && !children.length &&
    emitting.rate > 0 && emitting.burst === 0),
    'emitter audio response requires an independent continuous screen sprite without a burst');
  const spriteTilt = [...initial.tiltDegrees, ...initial.tiltVelocity, motion.tiltAcceleration]
    .some(endpoint => endpoint.some(Boolean));
  need(!spriteTilt || (sprite && !material.legacyPalette && !perspective),
    'sprite tilt requires an orthographic screen-facing sprite with a non-legacy material');
  const definition = freeze({ file, animationMode, sequenceMultiplier, ordinarySprite, ...material, ...emitting, ...initial,
    maxCount, warmupUs, ...motion, children, childrenOnly, trail, rope, worldSpace, worldSpaceRoot, noFrameBlending, spriteTilt,
    usedControlPoints: [...usedControlPoints] });
  definitions.add(definition);
  return definition;
}

function absoluteTravelBound(low, high, acceleration, drag, lifetimeUs, limit) {
  const ticks = lifetimeUs * 60;
  const keep = 1 - drag / 60;
  const accelerationStep = Math.abs(acceleration) / 60;
  let velocityBound = Math.max(Math.abs(low), Math.abs(high));
  let distance = 0;
  for (let tick = 0; tick < Math.floor(ticks / 1000000) && distance <= limit; ++tick) {
    distance += velocityBound / 60;
    velocityBound = (velocityBound + accelerationStep) * keep;
  }
  return distance + (ticks % 1000000) / 60000000 * velocityBound;
}

function principalAngle(angle) {
  const turn = 2 * Math.PI;
  const wrapped = angle % turn;
  return wrapped > Math.PI ? wrapped - turn : wrapped < -Math.PI ? wrapped + turn : wrapped || 0;
}

function normalizeSpriteRecipe(obj, definition, root = true, perspectiveCamera, rateCeiling = 1) {
  need(definitions.has(definition), 'unvalidated definition');
  record(obj, ['id', 'name', 'particle', 'instanceoverride', 'origin', 'angles', 'scale', 'visible',
    'parent', 'dependencies', 'parallaxDepth', 'locktransforms', 'perspective', 'image', 'model', 'solid',
    'disablepropagation', 'particlesrc'], 'object');
  need(obj.particle === definition.file, 'particle reference and definition differ');
  need(obj.image == null && obj.model == null, 'particle object also declares an image or model');
  need(field(obj, 'particlesrc', null) === null, 'inline particle sources are unsupported');
  const seed = integer(obj.id, 0, 0xffffffff, 'object id');
  if (Object.hasOwn(obj, 'name')) need(typeof obj.name === 'string' && obj.name.length <= 1024, 'invalid name');
  if (Object.hasOwn(obj, 'locktransforms')) need(typeof obj.locktransforms === 'boolean', 'dynamic locktransforms');
  need(field(obj, 'solid', true) === true && field(obj, 'disablepropagation', false) === false,
    'nondefault particle object composition is unsupported');
  const circle = !!definition.circleSequence;
  let depth;
  let particleProjection;
  let transform = obj;
  if (definition.depth) {
    need(typeof field(obj, 'perspective', false) === 'boolean', 'dynamic perspective is unsupported');
    const [x, y, origin] = vector(field(obj, 'origin', zero3), 3, -extentLimit, extentLimit, 'object origin');
    transform = { origin: [x, y, 0], angles: obj.angles, scale: obj.scale };
    if (Object.hasOwn(obj, 'visible')) transform.visible = obj.visible;
    record(perspectiveCamera, ['fov', 'near', 'far'], 'perspective camera');
    const fov = number(perspectiveCamera.fov, 1, 179, 'perspective camera fov');
    const near = number(perspectiveCamera.near, 0.0001, extentLimit, 'perspective camera near');
    const far = number(perspectiveCamera.far, near, extentLimit, 'perspective camera far');
    need(far > near, 'perspective camera far must exceed near');
    depth = { ...structuredClone(definition.depth), origin, fov, near, far };
  } else {
    const [x, y, z] = vector(obj.angles ?? zero3, 3, -extentLimit, extentLimit, 'object angles');
    if (x || y) {
      const angleX = principalAngle(x), angleY = principalAngle(y);
      need(root && (obj.parent == null || obj.parent === -1) && !circle && !definition.childrenOnly &&
        !definition.legacyPalette && !definition.rope && !definition.trail &&
        !definition.children.some(child => child.definition.spriteTilt),
        'out-of-plane transform requires a root orthographic sprite and children without sprite tilt');
      need(Boolean(angleX) !== Boolean(angleY) && Math.abs(Math.cos(angleX || angleY)) >= 1e-6,
        'out-of-plane transform requires a single axis away from edge-on');
      const scale = vector(obj.scale ?? white, 3, -extentLimit, extentLimit, 'object scale');
      const depthScale = number(scale[2], Number.MIN_VALUE, extentLimit, 'object depth scale');
      particleProjection = [angleX, angleY, depthScale];
      transform = { ...obj, angles: [0, 0, z] };
    }
  }
  const { scale } = validatePlanarTransform(transform, true, !!depth || !!particleProjection || definition.childrenOnly || circle);
  if (definition.legacyPalette)
    need(root && (obj.parent == null || obj.parent === -1), 'legacy particle requires a root scene object');
  if (depth) depth.scale = number(scale[2], Number.MIN_VALUE, extentLimit, 'object depth scale');
  const affineTrail = !!definition.trail && scale[0] !== scale[1];
  const hasChildTrail = definition.children.some(child => child.definition.trail);
  const [angleX, angleY] = particleProjection ?? zero3;
  const scaleX = scale[0] * Math.cos(angleY), scaleY = scale[1] * Math.cos(angleX);
  if (particleProjection && scaleX !== scaleY)
    need(!definition.children.some(child => child.mode !== 'eventfollow' && child.angle % 360 !== 0),
      'rotated particle child requires uniform projected parent scale');
  const signedRope = !!definition.rope && (scale[0] < 0 || scale[1] < 0);
  if (definition.trail || hasChildTrail) {
    need(obj.parent == null || obj.parent === -1, 'sprite trails require a root scene object');
    need(scaleX > 0 && scaleY > 0, 'sprite trails require a positive object scale');
    need(!definition.refraction || !affineTrail, 'refractive sprite trails require a uniform object scale');
  }
  if (definition.rope) {
    need(obj.parent == null || obj.parent === -1, 'rope renderers require a root scene object');
    need(scale[0] !== 0 && scale[1] !== 0, 'rope renderers require a nonzero object scale');
  }
  const parallax = vector(field(obj, 'parallaxDepth', [0, 0]), 2, -extentLimit, extentLimit, 'parallaxDepth');
  const overrides = field(obj, 'instanceoverride', {}) ?? {};
  record(overrides, ['id', 'alpha', 'colorn', 'count', 'rate', 'size', 'lifetime', 'speed', ...controlPointOverrides],
    'instanceoverride');
  for (const [id, key] of controlPointOverrides.entries()) {
    if (!Object.hasOwn(overrides, key)) continue;
    const label = 'instanceoverride ' + key;
    need(!definition.usedControlPoints.includes(id), label + ' is used by the particle graph');
    let value = overrides[key];
    if (value && typeof value === 'object' && !Array.isArray(value)) {
      record(value, ['value', 'script'], label);
      const script = field(value, 'script', '');
      // An unused point can discard a shared-value lookup. Retain a strict
      // diagnostic for wrappers with assignments, calls, or other callback logic.
      const readOnlyUpdate = /^(?:'use strict';\s*)?(?:export\s+let\s+__workshopId\s*=\s*'\d+';\s*)?export\s+function\s+update\s*\(\s*value\s*\)\s*\{\s*return[ \t]+shared\.[A-Za-z_$][\w$]*;?\s*\}$/;
      const source = typeof script === 'string' && script.length <= 4096
        ? script.replace(/\/\/[^\r\n\u2028\u2029]*|\/\*[^]*?\*\//g, '\n').trim() : '';
      need(readOnlyUpdate.test(source),
        label + ' must use a read-only shared-value update');
      value = field(value, 'value');
    }
    planar(value, -extentLimit, extentLimit, label);
  }
  if (overrides.id != null) integer(overrides.id, 0, 0xffffffff, 'instanceoverride id');
  const alphaOverride = number(field(overrides, 'alpha', 1), 0, Number.MAX_VALUE, 'instanceoverride alpha');
  // The override is a multiplier on the initialized particle alpha. Fold a
  // gain into the sampling range when the combined values still fit RGBA.
  const gain = Math.max(1, alphaOverride);
  const alpha = Math.min(1, alphaOverride);
  const preserveGain = definition.ordinarySprite && definition.alpha.some(value => value * gain > 1);
  const alphaGain = preserveGain ? number(gain, 1, 16, 'instanceoverride alpha gain') : undefined;
  const particleAlpha = definition.alpha.map(value =>
    preserveGain ? value : number(value * gain, 0, 1, 'scaled particle alpha'));
  const color = instanceColor(field(overrides, 'colorn', white));
  need(!definition.legacyPalette || color.every(channel => channel === 1),
    'legacy particle with instanceoverride colorn is unsupported');
  const count = number(field(overrides, 'count', 1), 0, Number.MAX_VALUE, 'instanceoverride count');
  const rate = definition.rate * number(field(overrides, 'rate', 1), 0, 1000, 'instanceoverride rate') * rateCeiling;
  const lifeMultiplier = number(field(overrides, 'lifetime', 1), 0, 1000, 'instanceoverride lifetime');
  const sizeMultiplier = instanceSize(field(overrides, 'size', 1));
  const speed = number(field(overrides, 'speed', 1), 0, Number.MAX_VALUE, 'instanceoverride speed');
  const scaleMotion = value => number(value * speed, -10000, 10000, 'scaled particle motion');
  const velocityLimit = definition.trail ? 20000 : 10000;
  const velocity = definition.velocity.map(point =>
    point.map(value => number(value * speed, -velocityLimit, velocityLimit, 'scaled particle motion')));
  if (depth) {
    depth.velocity = definition.depthVelocity.map(value =>
      number(value * speed, -velocityLimit, velocityLimit, 'scaled depth velocity'));
    depth.gravity = scaleMotion(definition.depthGravity);
    if (definition.positionWaveDepth) depth.positionWaveDepth = definition.positionWaveDepth;
  }
  const radialEmission = definition.radialEmission && {
    speed: definition.radialEmission.speed.map(value =>
      number(value * speed, -velocityLimit, velocityLimit, 'scaled sphere speed') || 0),
    sign: [...definition.radialEmission.sign]
  };
  const scaleCircleSpeed = value => number(value * speed, -7000, 7000, 'scaled circle sequence speed') || 0;
  const circleSequence = definition.circleSequence && {
    count: definition.circleSequence.count,
    bounds: [...definition.circleSequence.bounds],
    speedMin: definition.circleSequence.speedMin.map(scaleCircleSpeed),
    speedMax: definition.circleSequence.speedMax.map(scaleCircleSpeed)
  };
  const scaledTurbulence = key => {
    if (!definition[key]) return undefined;
    const parameters = structuredClone(definition[key]);
    parameters.speed = parameters.speed.map(value => number(value * speed, 0, 10000, 'scaled ' + key + ' speed'));
    return parameters.speed[1] && (key !== 'turbulence' || parameters.mask.some(Boolean)) ? parameters : undefined;
  };
  const turbulence = scaledTurbulence('turbulence');
  const turbulentVelocity = scaledTurbulence('turbulentVelocity');
  const controlForces = definition.controlForces.map(force => ({
    ...structuredClone(force), strength: scaleMotion(force.strength)
  })).filter(force => force.strength !== 0);
  const vortex = definition.vortex && {
    ...structuredClone(definition.vortex),
    speed: definition.vortex.speed.map(value => scaleMotion(value) || 0),
    centerForce: number(definition.vortex.centerForce * speed, 0, 10000, 'scaled vortex centerforce')
  };
  const activeVortex = vortex && (vortex.centerForce || vortex.speed.some(Boolean));
  const controlAcceleration = controlForces.reduce((sum, force) => sum + Math.abs(force.strength), 0);
  const gravity = definition.gravity.map(scaleMotion);
  const radialMaximum = radialEmission ? Math.max(...radialEmission.speed.map(Math.abs)) : 0;
  const moving = gravity.some(Boolean) || velocity.some(point => point.some(Boolean)) || radialMaximum > 0 ||
    turbulence || turbulentVelocity || controlAcceleration > 0 || activeVortex ||
    circleSequence?.speedMin.some(Boolean) || circleSequence?.speedMax.some(Boolean) ||
    depth?.gravity || depth?.velocity.some(Boolean);
  const drag = moving ? definition.drag : 0;
  const angularVelocity = definition.angularVelocity.map(scaleMotion);
  const angularAcceleration = scaleMotion(definition.angularAcceleration);
  const turning = angularAcceleration !== 0 || angularVelocity.some(Boolean);
  const angularDrag = turning ? definition.angularDrag : 0;
  const tilt = definition.spriteTilt ? {
    rotation: definition.tiltDegrees.map(angle => [...angle]),
    velocity: definition.tiltVelocity.map(rate => rate.map(scaleMotion)),
    acceleration: definition.tiltAcceleration.map(scaleMotion),
    drag: definition.angularDrag
  } : undefined;
  if (tilt && !tilt.velocity.some(rate => rate.some(Boolean)) && !tilt.acceleration.some(Boolean)) tilt.drag = 0;
  const effectiveRate = definition.limitPerFrame ? Math.min(rate, 60) : rate;
  const independent = root && !definition.rope && !definition.refraction && !definition.children.length;
  const allowDense = independent && !definition.trail;
  const allowDenseTrail = independent && !!definition.trail;
  const localTrail = allowDenseTrail && !definition.worldSpaceRoot &&
    (!definition.controlOrigin || definition.controlOrigin.space === 'local') &&
    controlForces.every(force => force.target.space === 'local') &&
    (!activeVortex || vortex.target.space === 'local');
  if (rateCeiling === 2) {
    const analytical = definition.ordinarySprite && allowDense && !turbulence && !turbulentVelocity &&
      !controlForces.length && !activeVortex;
    need((analytical || localTrail) && (!definition.controlOrigin || definition.controlOrigin.space === 'local') &&
      rate > 0 && effectiveRate === rate, 'sprite recipe is ineligible for double live emission rate');
  }
  if (definition.trail) number(effectiveRate, 0, allowDenseTrail ? 30000 : 1000, 'sprite trail rate');
  const rateHz = definition.trail && effectiveRate > 2000 ?
    integer(effectiveRate, 2001, 30000, 'sprite trail rate in whole Hz') : 0;
  const periodUs = rateHz ? Math.floor(1e6 / rateHz) : effectiveRate === 0 ? 0 : number(Math.round(1e6 / effectiveRate),
    allowDenseTrail ? 500 : (definition.trail || allowDense ? 1000 : 10000), 60000000, 'period');
  const lifetimeUs = definition.lifetime.map(seconds =>
    number(Math.round(seconds * lifeMultiplier * 1e6), 1, maxLifetimeUs, 'scaled lifetime'));
  if (drag < 0) {
    const distanceLimit = definition.oscillatePosition ? 997980000 : 998000000;
    for (let axis = 0; axis < 2; ++axis) {
      const extraSpread = depth ? 0 : Math.max(0, definition.radius[1] * definition.radialAxes[axis] - extentLimit);
      const radialComponentMaximum = definition.radialAxes[axis] ? radialMaximum : 0;
      const launchMaximum = radialComponentMaximum + (turbulentVelocity?.speed[1] ?? 0);
      const accelerationMaximum = Math.abs(gravity[axis]) + controlAcceleration +
        (turbulence ? Math.abs(turbulence.mask[axis]) * turbulence.speed[1] : 0);
      need(absoluteTravelBound(velocity[0][axis] - launchMaximum, velocity[1][axis] + launchMaximum,
        accelerationMaximum, drag, lifetimeUs[1],
        distanceLimit - extraSpread) <= distanceLimit - extraSpread,
        'particle acceleration exceeds scene coordinates');
    }
    if (depth) {
      const radialComponentMaximum = depth.radialAxis ? radialMaximum : 0;
      need(absoluteTravelBound(depth.velocity[0] - radialComponentMaximum,
        depth.velocity[1] + radialComponentMaximum, depth.gravity, drag, lifetimeUs[1],
        distanceLimit) <= distanceLimit, 'particle acceleration exceeds scene depth');
    }
  }
  if (angularDrag < 0) {
    const angleLimit = 100000000;
    need(absoluteTravelBound(...angularVelocity, angularAcceleration, angularDrag, lifetimeUs[1],
      angleLimit) <= angleLimit, 'particle angular acceleration exceeds supported angular displacement');
  }
  if (tilt?.drag < 0) {
    for (let axis = 0; axis < 2; axis++)
      need(absoluteTravelBound(tilt.velocity[0][axis], tilt.velocity[1][axis], tilt.acceleration[axis],
        tilt.drag, lifetimeUs[1], 100000000) <= 100000000, 'particle tilt acceleration exceeds rotation bound');
  }
  const size = definition.size.map(width => {
    const scaled = number(width * sizeMultiplier, 0.000001, 4096, 'scaled size');
    need(scaled * maximumSizeScale(definition) <= 4096, 'animated particle width exceeds 4096');
    return [scaled, scaled];
  });
  // Authored instance settings are single precision. Cast the product to an
  // integer after rounding it to the same precision as the operands.
  const pool = Math.trunc(Math.fround(Math.fround(definition.maxCount) * Math.fround(count)));
  need(Number.isSafeInteger(pool), 'instanceoverride count produces an unrepresentable source pool');
  const burst = definition.burst;
  // With an initial burst, the first periodic birth is one period later.
  const windowUs = Math.min(lifetimeUs[1], definition.durationUs || lifetimeUs[1]);
  let scheduled = periodUs === 0 ? burst : Math.ceil(windowUs / periodUs) + Math.max(0, burst - 1);
  if (rateHz) {
    const periodic = Math.ceil(windowUs * rateHz / 1e6);
    const first = Math.max(1, burst) + Math.floor((windowUs - 1) * rateHz / 1e6);
    const last = Math.max(0, definition.durationUs - 1);
    const available = definition.durationUs ?
      Math.floor(last / 1e6) * rateHz + Math.floor((last % 1e6) * rateHz / 1e6) : periodic;
    scheduled = Math.max(first, Math.min(periodic, available));
  }
  const fastTrailSchedule = !!definition.trail && periodUs > 0 && periodUs < 10000 && scheduled > maxSprites;
  need(allowDenseTrail || !fastTrailSchedule, 'fast sprite trail schedule exceeds 256 candidates');
  need(burst <= pool, 'instantaneous emission exceeds source pool');
  need(!circleSequence || scheduled <= pool, 'mapsequencearoundcontrolpoint cannot use a saturated source pool');
  const reserve = Math.min(scheduled, pool);
  const denseTrailEmission = allowDenseTrail && (effectiveRate > 1000 || fastTrailSchedule || reserve > maxSprites);
  const variablePool = scheduled > pool && lifetimeUs[0] !== lifetimeUs[1];
  const allowAnalytical = allowDense && !variablePool &&
    !turbulence && !controlForces.length && !activeVortex &&
    (!definition.controlOrigin || definition.controlOrigin.space === 'local');
  const largeVortex = allowDense && reserve > maxDenseSprites && activeVortex && vortex.target.space === 'local' &&
    !turbulence && !controlForces.length && !definition.oscillatePosition && !definition.legacyPalette &&
    (!definition.controlOrigin || definition.controlOrigin.space === 'local');
  const largeTrailEmission = denseTrailEmission && reserve > maxDenseTrailSprites && rateHz > 0 &&
    localTrail && !depth && !turbulence && !controlForces.length && !activeVortex &&
    !definition.legacyPalette;
  const capacity = largeTrailEmission ? maxLargeTrailSprites : denseTrailEmission ? maxDenseTrailSprites :
    (allowAnalytical ? maxAnalyticalSprites : largeVortex ? maxLargeVortexSprites : allowDense ? maxDenseSprites : maxSprites);
  need(reserve <= capacity, 'candidate count exceeds ' + capacity + '-sprite core bound');
  const analyticalEmission = allowAnalytical && reserve > maxDenseSprites;
  const independentVariableAnalyticalEmission = analyticalEmission &&
    lifetimeUs[0] !== lifetimeUs[1] && rateCeiling !== 2;
  const denseEmission = allowDense && ((periodUs > 0 && periodUs < 10000) || reserve > maxSprites);
  let extendedSpawnLifetime = false;
  const children = definition.children.map(link => {
    const childObject = { id: link.id, particle: link.definition.file };
    // Static links carry their XY pose separately. Their unit Z scale and zero
    // Z offset leave the root emitter's depth transform unchanged.
    if (depth) {
      childObject.origin = [0, 0, depth.origin];
      childObject.scale = [1, 1, depth.scale];
    }
    const child = normalizeSpriteRecipe(childObject, link.definition, false, perspectiveCamera);
    const isStatic = link.mode === 'static';
    const continuousFollow = link.mode === 'eventfollow' && child.emitter.periodUs > 0;
    // Runtime validation budgets the standalone child before applying the parent lifetime window.
    if (link.mode === 'eventfollow' && child.emitter.turbulence)
      need(motionTickBounds(child, false, true).restricted <= maxTurbulenceTicks,
        'Event Follow child turbulence tick budget exceeded');
    let childReserve = child.reserve;
    let parentReserve = reserve;
    let followReplay = 0;
    if (!isStatic) {
      const childWarmup = child.emitter.style.warmupUs;
      const childHorizon = (child.emitter.delayUs ?? 0) + child.emitter.lifetimeUs[1];
      const extendedSpawn = link.mode === 'eventspawn' && childHorizon > lifetimeUs[0];
      const eventDeath = link.mode === 'eventdeath';
      if (eventDeath) {
        need(!turbulence && !controlForces.length && !activeVortex,
          'Event Death requires analytical parent motion');
        need(!definition.particleAudio && rateCeiling !== 2 && !rateHz && !variablePool,
          'Event Death requires an analytical parent birth schedule');
      }
      if (extendedSpawn) {
        need(!definition.particleAudio && rateCeiling !== 2 && !rateHz && (reserve === 0 || !variablePool),
          'child lifetime exceeds the minimum parent lifetime for a non-analytical parent birth schedule');
        extendedSpawnLifetime = true;
      }
      if (eventDeath || extendedSpawn) {
        // Variable parent lifetimes widen the range of births that can contribute a death.
        const horizon = eventDeath ? childHorizon + lifetimeUs[1] - lifetimeUs[0] : childHorizon;
        const window = Math.min(horizon, definition.durationUs || horizon);
        parentReserve = reserve === 0 ? 0 : periodUs === 0 ? burst :
          Math.ceil(window / periodUs) + Math.max(0, burst - 1);
        need(parentReserve <= maxAnalyticalSprites,
          (eventDeath ? 'Event Death' : 'Event Spawn') + ' parent birth window exceeds 1280 candidates');
      }
      need(link.maxCount >= parentReserve, 'child link maxcount does not cover the parent reservation');
      if (continuousFollow) {
        const time = Math.max(0, lifetimeUs[1] + childWarmup - (child.emitter.delayUs ?? 0));
        const window = Math.min(time, child.emitter.durationUs ?? time);
        const births = window ? Math.ceil(window / child.emitter.periodUs) + Math.max(0, (child.emitter.burst ?? 0) - 1) : 0;
        childReserve = Math.min(childReserve, births);
        if (child.emitter.poolLimit && child.emitter.lifetimeUs[0] !== child.emitter.lifetimeUs[1])
          followReplay = reserve * births * (child.emitter.poolLimit + 1);
      } else if (!extendedSpawn && !eventDeath) {
        need(childHorizon <= lifetimeUs[0] + childWarmup, 'child lifetime exceeds the minimum parent lifetime');
      }
    }
    const result = { texture: child.texture, animationMode: child.animationMode, blend: child.blend,
      emitter: child.emitter, scale: [...link.scale],
      reserve: isStatic ? childReserve : parentReserve * childReserve, followReplay };
    if (link.mode !== 'eventspawn') result.mode = link.mode;
    if (link.definition.worldSpace) result.worldSpace = true;
    if (child.noFrameBlending) result.noFrameBlending = true;
    if (child.sequenceMultiplier !== undefined) result.sequenceMultiplier = child.sequenceMultiplier;
    if (link.offset.some(Boolean)) result.offset = [...link.offset];
    if (link.angle !== 0) result.angle = link.angle;
    return result;
  });
  const emitter = { type: 'sprite2d', seed, startUs: 0, periodUs, lifetimeUs, fadeInUs: 0, fadeOutUs: 0,
    box: definition.box.map(point => [...point]), velocity, size,
    color: definition.color.map(rgb => [...rgb]), alpha: particleAlpha,
    style: { radius: [...definition.radius], radialAxes: [...definition.radialAxes],
      rotationDegrees: [...definition.rotationDegrees], linkedSize: true,
      lifetimeFade: [...definition.lifetimeFade], warmupUs: definition.warmupUs } };
  if (alphaGain !== undefined) emitter.alphaGain = alphaGain;
  if (definition.frontFaceOnly) emitter.frontFaceOnly = true;
  if (definition.delayUs) emitter.delayUs = definition.delayUs;
  if (definition.durationUs) emitter.durationUs = definition.durationUs;
  if (definition.trail) emitter.trail = { ...definition.trail };
  if (rateHz) emitter.rateHz = rateHz;
  if (definition.rope) emitter.rope = { ...definition.rope };
  if (definition.controlOrigin) emitter.controlOrigin = structuredClone(definition.controlOrigin);
  if (controlForces.length) emitter.controlForces = controlForces;
  if (activeVortex) emitter.vortex = vortex;
  if (largeVortex) emitter.largeVortex = true;
  if (turbulence) emitter.turbulence = turbulence;
  if (turbulentVelocity) emitter.turbulentVelocity = turbulentVelocity;
  if (radialEmission && (radialMaximum || radialEmission.sign.some(Boolean)))
    emitter.radialEmission = radialEmission;
  if (depth) emitter.perspective = depth;
  if (definition.legacyPalette) emitter.legacyAppearance = {
    palette: definition.legacyPalette.map(rgb => [...rgb]), radialAxis: definition.legacyRadialAxis ?? 0
  };
  if (circleSequence) emitter.circleSequence = circleSequence;
  if (definition.overbright !== 1) emitter.overbright = definition.overbright;
  if (drag !== 0 || gravity.some(Boolean)) emitter.motion = { gravity, drag };
  if (turning) emitter.angularMotion = { velocity: angularVelocity, acceleration: angularAcceleration, drag: angularDrag };
  if (tilt) emitter.spriteTilt = tilt;
  if (scheduled > pool) emitter.poolLimit = pool;
  if (burst) emitter.burst = burst;
  if (definition.lifetimeExponent !== 1) emitter.lifetimeExponent = definition.lifetimeExponent;
  if (definition.sizeExponent !== 1) emitter.sizeExponent = definition.sizeExponent;
  if (definition.alphaExponent !== 1) emitter.alphaExponent = definition.alphaExponent;
  for (const key of ['oscillatePosition', 'oscillateAlpha', 'oscillateSize', 'sizeChange', 'additionalSizeChanges',
    'alphaChange', 'colorChange']) {
    if (definition[key]) emitter[key] = structuredClone(definition[key]);
  }
  const sampling = emitter.lifetimeExponent || emitter.sizeExponent || emitter.alphaExponent ? 'deterministic exponent-biased sampling' :
    'deterministic uniform sampling';
  const kind = definition.childrenOnly ? 'child-only particle group' : emitter.rope ? 'rope' : 'sprite';
  const projection = depth ? 'perspective ' : particleProjection ? 'orthographically projected ' : 'planar ';
  const warnings = ['Object ' + seed + ': reconstructed ' + projection + kind + ' with ' + sampling + ', ' +
    'nearest-microsecond timing, starttime as prewarm, maxcount/count as emitter capacity, ' +
    'and linked scalar width with texture aspect. Missing alpha fade thresholds default to .5.'];
  if (definition.legacyPalette)
    warnings.push('Object ' + seed + ': legacy particle palette uses the initial project color values.');
  if (turbulence || turbulentVelocity || children.some(child => child.emitter.turbulence || child.emitter.turbulentVelocity))
    warnings.push('Object ' + seed + ': reconstructed planar turbulence with deterministic noise.');
  if (circle) warnings.push('Object ' + seed + ': circle sequence uses planar radial offsets around the initializer control point' +
    (scale[2] !== 1 && (scale[0] !== scale[2] || scale[1] !== scale[2]) ? ' and ignores the object depth scale' : '') + '.');
  if (parallax.some(component => component !== 0)) warnings.push('Object ' + seed + ': particle parallaxDepth omitted.');
  return { kind: obj.visible === false ? 'disabled' : 'accepted', emitter, reserve, alpha, color, children,
    ...(particleProjection ? { particleProjection } : {}),
    extendedSpawnLifetime,
    denseEmission, denseTrailEmission, largeTrailEmission, analyticalEmission, independentVariableAnalyticalEmission,
    expandedVariableTrailPool: denseTrailEmission && variablePool && reserve > maxDenseSprites,
    childrenOnly: definition.childrenOnly, worldSpaceRoot: definition.worldSpaceRoot,
    texture: definition.texture, animationMode: definition.animationMode, blend: definition.blend,
    ...(definition.noFrameBlending ? { noFrameBlending: true } : {}),
    ...(definition.animationMode === 'sequence' && definition.sequenceMultiplier !== 1 ?
      { sequenceMultiplier: definition.sequenceMultiplier } : {}),
    ...(definition.particleAudio && periodUs > 0 ? { particleAudio: structuredClone(definition.particleAudio) } : {}),
    refraction: definition.refraction, affineTrail, signedRope, warnings };
}

function motionOperationCount(emitter) {
  return Number(!!emitter.turbulence) + Number(!!emitter.vortex) + (emitter.controlForces?.length ?? 0);
}

function motionTickBounds({ emitter, reserve }, historicalAnchors, legacyOnly, spacedTurbulence = false) {
  const operations = motionOperationCount(emitter);
  if (!operations) return { legacy: 0, dense: 0, restricted: 0, unspacedRestricted: 0 };
  const ticksAtAge = ageUs => Math.floor(ageUs * 60 / 1000000);
  const burstSlots = Math.max(1, emitter.burst ?? 0);
  let legacyTicks = reserve * ticksAtAge(emitter.lifetimeUs[1]);
  if (historicalAnchors || emitter.controlForces?.some(force => force.afterOscillation)) {
    const spaced = Math.max(0, reserve - burstSlots);
    legacyTicks -= spaced * (spaced + 1) / 2 * ticksAtAge(emitter.periodUs);
  }
  const legacy = legacyTicks * operations;
  const restricted = legacyOnly || !!emitter.turbulence;
  if (restricted && (!spacedTurbulence || legacyOnly ||
      emitter.controlOrigin && emitter.controlOrigin.space !== 'local' ||
      emitter.vortex && emitter.vortex.target.space !== 'local' ||
      emitter.controlForces?.some(force => force.target.space !== 'local')))
    return { legacy, dense: legacy, restricted: legacy, unspacedRestricted: legacy };

  // Live ages stop one microsecond before expiration. All births except the
  // initial burst are at least one period apart, even when the pool skips births.
  const oldestUs = emitter.lifetimeUs[1] - 1;
  let denseTicks = 0;
  for (let rank = 0; rank < reserve; rank++) {
    const gapUs = Math.max(0, rank + 1 - burstSlots) * emitter.periodUs;
    denseTicks += ticksAtAge(Math.max(0, oldestUs - gapUs));
  }
  const dense = denseTicks * operations;
  return { legacy, dense, restricted: restricted ? dense : 0, unspacedRestricted: restricted ? legacy : 0 };
}

function maximumSizeScale(emitter) {
  const changes = emitter.sizeChange ? [emitter.sizeChange, ...(emitter.additionalSizeChanges ?? [])] : [];
  // In a validated stack all other changes are neutral during each active window.
  const transitionScale = changes.length ? Math.max(...changes.flatMap(change => [change.start[0], change.end[0]])) : 1;
  return transitionScale * (emitter.oscillateSize?.scale[1] ?? 1);
}

function usesExpandedRange(emitter) {
  return emitter.lifetimeUs[1] > legacyMaxLifetimeUs ||
    (!emitter.perspective && emitter.style?.radialAxes.some(axis => axis > 1));
}

module.exports = { loadSpriteRecipe, normalizeSpriteRecipe, maxSprites, maxTurbulenceTicks, maxFollowReplay,
  maxDenseMotionTicks, motionOperationCount, motionTickBounds, maxRopePoints, maximumSizeScale,
  maxLargeVortexTicks, largeVortexVersion, particleTiltVersion, composedParticleTiltVersion, extendedSpawnLifetimeVersion,
  legacyMaxTrailLength, longTrailVersion, captureOnlyRefractionVersion, expandedRangeVersion, legacyAppearanceVersion,
  usesExpandedRange, analyticalSpriteVersion, independentVariableAnalyticalSpriteVersion,
  eventFollowPlaybackVersion, particleProjectionVersion, worldSpaceSpawnVersion, eventDeathVersion,
  instanceSize, instanceColor };
