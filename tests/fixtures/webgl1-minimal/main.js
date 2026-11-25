'use strict';

const canvas = document.getElementById('surface');
const gl = canvas.getContext('webgl');
if (!(gl instanceof WebGLRenderingContext) ||
    (typeof WebGL2RenderingContext !== 'undefined' && gl instanceof WebGL2RenderingContext) ||
    canvas.getContext('experimental-webgl') !== gl ||
    canvas.getContext('webgl2') !== null || canvas.getContext('2d') !== null) {
  throw new Error('Expected one WebGL 1 context shared by both context names');
}
const floatPrecision = gl.getShaderPrecisionFormat(gl.FRAGMENT_SHADER, gl.HIGH_FLOAT);
const intPrecision = gl.getShaderPrecisionFormat(gl.VERTEX_SHADER, gl.MEDIUM_INT);
if (!(floatPrecision instanceof WebGLShaderPrecisionFormat) ||
    floatPrecision.precision < 16 || floatPrecision.rangeMax < 62 ||
    intPrecision.precision !== 0 || intPrecision.rangeMin < 15 ||
    gl.getShaderPrecisionFormat(gl.FRAGMENT_SHADER, gl.RGBA) !== null ||
    gl.getError() !== gl.INVALID_ENUM) {
  throw new Error('Expected WebGL shader precision reporting and enum validation');
}

const vertexArrays = gl.getExtension('OES_vertex_array_object');
const instancing = gl.getExtension('ANGLE_instanced_arrays');
const derivatives = gl.getExtension('OES_standard_derivatives');
if (!vertexArrays || !instancing || !derivatives ||
    !gl.getSupportedExtensions().includes('OES_element_index_uint') ||
    gl.getExtension('oes_VERTEX_array_object') !== vertexArrays) {
  throw new Error('Expected WebGL 1 vertex arrays, instancing, uint indices, and derivatives');
}
gl.hint(derivatives.FRAGMENT_SHADER_DERIVATIVE_HINT_OES, gl.NICEST);
if (gl.getParameter(derivatives.FRAGMENT_SHADER_DERIVATIVE_HINT_OES) !== gl.NICEST)
  throw new Error('Expected the WebGL 1 derivative hint');

function compile(type, source) {
  const shader = gl.createShader(type);
  gl.shaderSource(shader, source);
  gl.compileShader(shader);
  if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
    throw new Error(`WebGL 1 shader compilation failed: ${gl.getShaderInfoLog(shader)}`);
  }
  return shader;
}

const vertex = compile(gl.VERTEX_SHADER, `
attribute vec2 position;
attribute float instanceScale;
varying mediump vec2 uv;
void main() {
  uv = position * 0.5 + 0.5;
  gl_Position = vec4(position * instanceScale, 0.0, 1.0);
}`);
const fragmentSource = `#version 100
#extension GL_OES_standard_derivatives : require
#extension GL_EXT_shader_texture_lod : require
precision mediump float;
varying mediump vec2 uv;
uniform sampler2D texture;
uniform float mirror;
uniform float lod;
void main() {
  vec2 sampleUV = vec2(mix(uv.x, 1.0 - uv.x, mirror), uv.y);
  vec4 byLevel = texture2DLodEXT(texture, sampleUV, lod);
  vec4 byGradient = texture2DGradEXT(texture, sampleUV, vec2(0.5, 0.0), vec2(0.0, 0.5));
  gl_FragColor = mix(byLevel, byGradient, mirror) * sign(dFdx(uv.x));
}`;
const disabledLodShader = gl.createShader(gl.FRAGMENT_SHADER);
gl.shaderSource(disabledLodShader, fragmentSource);
gl.compileShader(disabledLodShader);
if (gl.getShaderParameter(disabledLodShader, gl.COMPILE_STATUS)) {
  throw new Error('Expected the shader to require enabling EXT_shader_texture_lod');
}
gl.deleteShader(disabledLodShader);
gl.deleteShader(compile(gl.FRAGMENT_SHADER, `
#ifdef GL_EXT_shader_texture_lod
#extension GL_EXT_shader_texture_lod : require
#endif
precision mediump float;
void main() { gl_FragColor = vec4(1.0); }
`));

const textureLod = gl.getExtension('EXT_shader_texture_lod');
if (!textureLod || !gl.getSupportedExtensions().includes('EXT_shader_texture_lod') ||
    gl.getExtension('ext_SHADER_texture_lod') !== textureLod) {
  throw new Error('Expected the WebGL 1 shader texture LOD extension');
}
const fragment = compile(gl.FRAGMENT_SHADER, fragmentSource);
const program = gl.createProgram();
gl.attachShader(program, vertex);
gl.attachShader(program, fragment);
gl.linkProgram(program);
if (!gl.getProgramParameter(program, gl.LINK_STATUS)) {
  throw new Error(`WebGL 1 program linking failed: ${gl.getProgramInfoLog(program)}`);
}
const attributeCount = gl.getProgramParameter(program, gl.ACTIVE_ATTRIBUTES);
const activeAttributes = Array.from({length: attributeCount}, (_, index) => gl.getActiveAttrib(program, index));
if (attributeCount !== 2 ||
    !activeAttributes.some(info => info.name === 'position' && info.size === 1 && info.type === gl.FLOAT_VEC2) ||
    !activeAttributes.some(info => info.name === 'instanceScale' && info.size === 1 && info.type === gl.FLOAT) ||
    gl.getActiveAttrib(program, attributeCount) !== null || gl.getError() !== gl.INVALID_VALUE) {
  throw new Error('Expected linked program attribute reflection');
}
gl.deleteShader(vertex);
gl.deleteShader(fragment);
gl.useProgram(program);

const vertexArray = vertexArrays.createVertexArrayOES();
vertexArrays.bindVertexArrayOES(vertexArray);
if (!vertexArrays.isVertexArrayOES(vertexArray) ||
    gl.getParameter(vertexArrays.VERTEX_ARRAY_BINDING_OES) !== vertexArray) {
  throw new Error('Expected the bound WebGL 1 vertex array');
}

const positions = gl.createBuffer();
gl.bindBuffer(gl.ARRAY_BUFFER, positions);
gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 1, -1, -1, 1, 1, 1]), gl.STATIC_DRAW);
const position = gl.getAttribLocation(program, 'position');
gl.vertexAttribPointer(position, 2, gl.FLOAT, false, 0, 0);
gl.enableVertexAttribArray(position);

const instanceScales = gl.createBuffer();
gl.bindBuffer(gl.ARRAY_BUFFER, instanceScales);
gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([1]), gl.STATIC_DRAW);
const instanceScale = gl.getAttribLocation(program, 'instanceScale');
gl.vertexAttribPointer(instanceScale, 1, gl.FLOAT, false, 0, 0);
gl.enableVertexAttribArray(instanceScale);
instancing.vertexAttribDivisorANGLE(instanceScale, 1);
if (gl.getVertexAttrib(instanceScale, instancing.VERTEX_ATTRIB_ARRAY_DIVISOR_ANGLE) !== 1)
  throw new Error('Expected the instanced attribute divisor');

const indexBuffer = gl.createBuffer();
gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, indexBuffer);
gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, new Uint32Array([0, 1, 2, 3]), gl.STATIC_DRAW);
gl.drawElements(gl.TRIANGLE_STRIP, 4, gl.UNSIGNED_INT, 0);
if (gl.getError() !== gl.INVALID_ENUM || !gl.getExtension('OES_element_index_uint'))
  throw new Error('Expected 32-bit indices to require the WebGL 1 extension');
vertexArrays.bindVertexArrayOES(null);

const red = [255, 0, 0, 255];
const green = [0, 255, 0, 255];
const blue = [0, 0, 255, 255];
const yellow = [255, 255, 0, 255];
gl.activeTexture(gl.TEXTURE0);
gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
if (gl.getParameter(0x84ff) !== null || gl.getError() !== gl.INVALID_ENUM) {
  throw new Error('Expected the anisotropy limit to require extension negotiation');
}
const anisotropy = gl.getExtension('EXT_texture_filter_anisotropic');
if (!anisotropy || !gl.getSupportedExtensions().includes('EXT_texture_filter_anisotropic') ||
    gl.getExtension('ext_TEXTURE_filter_anisotropic') !== anisotropy ||
    gl.getParameter(anisotropy.MAX_TEXTURE_MAX_ANISOTROPY_EXT) < 2) {
  throw new Error('Expected the texture anisotropy extension on the test driver');
}
const anisotropyParam = anisotropy.TEXTURE_MAX_ANISOTROPY_EXT;
gl.texParameterf(gl.TEXTURE_2D, anisotropyParam, 1.5);
if (gl.getTexParameter(gl.TEXTURE_2D, anisotropyParam) !== 1.5) {
  throw new Error('Expected fractional texture anisotropy');
}
gl.texParameteri(gl.TEXTURE_2D, anisotropyParam, 1);
gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST_MIPMAP_NEAREST);
gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
const source = new ImageData(new Uint8ClampedArray([...red, ...green, ...blue, ...yellow]), 2, 2);
const black = [0, 0, 0, 255];
const base = new Uint8Array(4 * 4 * 4);
for (let offset = 0; offset < base.length; offset += 4) base.set(black, offset);
gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 4, 4, 0, gl.RGBA, gl.UNSIGNED_BYTE, base);
gl.texImage2D(gl.TEXTURE_2D, 1, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, source);
gl.texImage2D(gl.TEXTURE_2D, 2, gl.RGBA, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(black));
gl.uniform1i(gl.getUniformLocation(program, 'texture'), 0);
const mirror = gl.getUniformLocation(program, 'mirror');
const lod = gl.getUniformLocation(program, 'lod');
gl.uniform1f(lod, 1);
gl.disable(gl.DITHER);

