'use strict';
const canvas = document.getElementById('surface');
const gl = canvas.getContext('webgl2', { alpha: false, depth: false, antialias: false });
function check(ok, message) {
  if (!ok) throw new Error(message);
}
function noError(action) {
  const error = gl.getError();
  check(error === gl.NO_ERROR, `${action} produced ${error}`);
}
check(gl, 'missing WebGL2 context');
const extensions = gl.getSupportedExtensions();
check(extensions.includes('EXT_color_buffer_float'), 'missing float color buffer advertisement');
check(extensions.includes('EXT_color_buffer_half_float'), 'missing half-float color buffer advertisement');
noError('extension negotiation');

const uploadImage = new Image(7, 9);
const objectImage = new Image();
let fetchedBitmap, fetchedBitmapError;
fetch('upload.png').then(response => {
  check(response.ok && response.headers.get('content-type') === 'image/png', 'bundled PNG response');
  return response.blob();
}).then(async blob => {
  const objectURL = URL.createObjectURL(blob);
  objectImage.src = new URL('#texture', objectURL);
  const loaded = objectImage.decode();
  const read = fetch(objectURL).then(response => response.blob()).then(copy => {
    check(copy.type === blob.type && copy.size === blob.size, 'in-flight Blob URL fetch survived revocation');
  });
  URL.revokeObjectURL(objectURL);
  const [bitmap] = await Promise.all([createImageBitmap(blob), loaded, read]);
  return bitmap;
}).then(bitmap => { fetchedBitmap = bitmap; },
  error => { fetchedBitmapError = error; });
let fetchedDds, fetchedDdsError;
const ddsURL = new URL('./blue-block.dds', document.baseURI);
ddsURL.searchParams.set('cache', 'full precision');
fetch(ddsURL).then(response => {
  check(response.ok && response.headers.get('content-type') === 'application/octet-stream', 'bundled DDS response');
  return response.arrayBuffer();
}).then(bytes => { fetchedDds = bytes; }, error => { fetchedDdsError = error; });
uploadImage.src = 'upload.png';

const bitmapSource = new ImageData(new Uint8ClampedArray([
  1, 2, 3, 255, 200, 100, 50, 128,
  4, 5, 6, 255, 12, 34, 56, 255,
]), 2, 2);
let uploadBitmaps;
let bitmapError;
Promise.all(['none', 'premultiply'].map(premultiplyAlpha =>
  createImageBitmap(bitmapSource, 1, 0, 1, 2, {
    imageOrientation: 'flipY', premultiplyAlpha, resizeWidth: 2, resizeHeight: 2, resizeQuality: 'pixelated',
  })
)).then(bitmaps => { uploadBitmaps = bitmaps; }, error => { bitmapError = error; });

function compile(type, source) {
  const shader = gl.createShader(type);
  gl.shaderSource(shader, source);
  gl.compileShader(shader);
  check(gl.getShaderParameter(shader, gl.COMPILE_STATUS), gl.getShaderInfoLog(shader));
  return shader;
}
const vertices = compile(gl.VERTEX_SHADER, `#version 300 es
precision highp float;
void main() {
  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}`);
function link(fragmentSource, vertexShader = vertices) {
  const shader = compile(gl.FRAGMENT_SHADER, fragmentSource);
  const linked = gl.createProgram();
  gl.attachShader(linked, vertexShader);
  gl.attachShader(linked, shader);
  gl.linkProgram(linked);
  check(gl.getProgramParameter(linked, gl.LINK_STATUS), gl.getProgramInfoLog(linked));
  return linked;
}
function program(fragment) {
  const linked = link(`#version 300 es
precision highp float;
uniform sampler2D sourceTexture;
out vec4 rgba;
void main() {
  ${fragment}
}`);
  gl.useProgram(linked);
  gl.uniform1i(gl.getUniformLocation(linked, 'sourceTexture'), 0);
  return linked;
}
const toHalf = program(`
  vec4 sampleValue = texelFetch(sourceTexture, ivec2(gl_FragCoord.xy), 0);
  vec2 edgeValues = unpackHalf2x16(0x80000001u);
  bool packingWorks = packHalf2x16(vec2(1.0, -2.0)) == 0xc0003c00u &&
      packHalf2x16(vec2(1.00048828125, 65520.0)) == 0x7c003c00u &&
      edgeValues.x == 1.0 / 16777216.0 && floatBitsToUint(edgeValues.y) == 0x80000000u;
  rgba = packingWorks ? vec4(sampleValue.rgb * 2.0, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);
`);
const toCanvas = program(`
  ivec2 coord = ivec2(gl_FragCoord.xy / vec2(160.0, 90.0));
  vec4 sampleValue = texelFetch(sourceTexture, coord, 0);
  rgba = vec4(sampleValue.rgb * 0.5, 1.0);
`);
const feedback = program(`
  vec4 sampleValue = texelFetch(sourceTexture, ivec2(gl_FragCoord.xy), 0);
  rgba = vec4(vec3(1.0) - sampleValue.rgb, 1.0);
`);
gl.bindVertexArray(gl.createVertexArray());
gl.disable(gl.DITHER);
gl.activeTexture(gl.TEXTURE0);

function texture(internalFormat, type, data, format = gl.RGBA) {
  const handle = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, handle);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  gl.texImage2D(gl.TEXTURE_2D, 0, internalFormat, 2, 2, 0, format, type, data);
  noError('texture allocation');
  return handle;
}

