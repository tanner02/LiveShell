'use strict';

const canvas = document.getElementById('surface');
const gl = canvas.getContext('webgl');
if (!gl) throw new Error('WebGL 1 context unavailable');

function compile(type, source) {
  const shader = gl.createShader(type);
  gl.shaderSource(shader, source);
  gl.compileShader(shader);
  if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
    throw new Error(`Video texture shader compilation failed: ${gl.getShaderInfoLog(shader)}`);
  }
  return shader;
}

const vertex = compile(gl.VERTEX_SHADER, `
attribute vec2 position;
varying mediump vec2 uv;
void main() {
  uv = position * 0.5 + 0.5;
  gl_Position = vec4(position, 0.0, 1.0);
}`);
const fragment = compile(gl.FRAGMENT_SHADER, `
precision mediump float;
varying mediump vec2 uv;
uniform sampler2D frame;
void main() {
  vec3 color = texture2D(frame, uv).rgb;
  gl_FragColor = vec4(color.bgr, 1.0);
}`);
const program = gl.createProgram();
gl.attachShader(program, vertex);
gl.attachShader(program, fragment);
gl.linkProgram(program);
if (!gl.getProgramParameter(program, gl.LINK_STATUS)) {
  throw new Error(`Video texture program linking failed: ${gl.getProgramInfoLog(program)}`);
}
gl.deleteShader(vertex);
gl.deleteShader(fragment);
gl.useProgram(program);

const positions = gl.createBuffer();
gl.bindBuffer(gl.ARRAY_BUFFER, positions);
gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 1, -1, -1, 1, 1, 1]), gl.STATIC_DRAW);
const position = gl.getAttribLocation(program, 'position');
gl.vertexAttribPointer(position, 2, gl.FLOAT, false, 0, 0);
gl.enableVertexAttribArray(position);

gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
gl.uniform1i(gl.getUniformLocation(program, 'frame'), 0);
gl.disable(gl.DITHER);
gl.viewport(0, 0, canvas.width, canvas.height);

const video = document.createElement('video');
gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, video);
const unreadyError = gl.getError();
if (unreadyError !== gl.INVALID_VALUE) {
  throw new Error(`Unready video expected INVALID_VALUE, got ${unreadyError}`);
}
video.src = 'frames.mp4';
const pixel = new Uint8Array(4);
const preview = document.createElement('canvas');
preview.width = preview.height = 1;
const previewContext = preview.getContext('2d');

function expectFrame(label, expected) {
  gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  gl.readPixels(canvas.width / 2, canvas.height / 2, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixel);
  const error = gl.getError();
  if (error !== gl.NO_ERROR || !pixel.every((value, i) => Math.abs(value - expected[i]) <= 12)) {
    throw new Error(`${label} expected ${expected}, got ${pixel} with GL error ${error}`);
  }
}
function expectCanvasFrame(expected) {
  previewContext.drawImage(video, 0, 0, 1, 1);
  const rgba = previewContext.getImageData(0, 0, 1, 1).data;
  if (!rgba.every((value, i) => Math.abs(value - expected[i]) <= 12))
    throw new Error(`Canvas video draw expected ${expected}, got ${rgba}`);
}

function firstFrame(ms) {
  if (video.error || ms > 4000) throw new Error('Bundled video failed to load');
  if (video.readyState < video.HAVE_CURRENT_DATA) {
    requestAnimationFrame(firstFrame);
    return;
  }
  video.currentTime = 0.125;
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, video);
  expectFrame('texImage2D', [0, 0, 255, 255]);
  expectCanvasFrame([255, 0, 0, 255]);
  video.play();
  const updateTime = ms + 500;
  function secondFrame(time) {
    if (time < updateTime) {
      requestAnimationFrame(secondFrame);
      return;
    }
    if (video.paused || video.currentTime < 0.5) throw new Error('Video playback clock did not advance');
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, gl.RGBA, gl.UNSIGNED_BYTE, video);
    expectFrame('texSubImage2D during playback', [0, 255, 0, 255]);
    video.pause();
    video.currentTime = 0.75;
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, gl.RGBA, gl.UNSIGNED_BYTE, video);
    expectFrame('texSubImage2D after seek', [0, 255, 0, 255]);
    expectCanvasFrame([0, 255, 0, 255]);
  }
  requestAnimationFrame(secondFrame);
}

video.addEventListener('loadeddata', () => firstFrame(performance.now()), {once: true});