const pixel = new Uint8Array(4);
function expectPixel(x, y, expected, tolerance = 0) {
  gl.readPixels(x, y, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixel);
  const error = gl.getError();
  if (error !== gl.NO_ERROR || !pixel.every((value, i) => {
    const channel = expected[i];
    return channel === 0 || channel === 255 ? value === channel : Math.abs(value - channel) <= tolerance;
  })) {
    throw new Error(`Pixel (${x}, ${y}) expected ${expected}, got ${pixel} with GL error ${error}`);
  }
}

function testLegacyMaskTextures() {
  const sourceTexture = gl.getParameter(gl.TEXTURE_BINDING_2D);
  const viewport = gl.getParameter(gl.VIEWPORT);
  const unpackAlignment = gl.getParameter(gl.UNPACK_ALIGNMENT);
  const framebuffer = gl.createFramebuffer();
  const colorTexture = gl.createTexture();
  const maskTexture = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, colorTexture);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 2, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
  gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, colorTexture, 0);
  if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE) {
    throw new Error('Expected an RGBA framebuffer for WebGL 1 mask sampling');
  }

  gl.bindTexture(gl.TEXTURE_2D, maskTexture);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.viewport(0, 0, 2, 2);
  gl.uniform1f(lod, 0);
  vertexArrays.bindVertexArrayOES(vertexArray);
  function expectMask(expected) {
    instancing.drawElementsInstancedANGLE(gl.TRIANGLE_STRIP, 4, gl.UNSIGNED_INT, 0, 1);
    expected.forEach((rgba, i) => expectPixel(i % 2, Math.floor(i / 2), rgba));
  }

  const alpha = a => [0, 0, 0, a];
  const luminanceAlpha = (l, a = 255) => [l, l, l, a];
  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 8);
  // Each first row is padded to 8 bytes. The last row ends at its final texel.
  const singleChannel = new Uint8Array([19, 53, 255, 255, 255, 255, 255, 255, 101, 179]);
  const twoChannels = new Uint8Array([19, 23, 53, 67, 255, 255, 255, 255, 101, 113, 179, 191]);
  for (const [format, data, zero, expected] of [
    [gl.ALPHA, singleChannel, alpha(0), [alpha(19), alpha(53), alpha(101), alpha(179)]],
    [gl.LUMINANCE, singleChannel, luminanceAlpha(0),
      [luminanceAlpha(19), luminanceAlpha(53), luminanceAlpha(101), luminanceAlpha(179)]],
    [gl.LUMINANCE_ALPHA, twoChannels, luminanceAlpha(0, 0),
      [luminanceAlpha(19, 23), luminanceAlpha(53, 67), luminanceAlpha(101, 113), luminanceAlpha(179, 191)]],
  ]) {
    gl.texImage2D(gl.TEXTURE_2D, 0, format, 2, 2, 0, format, gl.UNSIGNED_BYTE, null);
    expectMask([zero, zero, zero, zero]);
    gl.texImage2D(gl.TEXTURE_2D, 0, format, 2, 2, 0, format, gl.UNSIGNED_BYTE, data);
    expectMask(expected);
  }

  const format = gl.LUMINANCE_ALPHA;
  const image = new ImageData(new Uint8ClampedArray([
    61, 31, 197, 211, 61, 31, 197, 211,
    61, 31, 197, 211, 61, 31, 197, 211,
  ]), 2, 2);
  const original = luminanceAlpha(61, 211);
  gl.texImage2D(gl.TEXTURE_2D, 0, format, format, gl.UNSIGNED_BYTE, image);
  expectMask([original, original, original, original]);
  gl.generateMipmap(gl.TEXTURE_2D);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST_MIPMAP_NEAREST);
  gl.uniform1f(lod, 1);
  expectMask([original, original, original, original]);

  const patch = new ImageData(new Uint8ClampedArray([149, 149, 149, 97]), 1, 1);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, format, gl.UNSIGNED_BYTE, patch);
  gl.uniform1f(lod, 0);
  expectMask([original, luminanceAlpha(149, 97), original, original]);
  const paddedPatch = new Uint8Array([177, 71, 0, 0, 0, 0, 0, 0, 94, 211]);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 1, 2, format, gl.UNSIGNED_BYTE, paddedPatch);
  expectMask([luminanceAlpha(177, 71), luminanceAlpha(149, 97), luminanceAlpha(94, 211), original]);

  gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, true);
  gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, true);
  const flippedPatch = new ImageData(new Uint8ClampedArray([100, 2, 3, 128, 160, 4, 5, 64]), 1, 2);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, format, gl.UNSIGNED_BYTE, flippedPatch);
  gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
  gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false);
  expectMask([luminanceAlpha(177, 71), luminanceAlpha(40, 64), luminanceAlpha(94, 211), luminanceAlpha(50, 128)]);

  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, maskTexture, 0);
  if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_INCOMPLETE_ATTACHMENT) {
    throw new Error('Expected a legacy mask texture to be color-sampleable only');
  }

  gl.pixelStorei(gl.UNPACK_ALIGNMENT, unpackAlignment);
  gl.uniform1f(lod, 1);
  vertexArrays.bindVertexArrayOES(null);
  gl.viewport(...viewport);
  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  gl.bindTexture(gl.TEXTURE_2D, sourceTexture);
  gl.deleteFramebuffer(framebuffer);
  gl.deleteTexture(maskTexture);
  gl.deleteTexture(colorTexture);
}

function testPackedColorTextures() {
  const sourceTexture = gl.getParameter(gl.TEXTURE_BINDING_2D);
  const viewport = gl.getParameter(gl.VIEWPORT);
  const unpackAlignment = gl.getParameter(gl.UNPACK_ALIGNMENT);
  const framebuffer = gl.createFramebuffer();
  const colorTexture = gl.createTexture();
  const packedTexture = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, colorTexture);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 2, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
  gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
  gl.bindTexture(gl.TEXTURE_2D, packedTexture);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST_MIPMAP_NEAREST);
  gl.viewport(0, 0, 2, 2);
  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 8);
  vertexArrays.bindVertexArrayOES(vertexArray);

  function attach(texture) {
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, texture, 0);
    if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE) {
      throw new Error('Expected a complete framebuffer for packed color texture checks');
    }
  }

  function expectPackedPixels(expected) {
    instancing.drawElementsInstancedANGLE(gl.TRIANGLE_STRIP, 4, gl.UNSIGNED_INT, 0, 1);
    expected.forEach((rgba, i) => expectPixel(i % 2, Math.floor(i / 2), rgba, 1));
  }

  const magenta = [255, 0, 255, 0];
  const renderSource = new Uint8Array([...magenta, ...magenta, ...magenta, ...magenta]);
  const emptyRenderSource = new Uint8Array(renderSource.length);
  const imageSource = new ImageData(new Uint8ClampedArray([...yellow, ...yellow, ...yellow, ...yellow]), 2, 2);
  for (const [format, type, words, expected] of [
    [gl.RGB, gl.UNSIGNED_SHORT_5_6_5, [0xf800, 0x07e0, 0x001f, 0x8408],
      [red, green, blue, [132, 130, 66, 255]]],
    [gl.RGBA, gl.UNSIGNED_SHORT_4_4_4_4, [0xf008, 0x0f04, 0x00ff, 0x8427],
      [[255, 0, 0, 136], [0, 255, 0, 68], blue, [136, 68, 34, 119]]],
    [gl.RGBA, gl.UNSIGNED_SHORT_5_5_5_1, [0xf801, 0x07c0, 0x003f, 0x8200],
      [red, [0, 255, 0, 0], blue, [132, 66, 0, 0]]],
  ]) {
    attach(colorTexture);
    const [first, second, third, fourth] = words;
    // The first row is padded to 8 bytes. The last row ends at its final texel.
    const data = new Uint16Array([first, second, 0xffff, 0xffff, third, fourth]);
    gl.texImage2D(gl.TEXTURE_2D, 0, format, 2, 2, 0, format, type, data);
    gl.texImage2D(gl.TEXTURE_2D, 0, format, 2, 2, 0, format, type, new Uint8Array(12));
    if (gl.getError() !== gl.INVALID_OPERATION) {
      throw new Error('Expected packed color uploads to require Uint16Array');
    }
    gl.texImage2D(gl.TEXTURE_2D, 1, format, 1, 1, 0, format, type, null);
    gl.uniform1f(lod, 1);
    const zero = format === gl.RGB ? black : [0, 0, 0, 0];
    expectPackedPixels([zero, zero, zero, zero]);

    gl.uniform1f(lod, 0);
    expectPackedPixels(expected);
    const patch = new Uint16Array([fourth, 0xffff, 0xffff, 0xffff, first]);
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, 1, 2, format, type, patch);
    expectPackedPixels([expected[0], expected[3], expected[2], expected[0]]);

    attach(packedTexture);
    gl.bindTexture(gl.TEXTURE_2D, colorTexture);
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 2, 2, gl.RGBA, gl.UNSIGNED_BYTE, renderSource);
    instancing.drawElementsInstancedANGLE(gl.TRIANGLE_STRIP, 4, gl.UNSIGNED_INT, 0, 1);
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 2, 2, gl.RGBA, gl.UNSIGNED_BYTE, emptyRenderSource);
    attach(colorTexture);
    gl.bindTexture(gl.TEXTURE_2D, packedTexture);
    const rendered = format === gl.RGB ? [255, 0, 255, 255] : magenta;
    expectPackedPixels([rendered, rendered, rendered, rendered]);

    gl.texImage2D(gl.TEXTURE_2D, 0, format, format, type, imageSource);
    gl.generateMipmap(gl.TEXTURE_2D);
    gl.uniform1f(lod, 1);
    expectPackedPixels([yellow, yellow, yellow, yellow]);
  }

  gl.pixelStorei(gl.UNPACK_ALIGNMENT, unpackAlignment);
  gl.uniform1f(lod, 1);
  vertexArrays.bindVertexArrayOES(null);
  gl.viewport(...viewport);
  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  gl.bindTexture(gl.TEXTURE_2D, sourceTexture);
  gl.deleteFramebuffer(framebuffer);
  gl.deleteTexture(packedTexture);
  gl.deleteTexture(colorTexture);
}