{
  const samplerTexture = texture(gl.RGBA8, gl.UNSIGNED_BYTE, new Uint8Array([
    255, 0, 0, 255, 0, 255, 0, 255, 255, 0, 0, 255, 0, 255, 0, 255
  ]));
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
  const target = texture(gl.RGBA8, gl.UNSIGNED_BYTE, null);
  const framebuffer = gl.createFramebuffer();
  gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, target, 0);
  gl.bindTexture(gl.TEXTURE_2D, samplerTexture);
  const linked = program('rgba = texture(sourceTexture, vec2(1.25, 0.25));');
  const red = '255,0,0,255', green = '0,255,0,255';
  const color = new Uint8Array(4);
  gl.viewport(0, 0, 2, 2);
  function samplePixel(action) {
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, color);
    noError(action);
  }
  function expectPixel(expected, action = 'sample through the current sampler binding') {
    samplePixel(action);
    check(color.join(',') === expected, `${action}: ${color}`);
  }
  expectPixel(green);
  const sampler = gl.createSampler();
  check(sampler instanceof WebGLSampler && gl.isSampler(sampler), 'valid sampler immediately after creation');
  gl.samplerParameterf(sampler, 0x84fe, 1.5);
  check(gl.getError() === gl.INVALID_ENUM, 'sampler anisotropy requires extension negotiation');
  const anisotropy = gl.getExtension('EXT_texture_filter_anisotropic');
  check(anisotropy && gl.getSupportedExtensions().includes('EXT_texture_filter_anisotropic'),
    'missing sampler anisotropy support on the test driver');
  const anisotropyParam = anisotropy.TEXTURE_MAX_ANISOTROPY_EXT;
  check(gl.getSamplerParameter(sampler, anisotropyParam) === 1, 'default sampler anisotropy');
  gl.samplerParameterf(sampler, anisotropyParam, 1.5);
  check(gl.getSamplerParameter(sampler, anisotropyParam) === 1.5, 'fractional sampler anisotropy');
  gl.samplerParameterf(sampler, anisotropyParam, 0.5);
  check(gl.getError() === gl.INVALID_VALUE &&
    gl.getSamplerParameter(sampler, anisotropyParam) === 1.5, 'invalid anisotropy preserves sampler state');
  gl.samplerParameteri(sampler, anisotropyParam, 1);
  check(gl.getSamplerParameter(sampler, gl.TEXTURE_WRAP_S) === gl.REPEAT, 'new sampler has default repeat');
  gl.samplerParameteri(sampler, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.samplerParameterf(sampler, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.samplerParameterf(sampler, gl.TEXTURE_MIN_LOD, -2.5);
  gl.samplerParameteri(sampler, gl.TEXTURE_MAX_LOD, 4);
  check(gl.getSamplerParameter(sampler, gl.TEXTURE_MIN_LOD) === -2.5 &&
    gl.getSamplerParameter(sampler, gl.TEXTURE_MAX_LOD) === 4, 'sampler LOD query types');
  gl.samplerParameteri(sampler, gl.TEXTURE_WRAP_S, 0x812d);
  check(gl.getError() === gl.INVALID_ENUM, 'desktop-only clamp-to-border is rejected');
  gl.bindSampler(gl.getParameter(gl.MAX_COMBINED_TEXTURE_IMAGE_UNITS), sampler);
  check(gl.getError() === gl.INVALID_VALUE, 'reject out-of-range sampler unit');
  gl.bindSampler(1, sampler);
  check(gl.getParameter(gl.SAMPLER_BINDING) === null, 'other texture unit stays unbound');
  expectPixel(green);
  gl.bindSampler(0, sampler);
  check(gl.getParameter(gl.SAMPLER_BINDING) === sampler, 'binding returns the original object');
  expectPixel(red);
  gl.deleteSampler(sampler);
  check(!gl.isSampler(sampler) && gl.getParameter(gl.SAMPLER_BINDING) === null, 'deletion clears unit zero');
  gl.activeTexture(gl.TEXTURE1);
  check(gl.getParameter(gl.SAMPLER_BINDING) === null, 'deletion clears every bound unit');
  gl.activeTexture(gl.TEXTURE0);
  gl.bindSampler(0, sampler);
  check(gl.getError() === gl.INVALID_OPERATION, 'deleted object cannot be rebound');
  expectPixel(green);
  gl.deleteSampler(sampler);

  check(gl.isEnabled(gl.CULL_FACE) === false &&
    gl.getParameter(gl.CULL_FACE_MODE) === gl.BACK &&
    gl.getParameter(gl.FRONT_FACE) === gl.CCW, 'default face culling state');
  check(gl.isEnabled(gl.TEXTURE_2D) === false && gl.getError() === gl.INVALID_ENUM,
    'isEnabled rejects a texture target');
  gl.enable(gl.CULL_FACE);
  gl.frontFace(gl.CW);
  check(gl.isEnabled(gl.CULL_FACE) === true && gl.getParameter(gl.FRONT_FACE) === gl.CW,
    'enabled back-face culling with clockwise fronts');
  gl.clear(gl.COLOR_BUFFER_BIT);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, color);
  noError('read offscreen pixel after culling the counterclockwise triangle');
  check(color.join(',') === '0,0,0,0', 'culled triangle leaves the clear color untouched');
  gl.cullFace(gl.FRONT);
  check(gl.getParameter(gl.CULL_FACE_MODE) === gl.FRONT, 'front-face culling query');
  expectPixel(green, 'draw the counterclockwise triangle with clockwise fronts and front-face culling');
  gl.cullFace(gl.BACK);
  gl.frontFace(gl.CCW);
  gl.disable(gl.CULL_FACE);
  check(gl.isEnabled(gl.CULL_FACE) === false, 'disabled face culling query');

  const defaultDepthRange = gl.getParameter(gl.DEPTH_RANGE);
  check(defaultDepthRange instanceof Float32Array && defaultDepthRange.join(',') === '0,1',
    'default depth range');
  gl.depthRange(0.25, 0.75);
  check(gl.getParameter(gl.DEPTH_RANGE).join(',') === '0.25,0.75', 'updated depth range');
  gl.depthRange(0.75, 0.25);
  check(gl.getError() === gl.INVALID_OPERATION &&
    gl.getParameter(gl.DEPTH_RANGE).join(',') === '0.25,0.75', 'reversed depth range preserves state');
  gl.depthRange(0, 1);
  gl.polygonOffset(1.5, -2);
  check(gl.getParameter(gl.POLYGON_OFFSET_FACTOR) === 1.5 &&
    gl.getParameter(gl.POLYGON_OFFSET_UNITS) === -2, 'polygon offset queries');
  gl.polygonOffset(0, 0);
  noError('restore raster state');

  const rgb565 = texture(gl.RGB565, gl.UNSIGNED_SHORT_5_6_5,
    new Uint16Array([0, 0xf800, 0, 0xf800]), gl.RGB);
  expectPixel(red, 'sample a sized RGB565 upload');
  const rgba4 = texture(gl.RGBA4, gl.UNSIGNED_SHORT_4_4_4_4, null);
  gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA4, 2, 2);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 2, 2, gl.RGBA, gl.UNSIGNED_SHORT_4_4_4_4,
    new Uint16Array([0, 0x0f0f, 0, 0x0f0f]));
  noError('upload to immutable RGBA4 storage');
  expectPixel(green, 'sample an immutable RGBA4 subimage');
  gl.deleteTexture(rgb565);
  gl.deleteTexture(rgba4);

  const packed10 = gl.UNSIGNED_INT_2_10_10_10_REV;
  const rgb10 = texture(gl.RGB10_A2, packed10,
    new Uint32Array([0, 0xc00003ff, 0, 0xc00003ff]));
  expectPixel(red, 'sample normalized RGB10_A2');
  const pixels10 = new ImageData(new Uint8ClampedArray([0, 255, 0, 170]), 1, 1);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, gl.RGBA, packed10, pixels10);
  noError('pack RGBA image data into RGB10_A2');
  expectPixel('0,255,0,170', 'sample image data with two-bit alpha');
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, 1, 1, gl.RGBA, packed10, new Uint16Array(2));
  check(gl.getError() === gl.INVALID_OPERATION, 'packed upload requires Uint32Array');
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(4));
  check(gl.getError() === gl.INVALID_OPERATION, 'RGB10_A2 rejects byte uploads');
  expectPixel('0,255,0,170', 'invalid uploads preserve RGB10_A2');
  gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, true);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, gl.RGBA, packed10, pixels10);
  gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
  expectPixel('0,170,0,170', 'premultiply image data before packing RGB10_A2');

  const rgb10ui = texture(gl.RGB10_A2UI, packed10, null, gl.RGBA_INTEGER);
  gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGB10_A2UI, 2, 2);
  const integerFbo = gl.createFramebuffer();
  gl.bindFramebuffer(gl.FRAMEBUFFER, integerFbo);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, rgb10ui, 0);
  check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_COMPLETE, 'RGB10_A2UI framebuffer');
  const value10 = new Uint32Array(4);
  gl.readPixels(1, 0, 1, 1, gl.RGBA_INTEGER, gl.UNSIGNED_INT, value10);
  noError('read zeroed RGB10_A2UI storage');
  check(value10.every(x => x === 0), 'immutable packed integer texture starts at zero');
  const packedBuffer = gl.createBuffer();
  const word = (3 << 30) | (1001 << 20) | (512 << 10) | 9;
  gl.bindBuffer(gl.PIXEL_UNPACK_BUFFER, packedBuffer);
  gl.bufferData(gl.PIXEL_UNPACK_BUFFER, new Uint32Array([0, word]), gl.STATIC_DRAW);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, 1, 1, gl.RGBA_INTEGER, packed10, 4);
  gl.bindBuffer(gl.PIXEL_UNPACK_BUFFER, null);
  gl.readPixels(1, 0, 1, 1, gl.RGBA_INTEGER, gl.UNSIGNED_INT, value10);
  noError('read packed integer texture after pixel buffer upload');
  check(value10.join(',') === '9,512,1001,3', `unpacked integer components: ${value10}`);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, gl.RGBA_INTEGER, packed10, pixels10);
  check(gl.getError() === gl.INVALID_OPERATION, 'integer texture rejects DOM image sources');
  gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
  const verify10 = link(`#version 300 es
precision highp int;
uniform highp usampler2D sourceIds;
out vec4 rgba;
void main() {
  uvec4 v = texelFetch(sourceIds, ivec2(1, 0), 0);
  rgba = all(equal(v, uvec4(9u, 512u, 1001u, 3u))) ? vec4(0,1,0,1) : vec4(1,0,0,1);
}`);
  gl.useProgram(verify10);
  gl.uniform1i(gl.getUniformLocation(verify10, 'sourceIds'), 0);
  expectPixel(green, 'sample RGB10_A2UI with an unsigned integer sampler');
  gl.useProgram(linked);
  gl.deleteProgram(verify10);
  gl.deleteBuffer(packedBuffer);
  gl.deleteFramebuffer(integerFbo);
  gl.deleteTexture(rgb10);
  gl.deleteTexture(rgb10ui);

  const hdr = program('rgba = vec4(texelFetch(sourceTexture, ivec2(1, 0), 0).rgb * 0.25, 1.0);');
  const sampleHdr = (r, g, b, action) => {
    samplePixel(action);
    check(Math.abs(color[0] - r) <= 1 && Math.abs(color[1] - g) <= 1 &&
      Math.abs(color[2] - b) <= 1 && color[3] === 255, `${action}: ${color}`);
  };
  const sharedHdr = gl.UNSIGNED_INT_5_9_9_9_REV;
  const hdrWord = (17 << 27) | (64 << 18) | (128 << 9) | 256;
  const rgb9 = texture(gl.RGB9_E5, sharedHdr, null, gl.RGB);
  gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGB9_E5, 2, 2);
  sampleHdr(0, 0, 0, 'zero-initialized RGB9_E5');
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, 1, 1, gl.RGB, sharedHdr, new Uint32Array([0, hdrWord]), 1);
  sampleHdr(128, 64, 32, 'sample shared-exponent HDR values including red greater than one');
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, 1, 1, gl.RGB, sharedHdr, new Float32Array(1));
  check(gl.getError() === gl.INVALID_OPERATION, 'packed HDR data requires a Uint32Array');
  const hdrImage = new ImageData(new Uint8ClampedArray([255, 0, 0, 128]), 1, 1);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, gl.RGB, sharedHdr, hdrImage);
  check(gl.getError() === gl.INVALID_OPERATION, 'packed shared exponent is a typed-data-only upload');
  gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, true);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, gl.RGB, gl.HALF_FLOAT, hdrImage);
  gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
  sampleHdr(32, 0, 0, 'premultiplied image upload to RGB9_E5');
  gl.generateMipmap(gl.TEXTURE_2D);
  check(gl.getError() === gl.INVALID_OPERATION, 'nonrenderable RGB9_E5 cannot generate mipmaps');

  const separateHdr = gl.UNSIGNED_INT_10F_11F_11F_REV;
  const colorWord = (448 << 22) | (960 << 11) | 1024;
  const rgb11 = texture(gl.R11F_G11F_B10F, separateHdr, new Uint32Array([0, colorWord, 0, 0]), gl.RGB);
  sampleHdr(128, 64, 32, 'sample packed independent HDR components');
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, gl.RGB, separateHdr, hdrImage);
  sampleHdr(64, 0, 0, 'pack an image into R11F_G11F_B10F');

  const hdrTriplets = [0, 0, 0, 2, 1, 0.5, 0, 0, 0, 0, 0, 0];
  for (const format of [gl.RGB16F, gl.RGB32F]) {
    const rgb = texture(format, gl.FLOAT, new Float32Array(hdrTriplets), gl.RGB);
    sampleHdr(128, 64, 32, 'sample a sized RGB float texture');
    gl.deleteTexture(rgb);
  }
  gl.deleteTexture(rgb9);
  gl.deleteTexture(rgb11);
  gl.useProgram(linked);
  gl.deleteProgram(hdr);

  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
  const snorm = link(`#version 300 es
precision highp float;
uniform sampler2D sourceTexture;
uniform vec4 expected;
out vec4 rgba;
void main() {
  vec4 v = texelFetch(sourceTexture, ivec2(1, 0), 0);
  rgba = all(equal(v, expected)) ? vec4(0,1,0,1) : vec4(1,0,0,1);
}`);
  gl.useProgram(snorm);
  gl.uniform1i(gl.getUniformLocation(snorm, 'sourceTexture'), 0);
  const snormExpected = gl.getUniformLocation(snorm, 'expected');
  for (const [format, external, channels] of [
    [gl.R8_SNORM, gl.RED, 1], [gl.RG8_SNORM, gl.RG, 2],
    [gl.RGB8_SNORM, gl.RGB, 3], [gl.RGBA8_SNORM, gl.RGBA, 4],
  ]) {
    const bytes = new Int8Array(channels * 4);
    bytes.set([-127, 127, -127, -127].slice(0, channels), channels);
    const normalized = texture(format, gl.BYTE, bytes, external);
    gl.uniform4f(snormExpected, ...[[-1, 0, 0, 1], [-1, 1, 0, 1], [-1, 1, -1, 1], [-1, 1, -1, -1]][channels - 1]);
    expectPixel(green, `sample signed normalized texture ${format}`);
    gl.generateMipmap(gl.TEXTURE_2D);
    check(gl.getError() === gl.INVALID_OPERATION, 'SNORM is texture-filterable but not color-renderable');
    gl.deleteTexture(normalized);
  }
  gl.deleteProgram(snorm);

  const integerRgbProgram = (samplerType, vectorType) => link(`#version 300 es
precision highp int;
uniform highp ${samplerType} sourceIds;
uniform ${vectorType} expected;
out vec4 rgba;
void main() {
  ${vectorType} v = texelFetch(sourceIds, ivec2(1, 0), 0);
  rgba = all(equal(v, expected)) ? vec4(0,1,0,1) : vec4(1,0,0,1);
}`);
  const signedRgb = integerRgbProgram('isampler2D', 'ivec4');
  const unsignedRgb = integerRgbProgram('usampler2D', 'uvec4');
  const expectIntegerRgb = (values, unsigned, action) => {
    const target = unsigned ? unsignedRgb : signedRgb;
    gl.useProgram(target);
    gl.uniform1i(gl.getUniformLocation(target, 'sourceIds'), 0);
    gl[unsigned ? 'uniform4ui' : 'uniform4i'](gl.getUniformLocation(target, 'expected'), ...values);
    expectPixel(green, action);
  };
  for (const [format, type, ArrayType, values, unsigned] of [
    [gl.RGB8I, gl.BYTE, Int8Array, [-128, 127, -7], false],
    [gl.RGB8UI, gl.UNSIGNED_BYTE, Uint8Array, [255, 129, 7], true],
    [gl.RGB16I, gl.SHORT, Int16Array, [-32768, 32767, -17], false],
    [gl.RGB16UI, gl.UNSIGNED_SHORT, Uint16Array, [65535, 32769, 17], true],
    [gl.RGB32I, gl.INT, Int32Array, [-2147483648, 2147483647, -33], false],
    [gl.RGB32UI, gl.UNSIGNED_INT, Uint32Array, [4294967295, 2147483649, 33], true],
  ]) {
    const rgb = texture(format, type, null, gl.RGB_INTEGER);
    gl.texStorage2D(gl.TEXTURE_2D, 1, format, 2, 2);
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, 1, 1, gl.RGB_INTEGER, type, new ArrayType(values));
    expectIntegerRgb([...values, 1], unsigned, `exact integer RGB sample ${format}`);
    gl.deleteTexture(rgb);
  }
  const integerImage = new ImageData(new Uint8ClampedArray([129, 3, 38, 255]), 1, 1);
  const rgb8ui = texture(gl.RGB8UI, gl.UNSIGNED_BYTE, null, gl.RGB_INTEGER);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, gl.RGB_INTEGER, gl.UNSIGNED_BYTE, integerImage);
  expectIntegerRgb([129, 3, 38, 1], true, 'RGB8UI image source preserves byte values');
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, rgb8ui, 0);
  check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_INCOMPLETE_ATTACHMENT,
    'three-channel integer textures are sampling-only');
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, target, 0);
  gl.deleteTexture(rgb8ui);
  gl.deleteProgram(signedRgb);
  gl.deleteProgram(unsignedRgb);
  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 4);

  const floatFilter = program('rgba = texture(sourceTexture, vec2(0.5, 0.25));');
  const floatPixels = [1, 0, 0, 1, 0, 1, 0, 1, 1, 0, 0, 1, 0, 1, 0, 1];
  const filteringTexture = texture(gl.RGBA32F, gl.FLOAT, new Float32Array(floatPixels));
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  expectPixel('0,0,0,255', '32-bit float LINEAR texture is incomplete before enabling the extension');
  check(gl.getParameter(gl.TEXTURE_BINDING_2D) === filteringTexture, 'incomplete sampling preserves the texture binding');
  const filteringSampler = gl.createSampler();
  gl.samplerParameteri(filteringSampler, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.samplerParameteri(filteringSampler, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.bindSampler(0, filteringSampler);
  expectPixel(green, 'nearest sampler overrides a linear float texture');
  gl.samplerParameteri(filteringSampler, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  expectPixel('0,0,0,255', '32-bit float LINEAR sampler is incomplete before enabling the extension');
  check(extensions.includes('OES_texture_float_linear'), 'float linear extension advertised');
  const floatLinear = gl.getExtension('oes_TEXTURE_float_linear');
  check(floatLinear && floatLinear === gl.getExtension('OES_texture_float_linear'), 'float linear extension is case-insensitive');
  const expectLinearColor = action => {
    samplePixel(action);
    check(Math.abs(color[0] - 128) <= 1 && Math.abs(color[1] - 128) <= 1 &&
      color[2] === 0 && color[3] === 255, `${action}: ${color}`);
  };
  expectLinearColor('linear sampler interpolates the float texture');
  gl.bindSampler(0, null);
  expectLinearColor('float texture filter works without a sampler object');
  gl.generateMipmap(gl.TEXTURE_2D);
  check(gl.getError() === gl.INVALID_OPERATION, 'float mipmaps also require a renderable format');
  gl.deleteSampler(filteringSampler);
  gl.deleteTexture(filteringTexture);
  gl.useProgram(linked);
  gl.deleteProgram(floatFilter);

  const s3tc = 'WEBGL_compressed_texture_s3tc';
  const s3tcSrgb = 'WEBGL_compressed_texture_s3tc_srgb';
  check(extensions.includes(s3tc) && extensions.includes(s3tcSrgb), 'missing S3TC extension advertisements');
  const dxt1 = 0x83f0;
  const srgbDxt1 = 0x8c4c;
  const compressed = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, compressed);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  const redBlock = new Uint16Array([0xffff, 0xf800, 0, 0, 0, 0xffff]);
  const greenBlock = new Uint16Array([0xffff, 0x07e0, 0, 0, 0, 0xffff]);
  function uploadCompressed(format, data, offset, length) {
    gl.compressedTexImage2D(gl.TEXTURE_2D, 0, format, 4, 4, 0, data, offset, length);
  }
  function updateCompressed(data, offset, length) {
    gl.compressedTexSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 4, 4, dxt1, data, offset, length);
  }
  uploadCompressed(dxt1, redBlock, 1, 4);
  check(gl.getError() === gl.INVALID_ENUM, 'DXT1 upload requires S3TC extension negotiation');
  check(gl.getExtension(s3tc)?.COMPRESSED_RGB_S3TC_DXT1_EXT === dxt1, 'linear DXT1 format constant');
  const linearFormats = gl.getParameter(gl.COMPRESSED_TEXTURE_FORMATS);
  check(linearFormats.includes(dxt1) && !linearFormats.includes(srgbDxt1), 'linear extension exposes only linear DXT1');
  uploadCompressed(srgbDxt1, redBlock, 1, 4);
  check(gl.getError() === gl.INVALID_ENUM, 'sRGB DXT1 upload requires separate extension negotiation');
  uploadCompressed(dxt1, redBlock, 1, 4);
  expectPixel(red, 'upload DXT1 from a Uint16Array element range');
  updateCompressed(greenBlock, 1, 4);
  expectPixel(green, 'replace DXT1 from a Uint16Array element range');

  const blueBytes = new Uint8Array([0xff, 0xff, 0x1f, 0, 0, 0, 0, 0, 0, 0, 0xff]);
  const blueBlock = new DataView(blueBytes.buffer, 1, 10);
  const compressedUnpackBuffer = gl.createBuffer();
  gl.bindBuffer(gl.PIXEL_UNPACK_BUFFER, compressedUnpackBuffer);
  const unpackBlocks = new Uint8Array([
    0xff, 0xff, 0xff, 0xff,
    0x00, 0xf8, 0, 0, 0, 0, 0, 0,
    0xe0, 0x07, 0, 0, 0, 0, 0, 0,
  ]);
  const blockSize = 8;
  const redOffset = 4;
  const greenOffset = unpackBlocks.length - blockSize;
  gl.bufferData(gl.PIXEL_UNPACK_BUFFER, unpackBlocks, gl.STATIC_DRAW);
  noError('allocate an unpack buffer for compressed upload checks');
  uploadCompressed(dxt1, redBlock, 1, 4);
  check(gl.getError() === gl.INVALID_OPERATION, 'reject a compressed client image with an unpack buffer bound');
  updateCompressed(redBlock, 1, 4);
  check(gl.getError() === gl.INVALID_OPERATION, 'reject a compressed client subimage with an unpack buffer bound');
  gl.bindBuffer(gl.PIXEL_UNPACK_BUFFER, null);
  expectPixel(green, 'sample DXT1 after rejected compressed uploads');

  gl.bindBuffer(gl.PIXEL_UNPACK_BUFFER, compressedUnpackBuffer);
  gl.compressedTexImage2D(gl.TEXTURE_2D, 0, dxt1, 4, 4, 0, blockSize, redOffset);
  expectPixel(red, 'sample a compressed image uploaded from a byte offset in an unpack buffer');
  gl.compressedTexImage2D(gl.TEXTURE_2D, 0, dxt1, 4, 4, 0, blockSize, greenOffset + 1);
  check(gl.getError() === gl.INVALID_OPERATION, 'reject a compressed image beyond the unpack buffer');
  expectPixel(red, 'sample the compressed image after rejecting an out-of-bounds upload');
  gl.compressedTexImage2D(gl.TEXTURE_2D, 0, dxt1, 4, 4, 0, blockSize, greenOffset);
  expectPixel(green, 'sample a compressed image uploaded through the end of an unpack buffer');
  gl.compressedTexSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 4, 4, dxt1, blockSize, greenOffset + 1);
  check(gl.getError() === gl.INVALID_OPERATION, 'reject a compressed subimage beyond the unpack buffer');
  expectPixel(green, 'sample the compressed image after rejecting an out-of-bounds subimage');
  gl.bindBuffer(gl.PIXEL_UNPACK_BUFFER, null);
  updateCompressed(blueBlock, 1, 8);
  expectPixel('0,0,255,255', 'replace DXT1 from a DataView byte range');

  check(gl.getExtension(s3tcSrgb)?.COMPRESSED_SRGB_S3TC_DXT1_EXT === srgbDxt1, 'sRGB DXT1 format constant');
  const allFormats = gl.getParameter(gl.COMPRESSED_TEXTURE_FORMATS);
  check(allFormats.includes(dxt1) && allFormats.includes(srgbDxt1), 'both DXT1 formats are exposed');
  const midRedBlock = new Uint16Array([0xffff, 0x8000, 0, 0, 0, 0xffff]);
  uploadCompressed(dxt1, midRedBlock, 1, 4);
  samplePixel('sample a linear DXT1 midtone');
  check(Math.abs(color[0] - 132) <= 2 && color.slice(1).join(',') === '0,0,255', `linear DXT1 midtone: ${color}`);
  uploadCompressed(srgbDxt1, midRedBlock, 1, 4);
  samplePixel('sample an sRGB DXT1 midtone');
  check(Math.abs(color[0] - 59) <= 2 && color.slice(1).join(',') === '0,0,255', `decoded sRGB DXT1 midtone: ${color}`);
  gl.deleteTexture(compressed);

  const immutableCompressed = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, immutableCompressed);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.texStorage2D(gl.TEXTURE_2D, 2, dxt1, 8, 8);
  noError('allocate two immutable DXT1 levels');
  check(gl.getTexParameter(gl.TEXTURE_2D, gl.TEXTURE_IMMUTABLE_FORMAT) === true &&
    gl.getTexParameter(gl.TEXTURE_2D, gl.TEXTURE_IMMUTABLE_LEVELS) === 2, 'immutable DXT1 storage queries');
  expectPixel('0,0,0,255', 'sample the zero-initialized DXT1 base level');
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_BASE_LEVEL, 1);
  expectPixel('0,0,0,255', 'sample the zero-initialized DXT1 mip level');
  gl.compressedTexSubImage2D(gl.TEXTURE_2D, 1, 0, 0, 4, 4, dxt1, redBlock, 1, 4);
  expectPixel(red, 'sample an immutable DXT1 mip level after a client subimage upload');
  gl.compressedTexImage2D(gl.TEXTURE_2D, 1, dxt1, 4, 4, 0, greenBlock, 1, 4);
  check(gl.getError() === gl.INVALID_OPERATION, 'compressedTexImage2D must reject immutable DXT1 storage');
  expectPixel(red, 'sample the immutable DXT1 mip level after rejected redefinition');
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_BASE_LEVEL, 0);
  expectPixel('0,0,0,255', 'sample the DXT1 base level after updating the mip level');
  gl.bindBuffer(gl.PIXEL_UNPACK_BUFFER, compressedUnpackBuffer);
  gl.compressedTexSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 4, 4, dxt1, blockSize, greenOffset);
  expectPixel(green, 'sample an immutable DXT1 subimage uploaded through the end of an unpack buffer');
  gl.bindBuffer(gl.PIXEL_UNPACK_BUFFER, null);
  gl.deleteBuffer(compressedUnpackBuffer);
  gl.deleteTexture(immutableCompressed);

  gl.useProgram(null);
  gl.deleteProgram(linked);
  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  gl.deleteFramebuffer(framebuffer);
  gl.deleteTexture(target);
  gl.deleteTexture(samplerTexture);
}

