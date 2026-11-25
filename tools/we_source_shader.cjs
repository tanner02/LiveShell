'use strict';
const { createHash } = require('node:crypto');
const { posix } = require('node:path');
const { prepareShaderPair, shaderMetadata } = require('./we_shader_compile.cjs');
const { collectShaderGraph } = require('./we_shader_graph.cjs');
const { comboName, readConditions, conditionNames, evaluateConditions, resolveConditionCombos } = require('./we_shader_conditions.cjs');
const { verifyEditorGizmos } = require('./we_shader_gizmos.cjs');
const { savedValue } = require('./we_parallax.cjs');
const blur = require('./we_blur.cjs');
const { shaderScript, shaderTimeline, shaderMaterialName } = require('./we_effect_bindings.cjs');

const legacyMaxPrograms = 24;
const schema91MaxPrograms = 32;
const maxPrograms = 64;
const variantCacheSize = 32;
const legacyMaxGraphs = 24;
const maxGraphs = 96;
const maxPasses = 24;
const maxTargets = 12;
const sourceTextureSlotCount = 8;
const decodedRawTextureFormats = new Set([0, 4, 6, 7, 8, 9]);
const maxFixedTargetSize = 2048;
const maxFitTargetSize = 2048;
const halfFloatTargetFormats = new Map([
  ['r16f', 'r16f'], ['rg1616f', 'rg16f'], ['rg16f', 'rg16f'],
  ['rgba16161616f', 'rgba16f'], ['rgba16f', 'rgba16f'],
]);
const decimalNumber = /^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?$/i;
const maxStageBytes = 192 * 1024;
const maxUniforms = 48;
const legacyMaxCaptures = 8;
const maxCaptures = 64;
const firstCapture = -4;
const repeatingEntry = firstCapture - maxCaptures;
const fullFrameName = '_rt_FullFrameBuffer';
const effectProjectionName = 'g_EffectModelViewProjectionMatrix';
const inverseEffectProjectionName = 'g_EffectTextureProjectionMatrixInverse';
const inverseMvpName = 'g_ModelViewProjectionMatrixInverse';
const sceneInputTypes = {
  g_Frametime: 'float',
  g_PointerPosition: 'vec2',
  g_PointerPositionLast: 'vec2',
  g_PointerState: 'vec4',
  [inverseEffectProjectionName]: 'mat4',
};
const composeBackgroundMaterial = 'materials/util/effectcomposebackground.json';
const legacyPreciseBlurHorizontal = 'materials/workshop/2499516781/effects/blur_precise_gaussian_x.json';
const legacyPreciseBlurGraphHash = 'b2e4c7102c27aa69c4b4d0825b3baab9ba887eeed198d7a305b9f9d87e9a2fd6';
const legacyPreciseBlurMembers = [
  [legacyPreciseBlurHorizontal, '5e749195578c4bf3a661ce7ab364bc360fb65af5b92f0865d03ae463375a0b8a'],
  ['materials/workshop/2499516781/effects/blur_precise_gaussian_y.json', 'bef6392aab79c9882511483fb11e45dee7378903fc326f4580cd08131750c187'],
  ['shaders/workshop/2499516781/effects/blur_precise_gaussian.vert', 'a1afae4bae1961fc9f16c6d86e866a09bc075f734e8b6f51816d3622bc285bae'],
  ['shaders/workshop/2499516781/effects/blur_precise_gaussian.frag', '04cada859c40c84f2952d1deb6ac5535ac8dde6ec56861dd8af33b02a145f116'],
  ['shaders/common_blur.h', 'b594e72584c3f9d2dff8ecb74cf71ac8e5b3e0ab7e57f9fd0dd1d964269cbc2e'],
];
const stockMotionBlur = 'effects/motionblur/effect.json';
const stockMotionHistory = '_rt_FullCompoBuffer1';
const reflectionPreviewDigests = new Map([
  ['effects/reflection/effect.json', [
    'c9d7dc3a3cb9fc84e647253d39881bcffab3d63ac6f67870e582c7eb064aac79',
    '252ea23de58812349cc3f45b49e7827d4384e424b51d9ffec712767a31d46e8a',
    'a292a718bb4518ab03a26f43ab8a10ce2cac6816253c985cb241a08db5f07314',
    '93acb5932a16c5b78c493706a57cbc064571e1bd58d8cb7524261f9034d0e9b4',
  ]],
  ['effects/waterripple/effect.json', [
    '8fc0d0b8a1136427cbfcfd4e6465c631186d3650701bf1dfc38159388b7574f7',
    '8f2c7cc3de3f198b35ea6f269207dae7057404e35b1f5d23d944160c61a152e9',
    'ae39920ece81f9e193eea11b6d6e010fa5faa9479be28df45a851f77116e1aef',
    '5872b519ea14303c64e5b07d8b38bd2cabd365b59aea23e5dc28c73395aacfed',
  ]],
]);
const captureName = /^_rt_imageLayerComposite_(-?(?:0|[1-9]\d*))_a$/;
const mediaTextureNames = new Map([['$mediaThumbnail', 'current'], ['$mediaPreviousThumbnail', 'previous']]);
const externalTarget = name => typeof name === 'string' && (name === fullFrameName || captureName.test(name));
const types = { '1406': 'float', '1404': 'int', '8b56': 'bool', '8b50': 'vec2', '8b51': 'vec3',
  '8b52': 'vec4', '8b5c': 'mat4', '8b5e': 'sampler2D' };
const propertyTypes = { visibility: ['bool'], bool: ['bool'], float: ['slider'], int: ['slider', 'combo'],
  vec2: ['color'], vec3: ['color'], vec4: ['color'], combo: ['bool', 'slider', 'combo'] };
const savedSettingKeys = ['value', 'user', 'script', 'scriptproperties', 'animation'];