function testFloatTextures() {
  const sourceTexture = gl.getParameter(gl.TEXTURE_BINDING_2D);
  const viewport = gl.getParameter(gl.VIEWPORT);
  const inputTexture = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, inputTexture);
  // The red channel is 2 + 2^-12, which would round to 2 in a half-float texture.
  const rangeSample = [2.000244140625, -0.5, 0.25, 1];
  const floatData = new Float32Array([...rangeSample, ...rangeSample]);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 1, 0, gl.RGBA, gl.FLOAT, floatData);
  if (gl.getError() !== gl.INVALID_ENUM) {
    throw new Error('Expected float texture uploads to require extension negotiation');
  }
  gl.clearColor(-2, 2, 4, 1);
  if (gl.getParameter(gl.COLOR_CLEAR_VALUE).join(',') !== '0,1,1,1') {
    throw new Error('Expected clamped clear-color state before float color support is enabled');
  }
  gl.clearColor(0, 0, 0, 0);

  const halfFloatType = 0x8d61;
  // These are the binary16 encodings of (2, -0.5, 0.25, 1) and (-2, 1.5, 0.75, 1).
  const halfSampleA = [0x4000, 0xb800, 0x3400, 0x3c00];
  const halfSampleB = [0xc000, 0x3e00, 0x3a00, 0x3c00];
  const halfData = new Uint16Array([...halfSampleA, ...halfSampleA]);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 1, 0, gl.RGBA, halfFloatType, halfData);
  if (gl.getError() !== gl.INVALID_ENUM) {
    throw new Error('Expected half-float texture uploads to require extension negotiation');
  }
  const halfTextures = gl.getExtension('OES_texture_half_float');
  if (!halfTextures || !gl.getSupportedExtensions().includes('OES_texture_half_float') ||
      gl.getExtension('oes_TEXTURE_half_float') !== halfTextures || halfTextures.HALF_FLOAT_OES !== halfFloatType) {
    throw new Error('Expected the WebGL 1 half-float texture extension');
  }

  const floatVertex = compile(gl.VERTEX_SHADER, `
attribute vec2 position;
varying highp vec2 uv;
void main() {
  uv = position * 0.5 + 0.5;
  gl_Position = vec4(position, 0.0, 1.0);
}`);
  const floatFragment = compile(gl.FRAGMENT_SHADER, `
#extension GL_EXT_shader_texture_lod : require
precision highp float;
varying highp vec2 uv;
uniform highp sampler2D image;
uniform bool copySample;
uniform bool centerSample;
uniform bool mipSample;
uniform bool halfSample;
void main() {
  vec2 coords = centerSample ? vec2(0.5) : uv;
  vec4 sampleColor = mipSample ? texture2DLodEXT(image, coords, 1.0) : texture2D(image, coords);
  if (copySample) gl_FragColor = sampleColor + vec4(halfSample && sampleColor.r > 0.0 ? 0.000244140625 : 0.0, 0.0, 0.0, 0.0);
  else if (all(equal(sampleColor, vec4(halfSample ? 2.0 : 2.000244140625, -0.5, 0.25, 1.0))))
    gl_FragColor = vec4(1.0, 0.0, 0.0, 1.0);
  else if (all(equal(sampleColor, vec4(-2.0, 1.5, 0.75, 1.0))))
    gl_FragColor = vec4(0.0, 1.0, 0.0, 1.0);
  else if (all(equal(sampleColor, vec4(0.0))))
    gl_FragColor = vec4(0.0, 0.0, 1.0, 1.0);
  else gl_FragColor = vec4(1.0);
}`);
  const floatProgram = gl.createProgram();
  gl.attachShader(floatProgram, floatVertex);
  gl.attachShader(floatProgram, floatFragment);
  gl.bindAttribLocation(floatProgram, position, 'position');
  gl.linkProgram(floatProgram);
  if (!gl.getProgramParameter(floatProgram, gl.LINK_STATUS)) {
    throw new Error(`WebGL 1 float texture program linking failed: ${gl.getProgramInfoLog(floatProgram)}`);
  }
  gl.deleteShader(floatVertex);
  gl.deleteShader(floatFragment);
  gl.useProgram(floatProgram);
  gl.uniform1i(gl.getUniformLocation(floatProgram, 'image'), 0);
  const copySample = gl.getUniformLocation(floatProgram, 'copySample');
  const centerSample = gl.getUniformLocation(floatProgram, 'centerSample');
  const mipSample = gl.getUniformLocation(floatProgram, 'mipSample');
  const halfSample = gl.getUniformLocation(floatProgram, 'halfSample');
  vertexArrays.bindVertexArrayOES(vertexArray);
  gl.viewport(0, 0, 2, 1);

  const framebuffer = gl.createFramebuffer();
  const colorTexture = gl.createTexture();
  const renderTexture = gl.createTexture();
  gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
  function allocate(texture, type, data) {
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 1, 0, gl.RGBA, type, data);
  }
  function attach(texture) {
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, texture, 0);
    if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE) {
      throw new Error('Expected a complete framebuffer for WebGL 1 float texture checks');
    }
  }
  function drawQuad() {
    instancing.drawElementsInstancedANGLE(gl.TRIANGLE_STRIP, 4, gl.UNSIGNED_INT, 0, 1);
  }
  function expectSamples(first, second) {
    drawQuad();
    expectPixel(0, 0, first, 1);
    expectPixel(1, 0, second, 1);
  }
  function expectFloatPixels(expected) {
    const pixels = new Float32Array(8);
    gl.readPixels(0, 0, 2, 1, gl.RGBA, gl.FLOAT, pixels);
    if (gl.getError() !== gl.NO_ERROR || !pixels.every((value, index) => value === expected[index])) {
      throw new Error(`Expected float framebuffer pixels ${expected}, got ${pixels}`);
    }
  }

  allocate(colorTexture, gl.UNSIGNED_BYTE, null);
  attach(colorTexture);
  gl.uniform1i(halfSample, 1);
  allocate(inputTexture, halfFloatType, halfData);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 1, 1, gl.RGBA, halfFloatType, new Float32Array(4));
  if (gl.getError() !== gl.INVALID_OPERATION) {
    throw new Error('Expected half-float uploads to use raw Uint16Array data');
  }
  expectSamples(red, red);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, 1, 1, gl.RGBA, halfFloatType, new Uint16Array(halfSampleB));
  expectSamples(red, green);

  allocate(renderTexture, halfFloatType, null);
  attach(renderTexture);
  if (gl.getFramebufferAttachmentParameter(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, 0x8211) !== gl.FLOAT) {
    throw new Error('Expected half-float color support to be enabled implicitly');
  }
  const halfColor = gl.getExtension('EXT_color_buffer_half_float');
  if (!halfColor || !gl.getSupportedExtensions().includes('EXT_color_buffer_half_float') ||
      gl.getExtension('ext_COLOR_buffer_half_float') !== halfColor ||
      halfColor.RGBA16F_EXT !== 0x881a || halfColor.RGB16F_EXT !== 0x881b ||
      halfColor.FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE_EXT !== 0x8211 || halfColor.UNSIGNED_NORMALIZED_EXT !== 0x8c17) {
    throw new Error('Expected half-float color-buffer extension constants');
  }
  // Adding 2^-12 to the positive red value changes it in binary32 and rounds away in binary16.
  gl.bindTexture(gl.TEXTURE_2D, inputTexture);
  gl.uniform1i(copySample, 1);
  drawQuad();
  attach(colorTexture);
  gl.bindTexture(gl.TEXTURE_2D, renderTexture);
  gl.uniform1i(copySample, 0);
  expectSamples(red, green);

  const renderbuffer = gl.createRenderbuffer();
  gl.bindRenderbuffer(gl.RENDERBUFFER, renderbuffer);
  gl.renderbufferStorage(gl.RENDERBUFFER, halfColor.RGBA16F_EXT, 2, 1);
  gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.RENDERBUFFER, renderbuffer);
  if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE ||
      gl.getFramebufferAttachmentParameter(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0,
        halfColor.FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE_EXT) !== gl.FLOAT) {
    throw new Error('Expected a complete half-float renderbuffer with floating-point components');
  }
  gl.clearColor(2, -1, 0.5, 1);
  if (gl.getParameter(gl.COLOR_CLEAR_VALUE).join(',') !== '2,-1,0.5,1') {
    throw new Error('Expected the half-float color extension to enable unclamped clears');
  }
  gl.clear(gl.COLOR_BUFFER_BIT);
  expectFloatPixels([2, -1, 0.5, 1, 2, -1, 0.5, 1]);
  gl.clearColor(0, 0, 0, 0);

  attach(renderTexture);
  gl.bindTexture(gl.TEXTURE_2D, inputTexture);
  gl.uniform1i(halfSample, 0);
  gl.uniform1i(copySample, 1);
  for (const [format, data, expected] of [
    [gl.ALPHA, [0x4000, 0xbc00], [0, 0, 0, 2, 0, 0, 0, -1]],
    [gl.LUMINANCE, [0x4000, 0xbc00], [2, 2, 2, 1, -1, -1, -1, 1]],
    [gl.LUMINANCE_ALPHA, [0x4000, 0xbc00, 0xc000, 0x4200], [2, 2, 2, -1, -2, -2, -2, 3]],
    [gl.RGB, [0x4000, 0xbc00, 0x4200, 0xc000, 0x3c00, 0], [2, -1, 3, 1, -2, 1, 0, 1]],
  ]) {
    gl.texImage2D(gl.TEXTURE_2D, 0, format, 2, 1, 0, format, halfFloatType, new Uint16Array(data));
    drawQuad();
    expectFloatPixels(expected);
  }
  attach(colorTexture);
  const halfImageBytes = [61, 128, 197, 211, 3, 67, 139, 253];
  const halfImageSource = new ImageData(new Uint8ClampedArray(halfImageBytes), 2, 1);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, halfFloatType, halfImageSource);
  expectSamples(halfImageBytes.slice(0, 4), halfImageBytes.slice(4));

  gl.uniform1i(halfSample, 0);
  gl.uniform1i(copySample, 1);
  gl.uniform1i(centerSample, 1);
  allocate(inputTexture, halfFloatType, new Uint16Array([0x3c00, 0, 0, 0x3c00, 0, 0x3c00, 0, 0x3c00]));
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  expectSamples(black, black);
  const halfLinear = gl.getExtension('OES_texture_half_float_linear');
  if (!halfLinear || !gl.getSupportedExtensions().includes('OES_texture_half_float_linear') ||
      gl.getExtension('oes_TEXTURE_half_float_linear') !== halfLinear) {
    throw new Error('Expected the WebGL 1 half-float linear filtering extension');
  }
  expectSamples([128, 128, 0, 255], [128, 128, 0, 255]);
  gl.generateMipmap(gl.TEXTURE_2D);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
  gl.uniform1i(mipSample, 1);
  expectSamples([128, 128, 0, 255], [128, 128, 0, 255]);
  gl.uniform1i(mipSample, 0);
  gl.uniform1i(copySample, 0);
  gl.uniform1i(centerSample, 0);

  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 1, 0, gl.RGBA, gl.FLOAT, floatData);
  if (gl.getError() !== gl.INVALID_ENUM) {
    throw new Error('Expected full-float uploads to remain gated after enabling half-float extensions');
  }
  const floatTextures = gl.getExtension('OES_texture_float');
  if (!floatTextures || !gl.getSupportedExtensions().includes('OES_texture_float') ||
      gl.getExtension('oes_TEXTURE_float') !== floatTextures) {
    throw new Error('Expected the WebGL 1 float texture extension');
  }
  allocate(inputTexture, gl.FLOAT, null);
  expectSamples(blue, blue);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 1, 0, gl.RGBA, gl.FLOAT, floatData);
  expectSamples(red, red);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1, 0, 1, 1, gl.RGBA, gl.FLOAT,
    new Float32Array([-2, 1.5, 0.75, 1]));
  expectSamples(red, green);

  // Copy the unbounded samples into the RGBA/FLOAT framebuffer and sample it back.
  allocate(renderTexture, gl.FLOAT, null);
  attach(renderTexture);
  if (gl.getFramebufferAttachmentParameter(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, 0x8211) !== gl.FLOAT) {
    throw new Error('Expected OES_texture_float to enable supported float color attachments implicitly');
  }
  const floatColor = gl.getExtension('WEBGL_color_buffer_float');
  if (!floatColor || !gl.getSupportedExtensions().includes('WEBGL_color_buffer_float') ||
      floatColor.RGBA32F_EXT !== 0x8814 || floatColor.FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE_EXT !== 0x8211 ||
      floatColor.UNSIGNED_NORMALIZED_EXT !== 0x8c17) {
    throw new Error('Expected float color-buffer extension constants');
  }
  gl.clearColor(-2, 2, 4, 1);
  if (gl.getParameter(gl.COLOR_CLEAR_VALUE).join(',') !== '-2,2,4,1') {
    throw new Error('Expected unclamped clear-color state after float color support is enabled');
  }
  gl.clear(gl.COLOR_BUFFER_BIT);
  expectFloatPixels([-2, 2, 4, 1, -2, 2, 4, 1]);
  gl.clearColor(0, 0, 0, 0);
  gl.bindTexture(gl.TEXTURE_2D, inputTexture);
  gl.uniform1i(copySample, 1);
  drawQuad();
  attach(colorTexture);
  gl.bindTexture(gl.TEXTURE_2D, renderTexture);
  gl.uniform1i(copySample, 0);
  expectSamples(red, green);
  if (gl.getFramebufferAttachmentParameter(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0,
      floatColor.FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE_EXT) !== floatColor.UNSIGNED_NORMALIZED_EXT) {
    throw new Error('Expected normalized color-buffer component query');
  }

  gl.bindTexture(gl.TEXTURE_2D, inputTexture);
  const byteSamples = [61, 128, 197, 211, 3, 67, 139, 253];
  const image = new ImageData(new Uint8ClampedArray(byteSamples), 2, 1);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.FLOAT, image);
  gl.uniform1i(copySample, 1);
  expectSamples(byteSamples.slice(0, 4), byteSamples.slice(4));

  attach(renderTexture);
  for (const [format, data, expected] of [
    [gl.ALPHA, [2, -1], [0, 0, 0, 2, 0, 0, 0, -1]],
    [gl.LUMINANCE, [2, -1], [2, 2, 2, 1, -1, -1, -1, 1]],
    [gl.LUMINANCE_ALPHA, [2, -1, -2, 3], [2, 2, 2, -1, -2, -2, -2, 3]],
    [gl.RGB, [2, -1, 3, -2, 1, 0], [2, -1, 3, 1, -2, 1, 0, 1]],
  ]) {
    gl.texImage2D(gl.TEXTURE_2D, 0, format, 2, 1, 0, format, gl.FLOAT, new Float32Array(data));
    drawQuad();
    expectFloatPixels(expected);
  }
  attach(colorTexture);

  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 1, 0, gl.RGBA, gl.FLOAT,
    new Float32Array([1, 0, 0, 1, 0, 1, 0, 1]));
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  gl.uniform1i(centerSample, 1);
  expectSamples(black, black);
  const linear = gl.getExtension('OES_texture_float_linear');
  if (!linear || !gl.getSupportedExtensions().includes('OES_texture_float_linear') ||
      gl.getExtension('oes_TEXTURE_float_linear') !== linear) {
    throw new Error('Expected the WebGL 1 float linear filtering extension');
  }
  expectSamples([128, 128, 0, 255], [128, 128, 0, 255]);
  gl.generateMipmap(gl.TEXTURE_2D);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
  gl.uniform1i(mipSample, 1);
  expectSamples([128, 128, 0, 255], [128, 128, 0, 255]);

  gl.bindRenderbuffer(gl.RENDERBUFFER, renderbuffer);
  gl.renderbufferStorage(gl.RENDERBUFFER, floatColor.RGBA32F_EXT, 2, 1);
  gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.RENDERBUFFER, renderbuffer);
  if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE) {
    throw new Error('Expected a complete float renderbuffer');
  }
  gl.clearColor(3, -1, 0.5, 1);
  gl.clear(gl.COLOR_BUFFER_BIT);
  expectFloatPixels([3, -1, 0.5, 1, 3, -1, 0.5, 1]);
  gl.clearColor(0, 0, 0, 0);

  vertexArrays.bindVertexArrayOES(null);
  gl.viewport(...viewport);
  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  gl.bindTexture(gl.TEXTURE_2D, sourceTexture);
  gl.useProgram(program);
  gl.deleteFramebuffer(framebuffer);
  gl.deleteRenderbuffer(renderbuffer);
  gl.deleteTexture(renderTexture);
  gl.deleteTexture(colorTexture);
  gl.deleteTexture(inputTexture);
  gl.deleteProgram(floatProgram);
}