// Exercise actual mip levels through the same typed upload and framebuffer path.
const mipTexture = texture(gl.RGBA8, gl.UNSIGNED_BYTE,
  new Uint8Array([100, 0, 0, 255, 0, 100, 0, 255, 0, 0, 100, 255, 100, 100, 100, 255]));
const mipTarget = gl.TEXTURE_2D;
gl.texParameteri(mipTarget, gl.TEXTURE_MIN_FILTER, gl.NEAREST_MIPMAP_NEAREST);
gl.texParameteri(mipTarget, gl.TEXTURE_MAX_LEVEL, 1);
gl.texImage2D(mipTarget, 1, gl.RGBA8, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
gl.texSubImage2D(mipTarget, 1, 0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array([1, 2, 3, 4]));
const mipFramebuffer = gl.createFramebuffer();
gl.bindFramebuffer(gl.FRAMEBUFFER, mipFramebuffer);
gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, mipTarget, mipTexture, 1);
noError('mipmap upload and attachment');
check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_COMPLETE, 'mipmap framebuffer incomplete');
const mipReadback = new Uint8Array(4);
gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, mipReadback);
check(mipReadback.join(',') === '1,2,3,4', 'manual mip level pixels');
gl.generateMipmap(mipTarget);
gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, mipReadback);
noError('generate and read mipmaps');
check(mipReadback.join(',') === '50,50,50,255', 'generated mip level pixels');

gl.texStorage2D(mipTarget, 2, gl.RGBA8, 2, 2);
noError('replace mutable levels with immutable storage');
check(gl.getTexParameter(mipTarget, gl.TEXTURE_IMMUTABLE_FORMAT) === true &&
  gl.getTexParameter(mipTarget, gl.TEXTURE_IMMUTABLE_LEVELS) === 2, 'immutable storage queries');
gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, mipReadback);
noError('read existing attachment after immutable allocation');
check(mipReadback.join(',') === '0,0,0,0', 'new immutable levels are zeroed');
gl.texSubImage2D(mipTarget, 1, 0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array([4, 5, 6, 7]));
gl.texImage2D(mipTarget, 1, gl.RGBA8, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
check(gl.getError() === gl.INVALID_OPERATION, 'texImage2D must reject immutable storage');
gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, mipReadback);
noError('read immutable subimage after rejected allocation');
check(mipReadback.join(',') === '4,5,6,7', 'immutable pixels survive rejected redefinition');
gl.deleteFramebuffer(mipFramebuffer);
gl.deleteTexture(mipTexture);

const sourceBytes = new Uint8Array(20).fill(73);
const sourceView = new Uint8Array(sourceBytes.buffer, 2, 16);
sourceView.set([
  255, 0, 0, 255, 255, 255, 0, 255,
  0, 0, 255, 255, 255, 0, 255, 255,
]);
const source = texture(gl.RGBA8, gl.UNSIGNED_BYTE, sourceView);
const updateBytes = new Uint8Array(19).fill(91);
const updateView = new Uint8Array(updateBytes.buffer, 3, 14);
updateView.set([0, 255, 0, 255, 255, 0, 255, 255, 0, 255, 255, 255], 2);
gl.pixelStorei(gl.UNPACK_ALIGNMENT, 8);
gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, 1, 2, gl.RGBA, gl.UNSIGNED_BYTE, updateView, 2);
noError('aligned offset subimage');

const colorTarget = texture(gl.RGBA16F, gl.HALF_FLOAT, null);
const framebuffer = gl.createFramebuffer();
gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, colorTarget, 0);
check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE, 'half-float framebuffer complete before extension enable');
{
  const halfFloat = gl.getExtension('EXT_color_buffer_half_float');
  check(halfFloat && gl.getExtension('EXT_color_buffer_half_float') === halfFloat,
    'half-float color buffer extension could not be enabled');
  check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_COMPLETE,
    'RGBA16F framebuffer incomplete with the half-float extension enabled');
  const savedViewport = gl.getParameter(gl.VIEWPORT);
  gl.useProgram(toHalf);
  gl.viewport(0, 0, 2, 2);
  for (const [internalFormat, format, expected] of [
    [gl.R16F, gl.RED, '2,0,0,1,0,0,0,1'],
    [gl.RG16F, gl.RG, '2,0,0,1,0,2,0,1'],
  ]) {
    const target = texture(internalFormat, gl.HALF_FLOAT, null, format);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, target, 0);
    check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_COMPLETE,
      `half-float framebuffer for format ${internalFormat} incomplete`);
    gl.bindTexture(gl.TEXTURE_2D, source);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    const pixels = new Float32Array(8);
    gl.readPixels(0, 0, 2, 1, gl.RGBA, gl.FLOAT, pixels);
    noError(`render and read half-float format ${internalFormat}`);
    check(pixels.join(',') === expected, `wrong pixels for half-float format ${internalFormat}: ${pixels}`);
    gl.deleteTexture(target);
  }
  gl.viewport(...savedViewport);
  gl.useProgram(null);

  const fullFloatTarget = texture(gl.RGBA32F, gl.FLOAT, null);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, fullFloatTarget, 0);
  check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE,
    'full-float framebuffer complete with only the half-float extension enabled');
  noError('check half-float extension framebuffer support');
  check(gl.getExtension('EXT_color_buffer_float'), 'float color buffer extension could not be enabled');
  gl.bindTexture(gl.TEXTURE_2D, fullFloatTarget);
  const mipColor = [0.25, 0.5, 0.75, 1];
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 2, 2, gl.RGBA, gl.FLOAT,
    new Float32Array([...mipColor, ...mipColor, ...mipColor, ...mipColor]));
  gl.generateMipmap(gl.TEXTURE_2D);
  noError('generate full-float mipmaps with both extensions enabled');
  check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_COMPLETE,
    'full-float framebuffer incomplete after enabling the full-float extension');
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, fullFloatTarget, 1);
  const mipSample = new Float32Array(4);
  gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.FLOAT, mipSample);
  noError('read generated full-float mipmap');
  check(mipSample.every((v, i) => v === mipColor[i]), `wrong full-float mipmap pixel: ${mipSample}`);
  gl.deleteTexture(fullFloatTarget);
  for (const format of [gl.RGB9_E5, gl.RGB16F, gl.RGB32F, gl.R11F_G11F_B10F]) {
    const rgb = texture(format, gl.FLOAT, null, gl.RGB);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, rgb, 0);
    const complete = gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_COMPLETE;
    check(complete === (format === gl.R11F_G11F_B10F), `wrong float color-buffer eligibility: ${format}`);
    gl.deleteTexture(rgb);
  }
  noError('check RGB float color-buffer eligibility');
  gl.bindTexture(gl.TEXTURE_2D, colorTarget);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, colorTarget, 0);
}
check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_COMPLETE, 'half-float framebuffer incomplete');
noError('framebuffer setup');

function renderTarget() {
  gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
  gl.viewport(0, 0, 2, 2);
  gl.activeTexture(gl.TEXTURE0 + 1);
  gl.bindTexture(gl.TEXTURE_2D, colorTarget);
  gl.activeTexture(gl.TEXTURE0);
  gl.bindTexture(gl.TEXTURE_2D, source);
  gl.useProgram(toHalf);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  noError('render to half-float target');
}

function present(marker) {
  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  gl.viewport(0, 0, canvas.width, canvas.height);
  gl.bindTexture(gl.TEXTURE_2D, colorTarget);
  gl.useProgram(toCanvas);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  // A corner pixel records that this phase ran, independently of the texture.
  gl.enable(gl.SCISSOR_TEST);
  gl.scissor(0, canvas.height - 1, 1, 1);
  gl.clearColor(...marker, 1);
  gl.clear(gl.COLOR_BUFFER_BIT);
  gl.disable(gl.SCISSOR_TEST);
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, framebuffer);
  noError('present framebuffer');
}

renderTarget();
present([1, 1, 1]);