function check(ok, why) { if (!ok) throw Error(why); }
function object(value) { return value !== null && typeof value === 'object' && !Array.isArray(value); }
function record(value, allowed, label) {
  check(object(value), label + ' must be an object');
  if (allowed) for (const key of Object.keys(value)) check(allowed.includes(key), label + ' has unsupported field ' + key);
  return value;
}
function passList(passes, limit, label) {
  check(Array.isArray(passes) && passes.length > 0 && passes.length <= limit,
    label + (limit === 1 ? ' requires exactly one pass' : ' has an unsupported pass count'));
  return passes;
}
function requiresSchema68({ targets, passes }) {
  return passes.length > 8 || targets.length > 4 || passes.some(pass => pass.swap !== undefined) ||
    targets.some((target, index) => target.history === true &&
      passes.filter(pass => pass.target === index).length > 1);
}
function readSlot(entry, label) {
  if (entry == null || entry === '') return null;
  if (typeof entry === 'string') entry = { name: entry };
  record(entry, ['name', 'repeat'], label);
  check(typeof entry.name === 'string' && (entry.repeat === undefined || typeof entry.repeat === 'boolean'), 'invalid ' + label);
  if (!entry.name) return null;
  const external = externalTarget(entry.name);
  check(external || !/^(?:_rt_|render(?:target)?[:/])/i.test(entry.name), label + ' cannot read a render target');
  check(!external || entry.repeat !== true, label + ' cannot repeat a render target');
  return { name: entry.name, repeat: entry.repeat, external };
}
function slots(entries, label) {
  if (entries === undefined) return [];
  check(Array.isArray(entries) && entries.length <= sourceTextureSlotCount, label + ' has unsupported texture slots');
  return entries.map((entry, i) => readSlot(entry, label + ' texture ' + i));
}
function saved(raw, kind, normalize, properties, label, warn, bindUniform) {
  if (!object(raw)) return normalize(raw);
  record(raw, savedSettingKeys, label);
  check(Object.hasOwn(raw, 'value'), label + ' requires a saved value');
  const { user, script, animation, value } = raw;
  check(script == null || typeof script === 'string', label + ' script must be text');
  if (script?.trim() || animation != null) {
    const initial = normalize(value);
    if (bindUniform && (shaderScript(raw) || shaderTimeline(raw, kind))) bindUniform(initial);
    if (!bindUniform) warn(label + ' uses its saved value. Source shader scripts and timelines are unsupported.');
    else {
      if (animation != null && !shaderTimeline(raw, kind))
        warn(label + ' has an unsupported source shader timeline type: ' + kind + '.');
      if (script?.trim() && !shaderScript(raw))
        warn(label + ' has unsupported source shader script properties.');
    }
    return initial;
  }
  if (user == null) return normalize(value);

  const property = name => object(properties) && Object.hasOwn(properties, name) ? properties[name] : undefined;
  if (typeof user === 'string' && user.trim()) {
    const definition = property(user);
    if (object(definition) && propertyTypes[kind].includes(definition.type) && Object.hasOwn(definition, 'value')) {
      try {
        return normalize(savedValue({ value, user }, properties, warn, label));
      } catch (error) {
        warn(label + ' uses its saved value. Source shader user property has an invalid value: ' + error.message);
        return normalize(value);
      }
    }
  } else if (kind === 'visibility' && object(user) && Object.keys(user).length === 2 &&
    typeof user.name === 'string' && user.name.trim() && typeof user.condition === 'string' &&
    /^(0|[1-9]\d{0,9})$/.test(user.condition)) {
    const definition = property(user.name);
    if (definition?.type === 'combo' && Array.isArray(definition.options) &&
      definition.options.some(option => option?.value === user.condition) &&
      definition.options.some(option => option?.value === definition.value)) {
      return normalize(definition.value === user.condition);
    }
  }
  warn(label + ' uses its saved value. Source shader user binding could not be resolved for this control.');
  return normalize(value);
}
function numeric(raw, label) {
  if (typeof raw === 'string' && decimalNumber.test(raw.trim())) raw = Number(raw);
  check(Number.isFinite(raw) && Math.abs(raw) <= 1e9, label + ' requires a bounded finite number');
  return raw;
}
function literalShaderOverride(raw) {
  if (typeof raw === 'boolean') return true;
  const fields = typeof raw === 'string' && raw.length <= 128
    ? (raw.includes(',') ? raw.split(',') : raw.trim().split(/\s+/))
    : Array.isArray(raw) ? raw : [raw];
  return fields.length >= 1 && fields.length <= 4 && fields.every(field => {
    if (typeof field === 'string' && field.length <= 128 && decimalNumber.test(field.trim())) field = Number(field);
    return Number.isFinite(field) && Math.abs(field) <= 1e9;
  });
}
function savedShaderOverride(raw) {
  return object(raw) && Object.hasOwn(raw, 'value') && literalShaderOverride(raw.value) &&
    Object.keys(raw).every(key => savedSettingKeys.includes(key)) &&
    (raw.script == null || typeof raw.script === 'string') &&
    (raw.scriptproperties == null || (typeof raw.script === 'string' && object(raw.scriptproperties))) &&
    (raw.user == null || typeof raw.user === 'string' || object(raw.user)) &&
    (raw.animation == null || object(raw.animation));
}
function uniformValue(raw, type, label) {
  if (type === 'bool') {
    if (typeof raw === 'boolean') raw = Number(raw);
    raw = numeric(raw, label);
    check(raw === 0 || raw === 1, label + ' requires a boolean');
    return [raw];
  }
  if (type === 'float' || type === 'int') {
    raw = numeric(raw, label);
    check(type !== 'int' || Number.isInteger(raw), label + ' requires an integer');
    return [raw];
  }
  const count = Number(type.at(-1));
  if (typeof raw === 'string') raw = raw.includes(',') ? raw.split(',') : raw.trim().split(/\s+/);
  check(Array.isArray(raw) && raw.length === count, label + ' requires ' + count + ' components');
  return raw.map(value => numeric(value, label));
}
const audioUniform = /^g_AudioSpectrum(16|32|64)(?:Left|Right)$/;
function usesOrdinaryQuadGeometry({ vertex, fragment }) {
  const source = vertex.replace(/^\s*#.*$/gm, '').replace(/\s+/g, '');
  const position = /\bvoidmain\(\)\{gl_Position=([^;]+);/.exec(source)?.[1]?.replace(/[()]/g, '');
  const guard = /\b(?:gl_ClipDistance|gl_CullDistance|gl_VertexID|gl_InstanceID|gl_FragCoord|gl_FrontFacing|gl_FragDepth)\b/;
  return /^g_ModelViewProjectionMatrix\*vec4a_Position,1(?:\.0*)?$/.test(position ?? '') &&
    vertex.match(/\bgl_Position\b/g)?.length === 1 &&
    vertex.match(/\ba_Position\b/g)?.length === 2 &&
    vertex.match(/\bg_ModelViewProjectionMatrix\b/g)?.length === 2 &&
    !/\bg_ModelViewProjectionMatrix\b/.test(fragment) && !guard.test(vertex) && !guard.test(fragment);
}
const legacyFoliageFile = 'effects/foliagesway/effect.json';
const legacyFoliageMaterial = 'materials/effects/foliagesway.json';
const legacyFoliageDigests = [
  [legacyFoliageFile, '7aa4a705b68c7420cab8e1785fa1ea1f62acee1b785977cdd00de4619e211769'],
  [legacyFoliageMaterial, '95896dcaa058cf8d80b6e0bc1f531a2e533c2da886023a5c22d336224e16e51d'],
  ['shaders/effects/foliagesway.vert', '05509179dcd8d4dec2aafcee27e2797ef71c1253903cd53faf53488eb41c65bf'],
  ['shaders/effects/foliagesway.frag', '6fed899b7d20863bc0e0242d5931539a5184b6269e812e023b261d778d0fe93d'],
];
function usesLocalPixelGeometry(vertex, legacyFoliage = false) {
  // Work on the preprocessed variant. Require extent-scaled XY offsets on
  // the position alias and an ordinary local projection of that alias.
  const main = /\bvoid\s+main\s*\([^)]*\)\s*\{/.exec(vertex);
  if (!main) return false;
  const body = vertex.slice(main.index + main[0].length);
  const base = /\bvec3\s+([A-Za-z_]\w*)\s*=\s*a_Position\s*;/.exec(body);
  if (!base || [...body.matchAll(/\ba_Position\b/g)].length !== 1) return false;
  const name = base[1];
  const output = [...body.matchAll(/\bgl_Position\s*=\s*([^;]+);/g)];
  if (output.length !== 1) return false;
  const projection = output[0][1].replace(/[\s()]/g, '');
  if (!new RegExp('^g_ModelViewProjectionMatrix\\*vec4' + name + ',1(?:\\.0*)?$').test(projection))
    return false;
  const offsets = new RegExp('\\b' + name + '\\s*\\.\\s*(xy|x|y)\\s*([+-])=([^;]+);', 'g');
  const matches = [...body.matchAll(offsets)];
  if (!matches.length || [...body.matchAll(new RegExp('\\b' + name + '\\b', 'g'))].length !== matches.length + 2)
    return false;
  if (legacyFoliage) {
    // This stock revision expresses the displacement in pixels directly.
    return matches.length === 2 && matches.every((offset, index) =>
      offset.index > base.index && offset.index < output[0].index &&
      offset[1] === ['x', 'y'][index] && offset[2] === '+');
  }
  return matches.every(offset => {
    const extent = { x: 'z', y: 'w', xy: 'zw' }[offset[1]];
    const startsInPixels = new RegExp('^g_Texture0Resolution\\.' + extent + '\\*');
    const pixels = term => startsInPixels.test(term) &&
      !term.replace(startsInPixels, '').includes('g_Texture0Resolution');
    const expression = offset[3].replace(/\s/g, '');
    if (offset.index <= base.index || offset.index >= output[0].index) return false;
    if (pixels(expression)) return true;
    if (!expression.startsWith('mix(') || !expression.endsWith(')')) return false;
    const args = [];
    let depth = 0, start = 4;
    for (let i = start; i < expression.length - 1; ++i) {
      if (expression[i] === '(') ++depth;
      if (expression[i] === ')') --depth;
      if (expression[i] === ',' && depth === 0) { args.push(expression.slice(start, i)); start = i + 1; }
    }
    args.push(expression.slice(start, -1));
    return depth === 0 && args.length === 3 && pixels(args[0]) && pixels(args[1]) &&
      !args[2].includes('g_Texture0Resolution');
  });
}
function reflected(source) {
  const sections = new Map();
  let section;
  for (const line of source.split('\n')) {
    const head = /^([\w ]+) reflection:$/.exec(line);
    if (head) { section = []; sections.set(head[1], section); continue; }
    if (!line.trim()) continue;
    const item = /^(\S+): offset -?\d+, type ([\da-f]+), size (\d+), index -?\d+, binding -?\d+, stages \d+(?:, arrayStride \d+(?:, topLevelArrayStride \d+)?)?$/i.exec(line);
    check(section && item, 'unrecognized shader reflection record');
    section.push({ name: item[1], type: types[item[2]], size: Number(item[3]) });
  }
  for (const sectionName of ['Uniform block', 'Buffer variable', 'Buffer block'])
    check(sections.get(sectionName)?.length === 0, 'shader uses unsupported blocks or buffers');
  const input = sections.get('Pipeline input'), output = sections.get('Pipeline output'), uniforms = sections.get('Uniform');
  check(input && input.every(v => v.size === 1 && ((v.name === 'a_Position' && v.type === 'vec3') ||
    (v.name === 'a_TexCoord' && v.type === 'vec2'))), 'shader uses unsupported planar vertex inputs');
  check(output?.length === 1 && output[0].name === 'ls_FragColor' && output[0].type === 'vec4' &&
    output[0].size === 1, 'shader requires one planar RGBA output');
  check(uniforms && uniforms.filter(uniform => !audioUniform.test(uniform.name)).length <= maxUniforms + 11,
    'shader has too many active uniforms');
  return uniforms;
}
function combine(base, override, properties, label, warn) {
  const result = {};
  for (const values of [base, override]) {
    if (values === undefined) continue;
    for (const [name, raw] of Object.entries(record(values, null, label))) {
      check(comboName.test(name), 'invalid shader combo ' + name);
      const comboLabel = label + ' ' + name;
      result[name] = saved(raw, 'combo', value => {
        const number = numeric(typeof value === 'boolean' ? Number(value) : value, comboLabel);
        check(Number.isInteger(number) && Math.abs(number) <= 1000000, 'Invalid shader combo value: ' + name);
        return number;
      }, properties, comboLabel, warn);
    }
  }
  return Object.fromEntries(Object.entries(result).sort(([a], [b]) => a.localeCompare(b)));
}

function parseShaderJson(source) {
  // Keep ordinary shader JSON on the native parser's fast path.
  try { return JSON.parse(source); } catch { /* Stock effects can use comments and trailing commas. */ }

  // Blank only comments and eligible commas so tokens cannot merge and diagnostics retain their positions.
  const normalized = source.split('');
  let previous;
  let trailingComma;
  for (const { 0: token, index } of source.matchAll(/"(?:[^"\\]|\\[\s\S])*"|\/\/[^\r\n]*|\/\*[\s\S]*?\*\/|\S/g)) {
    if (token.startsWith('//') || token.startsWith('/*')) {
      for (let i = index; i < index + token.length; i++)
        if (source[i] !== '\r' && source[i] !== '\n') normalized[i] = ' ';
      continue;
    }
    if ((token === ']' || token === '}') && trailingComma !== undefined) normalized[trailingComma] = ' ';
    trailingComma = token === ',' && previous !== undefined && !['[', '{', ',', ':'].includes(previous) ?
      index : undefined;
    previous = token;
  }
  return JSON.parse(normalized.join(''));
}

function createSourceShaderImporter({ read, safeName, scratch, loadTexture, readTextureFormat, properties, sceneExtent, partial = false }) {
  const graphs = new Map();
  const definitions = new Map();
  const materials = new Map();
  const variants = new Map();
  let scalarWaterwaves;
  let legacyFoliageSources;
  const readSource = name => legacyFoliageSources?.get(name) ?? read(safeName(name), maxStageBytes);
  const json = name => parseShaderJson(readSource(name).toString('utf8'));
  function isImplicitSinglePass(file) {
    const graph = json(file);
    return graph.fbos === undefined && graph.passes?.length === 1 &&
      Object.keys(graph.passes[0]).length === 1 && typeof graph.passes[0].material === 'string';
  }
  const reflectionPreviewGraphs = new Map();

  function matchesReflectionPreview(file) {
    const digests = reflectionPreviewDigests.get(file);
    if (!digests) return false;
    if (!reflectionPreviewGraphs.has(file)) {
      const name = file.split('/')[1];
      const members = [file, 'materials/effects/' + name + '.json',
        'shaders/effects/' + name + '.vert', 'shaders/effects/' + name + '.frag'];
      let matched = false;
      try {
        matched = members.every((member, index) =>
          createHash('sha256').update(readSource(member)).digest('hex') === digests[index]);
      } catch {
        // Leave graph and read diagnostics to the regular effect importers.
      }
      reflectionPreviewGraphs.set(file, matched);
    }
    return reflectionPreviewGraphs.get(file);
  }

  function matchesLegacyFoliage(file) {
    if (file !== legacyFoliageFile) return false;
    if (legacyFoliageSources === undefined) {
      const sources = new Map();
      legacyFoliageSources = null;
      try {
        for (const [name, digest] of legacyFoliageDigests) {
          const bytes = readSource(name);
          if (createHash('sha256').update(bytes).digest('hex') !== digest) return false;
          sources.set(name, bytes);
        }
        legacyFoliageSources = sources;
      } catch {
        // Leave unavailable or changed sources to the named importer.
      }
    }
    return legacyFoliageSources !== null;
  }

  function material(file, baseMaterial = false, legacyBlurCombine = false) {
    check(typeof file === 'string' && /^materials\/.+\.json$/i.test(file), 'invalid effect material path');
    if (!materials.has(file)) {
      const definition = record(json(file), ['passes'], 'effect material');
      const [singlePass] = passList(definition.passes, 1, 'effect material');
      const pass = record(singlePass, ['shader', 'blending', 'cullmode', 'depthtest', 'depthwrite',
        'combos', 'textures', 'usertextures', 'constantshadervalues', 'usershadervalues', 'alphawriting'], 'material pass');
      // Source passes already write all four RGBA channels on the GPU.
      check(pass.alphawriting === undefined || pass.alphawriting === 'enabled', 'unsupported material alpha writing');
      check(typeof pass.shader === 'string', 'missing shader path');
      const stage = extension => {
        const name = safeName('shaders/' + pass.shader + extension);
        return { name, source: readSource(name) };
      };
      materials.set(file, { pass, vertex: stage('.vert'), fragment: stage('.frag') });
    }
    const item = materials.get(file);
    const { pass } = item;
    check(baseMaterial || pass.usershadervalues === undefined, 'effect material does not support legacy user shader values');
    const blend = baseMaterial ? [undefined, 'normal', 'translucent', 'additive'].includes(pass.blending) :
      pass.blending === 'normal' || legacyBlurCombine && pass.blending === 'translucent';
    check(blend && (pass.cullmode === undefined || pass.cullmode === 'nocull') &&
      pass.depthtest === 'disabled' && pass.depthwrite === 'disabled',
    'material pass requires ' + (baseMaterial ? 'ordinary' : 'normal') + ' blending, no culling and disabled depth');
    return item;
  }

  function materialSources(item) {
    return item.sources ??= collectShaderGraph({ vertex: item.vertex, fragment: item.fragment,
      readInclude, maxFileBytes: maxStageBytes }).files;
  }
  function materialMetadata(file) {
    const item = material(file);
    return item.metadata ??= shaderMetadata(materialSources(item));
  }
  function baseTextureFormats(item, selected, declaredZero, combos) {
    if (!item.textureFormatSlots) {
      const source = materialSources(item).map(file =>
        file.source.replace(/\/\*[\s\S]*?\*\/|\/\/[^\r\n]*/g, ' ')).join('\n');
      const defined = new Set([...source.matchAll(/^\s*#\s*define\s+TEX([0-7])FORMAT\b/gm)].map(match => Number(match[1])));
      item.textureFormatSlots = [...new Set([...source.matchAll(/\bTEX([0-7])FORMAT\b/g)].map(match => Number(match[1])))]
        .filter(slot => !defined.has(slot)).sort((left, right) => left - right);
    }
    const referenced = item.textureFormatSlots;
    for (const slot of referenced) {
      const macro = 'TEX' + slot + 'FORMAT';
      const entry = selected[slot];
      if (Object.hasOwn(combos, macro) || !entry || entry.external) continue;
      const candidates = slot === 0 && declaredZero?.name !== entry.name ? [entry, declaredZero] : [entry];
      for (const candidate of candidates) {
        if (!candidate || candidate.external) break;
        try {
          const format = readTextureFormat(candidate.name);
          if (decodedRawTextureFormats.has(format)) combos[macro] = format;
          break;
        } catch (error) {
          // The active sampler still validates the asset. An inactive slot
          // must not change admission just because its saved file is broken.
          if (error.code !== 'ENOENT') break;
        }
      }
    }
  }
  function legacyMaterialValues(pass, override, uniforms) {
    const values = new Map();
    const pairs = { ...record(pass.usershadervalues ?? {}, null, 'material user shader values'),
      ...record(override.usershadervalues ?? {}, null, 'override user shader values') };
    check(Object.keys(pairs).length <= maxUniforms, 'too many legacy user shader values');
    for (const [property, target] of Object.entries(pairs)) {
      check(shaderMaterialName(target) && !values.has(target), 'invalid or duplicate legacy shader target ' + String(target));
      const definition = object(properties) && Object.hasOwn(properties, property) ? properties[property] : undefined;
      const supported = uniforms.some(uniform => uniform.metadata.material === target &&
        Object.hasOwn(propertyTypes, uniform.type) && propertyTypes[uniform.type].includes(definition?.type));
      check(supported && Object.hasOwn(definition, 'value'), 'legacy shader property ' + property + ' has no compatible material target ' + target);
      values.set(target, definition);
    }
    return values;
  }

  function authoredGraph(file) {
    if (!definitions.has(file)) {
      const legacyBlur = file === blur.file && blur.usesLegacyDefinition(read);
      if (legacyBlur) blur.verifyLegacyGraph(read);
      const definition = record(json(file),
        ['dependencies', 'editable', 'group', 'name', 'passes',
        'replacementkey', 'version', 'description', 'preview', 'performance', 'fbos', 'gizmos'], 'effect definition');
      const editorKeys = verifyEditorGizmos(definition.gizmos);
      const names = new Set();
      const condition = (raw, label) => {
        const parsed = readConditions(raw, label);
        for (const name of conditionNames(parsed)) names.add(name);
        return parsed;
      };
      let materialCount = 0;
      const authoredPasses = passList(definition.passes, maxPasses, 'effect definition').map((entry, index) => {
        const label = 'effect pass ' + (index + 1);
        const command = object(entry) && Object.hasOwn(entry, 'command');
        const { conditions, ...row } = record(entry, command ? ['command', 'target', 'source', 'conditions'] :
          ['material', 'target', 'bind', 'compose', 'conditions'], label);
        const gate = condition(conditions, label);
        let bindings;
        if (row.bind !== undefined) {
          check(Array.isArray(row.bind) && row.bind.length <= 12, label + ' has unsupported texture bindings');
          bindings = row.bind.map(binding => {
            const { conditions, ...authored } = record(binding, ['name', 'index', 'conditions'], label + ' binding');
            check(Number.isInteger(authored.index) && authored.index >= 0 && authored.index < 12 &&
              typeof authored.name === 'string', label + ' has an invalid bound slot');
            if (legacyBlur && authored.name === 'prev') authored.name = 'previous';
            return { authored, gate: condition(conditions, label + ' binding') };
          });
        }
        return { row, gate, bindings, sourcePass: command ? undefined : materialCount++, label };
      });
      const fbos = definition.fbos === undefined ? [] : definition.fbos;
      check(Array.isArray(fbos) && fbos.length <= maxTargets, 'effect has too many local render targets');
      const authoredTargets = fbos.map(fbo => {
        const { conditions, ...row } = record(fbo, ['name', 'scale', 'fit', 'format', 'width', 'height', 'uvs',
          'unique', 'clear', 'conditions'], 'local render target');
        return { row, gate: condition(conditions, 'local render target') };
      });
      definitions.set(file, { authoredPasses, authoredTargets, materialCount, names, editorKeys,
        localTargets: definition.fbos !== undefined, legacyBlur });
    }
    return definitions.get(file);
  }

  function structuralCombos(definition, overrides, warn) {
    const { names, authoredPasses } = definition;
    if (!names.size) return new Map();
    const maps = { defaults: [], authored: [] };
    const select = raw => Object.fromEntries(Object.entries(raw ?? {}).filter(([name, value]) => {
      if (!names.has(name)) return false;
      check(!object(value) || (value.script == null || typeof value.script === 'string' && !value.script.trim()) &&
        value.animation == null,
        'structural shader combo must use a static value: ' + name);
      return true;
    }));
    for (const { row, gate, sourcePass } of authoredPasses) {
      if (sourcePass === undefined) continue;
      // A disabled material need not be present to resolve the enclosing graph.
      const local = gate ? undefined : material(row.material).pass;
      if (local) maps.defaults.push(materialMetadata(row.material).combos);
      maps.authored.push(combine(select(local?.combos), select(overrides[sourcePass]?.combos),
        properties, 'Structural combo', warn));
    }
    return new Map([...names].sort().map(name => {
      const candidates = maps.authored.some(candidate => Object.hasOwn(candidate, name)) ? maps.authored : maps.defaults;
      return [name, resolveConditionCombos([name], candidates, 'effect graph').get(name)];
    }));
  }

  function graph(file, overrides = [], warn = () => {}) {
    const definition = authoredGraph(file);
    const { authoredPasses, authoredTargets, editorKeys, materialCount, localTargets, legacyBlur } = definition;
    check(Array.isArray(overrides), 'effect instance pass overrides must be an array');
    const combos = structuralCombos(definition, overrides, warn);
    const key = JSON.stringify([file, [...combos]]);
    if (!graphs.has(key)) {
      const active = ({ gate, label }) => evaluateConditions(gate, combos, label ?? 'local render target');
      const selected = authoredPasses.filter(active);
      const passes = passList(selected.map(({ row, bindings, label }) => bindings === undefined ? row : {
        ...row, bind: bindings.filter(binding => evaluateConditions(binding.gate, combos, label + ' binding'))
          .map(binding => binding.authored),
      }), maxPasses, 'effect definition');
      const compose = passes.some(pass => object(pass) && Object.hasOwn(pass, 'compose'));
      const composeBackground = compose && passes[0]?.material === composeBackgroundMaterial;
      const localCompose = compose && passes[0]?.material === legacyPreciseBlurHorizontal &&
        [[file, legacyPreciseBlurGraphHash], ...legacyPreciseBlurMembers].every(([member, digest]) =>
          createHash('sha256').update(readSource(member)).digest('hex') === digest);
      const explicit = localTargets || passes.length > 1 ||
        passes.some(pass => object(pass) && (Object.hasOwn(pass, 'target') || Object.hasOwn(pass, 'bind')));
      const fbos = authoredTargets.filter(active).map(({ row }) => row);
      if (compose)
        check(passes.length === 2 && fbos.length === 0 && passes.every(pass => object(pass) &&
          !Object.hasOwn(pass, 'target') && !Object.hasOwn(pass, 'bind')) && passes[0].compose === true &&
          (composeBackground || localCompose) && !Object.hasOwn(passes[1], 'compose'),
        'unsupported compose stage in source shader graph');
      const targetsByName = new Map();
      const targets = fbos.map(fbo => {
        check(!Object.hasOwn(fbo, 'unique') || typeof fbo.unique === 'boolean', 'local render target unique must be boolean');
        check(typeof fbo.name === 'string' && /^_rt_[A-Za-z0-9_]{1,60}$/.test(fbo.name) &&
          !/^_rt_(?:fullframebuffer|imagelayercomposite)/i.test(fbo.name) && !targetsByName.has(fbo.name),
        'invalid or duplicate local render target name');
        const format = fbo.format === undefined ? 'rgba8888' :
          typeof fbo.format === 'string' ? fbo.format.toLowerCase() : '';
        const floatFormat = halfFloatTargetFormats.get(format);
        const storageFormat = floatFormat ?? (format === 'r8' ? 'r8' : 'rgba8');
        const metadata = storageFormat === 'rgba8' ? {} : { format: storageFormat };
        if (Object.hasOwn(fbo, 'clear')) {
          const components = typeof fbo.clear === 'string' ? fbo.clear.trim().split(/\s+/) : [];
          check(components.length === 4 && components.every(component => decimalNumber.test(component)),
            'local render target clear must be a static space-delimited vec4');
          const clear = components.map(Number);
          check(clear.every(component => Number.isFinite(component) &&
            (floatFormat ? Math.abs(component) <= 65504 : component >= 0 && component <= 1)),
          'local render target clear components exceed the format range');
          metadata.clear = clear;
        }
        targetsByName.set(fbo.name, targetsByName.size);
        if (Object.hasOwn(fbo, 'fit')) {
          check(!['scale', 'width', 'height'].some(key => Object.hasOwn(fbo, key)),
            'fit local render target cannot specify scale, width or height');
          check(!Object.hasOwn(fbo, 'uvs'), 'local render target uvs require fixed width and height');
          check(Number.isInteger(fbo.fit) && fbo.fit >= 1 && fbo.fit <= maxFitTargetSize,
            'local render target fit must be an integer from 1 to ' + maxFitTargetSize);
          check(floatFormat || /^(?:r8|rgba_backbuffer|rgba8|rgba8888)$/.test(format),
            'fit local render target format must be R8, RGBA8 or half-float');
          return { fit: fbo.fit, ...metadata };
        }
        if (Object.hasOwn(fbo, 'width') || Object.hasOwn(fbo, 'height')) {
          const { width, height, uvs = 'clamp' } = fbo;
          check(!Object.hasOwn(fbo, 'scale'), 'fixed local render target cannot specify scale');
          check([width, height].every(size => Number.isInteger(size) && size >= 1 && size <= maxFixedTargetSize),
            'fixed local render target width and height must be integers from 1 to ' + maxFixedTargetSize);
          check(floatFormat || /^(?:r8|rgba8|rgba8888)$/.test(format),
            'fixed local render target format must be R8, RGBA8 or half-float');
          check(uvs === 'clamp' || uvs === 'repeat', 'fixed local render target uvs must be clamp or repeat');
          return { width, height, format: storageFormat, repeat: uvs === 'repeat',
            ...(metadata.clear && { clear: metadata.clear }) };
        }
        check(!Object.hasOwn(fbo, 'uvs'), 'local render target uvs require fixed width and height');
        check(floatFormat || /^(?:r8|rgba_backbuffer|rgba8|rgba8888)$/.test(format),
          'scaled local render target format must be R8, RGBA8 or half-float');
        const scale = fbo.scale === undefined ? 1 : fbo.scale;
        check(Number.isInteger(scale) && scale >= 1 && scale <= 8, 'local render target scale must be an integer from 1 to 8');
        return metadata.format || metadata.clear ? { scale, ...metadata } : scale;
      });
      // These two-stage composers feed a layer-sized intermediate to pass two.
      if (compose) targets.push(1);
      const writes = Array(targets.length).fill(0);
      const history = new Set();
      const swapped = new Set();
      const finalIndex = passes.findLastIndex(entry => entry?.command !== 'swap');
      check(finalIndex >= 0, 'effect must have a material pass writing the effect result');
      let lastTarget = -1;
      const stages = passes.map((entry, index) => {
        const { label, sourcePass } = selected[index];
        const final = index === finalIndex;
        if (object(entry) && Object.hasOwn(entry, 'command')) {
          const { command } = entry;
          check(command === 'copy' || command === 'swap', label + ' has an unsupported command');
          if (command === 'swap')
            check(index > finalIndex, label + ' swap must follow the final material pass');
          else
            check(!final, label + ' copy command cannot write the effect result');
          const source = targetsByName.get(entry.source), target = targetsByName.get(entry.target);
          check(source !== undefined && target !== undefined, label + ' ' + command + ' requires declared local render targets');
          check(source !== target, label + ' ' + command + ' reads its own destination');
          const sourceSize = targets[source], targetSize = targets[target];
          const sourceScale = typeof sourceSize === 'number' ? sourceSize : sourceSize.scale;
          const targetScale = typeof targetSize === 'number' ? targetSize : targetSize.scale;
          check(sourceScale === targetScale && sourceSize.fit === targetSize.fit &&
            sourceSize.width === targetSize.width && sourceSize.height === targetSize.height &&
            (sourceSize.format ?? 'rgba8') === (targetSize.format ?? 'rgba8'),
          label + ' ' + command + ' requires matching render target dimensions and format');
          if (command === 'swap') {
            check((sourceSize.repeat ?? false) === (targetSize.repeat ?? false),
              label + ' swap requires matching render target repeat mode');
            swapped.add(source);
            swapped.add(target);
            return { swap: source, target };
          }
          if (writes[source] === 0) history.add(source);
          writes[target]++;
          // Copy updates its named target without replacing the preceding material output.
          return { copy: source, target };
        }
        check(compose || (final ? entry.target === undefined : targetsByName.has(entry.target)),
          final ? label + ' must write the effect result' : label + ' must write a declared local render target');
        const target = final ? -1 : compose ? 0 : targetsByName.get(entry.target);
        const binds = entry.bind === undefined ? [] : entry.bind;
        check(Array.isArray(binds) && binds.length <= sourceTextureSlotCount, label + ' has unsupported texture bindings');
        const inputs = new Map();
        for (const binding of binds) {
          const slot = binding.index;
          check(Number.isInteger(slot) && slot >= 0 && slot < sourceTextureSlotCount && !inputs.has(slot), label + ' has an invalid or duplicate bound slot');
          const source = binding.name === 'previous' ? -1 : targetsByName.get(binding.name) ??
            (externalTarget(binding.name) ? binding.name : undefined);
          check(source !== undefined, label + ' reads an undeclared render target');
          if (typeof source === 'number' && source !== -1) {
            check(source !== target, label + ' reads its own destination');
            if (writes[source] === 0) history.add(source);
          }
          inputs.set(slot, source);
        }
        // Implicit slot zero follows the pass output. An explicit "previous"
        // bind always points to the input saved at the start of the effect.
        const implicitSource = lastTarget;
        if (!final) {
          writes[target]++;
          lastTarget = target;
        }
        return { material: entry.material, target, inputs, implicitSource, sourcePass, label, legacyBlur };
      });
      for (const target of new Set([...history, ...swapped])) {
        check(writes[target] > 0 || swapped.has(target), 'effect reads a render target before it is written and never writes it');
        const sizing = targets[target];
        targets[target] = typeof sizing === 'number' ? { scale: sizing, history: true } : { ...sizing, history: true };
      }
      if (!requiresSchema68({ targets, passes: stages }))
        for (let index = 0; index < fbos.length; index++)
          check(fbos[index].unique !== true || history.has(index), 'unique render target requires history');
      if (file === stockMotionBlur) {
        const historyTarget = targetsByName.get(stockMotionHistory);
        const [accumulation, copy] = stages;
        if (history.has(historyTarget) &&
            accumulation.material === 'materials/effects/motionblur_accumulation.json' &&
            accumulation.inputs.get(1) === historyTarget &&
            copy?.target === historyTarget && copy.copy === accumulation.target)
          accumulation.stockHistory = { unique: fbos[historyTarget].unique === true };
      }
      graphs.set(key, { explicit, targets, stages, composeBackground, localCompose, editorKeys, combos: Object.fromEntries(combos) });
    }
    const normalized = graphs.get(key);
    check(overrides.length <= materialCount, normalized.explicit ? 'effect instance has too many pass overrides' :
      'effect instance accepts at most one pass override');
    return normalized;
  }
  function readInclude(request, from) {
    for (const name of new Set([posix.join(posix.dirname(from), request), posix.join('shaders', request)])) {
      try { return { name, source: read(safeName(name), maxStageBytes) }; }
      catch (error) { if (error.code !== 'ENOENT') throw error; }
    }
    return null;
  }
  function annotation(prepared, name, linkedType) {
    let candidates = prepared.activeUniforms.filter(uniform => uniform.name === name);
    const stages = prepared.uniformUseStages?.get(name);
    if (stages === 1 || stages === 2)
      candidates = candidates.filter(uniform => prepared.uniformDeclarationStages.get(uniform) & stages);
    if (linkedType && candidates.length > 1) {
      // Inactive variants can declare a different type under the same name.
      // Keep ambiguity checks for declarations compatible with the linked type.
      const matching = candidates.filter(uniform =>
        uniform.type.replace(/^float([234])$/, 'vec$1') === linkedType);
      if (matching.length) candidates = matching;
    }
    candidates = candidates.filter(uniform => Object.keys(uniform.metadata).length);
    const data = candidates[0]?.metadata;
    // The editor slider bounds do not participate in a linked uniform binding.
    // Keep all other metadata in the comparison, including aliases and defaults.
    const bindingKey = metadata => {
      const { range } = metadata;
      const editorRange = Array.isArray(range) && range.length === 2 && range.every(Number.isFinite) && range[0] <= range[1];
      return JSON.stringify(Object.keys(metadata).filter(key => key !== 'range' || !editorRange).sort()
        .map(key => [key, metadata[key]]));
    };
    const binding = data && bindingKey(data);
    check(candidates.every(uniform => bindingKey(uniform.metadata) === binding), 'conflicting uniform annotations: ' + name);
    return data || {};
  }
  function preparePass(stage, override, explicit, image, addedTextures, warn, captureSource, ownCapture,
    structural, mirrorsEditorValue, ownPrevious, baseMaterial = false, historyOwner, puppetLocal = false) {
    record(override, ['id', 'name', 'constantshadervalues', 'combos', 'textures', 'usertextures',
      ...(baseMaterial ? ['usershadervalues'] : [])], 'pass override');
    // The legacy Blur has a translucent final layer output. Its shader
    // already combines the blur and original input; the quad composites it.
    const item = material(stage.material, baseMaterial, stage.legacyBlur && stage.target === -1 &&
      stage.material === 'materials/effects/blur_combine.json');
    const { pass, vertex, fragment } = item;
    for (const entries of [pass.usertextures, override.usertextures])
      check(entries === undefined || (Array.isArray(entries) && entries.length <= sourceTextureSlotCount), 'unsupported pass user textures');
    const userTexture = slot => override.usertextures?.[slot] ?? pass.usertextures?.[slot];
    let overrideTextures = override.textures;
    // Stock previews can save the instance name of the already bound history target.
    if (stage.stockHistory && Array.isArray(overrideTextures) && userTexture(1) == null) {
      const name = overrideTextures[1];
      const fullscreenHistory = image === 'models/util/fullscreenlayer.json' &&
        name === stockMotionHistory + '_fullscreen_15';
      const ownerPrefix = stockMotionHistory + '_' + historyOwner + '_';
      const ownUniqueHistory = stage.stockHistory.unique && Number.isSafeInteger(historyOwner) &&
        typeof name === 'string' && name.startsWith(ownerPrefix) && /^[0-9]+$/.test(name.slice(ownerPrefix.length));
      if (fullscreenHistory || ownUniqueHistory)
        overrideTextures = overrideTextures.map((texture, slot) => slot === 1 ? null : texture);
    }
    // The final pass can redundantly name the layer's own copy in the
    // override. Its explicit previous binding already reads the entry copy.
    const ownCopySlots = [];
    if (ownCapture !== undefined && stage.target === -1 && Array.isArray(overrideTextures))
      overrideTextures = overrideTextures.map((texture, slot) => {
        if (texture !== ownCapture || stage.inputs.get(slot) !== -1 || userTexture(slot) != null) return texture;
        ownCopySlots.push(slot);
        return null;
      });
    // A local one-pass effect can serialize its own slot-zero input by name.
    const usesOwnPrevious = !explicit && ownPrevious !== undefined && Array.isArray(overrideTextures) &&
      overrideTextures[0] === ownPrevious && userTexture(0) == null;
    if (usesOwnPrevious) overrideTextures = [null, ...overrideTextures.slice(1)];
    const declared = slots(pass.textures, 'material'), overrides = slots(overrideTextures, 'override');
    check(!usesOwnPrevious || !declared[0], 'own previous input conflicts with the slot-zero material texture');
    const selected = Array.from({ length: sourceTextureSlotCount }, (_, slot) => overrides[slot] ?? declared[slot]);
    const mediaFallbacks = new Map();
    for (const [slot, fallback] of selected.entries()) {
      const entry = userTexture(slot);
      if (entry == null) continue;
      record(entry, ['name', 'type'], 'pass user texture');
      check(entry.type === 'system' && mediaTextureNames.has(entry.name), 'unsupported pass user texture provider');
      check(slot > 0 && fallback && (!fallback.external || captureName.test(fallback.name)),
        'pass user texture requires an explicitly saved raster or image-layer capture fallback in slots 1 to 7');
      mediaFallbacks.set(slot, entry.name);
    }
    for (const slot of stage.inputs.keys())
      check(!selected[slot], 'bound slot ' + slot + ' also specifies a ' + (selected[slot]?.external ? 'render target' : 'static texture'));
    if (puppetLocal)
      check(!declared.some(entry => entry?.external) && !overrides.some(entry => entry?.external) && !mediaFallbacks.size,
        'puppet source shader requires local raster textures');
    const present = selected.map((entry, slot) => Boolean(entry) || stage.inputs.has(slot));
    const combos = combine(pass.combos, stage.legacyBlur ? override.combos ?? undefined : override.combos,
      properties, 'Combo', warn);
    const audioShake = stage.material === 'materials/effects/shake.json' && pass.shader === 'effects/shake' &&
      [1, 2, 3].includes(combos.AUDIOPROCESSING);
    if (baseMaterial && readTextureFormat) baseTextureFormats(item, selected, declared[0], combos);
    const conditions = Object.entries(structural);
    if (conditions.length) {
      const defaults = materialMetadata(stage.material);
      for (const [name, value] of conditions) {
        check(!Object.hasOwn(combos, name) || combos[name] === value, 'conflicting structural shader combo: ' + name);
        check(!defaults.uniforms.some(uniform => /^g_Texture[1-7]$/.test(uniform.name) && uniform.metadata.combo === name),
          'structural shader combo cannot depend on inferred texture presence: ' + name);
        // The default is already applied by the compiler. Only change the
        // profile of shaders which declare this combo.
        if (Object.hasOwn(defaults.combos, name) && defaults.combos[name] !== value) combos[name] = value;
      }
    }
    const key = JSON.stringify([stage.material, combos, present]);
    if (!variants.has(key)) {
      // Keep repeated saved variants inexpensive without retaining every
      // intermediate compiler result for the lifetime of the import.
      if (variants.size === variantCacheSize) variants.delete(variants.keys().next().value);
      try {
        const compiled = prepareShaderPair({ vertex, fragment, readInclude, combos, scratchRoot: scratch,
          maxFileBytes: maxStageBytes, maxStageBytes, reflect: true,
          missingTextureSlots: present.flatMap((exists, slot) => slot && !exists ? [slot] : []),
          inferCombos: metadata => Object.fromEntries(metadata.uniforms
            .filter(entry => /^g_Texture[1-7]$/.test(entry.name) && typeof entry.metadata.combo === 'string')
            .map(entry => [entry.metadata.combo, Number(present[Number(entry.name.at(-1))])])),
        });
        compiled.active = reflected(compiled.reflection);
        variants.set(key, compiled);
      } catch (error) { variants.set(key, error); }
    }
    const prepared = variants.get(key);
    if (prepared instanceof Error) throw prepared;
    if (baseMaterial) {
      check(usesOrdinaryQuadGeometry(prepared),
        'base material shader requires ordinary planar quad geometry and local fragment coordinates');
      check(selected[0] && !selected.some(entry => entry?.external),
        'base material shader requires local raster textures');
    }
    if (puppetLocal)
      check(usesOrdinaryQuadGeometry(prepared), 'puppet source shader requires ordinary quad geometry and local fragment coordinates');
    for (const slot of mediaFallbacks.keys())
      check(prepared.active.some(({ name, type, size }) => name === 'g_Texture' + slot && type === 'sampler2D' && size === 1),
        'pass user texture fallback requires an active shader sampler');
    const loadLocalTexture = (entry, meta, slot) => {
      const hint = meta.mode ?? meta.material ?? (explicit ? meta.label : '');
      const dataTexture = /mask|normal|noise|map|data/i.test(String(hint ?? ''));
      const role = baseMaterial ? 'baseShader' : dataTexture ? 'staticMask' : 'blendTexture';
      const allowAnimation = !puppetLocal && !mediaFallbacks.has(slot);
      const texture = loadTexture(entry, role, image, addedTextures, allowAnimation, allowAnimation && !dataTexture);
      if (puppetLocal)
        check(!texture.animated && !texture.video && texture.frames.length === 1,
          'puppet source shader requires static raster textures');
      return texture;
    };
    let slotZeroEntry, slotZeroTexture;
    if (!usesOwnPrevious && !stage.inputs.has(0) &&
        prepared.active.some(({ name }) => name === 'g_Texture0' || name === 'g_Texture0Resolution')) {
      const meta = annotation(prepared, 'g_Texture0');
      const missing = new Set();
      const choices = [() => overrides[0], () => declared[0], () => readSlot(meta.default, 'g_Texture0')];
      for (const choose of choices) {
        const entry = choose();
        if (!entry || missing.has(entry.name)) continue;
        if (!entry.external) {
          try {
            slotZeroTexture = loadLocalTexture(entry, meta, 0);
          } catch (error) {
            if (error.code !== 'ENOENT') throw error;
            missing.add(entry.name);
            continue;
          }
        }
        slotZeroEntry = entry;
        break;
      }
      for (const name of missing)
        warn('Slot zero texture ' + JSON.stringify(name) + ' is unavailable. Using ' +
          (slotZeroEntry ? JSON.stringify(slotZeroEntry.name) : 'the previous pass') + '.');
    }
    const graphPass = explicit || Boolean(slotZeroEntry) || selected.slice(1).some(entry => entry?.external) || prepared.active.some(({ name }) => {
      const slot = /^g_Texture([1-7])(?:Resolution)?$/.exec(name)?.[1];
      return slot !== undefined && !selected[slot] && externalTarget(annotation(prepared, 'g_Texture' + slot).default);
    });
    if (puppetLocal)
      check(!graphPass && !usesOwnPrevious, 'puppet source shader requires implicit layer input in slot zero and local raster textures');
    check(!usesOwnPrevious || !graphPass, 'own previous input requires a local-only shader pass');
    const instanceConstants = record(override.constantshadervalues ?? {}, null, 'override constants');
    const authored = {
      ...record(pass.constantshadervalues ?? {}, null, 'material constants'),
      ...instanceConstants,
    };
    const legacy = baseMaterial ? legacyMaterialValues(pass, override, prepared.uniforms) : new Map();
    const activeLegacy = new Set();
    const known = new Set(prepared.uniforms.flatMap(uniform => [uniform.name, uniform.metadata.material]));
    const uniforms = [], bindings = [], materialProperties = new Map();
    const textures = [];
    const mediaArtworkFor = (slot, fallback) => {
      const provider = mediaFallbacks.get(slot);
      if (provider === undefined) return {};
      warn('Texture slot ' + slot + ' uses its saved ' + fallback + ' when ' + provider + ' artwork is unavailable.');
      return { mediaArtwork: mediaTextureNames.get(provider) };
    };
    // Live targets return a graph input. An immutable producer instead fills
    // the regular texture slot and uses the producer's storage UV.
    const bindExternal = (name, slot) => {
      if (name === fullFrameName) return -3;
      const id = Number(captureName.exec(name)[1]);
      check(Number.isSafeInteger(id), 'invalid image-layer capture ID');
      const capture = captureSource?.(id);
      if (object(capture)) {
        check(!capture.nearest, 'image-layer capture ' + id + ' requires unsupported nearest filtering');
        textures.push({ slot, asset: capture.frames[0].asset, repeat: false, uvScale: capture.storageRatio,
          ...mediaArtworkFor(slot, 'image-layer capture') });
        return undefined;
      }
      check(!mediaFallbacks.has(slot), 'pass user texture requires a static raster capture fallback');
      check(Number.isInteger(capture) && capture >= 0 && capture < maxCaptures, 'unavailable image-layer capture ' + id);
      return firstCapture - capture;
    };
    const inputs = new Map();
    for (const [slot, source] of stage.inputs) {
      const input = typeof source === 'number' ? source : bindExternal(source, slot);
      if (input !== undefined) inputs.set(slot, input);
    }
    let readsPrevious = false;
    let usesEffectProjection = false;
    let usesSceneInputs = false;
    let usesInverseEffectProjection = false;
    let usesAudioSpectrum = false;
    let usesInverseMvp = false;
    const samplerSlots = new Set();
    const shaderText = prepared.vertex + '\n' + prepared.fragment;
    for (const { name, type, size } of prepared.active) {
      const audio = audioUniform.exec(name);
      if (audio) {
        const bands = Number(audio[1]);
        const declaration = new RegExp('\\buniform\\s+float\\s+' + name + '\\s*\\[\\s*' + bands + '\\s*\\]\\s*;');
        check(type === 'float' && size >= 1 && size <= bands && declaration.test(shaderText),
          'invalid audio spectrum uniform ' + name);
        const materialName = annotation(prepared, name).material;
        check(!Object.hasOwn(authored, name) && !(typeof materialName === 'string' && Object.hasOwn(authored, materialName)),
          'engine uniform cannot be overridden: ' + name);
        usesAudioSpectrum = true;
        continue;
      }
      check(size === 1 && /^[A-Za-z_][A-Za-z_0-9]{0,63}$/.test(name) && !name.startsWith('gl_') &&
        !new RegExp('\\buniform[^;{}]*\\b' + name + '\\s*\\[').test(shaderText),
      'unsupported uniform or array ' + name);
      if (name === 'g_ModelViewProjectionMatrix' || name === effectProjectionName || name === 'g_Time') {
        check(type === (name === 'g_Time' ? 'float' : 'mat4'), 'invalid engine uniform type ' + name);
        if (name === effectProjectionName) usesEffectProjection = true;
        continue;
      }
      if (name === inverseMvpName) {
        check(type === 'mat4', 'invalid engine uniform type ' + name);
        const materialName = annotation(prepared, name).material;
        check(!Object.hasOwn(authored, name) && !(typeof materialName === 'string' && Object.hasOwn(authored, materialName)),
          'engine uniform cannot be overridden: ' + name);
        usesInverseMvp = true;
        continue;
      }
      if (Object.hasOwn(sceneInputTypes, name)) {
        check(type === sceneInputTypes[name], 'invalid engine uniform type ' + name);
        const materialName = annotation(prepared, name).material;
        check(!Object.hasOwn(authored, name) && !(typeof materialName === 'string' && Object.hasOwn(authored, materialName)),
          'engine uniform cannot be overridden: ' + name);
        usesSceneInputs = true;
        usesInverseEffectProjection ||= name === inverseEffectProjectionName;
        continue;
      }
      const texture = /^g_Texture([0-7])(Resolution)?$/.exec(name);
      if (texture) {
        check(type === (texture[2] ? 'vec4' : 'sampler2D'), 'invalid texture uniform type ' + name);
        const slot = Number(texture[1]);
        if (!texture[2]) samplerSlots.add(slot);
        const meta = annotation(prepared, 'g_Texture' + slot);
        if (inputs.has(slot) || textures.some(binding => binding.slot === slot)) continue;
        if (slot === 0 && !slotZeroEntry) {
          if (!texture[2]) readsPrevious = true;
          if (graphPass) {
            check(stage.implicitSource === -1 || stage.implicitSource !== stage.target,
              'implicit slot zero reads its own destination');
            inputs.set(slot, stage.implicitSource);
          }
        } else {
          const entry = slot === 0 ? slotZeroEntry : selected[slot] ?? readSlot(meta.default, name);
          check(entry, 'missing texture for slot ' + slot);
          if (entry.external) {
            const input = bindExternal(entry.name, slot);
            if (input !== undefined) inputs.set(slot, input);
            continue;
          }
          const asset = slot === 0 ? slotZeroTexture : loadLocalTexture(entry, meta, slot);
          check(!graphPass || !asset.nearest, 'graph texture slot ' + slot + ' requires unsupported nearest filtering');
          if (mediaFallbacks.has(slot))
            check(asset.frames.length === 1, 'pass user texture requires a static raster fallback');
          // Repeating padded storage would tile the padding along with the
          // image. Inherit TEX repeat for a direct selection with no padding.
          const unpadded = asset.storageRatio?.[0] === 1 && asset.storageRatio?.[1] === 1;
          const repeat = entry.repeat ?? ((graphPass || !selected[slot] || unpadded) && asset.repeat === true);
          if (baseMaterial && slot === 0 && (asset.animated || asset.video)) {
            // Use the layer's prepared frame for both the base shader and CPU fallback.
            inputs.set(0, repeat ? repeatingEntry : stage.implicitSource);
            continue;
          }
          textures.push({ slot, asset: asset.frames[0].asset, repeat, uvScale: asset.storageRatio,
            ...(asset.animated ? { frames: asset.frames } : {}),
            ...mediaArtworkFor(slot, 'raster') });
        }
        continue;
      }
      check(!name.startsWith('g_Texture') && ['float', 'int', 'bool', 'vec2', 'vec3', 'vec4'].includes(type), 'unsupported uniform ' + name);
      known.add(name);
      const meta = annotation(prepared, name, type);
      const keys = [name, meta.material].filter((key, i, array) => typeof key === 'string' && array.indexOf(key) === i);
      const instanceMatches = baseMaterial ? keys.filter(key => Object.hasOwn(instanceConstants, key)) : [];
      const matches = instanceMatches.length ? instanceMatches : keys.filter(key => Object.hasOwn(authored, key));
      check(matches.length <= 1, 'ambiguous values for uniform ' + name);
      const label = 'Uniform ' + (matches[0] ?? name);
      const normalize = value => {
        check(value !== undefined, label + ' requires an authored value or shader default');
        return uniformValue(value, type, label);
      };
      const key = matches[0], setting = authored[key];
      const frequency = audioShake && (name === 'g_AudioFrequencyMin' || name === 'g_AudioFrequencyMax');
      if (frequency && object(setting))
        check(setting.script == null && setting.animation == null, 'Shake audio frequency bins cannot change during playback');
      const sceneTexelScale = name === 'g_TexelSize' ? 1 : name === 'g_TexelSizeHalf' ? .5 : 0;
      const defaultValue = type === 'vec2' && sceneTexelScale && meta.default === undefined
        ? sceneExtent?.map(axis => sceneTexelScale / axis) : meta.default;
      const property = legacy.get(meta.material);
      if (property) {
        check(propertyTypes[type]?.includes(property.type) && !activeLegacy.has(meta.material),
          'incompatible or ambiguous active legacy shader target ' + meta.material);
        activeLegacy.add(meta.material);
      }
      const value = property && !instanceMatches.length ? normalize(property.value) :
        matches.length ? saved(setting, type, normalize, properties, label, warn, baseMaterial ? undefined : initial => {
        bindings.push({ key, property: 'shaderUniform', uniform: uniforms.length, valueType: type, initial, setting });
      }) : normalize(defaultValue);
      if (!frequency && shaderMaterialName(meta.material)) {
        if (!materialProperties.has(meta.material)) {
          materialProperties.set(meta.material, { name: meta.material, uniform: uniforms.length, valueType: type,
            initial: value, ...(meta.linked === true && /^vec[234]$/.test(type) ? { linked: true } : {}) });
        } else if (materialProperties.get(meta.material)) {
          warn('Ignored ambiguous source shader material property ' + JSON.stringify(meta.material));
          materialProperties.set(meta.material, null);
        }
      }
      uniforms.push({ name, type, value });
    }
    if (audioShake) {
      // The stock vertex shader loops over this inclusive range in a 16-band array.
      const min = uniforms.find(({ name }) => name === 'g_AudioFrequencyMin')?.value[0];
      const max = uniforms.find(({ name }) => name === 'g_AudioFrequencyMax')?.value[0];
      if (min !== undefined || max !== undefined)
        check(Number.isInteger(min) && Number.isInteger(max) && min >= 0 && min <= max && max <= 15,
          'Shake audio frequency bins must be ordered integers in 0–15');
    }
    if (!graphPass) check(readsPrevious, 'shader does not sample the previous layer-local pass in slot zero');
    check(uniforms.length <= maxUniforms, 'shader has too many active parameter uniforms');
    for (const [name, value] of Object.entries(authored)) {
      if (known.has(name)) continue;
      if (baseMaterial && literalShaderOverride(value)) {
        warn('Ignored literal without a shader uniform ' + JSON.stringify(name));
        continue;
      }
      const instanceOnly = !Object.hasOwn(pass.constantshadervalues ?? {}, name);
      if (instanceOnly && mirrorsEditorValue(name, value)) continue;
      check(partial && instanceOnly, 'unrecognized shader constant ' + name);
      if (literalShaderOverride(value)) {
        warn('Ignored unbound literal shader override ' + JSON.stringify(name));
      } else {
        check(savedShaderOverride(value), 'unrecognized shader constant ' + name);
        warn('Ignored unbound saved shader override ' + JSON.stringify(name));
      }
    }
    const layerInputA = usesOwnPrevious && ownPrevious.endsWith('_a');
    if (usesOwnPrevious) warn('Own layer target ' + ownPrevious + (layerInputA ?
      ' uses the fullscreen layer A buffer under verified pass ordering.' :
      ' is treated as the previous local effect output.') + ' Native routing is unverified.');
    const program = { vertex: prepared.vertex, fragment: prepared.fragment,
      uniforms, textures: textures.sort((a, b) => a.slot - b.slot) };
    const dynamic = [...inputs].sort(([left], [right]) => left - right);
    if (graphPass) program.inputs = dynamic.map(([slot]) => slot);
    if (usesSceneInputs) program.sceneInputs = true;
    if (usesAudioSpectrum) program.audioSpectrum = true;
    if (usesInverseMvp) program.inverseMvp = true;
    if (layerInputA) program.layerInputA = true;
    if (!graphPass && !baseMaterial && !layerInputA && usesLocalPixelGeometry(prepared.vertex, stage.legacyFoliage))
      program.localPixelGeometry = true;
    if (stage.legacyFoliage)
      check(program.localPixelGeometry && !textures.length && !inputs.size && !usesOwnPrevious,
        'Legacy Foliage Sway requires pixel geometry and the previous local pass in slot zero');
    const samplesInput = (slot, source) => samplerSlots.has(slot) && inputs.get(slot) === source;
    if (usesEffectProjection) {
      check([...samplerSlots].some(slot => samplesInput(slot, -3)),
        'effect projection requires an active _rt_FullFrameBuffer sampler in the same pass');
      program.effectProjection = true;
    }
    if (puppetLocal) {
      check(!usesSceneInputs && !usesAudioSpectrum && !usesEffectProjection && !usesInverseEffectProjection &&
        !usesInverseMvp && !program.localPixelGeometry &&
        !inputs.size && !ownCopySlots.length, 'puppet source shader requires layer-local inputs and geometry');
      program.puppetLocal = true;
    }
    return { program, bindings, ownCopySlots, usesInverseEffectProjection,
      ...(baseMaterial ? { primaryTexture: slotZeroTexture } : {}),
      materialProperties: [...materialProperties.values()].filter(Boolean),
      inputs: dynamic.map(([slot, source]) => ({ slot, source })),
      samplesInput,
      evidence: { sources: prepared.sources, combos: prepared.combos,
      vertexSha256: prepared.vertexSha256, fragmentSha256: prepared.fragmentSha256 } };
  }
  function prepareBaseMaterial(file, override, image, addedTextures, warn) {
    const stage = { material: file, inputs: new Map(), target: -1, implicitSource: -1 };
    const rejectCapture = () => { throw Error('base material shader cannot read a capture'); };
    const pass = preparePass(stage, override, true, image, addedTextures, warn, rejectCapture, undefined,
      {}, () => false, undefined, true);
    const primary = pass.primaryTexture;
    const boundPrimary = primary?.animated || primary?.video
      ? pass.inputs.length === 1 && pass.inputs[0].slot === 0 && [stage.implicitSource, repeatingEntry].includes(pass.inputs[0].source)
      : pass.program.textures.some(texture => texture.slot === 0) && !pass.inputs.length;
    check(boundPrimary, 'base material shader requires an active local slot zero');
    check(!pass.program.effectProjection && !pass.program.inverseMvp && !pass.usesInverseEffectProjection,
      'base material shader cannot use projected coordinates');
    return { targets: [], passes: [{ ...pass, target: stage.target, material: file, sourcePass: 0 }],
      primaryTexture: pass.primaryTexture };
  }

  function prepare(effect, image, addedTextures, warn, captureSource, requiresProjection, allowLocalCopy = false,
    ownCapture, ownPrevious, composeEntryCopy = false, historyOwner, puppetLocal = false) {
    record(effect, ['file', 'id', 'name', 'username', 'visible', 'passes'], 'effect instance');
    check(effect.username === undefined || effect.username === '', 'unsupported custom effect name');
    const visible = saved(effect.visible, 'visibility', value => {
      check(value === undefined || typeof value === 'boolean', 'visibility must be boolean');
      return value;
    }, properties, 'Visibility', warn);
    if (visible === false) return null;
    let overrides = effect.passes ?? [];
    // These preview passes serialized an empty combo override as null.
    if (Array.isArray(overrides) && overrides.some(pass => object(pass) && pass.combos === null) &&
        matchesReflectionPreview(effect.file))
      overrides = overrides.map(pass => object(pass) && pass.combos === null ? { ...pass, combos: undefined } : pass);
    const legacyFoliage = matchesLegacyFoliage(effect.file);
    const { explicit, targets, stages, composeBackground, localCompose, editorKeys, combos } = graph(effect.file, overrides, warn);
    if (puppetLocal)
      check(!requiresProjection && !explicit && !composeBackground && !localCompose &&
        stages.length === 1 && !stages[0].inputs.size && !stages[0].stockHistory,
      'puppet source shader requires one layer-local pass');
    if (legacyFoliage) {
      check(!explicit && !composeBackground && !requiresProjection && stages.length === 1 &&
        stages[0].material === legacyFoliageMaterial && overrides.every(override =>
          object(override) && Object.keys(override).every(key => ['id', 'name', 'constantshadervalues'].includes(key))),
      'Legacy Foliage Sway requires one local pass with constant overrides');
    }
    check(!composeBackground || requiresProjection, 'source shader background composition requires copybackground on an ordinary quad');
    if (localCompose) {
      // The archived fragment samples only slot zero. ENABLEMASK is saved
      // editor metadata for this verified source tuple.
      check(!requiresProjection && overrides.length <= 2 && overrides.every((override, index) => {
        const variants = override?.combos ?? {};
        return object(variants) && Object.entries(variants).every(([name, value]) =>
          name === 'KERNEL' && [0, 1, 2].includes(value) || name === 'VERTICAL' && value === index ||
          name === 'ENABLEMASK' && index === 1 && [0, 1].includes(value));
      }), 'local compose requires the authored horizontal and vertical blur order');
    }
    const isMirrored = (stage, name, value) => editorKeys.has(name) && ['number', 'string', 'boolean'].includes(typeof value) &&
      stages.some(sibling => sibling.material && sibling.sourcePass !== stage.sourcePass &&
        Object.hasOwn(overrides[sibling.sourcePass]?.constantshadervalues ?? {}, name) &&
        overrides[sibling.sourcePass].constantshadervalues[name] === value &&
        materialMetadata(sibling.material).uniforms.some(uniform =>
          uniform.name === name || uniform.metadata.material === name));
    const passes = stages.map(stage => {
      if (stage.copy !== undefined || stage.swap !== undefined) return stage;
      const { sourcePass } = stage;
      const label = 'pass ' + (sourcePass + 1);
      try {
        const override = sourcePass < overrides.length ? overrides[sourcePass] : {};
        const prepared = preparePass(legacyFoliage ? { ...stage, legacyFoliage } : stage, override, explicit,
          image, addedTextures, explicit ? message => warn(label + ' ' + message) : warn, captureSource, ownCapture,
          combos, (name, value) => isMirrored(stage, name, value), ownPrevious, false, historyOwner, puppetLocal);
        return { ...prepared, target: stage.target, material: stage.material, sourcePass };
      } catch (error) {
        if (!explicit) throw error;
        throw Error(label + ': ' + error.message);
      }
    });
    if (composeBackground)
      check(passes[0].program.effectProjection && passes[0].samplesInput(0, -1) &&
        passes[0].samplesInput(1, -3) && passes[1].samplesInput(0, 0),
      'source shader background composition requires explicit projected scene and layer input routing');
    if (localCompose)
      check(passes.every(pass => pass.program.inputs.length === 1 && pass.program.textures.length === 0 &&
        !pass.program.effectProjection && !pass.usesInverseEffectProjection) &&
        passes[0].samplesInput(0, -1) && passes[1].samplesInput(0, 0),
      'local compose requires the layer input followed by the first pass output');
    const samplesLocal = passes.some(pass => pass.program && (!pass.program.inputs ||
      pass.inputs.some(({ slot }) => pass.samplesInput(slot, -1))));
    const readsScene = passes.some(pass => pass.inputs?.some(({ source }) => source === -3));
    const localCopy = requiresProjection && allowLocalCopy && samplesLocal && !readsScene;
    check(!passes.some(pass => pass.ownCopySlots?.some(slot =>
      (!localCopy && !composeEntryCopy) || !pass.samplesInput(slot, -1))),
      'own layer copy requires an active previous sampler on a copybackground layer');
    if (requiresProjection && !localCopy)
      check(passes.some(pass => pass.program?.effectProjection),
        'copybackground requires an explicit effect projection and _rt_FullFrameBuffer sampler');
    return explicit || passes[0].program.inputs ? { targets, passes, localCopy } : { ...passes[0], localCopy };
  }
  function scalarWaterwavesMaterial(file) {
    if (file !== 'effects/waterwaves/effect.json') return false;
    if (scalarWaterwaves === undefined) {
      scalarWaterwaves = null;
      try {
        const { explicit, composeBackground, stages } = graph(file);
        if (explicit || composeBackground || stages.length !== 1 ||
            stages[0].material !== 'materials/effects/waterwaves.json') return false;
        const { pass, fragment } = material(stages[0].material);
        if (pass.shader !== 'effects/waterwaves') return false;
        const perspective = shaderMetadata([{ logicalName: fragment.name, source: fragment.source.toString('utf8') }])
          .uniforms.filter(uniform => uniform.name === 'g_Perspective');
        if (perspective.length === 1 && perspective[0].type === 'float' && perspective[0].array === undefined &&
            ['perspective', 'ui_editor_properties_perspective'].includes(perspective[0].metadata.material))
          scalarWaterwaves = perspective[0].metadata.material;
      } catch {
        // The named effect also works when authored shader files are unavailable.
      }
    }
    return scalarWaterwaves;
  }
  return { prepare, prepareBaseMaterial, scalarWaterwavesMaterial, matchesLegacyFoliage, matchesReflectionPreview,
    isImplicitSinglePass };
}

module.exports = { createSourceShaderImporter, requiresSchema68, legacyMaxPrograms, schema91MaxPrograms, maxPrograms,
  legacyMaxGraphs, maxGraphs, legacyMaxCaptures, maxCaptures };