function testFragmentDepthAndBlend() {
  const depthSource = `#version 100
#extension GL_EXT_frag_depth : require
precision mediump float;
uniform vec4 color;
uniform float fragmentDepth;
void main() {
  gl_FragColor = color;
  gl_FragDepthEXT = fragmentDepth;
}`;
  const disabledShader = gl.createShader(gl.FRAGMENT_SHADER);
  gl.shaderSource(disabledShader, depthSource);
  gl.compileShader(disabledShader);
  if (gl.getShaderParameter(disabledShader, gl.COMPILE_STATUS)) {
    throw new Error('Expected GL_EXT_frag_depth to require extension negotiation');
  }
  gl.deleteShader(disabledShader);
  const fragmentDepth = gl.getExtension('EXT_frag_depth');
  if (!fragmentDepth || !gl.getSupportedExtensions().includes('EXT_frag_depth') ||
      gl.getExtension('ext_FRAG_depth') !== fragmentDepth) {
    throw new Error('Expected the WebGL 1 fragment depth extension');
  }

  const min = 0x8007;
  const max = 0x8008;
  gl.blendEquation(min);
  if (gl.getError() !== gl.INVALID_ENUM) {
    throw new Error('Expected MIN_EXT to require extension negotiation');
  }
  gl.blendEquationSeparate(gl.FUNC_ADD, max);
  if (gl.getError() !== gl.INVALID_ENUM ||
      gl.getParameter(gl.BLEND_EQUATION_RGB) !== gl.FUNC_ADD ||
      gl.getParameter(gl.BLEND_EQUATION_ALPHA) !== gl.FUNC_ADD) {
    throw new Error('Expected MAX_EXT to require extension negotiation and preserve blend state');
  }
  const blend = gl.getExtension('EXT_blend_minmax');
  if (!blend || !gl.getSupportedExtensions().includes('EXT_blend_minmax') ||
      gl.getExtension('ext_BLEND_minmax') !== blend ||
      blend.MIN_EXT !== min || blend.MAX_EXT !== max) {
    throw new Error('Expected the WebGL 1 min/max blend extension');
  }

  const sourceTexture = gl.getParameter(gl.TEXTURE_BINDING_2D);
  const framebuffer = gl.createFramebuffer();
  const texture = gl.createTexture();
  const depth = gl.createTexture();
  gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
  gl.bindTexture(gl.TEXTURE_2D, texture);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 2, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, texture, 0);
  gl.bindTexture(gl.TEXTURE_2D, depth);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.DEPTH_COMPONENT, 2, 2, 0,
    gl.DEPTH_COMPONENT, gl.UNSIGNED_SHORT, null);
  if (gl.getError() !== gl.INVALID_ENUM) {
    throw new Error('Expected depth texture allocation to require extension negotiation');
  }
  const depthTexture = gl.getExtension('WEBGL_depth_texture');
  if (!depthTexture || !gl.getSupportedExtensions().includes('WEBGL_depth_texture') ||
      gl.getExtension('webgl_DEPTH_texture') !== depthTexture ||
      gl.getExtension('WEBKIT_WEBGL_depth_texture') !== depthTexture ||
      depthTexture.UNSIGNED_INT_24_8_WEBGL !== 0x84fa) {
    throw new Error('Expected the WebGL 1 depth texture extension');
  }
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.DEPTH_COMPONENT, 2, 2, 0,
    gl.DEPTH_COMPONENT, gl.UNSIGNED_SHORT, null);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 2, 2, gl.DEPTH_COMPONENT, gl.UNSIGNED_SHORT, new Uint16Array(4));
  if (gl.getError() !== gl.INVALID_OPERATION) {
    throw new Error('Expected WebGL 1 depth texels to be writable only through rendering');
  }
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, depth, 0);
  if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE ||
      gl.getParameter(gl.DEPTH_BITS) < 16 || gl.getParameter(gl.STENCIL_BITS) !== 0) {
    throw new Error('Expected a complete framebuffer for fragment depth and blending');
  }

  const depthVertex = compile(gl.VERTEX_SHADER, `
attribute vec2 position;
uniform float clipDepth;
void main() { gl_Position = vec4(position, clipDepth, 1.0); }
`);
  const depthFragment = compile(gl.FRAGMENT_SHADER, depthSource);
  const depthProgram = gl.createProgram();
  gl.attachShader(depthProgram, depthVertex);
  gl.attachShader(depthProgram, depthFragment);
  gl.bindAttribLocation(depthProgram, 3, 'position');
  gl.linkProgram(depthProgram);
  if (!gl.getProgramParameter(depthProgram, gl.LINK_STATUS)) {
    throw new Error(`WebGL 1 fragment depth program linking failed: ${gl.getProgramInfoLog(depthProgram)}`);
  }
  const sampleFragment = compile(gl.FRAGMENT_SHADER, `
precision mediump float;
uniform sampler2D depthImage;
void main() {
  float z = texture2D(depthImage, vec2(0.5)).r;
  gl_FragColor = (abs(z - 0.25) < 0.01) ? vec4(0.0, 0.0, 1.0, 1.0) : vec4(1.0);
}`);
  const sampleProgram = gl.createProgram();
  gl.attachShader(sampleProgram, depthVertex);
  gl.attachShader(sampleProgram, sampleFragment);
  gl.bindAttribLocation(sampleProgram, gl.getAttribLocation(depthProgram, 'position'), 'position');
  gl.linkProgram(sampleProgram);
  if (!gl.getProgramParameter(sampleProgram, gl.LINK_STATUS)) {
    throw new Error(`WebGL 1 depth sampling program linking failed: ${gl.getProgramInfoLog(sampleProgram)}`);
  }
  gl.deleteShader(sampleFragment);
  gl.deleteShader(depthVertex);
  gl.deleteShader(depthFragment);
  gl.useProgram(depthProgram);

  const depthVertexArray = vertexArrays.createVertexArrayOES();
  vertexArrays.bindVertexArrayOES(depthVertexArray);
  gl.bindBuffer(gl.ARRAY_BUFFER, positions);
  const depthPosition = gl.getAttribLocation(depthProgram, 'position');
  if (depthPosition !== 3) throw new Error('Expected the attribute binding requested before linking');
  gl.vertexAttribPointer(depthPosition, 2, gl.FLOAT, false, 0, 0);
  gl.enableVertexAttribArray(depthPosition);
  const clipDepth = gl.getUniformLocation(depthProgram, 'clipDepth');
  const authoredDepth = gl.getUniformLocation(depthProgram, 'fragmentDepth');
  const color = gl.getUniformLocation(depthProgram, 'color');
  function drawQuad(clipZ, depthValue, rgba) {
    gl.uniform1f(clipDepth, clipZ);
    gl.uniform1f(authoredDepth, depthValue);
    gl.uniform4f(color, ...rgba);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  }

  gl.viewport(0, 0, 2, 2);
  gl.enable(gl.DEPTH_TEST);
  gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
  drawQuad(0.5, 0.25, [1, 0, 0, 1]);
  drawQuad(-0.5, 0.75, [0, 1, 0, 1]);
  expectPixel(0, 0, red);
  gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
  drawQuad(-0.5, 0.75, [0, 1, 0, 1]);
  drawQuad(0.5, 0.25, [1, 0, 0, 1]);
  expectPixel(0, 0, red);
  gl.disable(gl.DEPTH_TEST);

  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, null, 0);
  gl.useProgram(sampleProgram);
  gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  expectPixel(0, 0, blue);
  gl.useProgram(depthProgram);

  gl.bindTexture(gl.TEXTURE_2D, depth);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.DEPTH_COMPONENT, 2, 2, 0,
    gl.DEPTH_COMPONENT, gl.UNSIGNED_INT, null);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, depth, 0);
  if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE ||
      gl.getParameter(gl.DEPTH_BITS) < 16 || gl.getParameter(gl.STENCIL_BITS) !== 0) {
    throw new Error('Expected depth textures allocated with UNSIGNED_INT to render');
  }
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, null, 0);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.DEPTH_STENCIL, 2, 2, 0,
    gl.DEPTH_STENCIL, depthTexture.UNSIGNED_INT_24_8_WEBGL, null);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_STENCIL_ATTACHMENT, gl.TEXTURE_2D, depth, 0);
  const packedStatus = gl.checkFramebufferStatus(gl.FRAMEBUFFER);
  const packedDepthBits = gl.getParameter(gl.DEPTH_BITS);
  const packedStencilBits = gl.getParameter(gl.STENCIL_BITS);
  const packedError = gl.getError();
  if (packedStatus !== gl.FRAMEBUFFER_COMPLETE || packedDepthBits < 24 || packedStencilBits < 8 ||
      packedError !== gl.NO_ERROR) {
    throw new Error(`Packed depth/stencil framebuffer ${packedStatus}, depth ${packedDepthBits}, stencil ${packedStencilBits}, error ${packedError}`);
  }

  function checkBlendEquation(rgb, alpha) {
    if (gl.getParameter(gl.BLEND_EQUATION) !== rgb ||
        gl.getParameter(gl.BLEND_EQUATION_RGB) !== rgb ||
        gl.getParameter(gl.BLEND_EQUATION_ALPHA) !== alpha) {
      throw new Error('Expected the current RGB and alpha blend equations');
    }
  }

  gl.blendColor(0.25, 0.5, 0.75, 1);
  const blendColor = gl.getParameter(gl.BLEND_COLOR);
  if (!(blendColor instanceof Float32Array) || blendColor.join(',') !== '0.25,0.5,0.75,1') {
    throw new Error('Expected the current constant blend color');
  }
  gl.blendColor(0, 0, 0, 0);
  gl.blendFunc(gl.ZERO, gl.ZERO);
  drawQuad(0, 0.5, [1, 1, 0, 1]);
  gl.enable(gl.BLEND);
  gl.blendEquation(blend.MIN_EXT);
  checkBlendEquation(blend.MIN_EXT, blend.MIN_EXT);
  drawQuad(0, 0.5, [0, 1, 1, 0]);
  expectPixel(0, 0, [0, 255, 0, 0]);

  gl.disable(gl.BLEND);
  drawQuad(0, 0.5, [1, 1, 0, 1]);
  gl.enable(gl.BLEND);
  gl.blendEquation(blend.MAX_EXT);
  checkBlendEquation(blend.MAX_EXT, blend.MAX_EXT);
  drawQuad(0, 0.5, [0, 1, 1, 0]);
  expectPixel(0, 0, [255, 255, 255, 255]);

  gl.disable(gl.BLEND);
  drawQuad(0, 0.5, [1, 1, 0, 1]);
  gl.enable(gl.BLEND);
  gl.blendEquationSeparate(blend.MAX_EXT, blend.MIN_EXT);
  checkBlendEquation(blend.MAX_EXT, blend.MIN_EXT);
  drawQuad(0, 0.5, [0, 1, 1, 0]);
  expectPixel(0, 0, [255, 255, 255, 0]);
  gl.disable(gl.BLEND);
  gl.blendEquation(gl.FUNC_ADD);
  gl.blendFunc(gl.ONE, gl.ZERO);

  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  gl.bindTexture(gl.TEXTURE_2D, sourceTexture);
  vertexArrays.bindVertexArrayOES(null);
  gl.bindBuffer(gl.ARRAY_BUFFER, instanceScales);
  gl.useProgram(program);
  gl.deleteFramebuffer(framebuffer);
  gl.deleteTexture(depth);
  gl.deleteTexture(texture);
  vertexArrays.deleteVertexArrayOES(depthVertexArray);
  gl.deleteProgram(depthProgram);
  gl.deleteProgram(sampleProgram);
}