function checkBundledDds() {
  check(fetchedDds, `bundled DDS fetch failed: ${fetchedDdsError ?? 'pending'}`);
  const dds = new DataView(fetchedDds);
  const magic = new TextDecoder('utf-8', {fatal: true}).decode(new Uint8Array(fetchedDds, 0, 4));
  check(dds.byteLength === 136 && dds.getUint32(0, true) === 0x20534444 &&
    dds.getUint32(84, true) === 0x31545844 && magic === 'DDS ' &&
    new TextEncoder().encode(magic).join(',') === '68,68,83,32', 'bundled DDS bytes retain the DXT1 header');
  const savedRead = gl.getParameter(gl.READ_FRAMEBUFFER_BINDING);
  const savedDraw = gl.getParameter(gl.DRAW_FRAMEBUFFER_BINDING);
  const savedTexture = gl.getParameter(gl.TEXTURE_BINDING_2D);
  const savedViewport = gl.getParameter(gl.VIEWPORT);
  const result = texture(gl.RGBA16F, gl.HALF_FLOAT, null);
  const ddsFbo = gl.createFramebuffer();
  gl.bindFramebuffer(gl.FRAMEBUFFER, ddsFbo);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, result, 0);
  const ddsTexture = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, ddsTexture);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.compressedTexImage2D(gl.TEXTURE_2D, 0, gl.getExtension('WEBGL_compressed_texture_s3tc').COMPRESSED_RGB_S3TC_DXT1_EXT,
    4, 4, 0, dds, 128, 8);
  gl.viewport(0, 0, 2, 2);
  gl.useProgram(toHalf);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  const ddsPixel = new Float32Array(4);
  gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.FLOAT, ddsPixel);
  noError('sample the bundled DDS block');
  check(ddsPixel.join(',') === '0,0,2,1', 'sample the blue block fetched from the bundle');
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, savedRead);
  gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, savedDraw);
  gl.bindTexture(gl.TEXTURE_2D, savedTexture);
  gl.viewport(...savedViewport);
  gl.useProgram(toCanvas);
  gl.deleteFramebuffer(ddsFbo);
  gl.deleteTexture(result);
  gl.deleteTexture(ddsTexture);
}

function checkBptcUploads() {
  const bptc = gl.getExtension('EXT_texture_compression_bptc');
  check(bptc, 'missing BPTC extension for BC6H uploads');
  const unsigned = bptc.COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_EXT;
  const signed = bptc.COMPRESSED_RGB_BPTC_SIGNED_FLOAT_EXT;
  // BC6H mode bits 00011 encode two explicit 10-bit RGB endpoints. Each block
  // repeats its endpoint and uses zero indices for a constant 4-by-4 image.
  const unsignedBlock = new Uint8Array([
    0x43, 0x42, 0, 0x60, 0x94, 0x10, 0, 0x18, 0x01, 0, 0, 0, 0, 0, 0, 0,
  ]);
  const signedBlock = new Uint8Array([
    0xe3, 0x5e, 0, 0x44, 0xba, 0x17, 0, 0x91, 0, 0, 0, 0, 0, 0, 0, 0,
  ]);
  const savedRead = gl.getParameter(gl.READ_FRAMEBUFFER_BINDING);
  const savedDraw = gl.getParameter(gl.DRAW_FRAMEBUFFER_BINDING);
  const savedTexture = gl.getParameter(gl.TEXTURE_BINDING_2D);
  const savedViewport = gl.getParameter(gl.VIEWPORT);
  const result = texture(gl.RGBA32F, gl.FLOAT, null);
  const target = gl.createFramebuffer();
  gl.bindFramebuffer(gl.FRAMEBUFFER, target);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, result, 0);
  check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_COMPLETE, 'BC6H float sample target incomplete');
  const linked = link(`#version 300 es
precision highp float;
uniform highp sampler2D sourceTexture;
out vec4 rgba;
void main() {
  rgba = texelFetch(sourceTexture, ivec2(gl_FragCoord.xy) * 3, 0);
}`);
  gl.useProgram(linked);
  gl.viewport(0, 0, 2, 2);
  const pixels = new Float32Array(16);
  function expectSample(expected, action) {
    noError(`${action} upload`);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    gl.readPixels(0, 0, 2, 2, gl.RGBA, gl.FLOAT, pixels);
    noError(action);
    check(pixels.every((value, i) => value === expected[i % 4]), `${action}: ${pixels}`);
  }
  function bindCompressedTexture() {
    const handle = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, handle);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    return handle;
  }
  const bc7Texture = bindCompressedTexture();
  gl.texStorage2D(gl.TEXTURE_2D, 1, bptc.COMPRESSED_RGBA_BPTC_UNORM_EXT, 4, 4);
  expectSample([0, 0, 0, 0], 'sample the transparent black in untouched BC7 storage');

  const unsignedTexture = bindCompressedTexture();
  gl.compressedTexImage2D(gl.TEXTURE_2D, 0, unsigned, 4, 4, 0, unsignedBlock);
  expectSample([2.119140625, 0, 3.935546875, 1], 'sample unsigned BC6H from a client upload');

  const signedTexture = bindCompressedTexture();
  gl.texStorage2D(gl.TEXTURE_2D, 1, signed, 4, 4);
  expectSample([0, 0, 0, 1], 'sample the zero-initialized signed BC6H storage');
  const unpackBuffer = gl.createBuffer();
  const offset = 4;
  const unpackBytes = new Uint8Array(offset + signedBlock.byteLength);
  unpackBytes.set(signedBlock, offset);
  gl.bindBuffer(gl.PIXEL_UNPACK_BUFFER, unpackBuffer);
  gl.bufferData(gl.PIXEL_UNPACK_BUFFER, unpackBytes, gl.STATIC_DRAW);
  gl.compressedTexSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 4, 4, signed, signedBlock.byteLength, offset);
  gl.bindBuffer(gl.PIXEL_UNPACK_BUFFER, null);
  expectSample([-2.150390625, 0, 6.35546875, 1], 'sample immutable signed BC6H from an unpack buffer');

  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, savedRead);
  gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, savedDraw);
  gl.bindTexture(gl.TEXTURE_2D, savedTexture);
  gl.viewport(...savedViewport);
  gl.useProgram(toCanvas);
  gl.deleteProgram(linked);
  gl.deleteBuffer(unpackBuffer);
  gl.deleteTexture(signedTexture);
  gl.deleteTexture(unsignedTexture);
  gl.deleteTexture(bc7Texture);
  gl.deleteFramebuffer(target);
  gl.deleteTexture(result);
}

setTimeout(() => {
  gl.bindTexture(gl.TEXTURE_2D, source);
  const rgbaInteger = gl.RGBA_INTEGER ?? 0x8d99;
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 1, 1, rgbaInteger, gl.UNSIGNED_BYTE, new Uint8Array(8).fill(255));
  check(gl.getError() !== gl.NO_ERROR, 'mismatched integer format accepted');
  noError('mismatched upload cleared its error');
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 1, 2, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(11).fill(255));
  check(gl.getError() !== gl.NO_ERROR, 'truncated aligned upload accepted');
  noError('truncated upload cleared its error');
  renderTarget();
  present([1, 1, 0]);
}, 100);

setTimeout(() => {
  gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
  gl.viewport(0, 0, 2, 2);
  gl.bindTexture(gl.TEXTURE_2D, colorTarget);
  gl.useProgram(feedback);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  check(gl.getError() === gl.INVALID_OPERATION, 'texture feedback draw was not rejected');
  noError('feedback cleared its error');
  present([1, 0, 1]);
}, 200);

function checkDomSourceUploads() {
  check(uploadImage.complete && uploadImage.naturalWidth === 1 && uploadImage.naturalHeight === 2,
    'bundled texture image loaded');
  const savedReadFramebuffer = gl.getParameter(gl.READ_FRAMEBUFFER_BINDING);
  const savedTexture = gl.getParameter(gl.TEXTURE_BINDING_2D);
  const framebuffer = gl.createFramebuffer();
  const imageTexture = texture(gl.RGBA8, gl.UNSIGNED_BYTE, null);
  check(gl.getParameter(gl.TEXTURE_BINDING_2D) === imageTexture, 'query the bound upload texture');
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, framebuffer);
  gl.framebufferTexture2D(gl.READ_FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, imageTexture, 0);
  function checkPixels(width, expected, action) {
    const pixels = new Uint8Array(expected.length);
    gl.readPixels(0, 0, width, expected.length / (4 * width), gl.RGBA, gl.UNSIGNED_BYTE, pixels);
    noError(action);
    check(pixels.every((byte, i) => byte === expected[i]), `${action}: ${pixels}`);
  }

  const top = [200, 100, 50, 128], bottom = [12, 34, 56, 255];
  check(fetchedBitmap, `fetched PNG bitmap failed: ${fetchedBitmapError ?? 'pending'}`);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, fetchedBitmap);
  noError('allocate texture from the fetched PNG Blob');
  checkPixels(1, [...top, ...bottom], 'fetched PNG decoded with straight alpha');
  fetchedBitmap.close();
  check(objectImage.complete && objectImage.naturalWidth === 1 && objectImage.naturalHeight === 2 &&
    objectImage.currentSrc.endsWith('#texture'), 'in-flight Blob URL image loaded after revocation');
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, objectImage);
  noError('allocate texture from the Blob URL image');
  checkPixels(1, [...top, ...bottom], 'Blob URL image uses native decoded pixels');
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, uploadImage);
  noError('allocate texture from the bundled image');
  checkPixels(1, [...top, ...bottom], 'bundled image uses natural dimensions and straight alpha');
  gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, true);
  gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, true);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, uploadImage);
  noError('allocate texture from the bundled image with unpack transforms');
  checkPixels(1, [...bottom, 100, 50, 25, 128], 'flip bundled image rows and premultiply alpha');
  gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false);
  gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);

  const left = [21, 43, 65, 255], right = [87, 109, 131, 255];
  const imageData = new ImageData(new Uint8ClampedArray([...left, ...right, ...bottom, ...top]), 2, 2);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, imageData);
  noError('allocate texture from ImageData');
  checkPixels(2, [...left, ...right, ...bottom, ...top], 'read ImageData upload');

  gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, true);
  gl.pixelStorei(gl.UNPACK_ROW_LENGTH, 2);
  gl.pixelStorei(gl.UNPACK_SKIP_ROWS, 1);
  gl.pixelStorei(gl.UNPACK_SKIP_PIXELS, 1);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, imageData);
  noError('allocate texture from a flipped and cropped ImageData');
  checkPixels(1, right, 'crop after flipping ImageData rows');
  check(gl.getParameter(gl.UNPACK_ALIGNMENT) === 8 && gl.getParameter(gl.UNPACK_ROW_LENGTH) === 2 &&
    gl.getParameter(gl.UNPACK_SKIP_ROWS) === 1 && gl.getParameter(gl.UNPACK_SKIP_PIXELS) === 1,
    'DOM upload preserves pixel unpack state');
  gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false);
  gl.pixelStorei(gl.UNPACK_ROW_LENGTH, 0);
  gl.pixelStorei(gl.UNPACK_SKIP_ROWS, 0);
  gl.pixelStorei(gl.UNPACK_SKIP_PIXELS, 0);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, imageData);
  noError('restore full ImageData upload before subimage update');

  const scratch = document.createElement('canvas');
  scratch.width = 1;
  scratch.height = 2;
  scratch.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray([...left, ...right]), 1, 2), 0, 0);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, scratch);
  noError('update texture from a 2D canvas');
  checkPixels(2, [...left, ...left, ...bottom, ...right], '2D canvas updates the selected column');

  check(uploadBitmaps, `ImageBitmap creation did not complete successfully: ${bitmapError ?? 'pending'}`);
  const [straightBitmap, premultipliedBitmap] = uploadBitmaps;
  check(uploadBitmaps.every(bitmap => bitmap instanceof ImageBitmap && bitmap.width === 2 && bitmap.height === 2),
    'ImageBitmap resize dimensions');
  gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, true);
  gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, true);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, straightBitmap);
  noError('allocate texture from the straight-alpha ImageBitmap');
  checkPixels(2, [...bottom, ...bottom, ...top, ...top], 'ImageBitmap crop, resize and flip with unpack flags set');
  check(gl.getParameter(gl.UNPACK_FLIP_Y_WEBGL) && gl.getParameter(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL),
    'ImageBitmap upload preserves pixel unpack flags');
  gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false);
  gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, gl.RGBA, gl.UNSIGNED_BYTE, premultipliedBitmap);
  noError('update texture from the premultiplied ImageBitmap');
  const premultipliedTop = [100, 50, 25, 128];
  checkPixels(2, [...bottom, ...bottom, ...premultipliedTop, ...premultipliedTop], 'ImageBitmap premultiplies alpha');
  const bitmapCanvas = document.createElement('canvas');
  bitmapCanvas.width = bitmapCanvas.height = 4;
  const bitmapContext = bitmapCanvas.getContext('2d');
  bitmapContext.drawImage(straightBitmap, 0, 0);
  check(bitmapContext.getImageData(0, 0, 1, 1).data.every((byte, i) => byte === bottom[i]),
    'Canvas2D drawImage samples the bitmap');
  const bitmapPattern = bitmapContext.createPattern(straightBitmap, 'repeat');
  for (const bitmap of uploadBitmaps) {
    bitmap.close();
    check(bitmap.width === 0 && bitmap.height === 0, 'closed ImageBitmap dimensions');
  }
  bitmapContext.fillStyle = bitmapPattern;
  bitmapContext.fillRect(2, 0, 2, 2);
  check(bitmapContext.getImageData(2, 0, 1, 1).data.every((byte, i) => byte === bottom[i]),
    'Canvas2D pattern keeps its snapshot after closing the bitmap');

  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, savedReadFramebuffer);
  gl.bindTexture(gl.TEXTURE_2D, savedTexture);
  gl.deleteFramebuffer(framebuffer);
  gl.deleteTexture(imageTexture);
}

function* mrtStages() {
  checkBundledDds();
  checkDomSourceUploads();
  checkBptcUploads();
  function expectError(expected, action) {
    const error = gl.getError();
    check(error === expected, `${action}: got ${error}, expected ${expected}`);
    noError(action);
  }
  const attachments = Array.from({ length: 5 }, (_, i) => gl.COLOR_ATTACHMENT0 + i);
  const maxDrawBuffers = gl.getParameter(gl.MAX_DRAW_BUFFERS);
  check(maxDrawBuffers >= attachments.length, 'fixture needs five draw buffers');
  check(gl.getParameter(gl.MAX_COLOR_ATTACHMENTS) >= attachments.length, 'fixture needs five color attachments');
  const drawBuffer = i => gl.getParameter(gl.DRAW_BUFFER0 + i);
  const readBuffer = () => gl.getParameter(gl.READ_BUFFER);
  function attach(target, slot, image) {
    gl.framebufferTexture2D(target, attachments[slot], gl.TEXTURE_2D, image, 0);
  }
  function complete(target, description) {
    check(gl.checkFramebufferStatus(target) === gl.FRAMEBUFFER_COMPLETE, description);
    noError(description);
  }
  function bindSampler(programHandle, name, unit, image) {
    gl.activeTexture(gl.TEXTURE0 + unit);
    gl.bindTexture(gl.TEXTURE_2D, image);
    const location = gl.getUniformLocation(programHandle, name);
    check(location !== null, `missing sampler ${name}`);
    gl.uniform1i(location, unit);
  }

  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  {
    const color = gl.createRenderbuffer();
    const depthStencil = gl.createRenderbuffer();
    const target = gl.RENDERBUFFER;
    const testFbo = gl.createFramebuffer();
    const pixels = new Uint8Array(4);
    const parameter = pname => gl.getRenderbufferParameter(target, pname);
    const expectPixel = (expected, action, x = 0) => {
      gl.readPixels(x, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
      noError(action);
      check(pixels.join(',') === expected, `${action}: ${pixels}`);
    };

    check(color instanceof WebGLRenderbuffer, 'create a WebGLRenderbuffer object');
    gl.bindRenderbuffer(target, color);
    check(gl.isRenderbuffer(color) && gl.getParameter(gl.RENDERBUFFER_BINDING) === color,
      'renderbuffer binding returns the original object');
    gl.enable(gl.SCISSOR_TEST);
    gl.scissor(2, 2, 0, 0);
    gl.colorMask(false, false, false, false);
    gl.renderbufferStorage(target, gl.RGBA8, 2, 2);
    check(parameter(gl.RENDERBUFFER_WIDTH) === 2 && parameter(gl.RENDERBUFFER_HEIGHT) === 2 &&
      parameter(gl.RENDERBUFFER_INTERNAL_FORMAT) === gl.RGBA8 && parameter(gl.RENDERBUFFER_RED_SIZE) === 8 &&
      parameter(gl.RENDERBUFFER_ALPHA_SIZE) === 8 && parameter(gl.RENDERBUFFER_SAMPLES) === 0,
      'RGBA8 renderbuffer storage queries');
    gl.bindFramebuffer(gl.FRAMEBUFFER, testFbo);
    check(gl.getParameter(gl.DRAW_FRAMEBUFFER_BINDING) === testFbo &&
      gl.getParameter(gl.READ_FRAMEBUFFER_BINDING) === testFbo, 'framebuffer bindings return the original object');
    gl.framebufferRenderbuffer(gl.DRAW_FRAMEBUFFER, attachments[0], target, color);
    complete(gl.READ_FRAMEBUFFER, 'color renderbuffer framebuffer');
    expectPixel('0,0,0,0', 'fresh color storage starts at zero');
    gl.bindRenderbuffer(target, depthStencil);
    gl.renderbufferStorage(target, gl.DEPTH24_STENCIL8, 2, 2);
    check(parameter(gl.RENDERBUFFER_DEPTH_SIZE) === 24 && parameter(gl.RENDERBUFFER_STENCIL_SIZE) === 8,
      'packed depth and stencil storage queries');
    gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_STENCIL_ATTACHMENT, target, depthStencil);
    complete(gl.FRAMEBUFFER, 'color and packed depth-stencil renderbuffer framebuffer');

    gl.disable(gl.SCISSOR_TEST);
    gl.colorMask(true, true, true, true);
    gl.clearColor(1, 0, 0, 1);
    gl.clear(gl.COLOR_BUFFER_BIT);
    expectPixel('255,0,0,255', 'clear and read renderbuffer color');
    const greenFragment = `#version 300 es
precision highp float;
out vec4 rgba;
void main() { rgba = vec4(0.0, 1.0, 0.0, 1.0); }`;
    const greenProgram = link(greenFragment);
    gl.viewport(0, 0, 2, 2);
    gl.useProgram(greenProgram);
    gl.enable(gl.DEPTH_TEST);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    expectPixel('0,255,0,255', 'draw into the color renderbuffer and write depth');
    gl.clear(gl.COLOR_BUFFER_BIT);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    expectPixel('255,0,0,255', 'reject an equal-depth draw after a color-only clear');
    gl.clear(gl.DEPTH_BUFFER_BIT);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    expectPixel('0,255,0,255', 'draw at the same depth after clearing the depth renderbuffer');
    gl.disable(gl.DEPTH_TEST);

    const maxSamples = gl.getParameter(gl.MAX_SAMPLES);
    const colorSamples = gl.getInternalformatParameter(target, gl.RGBA8, gl.SAMPLES);
    noError('query RGBA8 multisample counts');
    check(colorSamples instanceof Int32Array &&
      colorSamples.every((count, i) => count > 0 && count <= maxSamples && (!i || count < colorSamples[i - 1])),
      'invalid RGBA8 multisample counts');
    const depthSamples = gl.getInternalformatParameter(target, gl.DEPTH24_STENCIL8, gl.SAMPLES);
    noError('query packed depth-stencil multisample counts');
    check(depthSamples instanceof Int32Array, 'invalid packed depth-stencil multisample counts');
    const sharedSamples = colorSamples.find(count => depthSamples.includes(count));
    const samples = sharedSamples ?? colorSamples[0];
    check(samples > 0, 'fixture needs multisample RGBA8 renderbuffers');

    gl.bindRenderbuffer(target, color);
    gl.renderbufferStorageMultisample(gl.FRAMEBUFFER, samples, gl.RGBA8, 2, 2);
    expectError(gl.INVALID_ENUM, 'multisample storage with an invalid target');
    gl.renderbufferStorageMultisample(target, -1, gl.RGBA8, 2, 2);
    expectError(gl.INVALID_VALUE, 'multisample storage with a negative sample count');
    gl.renderbufferStorageMultisample(target, maxSamples + 1, gl.RGBA8, 2, 2);
    expectError(gl.INVALID_VALUE, 'multisample storage exceeding MAX_SAMPLES');
    gl.renderbufferStorageMultisample(target, samples, gl.RGBA, 2, 2);
    expectError(gl.INVALID_ENUM, 'multisample storage with an unsized format');
    expectPixel('0,255,0,255', 'rejected multisample allocations preserve color storage');
    gl.renderbufferStorageMultisample(target, samples, gl.RGBA8, 2, 2);
    check(parameter(gl.RENDERBUFFER_SAMPLES) === samples, 'multisample renderbuffer sample count');
    check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_INCOMPLETE_MULTISAMPLE,
      'framebuffer accepted mismatched color and depth-stencil samples');
    if (sharedSamples !== undefined) {
      gl.bindRenderbuffer(target, depthStencil);
      gl.renderbufferStorageMultisample(target, samples, gl.DEPTH24_STENCIL8, 2, 2);
      complete(gl.FRAMEBUFFER, 'matching multisample color and depth-stencil attachments');
    }
    gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_STENCIL_ATTACHMENT, target, null);
    complete(gl.FRAMEBUFFER, 'multisample color framebuffer');
    check(gl.getParameter(gl.SAMPLES) === samples && gl.getParameter(gl.SAMPLE_BUFFERS) === 1,
      'framebuffer multisample state');
    pixels.fill(73);
    gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
    expectError(gl.INVALID_OPERATION, 'direct read from multisample framebuffer');
    check(pixels.every(byte => byte === 73), 'rejected multisample read modified the destination');

    const savedUnit = gl.getParameter(gl.ACTIVE_TEXTURE);
    gl.activeTexture(gl.TEXTURE0 + 6);
    const resolveColor = texture(gl.RGBA8, gl.UNSIGNED_BYTE, null);
    const resolveFbo = gl.createFramebuffer();
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, resolveFbo);
    gl.framebufferTexture2D(gl.DRAW_FRAMEBUFFER, attachments[0], gl.TEXTURE_2D, resolveColor, 0);
    complete(gl.DRAW_FRAMEBUFFER, 'single-sample resolve framebuffer');
    gl.clear(gl.COLOR_BUFFER_BIT);
    function resolve(expected, action) {
      gl.blitFramebuffer(0, 0, 2, 2, 0, 0, 2, 2, gl.COLOR_BUFFER_BIT, gl.NEAREST);
      noError(action);
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER, resolveFbo);
      expectPixel(expected, action);
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER, testFbo);
    }
    resolve('0,0,0,0', 'resolve freshly allocated multisample color');
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, testFbo);
    gl.clear(gl.COLOR_BUFFER_BIT);
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, resolveFbo);
    resolve('255,0,0,255', 'resolve cleared multisample color');
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, testFbo);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, resolveFbo);
    gl.blitFramebuffer(0, 0, 2, 2, 0, 0, 1, 2, gl.COLOR_BUFFER_BIT, gl.NEAREST);
    expectError(gl.INVALID_OPERATION, 'scaled multisample resolve');
    gl.blitFramebuffer(0, 0, 1, 2, 1, 0, 2, 2, gl.COLOR_BUFFER_BIT, gl.NEAREST);
    expectError(gl.INVALID_OPERATION, 'offset multisample resolve');
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, resolveFbo);
    expectPixel('255,0,0,255', 'rejected multisample resolves preserve destination color');
    expectPixel('255,0,0,255', 'rejected offset resolve preserves destination color', 1);
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, testFbo);
    gl.blitFramebuffer(0, 0, 2, 2, 0, 0, 2, 2, gl.COLOR_BUFFER_BIT, gl.NEAREST);
    expectError(gl.INVALID_OPERATION, 'blit into a multisample framebuffer');
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, testFbo);
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, resolveFbo);
    resolve('0,255,0,255', 'resolve drawn multisample color');
    if (samples > 1) {
      const triangle = compile(gl.VERTEX_SHADER, `#version 300 es
void main() {
  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
  gl_Position = vec4(p - 1.0, 0.0, 1.0);
}`);
      const edge = link(greenFragment, triangle);
      gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, testFbo);
      gl.clear(gl.COLOR_BUFFER_BIT);
      gl.useProgram(edge);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
      gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, resolveFbo);
      gl.blitFramebuffer(0, 0, 2, 2, 0, 0, 2, 2, gl.COLOR_BUFFER_BIT, gl.LINEAR);
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER, resolveFbo);
      gl.readPixels(1, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
      noError('resolve sample coverage at a triangle edge');
      check(pixels[0] > 0 && pixels[1] > 0 && pixels[2] === 0 && pixels[3] === 255,
        'multisample resolve did not blend the edge over the background');
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER, testFbo);
      gl.useProgram(greenProgram);
      gl.deleteProgram(edge);
      gl.deleteShader(triangle);
    }
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, testFbo);
    gl.deleteFramebuffer(resolveFbo);
    gl.deleteTexture(resolveColor);
    gl.activeTexture(savedUnit);
    gl.bindRenderbuffer(target, depthStencil);

    gl.viewport(0, 0, canvas.width, canvas.height);
    gl.useProgram(toCanvas);
    gl.deleteProgram(greenProgram);

    gl.deleteRenderbuffer(depthStencil);
    check(!gl.isRenderbuffer(depthStencil) && gl.getParameter(gl.RENDERBUFFER_BINDING) === null,
      'deleting a renderbuffer invalidates the object and clears its binding');
    gl.deleteRenderbuffer(color);
    check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT,
      'deleting the color renderbuffer removes the framebuffer attachment');
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    gl.deleteFramebuffer(testFbo);
    noError('release renderbuffer framebuffer');
  }
  {
    function attachRenderbuffer(attachment, format) {
      const image = gl.createRenderbuffer();
      gl.bindRenderbuffer(gl.RENDERBUFFER, image);
      gl.renderbufferStorage(gl.RENDERBUFFER, format, 2, 2);
      gl.framebufferRenderbuffer(gl.FRAMEBUFFER, attachment, gl.RENDERBUFFER, image);
      return image;
    }
    function createBlitTarget() {
      const target = gl.createFramebuffer();
      gl.bindFramebuffer(gl.FRAMEBUFFER, target);
      const color = attachRenderbuffer(attachments[0], gl.RGBA8);
      const packed = attachRenderbuffer(gl.DEPTH_STENCIL_ATTACHMENT, gl.DEPTH24_STENCIL8);
      complete(gl.FRAMEBUFFER, 'single-sample depth-stencil blit framebuffer');
      return { target, color, packed };
    }
    const depthStencilBits = gl.DEPTH_BUFFER_BIT | gl.STENCIL_BUFFER_BIT;
    function clearDepthStencil(depth, stencil) {
      gl.clearDepth(depth);
      gl.clearStencil(stencil);
      gl.clear(depthStencilBits);
    }
    const blitSource = createBlitTarget();
    clearDepthStencil(0.25, 3);
    gl.enable(gl.SCISSOR_TEST);
    gl.scissor(0, 0, 1, 2);
    clearDepthStencil(0.75, 7);
    gl.disable(gl.SCISSOR_TEST);
    const blitDestination = createBlitTarget();
    clearDepthStencil(0.25, 3);
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, blitSource.target);
    gl.blitFramebuffer(2, 0, 0, 2, 0, 0, 2, 2, depthStencilBits, gl.LINEAR);
    expectError(gl.INVALID_OPERATION, 'linear depth-stencil blit');

    const greenProgram = link(`#version 300 es
precision highp float;
out vec4 rgba;
void main() { rgba = vec4(0.0, 1.0, 0.0, 1.0); }`);
    gl.useProgram(greenProgram);
    gl.viewport(0, 0, 2, 2);
    gl.clearColor(1, 0, 0, 1);
    const blitPixels = new Uint8Array(8);
    const red = '255,0,0,255';
    const green = '0,255,0,255';
    function expectDraw(test, left, right, action) {
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER, blitDestination.target);
      gl.clear(gl.COLOR_BUFFER_BIT);
      gl.enable(test);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
      gl.disable(test);
      gl.readPixels(0, 0, 2, 1, gl.RGBA, gl.UNSIGNED_BYTE, blitPixels);
      noError(action);
      check(blitPixels.join(',') === `${left},${right}`, `${action}: ${blitPixels}`);
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER, blitSource.target);
    }
    gl.depthMask(false);
    gl.stencilMask(0);
    gl.stencilFunc(gl.EQUAL, 7, 0xff);
    gl.stencilOp(gl.KEEP, gl.KEEP, gl.KEEP);
    check(gl.getParameter(gl.DEPTH_WRITEMASK) === false &&
      gl.getParameter(gl.STENCIL_REF) === 7 && gl.getParameter(gl.STENCIL_VALUE_MASK) === 0xff,
      'depth mask and stencil function state');
    gl.stencilMaskSeparate(gl.FRONT, 1);
    check(gl.getParameter(gl.STENCIL_WRITEMASK) === 1 && gl.getParameter(gl.STENCIL_BACK_WRITEMASK) === 0,
      'separate stencil write masks');
    gl.enable(gl.STENCIL_TEST);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    expectError(gl.INVALID_OPERATION, 'draw with incompatible front and back stencil masks');
    gl.disable(gl.STENCIL_TEST);
    gl.stencilMask(0);
    expectDraw(gl.DEPTH_TEST, red, red, 'rejected linear blit preserves destination depth');
    expectDraw(gl.STENCIL_TEST, red, red, 'rejected linear blit preserves destination stencil');

    gl.blitFramebuffer(2, 0, 0, 2, 0, 0, 2, 2, gl.DEPTH_BUFFER_BIT, gl.NEAREST);
    noError('flip depth with depth writes masked');
    expectDraw(gl.DEPTH_TEST, red, green, 'depth test uses copied depth');
    expectDraw(gl.STENCIL_TEST, red, red, 'depth-only blit preserves destination stencil');

    gl.blitFramebuffer(2, 0, 0, 2, 0, 0, 2, 2, gl.STENCIL_BUFFER_BIT, gl.NEAREST);
    noError('flip stencil with stencil writes masked');
    expectDraw(gl.STENCIL_TEST, red, green, 'stencil EQUAL uses copied stencil');
    expectDraw(gl.DEPTH_TEST, red, green, 'stencil-only blit preserves destination depth');

    gl.blitFramebuffer(0, 0, 2, 2, 0, 0, 2, 2, depthStencilBits, gl.NEAREST);
    noError('copy packed depth and stencil together');
    expectDraw(gl.DEPTH_TEST, green, red, 'packed blit copies depth');
    expectDraw(gl.STENCIL_TEST, green, red, 'packed blit copies stencil');

    gl.framebufferRenderbuffer(gl.DRAW_FRAMEBUFFER, gl.DEPTH_STENCIL_ATTACHMENT, gl.RENDERBUFFER, null);
    gl.bindFramebuffer(gl.FRAMEBUFFER, blitDestination.target);
    const depth16 = attachRenderbuffer(gl.DEPTH_ATTACHMENT, gl.DEPTH_COMPONENT16);
    complete(gl.DRAW_FRAMEBUFFER, 'depth-only blit framebuffer');
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, blitSource.target);
    gl.blitFramebuffer(0, 0, 2, 2, 0, 0, 2, 2, gl.DEPTH_BUFFER_BIT, gl.NEAREST);
    expectError(gl.INVALID_OPERATION, 'depth blit between different formats');

    gl.depthMask(true);
    gl.stencilMask(0xffffffff);
    gl.stencilFunc(gl.ALWAYS, 0, 0xffffffff);
    gl.clearDepth(1);
    gl.clearStencil(0);
    gl.scissor(2, 2, 0, 0);
    gl.viewport(0, 0, canvas.width, canvas.height);
    gl.useProgram(toCanvas);
    gl.deleteProgram(greenProgram);
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    gl.bindRenderbuffer(gl.RENDERBUFFER, null);
    gl.deleteRenderbuffer(depth16);
    for (const { target, color, packed } of [blitSource, blitDestination]) {
      gl.deleteFramebuffer(target);
      gl.deleteRenderbuffer(color);
      gl.deleteRenderbuffer(packed);
    }
    noError('release depth-stencil blit framebuffers');
  }
  {
    const savedUnit = gl.getParameter(gl.ACTIVE_TEXTURE);
    const depthUnit = 6;
    gl.activeTexture(gl.TEXTURE0 + depthUnit);
    const depthImage = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, depthImage);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    gl.texStorage2D(gl.TEXTURE_2D, 1, gl.DEPTH_COMPONENT24, 2, 2);
    noError('allocate a DEPTH_COMPONENT24 texture');

    const depthFbo = gl.createFramebuffer();
    gl.bindFramebuffer(gl.FRAMEBUFFER, depthFbo);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, depthImage, 0);
    gl.drawBuffers([gl.NONE]);
    gl.readBuffer(gl.NONE);
    complete(gl.FRAMEBUFFER, 'depth texture framebuffer');

    const colorImage = texture(gl.RGBA8, gl.UNSIGNED_BYTE, null);
    const colorFbo = gl.createFramebuffer();
    gl.bindFramebuffer(gl.FRAMEBUFFER, colorFbo);
    attach(gl.FRAMEBUFFER, 0, colorImage);
    complete(gl.FRAMEBUFFER, 'depth sampling color framebuffer');
    const sampleDepth = program(`
      float depth = texture(sourceTexture, gl_FragCoord.xy * 0.5).r;
      rgba = vec4(depth, 0.0, 0.0, 1.0);
    `);
    bindSampler(sampleDepth, 'sourceTexture', depthUnit, depthImage);
    gl.viewport(0, 0, 2, 2);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    const pixels = new Uint8Array(8);
    gl.readPixels(0, 0, 2, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
    noError('sample newly allocated depth values');
    check(pixels.join(',') === '255,0,0,255,255,0,0,255', 'fresh depth storage was not initialized to one');
    gl.bindFramebuffer(gl.FRAMEBUFFER, depthFbo);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    expectError(gl.INVALID_OPERATION, 'sample a depth texture attached to the current draw framebuffer');
    gl.clearDepth(0.25);
    gl.clear(gl.DEPTH_BUFFER_BIT);
    gl.enable(gl.SCISSOR_TEST);
    gl.scissor(1, 0, 1, 2);
    gl.clearDepth(0.75);
    gl.clear(gl.DEPTH_BUFFER_BIT);
    gl.disable(gl.SCISSOR_TEST);
    noError('clear distinct depth values across the texture');
    gl.bindFramebuffer(gl.FRAMEBUFFER, colorFbo);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    gl.readPixels(0, 0, 2, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
    noError('sample cleared depth values into a color texture');
    check(pixels.join(',') === '64,0,0,255,191,0,0,255', `wrong depth samples: ${pixels}`);

    const compareDepth = link(`#version 300 es
precision highp float;
uniform highp sampler2DShadow comparisonTexture;
out vec4 rgba;
void main() {
  float result = texture(comparisonTexture, vec3(gl_FragCoord.xy * 0.5, 0.5));
  rgba = vec4(result, 0.0, 0.0, 1.0);
}`);
    gl.useProgram(compareDepth);
    bindSampler(compareDepth, 'comparisonTexture', depthUnit, depthImage);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    expectError(gl.INVALID_OPERATION, 'shadow sampler requires the depth compare mode');
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_COMPARE_MODE, gl.COMPARE_REF_TO_TEXTURE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_COMPARE_FUNC, gl.LEQUAL);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    gl.readPixels(0, 0, 2, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
    noError('compare cleared depth values through a shadow sampler');
    check(pixels.join(',') === '0,0,0,255,255,0,0,255', `wrong depth comparisons: ${pixels}`);

    const packedTexture = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, packedTexture);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.DEPTH24_STENCIL8, 2, 2, 0, gl.DEPTH_STENCIL, gl.UNSIGNED_INT_24_8, null);
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, 1, 1, gl.DEPTH_STENCIL, gl.UNSIGNED_INT_24_8,
      new Uint32Array([0x99999907]));
    gl.bindFramebuffer(gl.FRAMEBUFFER, depthFbo);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_STENCIL_ATTACHMENT, gl.TEXTURE_2D, packedTexture, 0);
    complete(gl.FRAMEBUFFER, 'packed depth/stencil texture framebuffer');
    gl.bindFramebuffer(gl.FRAMEBUFFER, colorFbo);
    gl.useProgram(sampleDepth);
    bindSampler(sampleDepth, 'sourceTexture', depthUnit, packedTexture);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    gl.readPixels(0, 0, 2, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
    noError('sample packed depth/stencil texture with a typed subimage');
    check(pixels.join(',') === '255,0,0,255,153,0,0,255', `wrong packed depth samples: ${pixels}`);
    gl.deleteTexture(packedTexture);
    gl.bindFramebuffer(gl.FRAMEBUFFER, depthFbo);
    check(gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT,
      'deleting a packed depth texture detaches both aspects');

    gl.clearDepth(1);
    gl.scissor(2, 2, 0, 0);
    gl.viewport(0, 0, canvas.width, canvas.height);
    gl.useProgram(toCanvas);
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    gl.bindTexture(gl.TEXTURE_2D, null);
    gl.activeTexture(savedUnit);
    gl.deleteProgram(sampleDepth);
    gl.deleteProgram(compareDepth);
    gl.deleteFramebuffer(colorFbo);
    gl.deleteFramebuffer(depthFbo);
    gl.deleteTexture(colorImage);
    gl.deleteTexture(depthImage);
    noError('release depth texture framebuffers');
  }
  check(drawBuffer(0) === gl.BACK && readBuffer() === gl.BACK, 'wrong default routing');
  gl.drawBuffers([gl.NONE]);
  gl.readBuffer(gl.NONE);
  check(drawBuffer(0) === gl.NONE && readBuffer() === gl.NONE, 'default routing changes were lost');
  gl.drawBuffers([attachments[0]]);
  expectError(gl.INVALID_OPERATION, 'default draw accepted a color attachment');
  gl.clearColor(0, 0, 0, 1);
  gl.clear(gl.COLOR_BUFFER_BIT);
  noError('clear with no default draw buffer');

  const floatTargets = [texture(gl.RGBA8, gl.UNSIGNED_BYTE, null), texture(gl.RGBA16F, gl.HALF_FLOAT, null)];
  const floatFbo = gl.createFramebuffer();
  gl.bindFramebuffer(gl.FRAMEBUFFER, floatFbo);
  check(drawBuffer(0) === attachments[0] && drawBuffer(1) === gl.NONE &&
        readBuffer() === attachments[0], 'wrong initial FBO routing');
  attach(gl.FRAMEBUFFER, 0, floatTargets[0]);
  attach(gl.FRAMEBUFFER, 1, floatTargets[1]);
  gl.drawBuffers(attachments.slice(0, 2));
  gl.readBuffer(attachments[1]);
  complete(gl.FRAMEBUFFER, 'two float color targets');
  gl.readBuffer(gl.TEXTURE_2D);
  expectError(gl.INVALID_ENUM, 'unrecognized read buffer enum');
  check(readBuffer() === attachments[1], 'invalid read changed routing');
  gl.drawBuffers([attachments[1], attachments[0]]);
  expectError(gl.INVALID_OPERATION, 'unordered draw attachments');
  gl.drawBuffers(Array(maxDrawBuffers + 1).fill(gl.NONE));
  expectError(gl.INVALID_VALUE, 'oversized draw buffer list');
  gl.drawBuffers([gl.TEXTURE_2D]);
  expectError(gl.INVALID_ENUM, 'unrecognized draw buffer enum');
  check(drawBuffer(0) === attachments[0] && drawBuffer(1) === attachments[1], 'invalid draw changed routing');
  const disposable = texture(gl.RGBA8, gl.UNSIGNED_BYTE, null);
  attach(gl.FRAMEBUFFER, 2, disposable);
  gl.drawBuffers(attachments.slice(0, 3));
  gl.readBuffer(attachments[2]);
  gl.deleteTexture(disposable);
  check(readBuffer() === attachments[2] && drawBuffer(2) === attachments[2],
    'attachment deletion changed read or draw selection');
  complete(gl.FRAMEBUFFER, 'remaining color targets after attachment deletion');
  gl.readBuffer(attachments[1]);
  const floatMrt = link(`#version 300 es
precision highp float;
layout(location=0) out vec4 first;
layout(location=1) out vec4 second;
void main() {
  first = vec4(1.0, 0.0, 0.0, 1.0);
  second = vec4(-2.0, 0.5, 2.0, 1.0);
}`);
  const floatSparse = link(`#version 300 es
precision highp float;
layout(location=1) out vec4 second;
void main() { second = vec4(-1.0, 0.25, 4.0, 1.0); }`);
  yield;
  gl.viewport(0, 0, 2, 2);
  gl.useProgram(floatMrt);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  noError('two float color writes');
  yield;
  gl.drawBuffers(attachments.slice(0, 2));
  gl.useProgram(floatSparse);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  expectError(gl.INVALID_OPERATION, 'active color route without shader output');
  gl.drawBuffers([gl.NONE, attachments[1]]);
  gl.enable(gl.SCISSOR_TEST);
  gl.scissor(0, 0, 1, 2);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  gl.disable(gl.SCISSOR_TEST);
  noError('sparse float color write');
  yield;

  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 4);
  const idImage = texture(gl.R32UI, gl.UNSIGNED_INT, new Uint32Array([
    4000000001, 4000000002, 4000000011, 4000000012,
  ]), gl.RED_INTEGER);
  const signedIdImage = texture(gl.R16I, gl.SHORT, new Int16Array([
    -32768, -32767, -32758, -32757,
  ]), gl.RED_INTEGER);
  const seeds = attachments.map((_, i) => [3000000000 + i, 41 * (i + 1), 10000 - i, 0xabcdef00 + i]);
  const integerTargets = attachments.map((_, i) => {
    const image = texture(gl.RGBA32UI, gl.UNSIGNED_INT, null, gl.RGBA_INTEGER);
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 2, 2, gl.RGBA_INTEGER, gl.UNSIGNED_INT,
      new Uint32Array([...seeds[i], ...seeds[i], ...seeds[i], ...seeds[i]]));
    noError(`reset integer color target ${i}`);
    return image;
  });
  const intFbo = gl.createFramebuffer();
  gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, intFbo);
  check(drawBuffer(0) === attachments[0] && drawBuffer(1) === gl.NONE, 'float routes leaked into integer FBO');
  check(readBuffer() === attachments[1], 'draw bind modified float read state');
  integerTargets.forEach((image, i) => attach(gl.DRAW_FRAMEBUFFER, i, image));
  gl.drawBuffers(attachments);
  complete(gl.DRAW_FRAMEBUFFER, 'five RGBA32UI color targets');
  gl.drawBuffers(attachments.slice(0, 2));
  gl.useProgram(floatMrt);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  expectError(gl.INVALID_OPERATION, 'float output into integer color target');
  gl.drawBuffers(attachments);
  const integerMrt = link(`#version 300 es
precision highp int;
uniform highp usampler2D sourceIds;
${attachments.map((_, i) => `layout(location=${i}) out uvec4 target${i};`).join('\n')}
void main() {
  uint id = texelFetch(sourceIds, ivec2(gl_FragCoord.xy), 0).r;
  ${attachments.map((_, i) => `target${i} = uvec4(id + ${i}u, ${0x10000000 + i}u, ${0xffffffff - i}u, ${900 + i}u);`).join('\n')}
}`);
  yield;
  gl.useProgram(integerMrt);
  bindSampler(integerMrt, 'sourceIds', 0, idImage);
  gl.enable(gl.SCISSOR_TEST);
  gl.scissor(0, 0, 1, 2);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  gl.disable(gl.SCISSOR_TEST);
  noError('five integer outputs');
  gl.bindTexture(gl.TEXTURE_2D, integerTargets[4]);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  expectError(gl.INVALID_OPERATION, 'active integer sampler feedback at attachment 4');
  gl.bindTexture(gl.TEXTURE_2D, source);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  expectError(gl.INVALID_OPERATION, 'unsigned sampler bound to a normalized texture');
  yield;

  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, intFbo);
  check(readBuffer() === attachments[0], 'float read selection leaked into integer FBO');
  const record = new Uint32Array(attachments.length * 4 + 2).fill(0x12345678);
  attachments.forEach((attachment, i) => {
    gl.readBuffer(attachment);
    const offset = i * 4 + 1;
    gl.readPixels(0, 0, 1, 1, gl.RGBA_INTEGER, gl.UNSIGNED_INT, record.subarray(offset, offset + 4));
    noError(`read integer attachment ${i}`);
    check(record[offset] === 4000000001 + i && record[offset + 1] === 0x10000000 + i &&
          record[offset + 2] === 0xffffffff - i && record[offset + 3] === 900 + i, `wrong integer read from attachment ${i}`);
  });
  check(record[0] === 0x12345678 && record[record.length - 1] === 0x12345678, 'readPixels overwrote subview boundary');
  gl.readBuffer(gl.NONE);
  gl.readPixels(0, 0, 1, 1, gl.RGBA_INTEGER, gl.UNSIGNED_INT, record.subarray(0, 4));
  expectError(gl.INVALID_OPERATION, 'readPixels with no read buffer');
  check(record[0] === 0x12345678, 'failed readPixels wrote to the destination');
  gl.readBuffer(attachments[4]);
  gl.pixelStorei(gl.PACK_ROW_LENGTH, 5);
  gl.pixelStorei(gl.PACK_SKIP_ROWS, 1);
  gl.pixelStorei(gl.PACK_SKIP_PIXELS, 1);
  const packed = new Uint32Array(100).fill(0x12345678);
  const expectedPack = packed.slice();
  for (let y = 0; y < 2; y++) {
    expectedPack.set([4000000005 + 10 * y, 0x10000004, 0xfffffffb, 904], ((y + 2) * 5 + 2) * 4);
    expectedPack.set(seeds[4], ((y + 2) * 5 + 3) * 4);
  }
  gl.readPixels(-1, -1, 3, 3, gl.RGBA_INTEGER, gl.UNSIGNED_INT, packed);
  noError('clipped read of integer color target with pack layout');
  check(packed.every((word, i) => word === expectedPack[i]), 'clipped read damaged packed rows or skipped pixels');

  const packTarget = gl.PIXEL_PACK_BUFFER;
  const packOffset = 8;
  const offsetWords = packOffset / Uint32Array.BYTES_PER_ELEMENT;
  const packBuffer = gl.createBuffer();
  const packContents = new Uint32Array(packed.length + 2 * offsetWords).fill(0x12345678);
  const packExpected = packContents.slice();
  packExpected.set(expectedPack, offsetWords);
  gl.readPixels(-1, -1, 3, 3, gl.RGBA_INTEGER, gl.UNSIGNED_INT, packOffset);
  expectError(gl.INVALID_OPERATION, 'numeric readPixels without a pixel pack buffer');
  gl.bindBuffer(packTarget, packBuffer);
  check(gl.getParameter(gl.PIXEL_PACK_BUFFER_BINDING) === packBuffer, 'pixel pack binding lost object identity');
  gl.bufferData(packTarget, packContents, gl.STREAM_READ);
  noError('initialize pixel pack buffer');
  gl.readPixels(-1, -1, 3, 3, gl.RGBA_INTEGER, gl.UNSIGNED_INT, packOffset);
  noError('clipped numeric readPixels with byte offset and pack layout');

  gl.pixelStorei(gl.PACK_ROW_LENGTH, 0);
  gl.pixelStorei(gl.PACK_SKIP_ROWS, 0);
  gl.pixelStorei(gl.PACK_SKIP_PIXELS, 0);
  noError('reset pack layout');
  const typedDestination = new Uint32Array(4).fill(0x12345678);
  gl.readPixels(0, 0, 1, 1, gl.RGBA_INTEGER, gl.UNSIGNED_INT, typedDestination);
  expectError(gl.INVALID_OPERATION, 'typed readPixels with a pixel pack buffer');
  check(typedDestination.every(word => word === 0x12345678), 'rejected typed read damaged its destination');
  gl.readPixels(0, 0, 1, 1, gl.RGBA_INTEGER, gl.UNSIGNED_INT, -4);
  expectError(gl.INVALID_VALUE, 'negative pixel pack offset');
  gl.readPixels(0, 0, 1, 1, gl.RGBA_INTEGER, gl.UNSIGNED_INT, packOffset + 1);
  expectError(gl.INVALID_OPERATION, 'unaligned pixel pack offset');
  gl.readPixels(0, 0, 1, 1, gl.RGBA_INTEGER, gl.UNSIGNED_INT, packContents.byteLength - 4);
  expectError(gl.INVALID_OPERATION, 'pixel pack read beyond end of buffer');

  check(gl.fenceSync(gl.SYNC_GPU_COMMANDS_COMPLETE, 1) === null, 'fence accepted nonzero flags');
  expectError(gl.INVALID_VALUE, 'fence with nonzero flags');
  const fence = gl.fenceSync(gl.SYNC_GPU_COMMANDS_COMPLETE, 0);
  check(fence && gl.isSync(fence), 'missing pixel pack fence');
  check(gl.getSyncParameter(fence, gl.SYNC_CONDITION) === gl.SYNC_GPU_COMMANDS_COMPLETE &&
        gl.getSyncParameter(fence, gl.SYNC_STATUS) === gl.UNSIGNALED, 'new fence condition or status');
  check(gl.clientWaitSync(fence, 2, 0) === gl.WAIT_FAILED, 'client wait accepted invalid flags');
  expectError(gl.INVALID_OPERATION, 'client wait with invalid flags');
  check(gl.getParameter(gl.MAX_CLIENT_WAIT_TIMEOUT_WEBGL) === 0 &&
    gl.clientWaitSync(fence, 0, 1) === gl.WAIT_FAILED, 'positive client wait could block the frame');
  expectError(gl.INVALID_OPERATION, 'client wait exceeded the timeout limit');
  gl.flush();
  check(gl.clientWaitSync(fence, 0, 0) === gl.TIMEOUT_EXPIRED, 'new fence signaled in the callback that created it');
  noError('flush and poll the pixel pack fence');
  yield;

  const fenceResult = gl.clientWaitSync(fence, 0, 0);
  check(fenceResult === gl.ALREADY_SIGNALED || fenceResult === gl.CONDITION_SATISFIED,
    `pixel pack fence did not signal across frames: ${fenceResult}`);
  check(gl.getSyncParameter(fence, gl.SYNC_STATUS) === gl.SIGNALED, 'completed fence status');
  gl.deleteSync(fence);
  check(!gl.isSync(fence), 'deleted fence is still valid');
  gl.deleteSync(fence);
  noError('poll and delete the pixel pack fence');
  check(gl.clientWaitSync(fence, 0, 0) === gl.WAIT_FAILED, 'client wait accepted a deleted fence');
  expectError(gl.INVALID_VALUE, 'client wait on a deleted fence');
  const packReadback = new Uint32Array(packContents.length);
  gl.getBufferSubData(packTarget, 0, packReadback);
  noError('read back the pixel pack buffer');
  check(packReadback.every((word, i) => word === packExpected[i]), 'pixel pack read damaged data or sentinels');

  // Copy the two written pixel rows, including their intervening padding, on the GPU.
  const unpackTarget = gl.PIXEL_UNPACK_BUFFER;
  const unpackBuffer = gl.createBuffer();
  const unpackOffset = 12;
  const wordBytes = Uint32Array.BYTES_PER_ELEMENT;
  const firstPixel = offsetWords + (2 * 5 + 2) * 4;
  const unpackSize = unpackOffset + (5 + 2) * 4 * wordBytes;
  const uploadedImage = texture(gl.RGBA32UI, gl.UNSIGNED_INT, null, gl.RGBA_INTEGER);
  const uploadedFbo = gl.createFramebuffer();
  const uploadImage = data => gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA32UI, 2, 2, 0,
    gl.RGBA_INTEGER, gl.UNSIGNED_INT, data);
  const uploadColumn = data => gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 1, 2,
    gl.RGBA_INTEGER, gl.UNSIGNED_INT, data);
  uploadImage(unpackOffset);
  expectError(gl.INVALID_OPERATION, 'numeric texImage2D without a pixel unpack buffer');
  uploadColumn(unpackOffset);
  expectError(gl.INVALID_OPERATION, 'numeric texSubImage2D without a pixel unpack buffer');
  gl.bindBuffer(unpackTarget, unpackBuffer);
  check(gl.getParameter(gl.PIXEL_UNPACK_BUFFER_BINDING) === unpackBuffer, 'pixel unpack binding lost object identity');
  gl.bufferData(unpackTarget, unpackSize, gl.STREAM_DRAW);
  gl.bindBuffer(gl.COPY_READ_BUFFER, packBuffer);
  gl.bindBuffer(gl.COPY_WRITE_BUFFER, unpackBuffer);
  gl.copyBufferSubData(gl.COPY_READ_BUFFER, gl.COPY_WRITE_BUFFER,
    firstPixel * wordBytes, unpackOffset, unpackSize - unpackOffset);
  gl.bindBuffer(gl.COPY_READ_BUFFER, null);
  gl.bindBuffer(gl.COPY_WRITE_BUFFER, null);
  gl.bindBuffer(packTarget, null);
  gl.pixelStorei(gl.UNPACK_ROW_LENGTH, 5);
  noError('copy packed pixels to the unpack buffer');
  uploadImage(unpackOffset);
  noError('allocate texture from the unpack buffer at a byte offset');

  const replacement = new Uint32Array(28).fill(0x12345678);
  for (const [upload, name] of [[uploadImage, 'texImage2D'], [uploadColumn, 'texSubImage2D']]) {
    upload(replacement);
    expectError(gl.INVALID_OPERATION, `typed ${name} with a pixel unpack buffer`);
    upload(unpackOffset + 1);
    expectError(gl.INVALID_OPERATION, `unaligned ${name} pixel unpack offset`);
    upload(unpackSize - wordBytes);
    expectError(gl.INVALID_OPERATION, `${name} upload beyond end of pixel unpack buffer`);
  }
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, uploadedFbo);
  attach(gl.READ_FRAMEBUFFER, 0, uploadedImage);
  complete(gl.READ_FRAMEBUFFER, 'texture uploaded from the pixel unpack buffer');
  const uploadedPixels = new Uint32Array(16);
  gl.readPixels(0, 0, 2, 2, gl.RGBA_INTEGER, gl.UNSIGNED_INT, uploadedPixels);
  noError('read texture after rejected unpack uploads');
  const expectedUpload = [
    4000000005, 0x10000004, 0xfffffffb, 904, ...seeds[4],
    4000000015, 0x10000004, 0xfffffffb, 904, ...seeds[4],
  ];
  check(uploadedPixels.every((word, i) => word === expectedUpload[i]), 'wrong pixels after unpack allocation or rejected uploads');
  gl.pixelStorei(gl.UNPACK_SKIP_PIXELS, 1);
  uploadColumn(unpackOffset);
  noError('update texture from the unpack buffer with skipped pixels');
  gl.pixelStorei(gl.UNPACK_ROW_LENGTH, 0);
  gl.pixelStorei(gl.UNPACK_SKIP_PIXELS, 0);
  gl.readPixels(0, 0, 2, 2, gl.RGBA_INTEGER, gl.UNSIGNED_INT, uploadedPixels);
  noError('read texture updated from the unpack buffer');
  check(uploadedPixels.every((word, i) => word === seeds[4][i % 4]), 'wrong pixels after unpack subimage');
  const immutable = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, immutable);
  gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA32UI, 2, 2);
  noError('immutable texture storage with an authored unpack buffer bound');
  check(gl.getParameter(gl.PIXEL_UNPACK_BUFFER_BINDING) === unpackBuffer, 'storage lost the pixel unpack binding');
  attach(gl.READ_FRAMEBUFFER, 0, immutable);
  gl.readPixels(0, 0, 2, 2, gl.RGBA_INTEGER, gl.UNSIGNED_INT, uploadedPixels);
  noError('read immutable texture initialized with an unpack buffer bound');
  check(uploadedPixels.every(word => word === 0), 'storage initialized from the author buffer');

  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, intFbo);
  gl.readBuffer(attachments[4]);
  gl.copyTexImage2D(gl.TEXTURE_2D, 0, gl.RGBA32UI, 0, 0, 2, 2, 0);
  expectError(gl.INVALID_OPERATION, 'copyTexImage2D attempted to redefine immutable storage');
  const clippedImage = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, clippedImage);
  gl.copyTexImage2D(gl.TEXTURE_2D, 0, gl.RGBA16UI, 0, 0, 2, 2, 0);
  expectError(gl.INVALID_OPERATION, 'copyTexImage2D attempted to change integer component sizes');
  gl.copyTexImage2D(gl.TEXTURE_2D, 0, gl.RGBA32UI, 1, 0, 2, 2, 0);
  noError('allocate a clipped integer copy while an unpack buffer is bound');
  check(gl.getParameter(gl.PIXEL_UNPACK_BUFFER_BINDING) === unpackBuffer, 'copy lost the unpack binding');
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, uploadedFbo);
  attach(gl.READ_FRAMEBUFFER, 0, clippedImage);
  gl.readPixels(0, 0, 2, 2, gl.RGBA_INTEGER, gl.UNSIGNED_INT, uploadedPixels);
  noError('read the clipped integer copy');
  const clippedExpected = [...seeds[4], 0, 0, 0, 0, ...seeds[4], 0, 0, 0, 0];
  check(uploadedPixels.every((word, i) => word === clippedExpected[i]), 'out-of-bounds copied texels were not zero');
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, intFbo);
  gl.deleteTexture(clippedImage);
  gl.deleteTexture(immutable);
  gl.deleteFramebuffer(uploadedFbo);
  gl.deleteTexture(uploadedImage);
  gl.deleteBuffer(unpackBuffer);
  check(gl.getParameter(gl.PIXEL_UNPACK_BUFFER_BINDING) === null, 'deleted unpack buffer remained bound');
  gl.bindBuffer(packTarget, packBuffer);

  gl.deleteBuffer(packBuffer);
  check(gl.getParameter(gl.PIXEL_PACK_BUFFER_BINDING) === null, 'deleted pixel pack buffer remained bound');
  noError('release pixel pack buffer');

  const blitImage = texture(gl.RGBA32UI, gl.UNSIGNED_INT, null, gl.RGBA_INTEGER);
  const blitFbo = gl.createFramebuffer();
  gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, blitFbo);
  attach(gl.DRAW_FRAMEBUFFER, 1, integerTargets[4]);
  gl.drawBuffers([gl.NONE, attachments[1]]);
  complete(gl.DRAW_FRAMEBUFFER, 'integer blit destination');
  gl.blitFramebuffer(2, 0, 0, 2, 0, 0, 2, 2, gl.COLOR_BUFFER_BIT, gl.NEAREST);
  expectError(gl.INVALID_OPERATION, 'blit aliases the same image across framebuffers');
  attach(gl.DRAW_FRAMEBUFFER, 1, blitImage);
  gl.blitFramebuffer(2, 0, 0, 2, 0, 0, 2, 2, gl.COLOR_BUFFER_BIT, gl.LINEAR);
  expectError(gl.INVALID_OPERATION, 'linear filter with an integer read buffer');
  gl.blitFramebuffer(2, 0, 0, 2, 0, 0, 2, 2, gl.COLOR_BUFFER_BIT, gl.NEAREST);
  noError('flipped blit from integer attachment 4 to attachment 1');
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, blitFbo);
  gl.readBuffer(attachments[1]);
  const blitPixels = new Uint32Array(16);
  gl.readPixels(0, 0, 2, 2, gl.RGBA_INTEGER, gl.UNSIGNED_INT, blitPixels);
  noError('read flipped integer blit');
  const expectedBlit = [
    ...seeds[4], 4000000005, 0x10000004, 0xfffffffb, 904,
    ...seeds[4], 4000000015, 0x10000004, 0xfffffffb, 904,
  ];
  check(blitPixels.every((word, i) => word === expectedBlit[i]), 'flipped integer blit pixels');
  gl.deleteFramebuffer(blitFbo);
  gl.deleteTexture(blitImage);
  gl.bindFramebuffer(gl.FRAMEBUFFER, floatFbo);
  check(drawBuffer(0) === gl.NONE && drawBuffer(1) === attachments[1] &&
        readBuffer() === attachments[1], 'float FBO routing not restored');
  gl.bindFramebuffer(gl.FRAMEBUFFER, intFbo);
  check(attachments.every((attachment, i) => drawBuffer(i) === attachment) &&
        readBuffer() === attachments[4], 'integer FBO routing not restored');
  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  check(drawBuffer(0) === gl.NONE && readBuffer() === gl.NONE, 'default routing not restored');
  gl.drawBuffers([gl.BACK]);
  gl.readBuffer(gl.BACK);
  const previousMarker = new Uint8Array(4);
  gl.readPixels(0, canvas.height - 1, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, previousMarker);
  noError('read restored canvas');
  check(previousMarker.join(',') === '255,0,255,255', 'default draw route NONE let a clear through');

  const copyReadFbo = gl.createFramebuffer();
  const copyCheckFbo = gl.createFramebuffer();
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, copyReadFbo);
  attach(gl.READ_FRAMEBUFFER, 0, floatTargets[1]);
  attach(gl.READ_FRAMEBUFFER, 1, source);
  const floatCopy = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, floatCopy);
  gl.copyTexImage2D(gl.TEXTURE_2D, 0, gl.RGBA16F, 0, 0, 2, 2, 0);
  noError('copy floating-point pixels without clamping');
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, copyCheckFbo);
  attach(gl.READ_FRAMEBUFFER, 0, floatCopy);
  const copiedFloats = new Float32Array(8);
  gl.readPixels(0, 0, 2, 1, gl.RGBA, gl.FLOAT, copiedFloats);
  noError('read copied floating-point pixels');
  check(copiedFloats.join(',') === '-1,0.25,4,1,-2,0.5,2,1', 'floating-point copy changed component values');
  gl.deleteTexture(floatCopy);
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, copyReadFbo);
  gl.readBuffer(attachments[1]);
  complete(gl.READ_FRAMEBUFFER, 'copy source with a nonzero read attachment');

  const copiedImage = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, copiedImage);
  gl.copyTexImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 0, 0, 2, 2, 0);
  noError('allocate a texture from the selected read attachment');
  const copiedPixels = new Uint8Array(16);
  function checkCopy(image, expected, action) {
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, copyCheckFbo);
    attach(gl.READ_FRAMEBUFFER, 0, image);
    gl.readPixels(0, 0, 2, 2, gl.RGBA, gl.UNSIGNED_BYTE, copiedPixels);
    noError(action);
    check(copiedPixels.every((byte, i) => byte === expected[i]), `${action}: ${copiedPixels}`);
  }
  const red = [255, 0, 0, 255];
  const green = [0, 255, 0, 255];
  const blue = [0, 0, 255, 255];
  const cyan = [0, 255, 255, 255];
  checkCopy(copiedImage, [...red, ...green, ...blue, ...cyan], 'read allocated copy');

  const untouched = [11, 22, 33, 44];
  const subImage = texture(gl.RGBA8, gl.UNSIGNED_BYTE,
    new Uint8Array([...untouched, ...untouched, ...untouched, ...untouched]));
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, copyReadFbo);
  gl.copyTexSubImage2D(gl.TEXTURE_2D, 0, 0, 0, -1, 0, 2, 2);
  noError('copy a subimage with a clipped source');
  gl.readBuffer(gl.NONE);
  gl.copyTexSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 0, 0, 1, 1);
  expectError(gl.INVALID_OPERATION, 'copy a subimage with no read buffer');
  gl.readBuffer(attachments[1]);
  gl.bindTexture(gl.TEXTURE_2D, source);
  gl.copyTexSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 1, 0, 1, 1);
  expectError(gl.INVALID_OPERATION, 'copy a subimage into its own source level');
  checkCopy(source, [...red, ...green, ...blue, ...cyan], 'read source after rejected copy');
  checkCopy(subImage, [...untouched, ...red, ...untouched, ...blue], 'read clipped subimage');

  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, null);
  gl.bindTexture(gl.TEXTURE_2D, subImage);
  gl.copyTexSubImage2D(gl.TEXTURE_2D, 0, 0, 1, 0, canvas.height - 1, 1, 1);
  expectError(gl.INVALID_OPERATION, 'copy from an RGB drawing buffer to RGBA storage');
  const canvasCopy = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, canvasCopy);
  gl.copyTexImage2D(gl.TEXTURE_2D, 0, gl.RGB8, 0, canvas.height - 1, 1, 1, 0);
  noError('copy a pixel from the RGB drawing buffer');
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, copyCheckFbo);
  attach(gl.READ_FRAMEBUFFER, 0, canvasCopy);
  const copiedMarker = new Uint8Array(4);
  gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, copiedMarker);
  noError('read copied canvas marker');
  check(copiedMarker.every((byte,i) => byte === previousMarker[i]), 'copy changed canvas marker');
  gl.deleteTexture(canvasCopy);
  gl.deleteFramebuffer(copyCheckFbo);
  gl.deleteFramebuffer(copyReadFbo);
  gl.deleteTexture(copiedImage);
  gl.deleteTexture(subImage);

  const examine = link(`#version 300 es
precision highp float;
precision highp int;
uniform sampler2D firstColor;
uniform sampler2D secondColor;
uniform highp usampler2D inputIds;
uniform highp isampler2D signedIds;
${attachments.map((_, i) => `uniform highp usampler2D sample${i};`).join('\n')}
out vec4 color;
void main() {
  ivec2 p = ivec2(gl_FragCoord.xy);
  uint id = 4000000001u + uint(p.x + p.y * 10);
  bool inputOk = texelFetch(inputIds, p, 0).r == id &&
      texelFetch(signedIds, p, 0).r == -32768 + p.x + p.y * 10;
  bool floatOk = texelFetch(firstColor, p, 0) == vec4(1.0, 0.0, 0.0, 1.0) &&
      texelFetch(secondColor, p, 0) == (p.x == 0 ? vec4(-1.0, 0.25, 4.0, 1.0) : vec4(-2.0, 0.5, 2.0, 1.0));
  bool integerOk = true;
  ${seeds.map((seed, i) => `integerOk = integerOk && texelFetch(sample${i}, p, 0) ==
      (p.x == 0 ? uvec4(id + ${i}u, ${0x10000000 + i}u, ${0xffffffff - i}u, ${900 + i}u) :
                  uvec4(${seed.map(value => `${value}u`).join(', ')}));`).join('\n')}
  color = vec4(float(inputOk), float(floatOk), float(integerOk), 1.0);
}`);
  const resultImage = texture(gl.RGBA8, gl.UNSIGNED_BYTE, null);
  const resultFbo = gl.createFramebuffer();
  gl.bindFramebuffer(gl.FRAMEBUFFER, resultFbo);
  attach(gl.FRAMEBUFFER, 0, resultImage);
  complete(gl.FRAMEBUFFER, 'canvas blit source');
  yield;
  gl.viewport(0, 0, 2, 2);
  gl.useProgram(examine);
  bindSampler(examine, 'firstColor', 0, floatTargets[0]);
  bindSampler(examine, 'secondColor', 1, floatTargets[1]);
  bindSampler(examine, 'inputIds', 2, idImage);
  integerTargets.forEach((image, i) => bindSampler(examine, `sample${i}`, i + 3, image));
  bindSampler(examine, 'signedIds', 8, signedIdImage);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
  noError('verify float and integer attachments in the blit source');
  gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, null);
  gl.readBuffer(gl.NONE);
  gl.drawBuffers([gl.NONE]);
  gl.blitFramebuffer(0, 0, 2, 2, 0, 0, 2, 2, gl.COLOR_BUFFER_BIT, gl.NEAREST);
  noError('blit with no destination attachment is discarded');
  gl.drawBuffers([gl.BACK]);
  gl.blitFramebuffer(0, 0, 2, 2, 0, 0, 2, 2, gl.COLOR_BUFFER_BIT, gl.NEAREST);
  expectError(gl.INVALID_OPERATION, 'blit with no source attachment and an active destination');
  gl.readBuffer(gl.COLOR_ATTACHMENT0);
  gl.blitFramebuffer(-2147483648, 0, 0, 2, 0, 0, 2, 2, gl.COLOR_BUFFER_BIT, gl.NEAREST);
  expectError(gl.INVALID_VALUE, 'source width overflows a signed 32-bit integer');
  gl.colorMask(false, false, false, false);
  gl.blitFramebuffer(0, 0, 2, 2, 0, 0, canvas.width, canvas.height, gl.COLOR_BUFFER_BIT, gl.LINEAR);
  noError('scale and present through the default draw framebuffer with color writes masked');
  gl.colorMask(true, true, true, true);
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, null);
  gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, resultFbo);
  gl.clearColor(0, 0, 1, 1);
  gl.clear(gl.COLOR_BUFFER_BIT);
  gl.blitFramebuffer(-1, 0, 1, 1, 0, 0, 2, 1, gl.COLOR_BUFFER_BIT, gl.NEAREST);
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, resultFbo);
  const clipped = new Uint8Array(16);
  gl.readPixels(0, 0, 2, 2, gl.RGBA, gl.UNSIGNED_BYTE, clipped);
  noError('read clipped blit');
  check(clipped.join(',') === '0,0,255,255,255,255,255,255,0,0,255,255,0,0,255,255',
    'an out-of-bounds source leaves the corresponding destination pixels untouched');
}
// Separate link, draw and readback work across frames to respect the host budget.
const stages = mrtStages();
function runMrtStage() {
  if (!stages.next().done) setTimeout(runMrtStage, 100);
}
setTimeout(runMrtStage, 300);