function testDrawBuffers() {
  const fragmentSource = `#version 100
#extension GL_EXT_draw_buffers : require
precision mediump float;
uniform int expectedMaxDrawBuffers;
uniform bool writeFourthOutput;
void main() {
  gl_FragData[0] = vec4(float(gl_MaxDrawBuffers == expectedMaxDrawBuffers), 0.0, 0.0, 1.0);
  gl_FragData[1] = vec4(0.0, 1.0, 0.0, 1.0);
  gl_FragData[2] = vec4(0.0, 0.0, 1.0, 1.0);
  if (writeFourthOutput) gl_FragData[3] = vec4(1.0, 1.0, 0.0, 1.0);
}`;
  if (gl.getParameter(0x8824) !== null || gl.getError() !== gl.INVALID_ENUM) {
    throw new Error('Expected the draw buffer limit to require extension negotiation');
  }
  const disabledShader = gl.createShader(gl.FRAGMENT_SHADER);
  gl.shaderSource(disabledShader, fragmentSource);
  gl.compileShader(disabledShader);
  if (gl.getShaderParameter(disabledShader, gl.COMPILE_STATUS)) {
    throw new Error('Expected GL_EXT_draw_buffers to require extension negotiation');
  }
  gl.deleteShader(disabledShader);

  const ext = gl.getExtension('WEBGL_draw_buffers');
  if (!ext || !gl.getSupportedExtensions().includes('WEBGL_draw_buffers') ||
      gl.getExtension('webgl_DRAW_buffers') !== ext) {
    throw new Error('Expected the WebGL 1 draw buffers extension');
  }
  const maxDrawBuffers = gl.getParameter(ext.MAX_DRAW_BUFFERS_WEBGL);
  const maxColorAttachments = gl.getParameter(ext.MAX_COLOR_ATTACHMENTS_WEBGL);
  if (!Number.isInteger(maxDrawBuffers) || maxDrawBuffers < 4 ||
      !Number.isInteger(maxColorAttachments) || maxColorAttachments < maxDrawBuffers ||
      gl.getParameter(ext.DRAW_BUFFER0_WEBGL) !== gl.BACK ||
      gl.getParameter(ext.DRAW_BUFFER1_WEBGL) !== gl.NONE) {
    throw new Error('Expected WebGL 1 draw buffer limits and default framebuffer state');
  }

  const framebuffer = gl.createFramebuffer();
  const readFramebuffer = gl.createFramebuffer();
  const sourceTexture = gl.getParameter(gl.TEXTURE_BINDING_2D);
  gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
  const attachments = [ext.COLOR_ATTACHMENT0_WEBGL, ext.COLOR_ATTACHMENT1_WEBGL,
    ext.COLOR_ATTACHMENT2_WEBGL, ext.COLOR_ATTACHMENT3_WEBGL];
  const textures = attachments.map(attachment => {
    const texture = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 2, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, attachment, gl.TEXTURE_2D, texture, 0);
    return texture;
  });
  ext.drawBuffersWEBGL([attachments[0], attachments[0]]);
  if (gl.getError() !== gl.INVALID_OPERATION ||
      gl.getParameter(ext.DRAW_BUFFER1_WEBGL) !== gl.NONE) {
    throw new Error('Expected duplicate draw buffers to leave the framebuffer state unchanged');
  }
  ext.drawBuffersWEBGL(attachments);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, attachments[3], gl.TEXTURE_2D, textures[0], 0);
  if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_UNSUPPORTED) {
    throw new Error('Expected a framebuffer to reject the same texture image on two color attachments');
  }
  gl.framebufferTexture2D(gl.FRAMEBUFFER, attachments[3], gl.TEXTURE_2D, textures[3], 0);
  if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE ||
      !attachments.every((attachment, i) =>
        gl.getParameter(ext.DRAW_BUFFER0_WEBGL + i) === attachment) ||
      gl.getError() !== gl.NO_ERROR) {
    throw new Error('Expected a complete framebuffer with four active draw buffers');
  }

  const mrtVertex = compile(gl.VERTEX_SHADER, `
attribute vec2 position;
void main() { gl_Position = vec4(position, 0.0, 1.0); }
`);
  function link(fragmentText) {
    const shader = compile(gl.FRAGMENT_SHADER, fragmentText);
    const linked = gl.createProgram();
    gl.attachShader(linked, mrtVertex);
    gl.attachShader(linked, shader);
    gl.linkProgram(linked);
    if (!gl.getProgramParameter(linked, gl.LINK_STATUS)) {
      throw new Error(`WebGL 1 draw buffers program linking failed: ${gl.getProgramInfoLog(linked)}`);
    }
    gl.deleteShader(shader);
    return linked;
  }
  const mrtProgram = link(fragmentSource);
  const noColorProgram = link('precision mediump float; void main() {}');
  const singleColorProgram = link('precision mediump float; void main() { gl_FragColor = vec4(1.0); }');
  const broadcastProgram = link(`#extension GL_EXT_draw_buffers : require
precision mediump float;
void main() { gl_FragColor = vec4(1.0, 0.0, 1.0, 1.0); }`);
  gl.deleteShader(mrtVertex);
  const mrtVertexArray = vertexArrays.createVertexArrayOES();
  vertexArrays.bindVertexArrayOES(mrtVertexArray);
  gl.bindBuffer(gl.ARRAY_BUFFER, positions);
  const mrtPosition = gl.getAttribLocation(mrtProgram, 'position');
  gl.vertexAttribPointer(mrtPosition, 2, gl.FLOAT, false, 0, 0);
  gl.enableVertexAttribArray(mrtPosition);
  gl.useProgram(mrtProgram);
  gl.uniform1i(gl.getUniformLocation(mrtProgram, 'expectedMaxDrawBuffers'), maxDrawBuffers);
  const writeFourthOutput = gl.getUniformLocation(mrtProgram, 'writeFourthOutput');
  gl.uniform1i(writeFourthOutput, 1);
  gl.viewport(0, 0, 2, 2);
  gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  gl.useProgram(singleColorProgram);
  gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  if (gl.getError() !== gl.INVALID_OPERATION) {
    throw new Error('Expected single-color shaders to reject multiple active draw buffers');
  }
  gl.useProgram(noColorProgram);
  gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);

  gl.bindFramebuffer(gl.FRAMEBUFFER, readFramebuffer);
  if (gl.getParameter(ext.DRAW_BUFFER0_WEBGL) !== gl.COLOR_ATTACHMENT0 ||
      gl.getParameter(ext.DRAW_BUFFER1_WEBGL) !== gl.NONE) {
    throw new Error('Expected each framebuffer to retain its own draw buffers');
  }
  [red, green, blue, yellow].forEach((color, i) => {
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, textures[i], 0);
    expectPixel(0, 0, color);
  });
  gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
  gl.useProgram(mrtProgram);
  gl.uniform1i(writeFourthOutput, 0);
  gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  gl.bindFramebuffer(gl.FRAMEBUFFER, readFramebuffer);
  expectPixel(0, 0, [0, 0, 0, 0]);

  gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
  gl.useProgram(broadcastProgram);
  gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  gl.bindFramebuffer(gl.FRAMEBUFFER, readFramebuffer);
  for (const texture of textures) {
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, texture, 0);
    expectPixel(0, 0, [255, 0, 255, 255]);
  }

  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  gl.bindTexture(gl.TEXTURE_2D, sourceTexture);
  vertexArrays.bindVertexArrayOES(null);
  gl.bindBuffer(gl.ARRAY_BUFFER, instanceScales);
  gl.useProgram(program);
  gl.deleteFramebuffer(readFramebuffer);
  gl.deleteFramebuffer(framebuffer);
  textures.forEach(texture => gl.deleteTexture(texture));
  vertexArrays.deleteVertexArrayOES(mrtVertexArray);
  gl.deleteProgram(broadcastProgram);
  gl.deleteProgram(noColorProgram);
  gl.deleteProgram(singleColorProgram);
  gl.deleteProgram(mrtProgram);
}

function testS3tcTextures() {
  const sourceTexture = gl.getParameter(gl.TEXTURE_BINDING_2D);
  const viewport = gl.getParameter(gl.VIEWPORT);
  const texture = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, texture);

  const formats = [0x83f0, 0x83f1, 0x83f2, 0x83f3];
  const disabledFormats = gl.getParameter(gl.COMPRESSED_TEXTURE_FORMATS);
  // RGB565 endpoint zero is selected by every texel in these solid blocks.
  const redBlock = [0x00, 0xf8, 0, 0, 0, 0, 0, 0];
  const greenBlock = [0xe0, 0x07, 0, 0, 0, 0, 0, 0];
  gl.compressedTexImage2D(gl.TEXTURE_2D, 0, formats[0], 4, 4, 0, new Uint8Array(redBlock));
  if (!(disabledFormats instanceof Uint32Array) ||
      formats.some(format => disabledFormats.includes(format)) || gl.getError() !== gl.INVALID_ENUM) {
    throw new Error('Expected S3TC texture formats to require extension negotiation');
  }

  const ext = gl.getExtension('WEBGL_compressed_texture_s3tc');
  const enabledFormats = gl.getParameter(gl.COMPRESSED_TEXTURE_FORMATS);
  if (!ext || !gl.getSupportedExtensions().includes('WEBGL_compressed_texture_s3tc') ||
      gl.getExtension('webgl_COMPRESSED_texture_s3tc') !== ext ||
      ext.COMPRESSED_RGB_S3TC_DXT1_EXT !== formats[0] ||
      ext.COMPRESSED_RGBA_S3TC_DXT1_EXT !== formats[1] ||
      ext.COMPRESSED_RGBA_S3TC_DXT3_EXT !== formats[2] ||
      ext.COMPRESSED_RGBA_S3TC_DXT5_EXT !== formats[3] ||
      !(enabledFormats instanceof Uint32Array) ||
      !formats.every(format => enabledFormats.includes(format)) || gl.getError() !== gl.NO_ERROR) {
    throw new Error('Expected the S3TC extension and all four compressed texture formats');
  }

  const framebuffer = gl.createFramebuffer();
  const colorTexture = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, colorTexture);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 2, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
  gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, colorTexture, 0);
  if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE) {
    throw new Error('Expected an RGBA framebuffer for S3TC sampling');
  }

  gl.bindTexture(gl.TEXTURE_2D, texture);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.viewport(0, 0, 2, 2);
  gl.uniform1f(lod, 0);
  vertexArrays.bindVertexArrayOES(vertexArray);
  function expectBlocks(left, right, tolerance = 0) {
    instancing.drawElementsInstancedANGLE(gl.TRIANGLE_STRIP, 4, gl.UNSIGNED_INT, 0, 1);
    expectPixel(0, 0, left, tolerance);
    expectPixel(1, 0, right, tolerance);
  }

  const transparentBlock = [0, 0, 0, 0, 0xff, 0xff, 0xff, 0xff];
  const dxt3Block = (alphaByte, rgb) => [...Array(8).fill(alphaByte), ...rgb];
  const dxt5Block = (alpha, rgb) => [alpha, 0, 0, 0, 0, 0, 0, 0, ...rgb];
  for (const [format, initial, patch, firstColor, patchColor] of [
    [formats[0], redBlock, greenBlock, red, green],
    [formats[1], redBlock, transparentBlock, red, [0, 0, 0, 0]],
    [formats[2], dxt3Block(0x88, redBlock), dxt3Block(0x44, greenBlock), [255, 0, 0, 136], [0, 255, 0, 68]],
    [formats[3], dxt5Block(192, redBlock), dxt5Block(65, greenBlock), [255, 0, 0, 192], [0, 255, 0, 65]],
  ]) {
    const upload = new Uint8Array([...initial, ...initial]);
    gl.compressedTexImage2D(gl.TEXTURE_2D, 0, format, 8, 4, 0, upload);
    if (gl.getError() !== gl.NO_ERROR) throw new Error(`S3TC upload failed for ${format}`);
    expectBlocks(firstColor, firstColor);

    gl.compressedTexImage2D(gl.TEXTURE_2D, 0, format, 8, 4, 0, upload.subarray(1));
    if (gl.getError() !== gl.INVALID_VALUE) throw new Error(`Expected short S3TC upload rejection for ${format}`);
    const patchView = new Uint8Array([0, ...patch, 0]);
    gl.compressedTexSubImage2D(gl.TEXTURE_2D, 0, 4, 0, 4, 4, format, patchView.subarray(1));
    if (gl.getError() !== gl.INVALID_VALUE) throw new Error(`Expected long S3TC update rejection for ${format}`);
    expectBlocks(firstColor, firstColor);

    gl.compressedTexSubImage2D(gl.TEXTURE_2D, 0, 4, 0, 4, 4, format, patchView.subarray(1, -1));
    if (gl.getError() !== gl.NO_ERROR) throw new Error(`S3TC update failed for ${format}`);
    expectBlocks(firstColor, patchColor);
  }

  gl.compressedTexSubImage2D(gl.TEXTURE_2D, 0, 2, 0, 4, 4, formats[3], new Uint8Array(dxt5Block(192, redBlock)));
  if (gl.getError() !== gl.INVALID_OPERATION) throw new Error('Expected unaligned S3TC updates to fail');
  gl.compressedTexImage2D(gl.TEXTURE_2D, 0, formats[0], 3, 4, 0, new Uint8Array(redBlock));
  if (gl.getError() !== gl.INVALID_OPERATION) throw new Error('Expected an invalid S3TC base width to fail');
  const blueBlock = [0x1f, 0, 0, 0, 0, 0, 0, 0];
  gl.compressedTexImage2D(gl.TEXTURE_2D, 0, formats[0], 4, 4, 0, new Uint8Array(redBlock));
  gl.compressedTexImage2D(gl.TEXTURE_2D, 1, formats[0], 2, 2, 0, new Uint8Array(greenBlock));
  gl.compressedTexImage2D(gl.TEXTURE_2D, 2, formats[0], 1, 1, 0, new Uint8Array(blueBlock));
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST_MIPMAP_NEAREST);
  gl.uniform1f(lod, 1);
  expectBlocks(green, green);
  gl.uniform1f(lod, 2);
  expectBlocks(blue, blue);
  gl.generateMipmap(gl.TEXTURE_2D);
  if (gl.getError() !== gl.INVALID_OPERATION) throw new Error('Expected compressed mipmaps to be supplied by the project');
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, texture, 0);
  if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_INCOMPLETE_ATTACHMENT) {
    throw new Error('Expected S3TC textures to be sampling-only attachments');
  }

  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, colorTexture, 0);
  testRgtcTextures();
  gl.uniform1f(lod, 0);
  testBptcTextures(expectBlocks);

  vertexArrays.bindVertexArrayOES(null);
  gl.uniform1f(lod, 1);
  gl.viewport(...viewport);
  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  gl.bindTexture(gl.TEXTURE_2D, sourceTexture);
  gl.deleteFramebuffer(framebuffer);
  gl.deleteTexture(colorTexture);
  gl.deleteTexture(texture);
}

function testRgtcTextures() {
  const extensionName = 'EXT_texture_compression_rgtc';
  const formats = {
    COMPRESSED_RED_RGTC1_EXT: 0x8dbb,
    COMPRESSED_SIGNED_RED_RGTC1_EXT: 0x8dbc,
    COMPRESSED_RED_GREEN_RGTC2_EXT: 0x8dbd,
    COMPRESSED_SIGNED_RED_GREEN_RGTC2_EXT: 0x8dbe,
  };
  const disabledFormats = gl.getParameter(gl.COMPRESSED_TEXTURE_FORMATS);
  const ext = gl.getExtension(extensionName);
  const enabledFormats = gl.getParameter(gl.COMPRESSED_TEXTURE_FORMATS);
  if (!ext || !gl.getSupportedExtensions().includes(extensionName) ||
      gl.getExtension('ext_TEXTURE_compression_rgtc') !== ext ||
      !Object.entries(formats).every(([name, format]) =>
        ext[name] === format && !disabledFormats.includes(format) && enabledFormats.includes(format))) {
    throw new Error('Expected the RGTC extension and all four negotiated compressed texture formats');
  }

  const samplingVertex = compile(gl.VERTEX_SHADER, `
attribute vec2 position;
attribute float instanceScale;
varying mediump vec2 uv;
void main() {
  uv = position * 0.5 + 0.5;
  gl_Position = vec4(position * instanceScale, 0.0, 1.0);
}`);
  const shader = compile(gl.FRAGMENT_SHADER, `
precision mediump float;
varying mediump vec2 uv;
uniform sampler2D image;
void main() {
  vec4 sampleColor = texture2D(image, uv);
  gl_FragColor = vec4(sampleColor.rg * 0.5 + 0.5, sampleColor.ba);
}`);
  const samplingProgram = gl.createProgram();
  gl.attachShader(samplingProgram, samplingVertex);
  gl.attachShader(samplingProgram, shader);
  for (const name of ['position', 'instanceScale']) {
    gl.bindAttribLocation(samplingProgram, gl.getAttribLocation(program, name), name);
  }
  gl.linkProgram(samplingProgram);
  if (!gl.getProgramParameter(samplingProgram, gl.LINK_STATUS)) {
    throw new Error(`RGTC sampling program linking failed: ${gl.getProgramInfoLog(samplingProgram)}`);
  }
  gl.useProgram(samplingProgram);
  gl.uniform1i(gl.getUniformLocation(samplingProgram, 'image'), 0);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  // Each texel selects the first endpoint. 0x81 represents -127 for signed formats.
  const block = endpoint => [endpoint, 0, 0, 0, 0, 0, 0, 0];
  for (const [format, bytes, color] of [
    [formats.COMPRESSED_RED_RGTC1_EXT, block(255), [255, 128, 0, 255]],
    [formats.COMPRESSED_SIGNED_RED_RGTC1_EXT, block(0x81), [0, 128, 0, 255]],
    [formats.COMPRESSED_RED_GREEN_RGTC2_EXT, [...block(0), ...block(255)], [128, 255, 0, 255]],
    [formats.COMPRESSED_SIGNED_RED_GREEN_RGTC2_EXT, [...block(127), ...block(0x81)], [255, 0, 0, 255]],
  ]) {
    gl.compressedTexImage2D(gl.TEXTURE_2D, 0, format, 4, 4, 0, new Uint8Array(bytes));
    if (gl.getError() !== gl.NO_ERROR) throw new Error(`RGTC upload failed for ${format}`);
    instancing.drawElementsInstancedANGLE(gl.TRIANGLE_STRIP, 4, gl.UNSIGNED_INT, 0, 1);
    expectPixel(0, 0, color, 1);
  }
  gl.useProgram(program);
  gl.deleteProgram(samplingProgram);
  gl.deleteShader(samplingVertex);
  gl.deleteShader(shader);
}

function testBptcTextures(expectBlocks) {
  const extensionName = 'EXT_texture_compression_bptc';
  const formats = {
    COMPRESSED_RGBA_BPTC_UNORM_EXT: 0x8e8c,
    COMPRESSED_SRGB_ALPHA_BPTC_UNORM_EXT: 0x8e8d,
    COMPRESSED_RGB_BPTC_SIGNED_FLOAT_EXT: 0x8e8e,
    COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_EXT: 0x8e8f,
  };
  // Mode 6 stores two RGBA endpoints with one low bit per endpoint. The
  // endpoints match within each block, and all texel indices are zero.
  const initialBlock = [0x40, 0x10, 0x08, 0x08, 0x04, 0x83, 0xa1, 0x50, 0, 0, 0, 0, 0, 0, 0, 0];
  const patchBlock = [0x40, 0x30, 0x18, 0x06, 0x83, 0x40, 0x78, 0xbc, 1, 0, 0, 0, 0, 0, 0, 0];
  const disabledFormats = gl.getParameter(gl.COMPRESSED_TEXTURE_FORMATS);
  const linear = formats.COMPRESSED_RGBA_BPTC_UNORM_EXT;
  gl.compressedTexImage2D(gl.TEXTURE_2D, 0, linear, 4, 4, 0, new Uint8Array(initialBlock));
  if (gl.getError() !== gl.INVALID_ENUM) {
    throw new Error('Expected BPTC texture formats to require extension negotiation');
  }

  const ext = gl.getExtension(extensionName);
  const enabledFormats = gl.getParameter(gl.COMPRESSED_TEXTURE_FORMATS);
  if (!ext || !gl.getSupportedExtensions().includes(extensionName) ||
      gl.getExtension('ext_TEXTURE_compression_bptc') !== ext ||
      !(disabledFormats instanceof Uint32Array) || !(enabledFormats instanceof Uint32Array) ||
      !Object.entries(formats).every(([name, format]) =>
        ext[name] === format && !disabledFormats.includes(format) && enabledFormats.includes(format))) {
    throw new Error('Expected the BPTC extension and all four negotiated compressed texture formats');
  }

  const upload = new Uint8Array([...initialBlock, ...initialBlock]);
  const patch = new Uint8Array([0, ...patchBlock, 0]).subarray(1, -1);
  // The sRGB variant decodes RGB to linear values and preserves alpha.
  for (const [format, firstColor, patchColor, tolerance] of [
    [linear, [64, 128, 192, 160], [193, 97, 33, 121], 0],
    [formats.COMPRESSED_SRGB_ALPHA_BPTC_UNORM_EXT, [13, 55, 134, 160], [136, 30, 4, 121], 1],
  ]) {
    gl.compressedTexImage2D(gl.TEXTURE_2D, 0, format, 8, 4, 0, upload);
    if (gl.getError() !== gl.NO_ERROR) throw new Error(`BPTC upload failed for ${format}`);
    expectBlocks(firstColor, firstColor, tolerance);

    gl.compressedTexSubImage2D(gl.TEXTURE_2D, 0, 4, 0, 4, 4, format, patch);
    if (gl.getError() !== gl.NO_ERROR) throw new Error(`BPTC update failed for ${format}`);
    expectBlocks(firstColor, patchColor, tolerance);
  }
}

function draw(mirrored) {
  gl.viewport(0, 0, canvas.width, canvas.height);
  gl.uniform1f(mirror, Number(mirrored));
  vertexArrays.bindVertexArrayOES(vertexArray);
  instancing.drawElementsInstancedANGLE(gl.TRIANGLE_STRIP, 4, gl.UNSIGNED_INT, 0, 1);
  vertexArrays.bindVertexArrayOES(null);
  expectPixel(80, 45, mirrored ? green : red);
  expectPixel(240, 45, mirrored ? red : green);
  expectPixel(80, 135, mirrored ? yellow : blue);
  expectPixel(240, 135, mirrored ? blue : yellow);
}
testFragmentDepthAndBlend();
testDrawBuffers();
testLegacyMaskTextures();
testPackedColorTextures();
testFloatTextures();
testS3tcTextures();
draw(false);
const measuredBox = document.createElement('div');
measuredBox.style.width = '96px';
measuredBox.style.height = '45px';
document.body.appendChild(measuredBox);
let receivedSizes = 0;
const observer = new ResizeObserver(entries => {
  const expectedWidth = receivedSizes === 0 ? 96 : 128;
  const box = measuredBox.getBoundingClientRect();
  if (entries.length !== 1 || entries[0].target !== measuredBox ||
      entries[0].contentRect.width !== expectedWidth || entries[0].contentRect.height !== 45 ||
      entries[0].contentBoxSize[0].inlineSize !== expectedWidth ||
      box.width !== expectedWidth || box.height !== 45 || measuredBox.clientWidth !== expectedWidth) {
    throw new Error('Expected ResizeObserver to report the actual CSS box');
  }
  receivedSizes++;
});
observer.observe(measuredBox);
let widthMutationObserved = false;
const mutationObserver = new MutationObserver(records => {
  const [record] = records;
  widthMutationObserved = records.length === 1 && record.target === measuredBox &&
    record.type === 'attributes' && record.attributeName === 'style' &&
    /width:\s*96px/.test(record.oldValue) && measuredBox.style.width === '128px';
});
mutationObserver.observe(measuredBox, {attributeFilter: ['style'], attributeOldValue: true});
let changedSize = false;
function frame(ms) {
  if (ms < 100) requestAnimationFrame(frame);
  else if (!changedSize) {
    if (receivedSizes !== 1) throw new Error('Expected an initial resize notification');
    changedSize = true;
    measuredBox.style.width = '128px';
    draw(true);
    requestAnimationFrame(frame);
  } else {
    if (receivedSizes !== 2) throw new Error('Expected one notification after changing CSS width');
    if (!widthMutationObserved) throw new Error('Expected a style mutation job between active frames');
    mutationObserver.disconnect();
    observer.disconnect();
    measuredBox.remove();
  }
}
requestAnimationFrame(frame);
