const surface = document.getElementById('surface');
const gl = surface.getContext('webgl2', { alpha: true, depth: true });
if (!gl || surface.getContext('2d') !== null || surface.getContext('webgl2') !== gl) {
  throw new Error('Canvas did not retain its WebGL2 context');
}
const overlay = document.getElementById('overlay').getContext('2d');
const underlay = document.getElementById('underlay').getContext('2d');
underlay.fillStyle = 'blue';
underlay.fillRect(0, 0, 320, 180);
underlay.fillStyle = 'magenta';
underlay.fillRect(0, 0, 2, 1);
underlay.fillRect(0, 179, 1, 1);

function shader(type, source) {
  const value = gl.createShader(type);
  gl.shaderSource(value, source);
  gl.compileShader(value);
  if (!gl.getShaderParameter(value, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(value));
  return value;
}

function checkShaderSourceLimits() {
  const base = '#version 300 es\nvoid main() {}\n';
  const limit = 1024 * 1024;
  const atLimit = base.padEnd(limit, ' ');
  const first = gl.createShader(gl.VERTEX_SHADER);
  const second = gl.createShader(gl.VERTEX_SHADER);
  const third = gl.createShader(gl.VERTEX_SHADER);
  gl.shaderSource(first, atLimit);
  gl.shaderSource(second, atLimit);
  if (gl.getError() !== gl.NO_ERROR || gl.getShaderSource(first) !== atLimit)
    throw new Error('1 MiB shader source was rejected');
  gl.shaderSource(third, base);
  if (gl.getError() !== gl.OUT_OF_MEMORY || gl.getShaderSource(third) !== '')
    throw new Error('2 MiB retained shader quota was not enforced');
  gl.shaderSource(first, atLimit.slice(0, -1) + 'é');
  if (gl.getError() !== gl.INVALID_VALUE || gl.getShaderSource(first) !== atLimit)
    throw new Error('Oversize UTF-8 source replaced an accepted shader');
  gl.shaderSource(first, base);
  gl.shaderSource(third, base);
  if (gl.getError() !== gl.NO_ERROR) throw new Error('Shader replacement did not release source quota');
  gl.deleteShader(second);
  gl.shaderSource(third, atLimit);
  if (gl.getError() !== gl.NO_ERROR) throw new Error('Shader deletion did not release source quota');
  gl.deleteShader(first);
  gl.deleteShader(third);
}
checkShaderSourceLimits();

function checkBufferTransfers() {
  const source = gl.createBuffer();
  const destination = gl.createBuffer();
  gl.bindBuffer(gl.COPY_READ_BUFFER, source);
  gl.bufferData(gl.COPY_READ_BUFFER, new Uint8Array([1, 2, 3, 4, 5, 6, 7, 8]), gl.STATIC_DRAW);
  gl.bindBuffer(gl.COPY_WRITE_BUFFER, destination);
  gl.bufferData(gl.COPY_WRITE_BUFFER, new Uint8Array(10).fill(99), gl.STATIC_DRAW);
  gl.copyBufferSubData(gl.COPY_READ_BUFFER, gl.COPY_WRITE_BUFFER, 1, 3, 4);
  if (gl.getError() !== gl.NO_ERROR) throw new Error('Buffer copy with byte offsets failed');

  const output = new Uint16Array(6).fill(0xffff);
  const view = output.subarray(1, 5);
  gl.getBufferSubData(gl.COPY_WRITE_BUFFER, 3, view, 1, 2);
  const bytes = new Uint8Array(output.buffer);
  if (gl.getError() !== gl.NO_ERROR ||
      bytes.join(',') !== '255,255,255,255,2,3,4,5,255,255,255,255') {
    throw new Error('Buffer readback used the wrong destination view or element range');
  }

  const raw = new Uint8Array(6).fill(255);
  const data = new DataView(raw.buffer, 1, 4);
  gl.getBufferSubData(gl.COPY_WRITE_BUFFER, 3, data, 1, 3);
  if (gl.getError() !== gl.NO_ERROR || raw.join(',') !== '255,255,2,3,4,255')
    throw new Error('DataView did not use byte offsets');
  gl.getBufferSubData(gl.COPY_WRITE_BUFFER, 9, data, 1, 3);
  if (gl.getError() !== gl.INVALID_OPERATION || raw.join(',') !== '255,255,2,3,4,255')
    throw new Error('Out-of-bounds readback changed the destination');
  gl.getBufferSubData(gl.COPY_WRITE_BUFFER, 3, data, 2, 3);
  if (gl.getError() !== gl.INVALID_VALUE || raw.join(',') !== '255,255,2,3,4,255')
    throw new Error('Out-of-bounds destination range changed bytes');
  if (gl.getBufferParameter(gl.COPY_WRITE_BUFFER, gl.BUFFER_SIZE) !== 10 ||
      gl.getBufferParameter(gl.COPY_WRITE_BUFFER, gl.BUFFER_USAGE) !== gl.STATIC_DRAW)
    throw new Error('Incorrect buffer size or usage');

  const remaining = new Uint8Array(5).fill(255);
  gl.getBufferSubData(gl.COPY_WRITE_BUFFER, 6, remaining, 1, 0);
  if (gl.getError() !== gl.NO_ERROR || remaining.join(',') !== '255,5,99,99,99') {
    throw new Error('Buffer readback did not default zero length to the rest of the destination');
  }

  gl.bindBuffer(gl.COPY_READ_BUFFER, destination);
  gl.copyBufferSubData(gl.COPY_READ_BUFFER, gl.COPY_WRITE_BUFFER, 3, 5, 4);
  if (gl.getError() !== gl.INVALID_VALUE) throw new Error('Overlapping buffer copy was accepted');

  const stored = new Uint8Array(10);
  gl.getBufferSubData(gl.COPY_READ_BUFFER, 0, stored);
  if (gl.getError() !== gl.NO_ERROR || stored.join(',') !== '99,99,99,2,3,4,5,99,99,99') {
    throw new Error('Rejected buffer copy changed the destination');
  }
  gl.deleteBuffer(source);
  gl.deleteBuffer(destination);
  gl.getBufferSubData(gl.COPY_READ_BUFFER, 0, stored);
  if (gl.getError() !== gl.INVALID_OPERATION) throw new Error('Deleted buffer remained bound');
}
checkBufferTransfers();

function checkTransformFeedback() {
  const vertex = shader(gl.VERTEX_SHADER, `#version 300 es
in vec2 inputValue;
out vec4 captured;
void main() {
  captured = vec4(inputValue, inputValue.yx + vec2(0.5, -0.5));
  gl_Position = vec4(inputValue, 0.0, 1.0);
  gl_PointSize = 1.0;
}
`);
  const fragment = shader(gl.FRAGMENT_SHADER, `#version 300 es
precision mediump float;
out vec4 pixel;
void main() { pixel = vec4(1.0); }
`);
  const program = gl.createProgram();
  gl.attachShader(program, vertex);
  gl.attachShader(program, fragment);
  gl.transformFeedbackVaryings(program, ['captured'], gl.SEPARATE_ATTRIBS);
  gl.linkProgram(program);
  if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(program));
  gl.deleteShader(vertex);
  gl.deleteShader(fragment);
  gl.useProgram(program);

  const array = gl.createVertexArray();
  gl.bindVertexArray(array);
  const input = gl.createBuffer();
  gl.bindBuffer(gl.ARRAY_BUFFER, input);
  gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([1, 2, -3, 4, 5, -6]), gl.STATIC_DRAW);
  const attribute = gl.getAttribLocation(program, 'inputValue');
  gl.vertexAttribPointer(attribute, 2, gl.FLOAT, false, 0, 0);
  gl.enableVertexAttribArray(attribute);

  const varying = gl.getTransformFeedbackVarying(program, 0);
  if (!varying || varying.name !== 'captured' || varying.size !== 1 || varying.type !== gl.FLOAT_VEC4)
    throw new Error('Incorrect transform feedback reflection');
  const feedback = gl.createTransformFeedback();
  gl.bindTransformFeedback(gl.TRANSFORM_FEEDBACK, feedback);
  if (gl.getParameter(gl.TRANSFORM_FEEDBACK_BINDING) !== feedback || !gl.isTransformFeedback(feedback))
    throw new Error('Named transform feedback binding did not resolve to its object');
  gl.enable(gl.RASTERIZER_DISCARD);
  if (gl.getError() !== gl.NO_ERROR) throw new Error('Transform feedback setup failed');
  gl.beginTransformFeedback(gl.POINTS);
  if (gl.getError() !== gl.INVALID_OPERATION) throw new Error('Missing transform feedback buffer was accepted');

  const output = gl.createBuffer();
  const captured = new Float32Array(8);
  gl.bindBufferBase(gl.TRANSFORM_FEEDBACK_BUFFER, 0, output);
  gl.bufferData(gl.TRANSFORM_FEEDBACK_BUFFER, captured.byteLength / 2, gl.STREAM_READ);
  gl.beginTransformFeedback(gl.POINTS);
  if (gl.getError() !== gl.NO_ERROR) throw new Error('Transform feedback could not begin with space for one vertex');
  gl.drawArrays(gl.POINTS, 0, 2);
  if (gl.getError() !== gl.INVALID_OPERATION) throw new Error('Undersized transform feedback buffer was accepted');
  gl.endTransformFeedback();

  const padded = new Float32Array(10).fill(99);
  gl.bufferData(gl.TRANSFORM_FEEDBACK_BUFFER, padded, gl.STREAM_READ);
  gl.bindBufferRange(gl.TRANSFORM_FEEDBACK_BUFFER, 0, output, 4, captured.byteLength);
  gl.beginTransformFeedback(gl.POINTS);
  gl.getBufferSubData(gl.TRANSFORM_FEEDBACK_BUFFER, 0, padded);
  if (gl.getError() !== gl.INVALID_OPERATION || !padded.every(value => value === 99))
    throw new Error('Readback from an active capture was accepted');
  gl.drawArrays(gl.POINTS, 0, 1);
  gl.pauseTransformFeedback();
  if (!gl.getParameter(gl.TRANSFORM_FEEDBACK_PAUSED)) throw new Error('Capture was not paused');
  gl.bindTransformFeedback(gl.TRANSFORM_FEEDBACK, null);
  gl.drawArrays(gl.POINTS, 1, 1);
  gl.bindTransformFeedback(gl.TRANSFORM_FEEDBACK, feedback);
  gl.resumeTransformFeedback();
  gl.drawArrays(gl.POINTS, 2, 1);
  if (gl.getError() !== gl.NO_ERROR) throw new Error('Valid transform feedback capture failed');
  gl.drawArrays(gl.POINTS, 0, 1);
  if (gl.getError() !== gl.INVALID_OPERATION) throw new Error('Capture ignored bytes already written');
  gl.endTransformFeedback();
  gl.getBufferSubData(gl.TRANSFORM_FEEDBACK_BUFFER, 4, captured);
  gl.getBufferSubData(gl.TRANSFORM_FEEDBACK_BUFFER, 0, padded);
  if (padded[0] !== 99 || padded[9] !== 99) throw new Error('Capture changed bytes outside its bound range');
  if (gl.getError() !== gl.NO_ERROR || captured.join(',') !== '1,2,2.5,0.5,5,-6,-5.5,4.5') {
    throw new Error('Unexpected transform feedback output: ' + captured.join(','));
  }

  gl.disable(gl.RASTERIZER_DISCARD);
  gl.bindBufferBase(gl.TRANSFORM_FEEDBACK_BUFFER, 0, null);
  gl.bindTransformFeedback(gl.TRANSFORM_FEEDBACK, null);
  gl.deleteTransformFeedback(feedback);
  if (gl.isTransformFeedback(feedback)) throw new Error('Capture remained valid after deletion');
  gl.bindVertexArray(null);
  gl.deleteVertexArray(array);
  gl.deleteBuffer(input);
  gl.deleteBuffer(output);
  gl.useProgram(null);
  gl.deleteProgram(program);
  if (gl.getError() !== gl.NO_ERROR) throw new Error('Transform feedback cleanup failed');
}
checkTransformFeedback();

const vertex = shader(gl.VERTEX_SHADER, `#version 300 es
in vec2 position;
void main() { gl_Position = vec4(position, 0.0, 1.0); }
`);
const fragment = shader(gl.FRAGMENT_SHADER, `#version 300 es
precision mediump float;
uniform vec4 tint;
out vec4 pixel;
void main() { pixel = tint; }
`);
const program = gl.createProgram();
gl.attachShader(program, vertex);
gl.attachShader(program, fragment);
gl.linkProgram(program);
if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(program));
gl.deleteShader(vertex);
gl.deleteShader(fragment);
gl.useProgram(program);
const tint = gl.getUniformLocation(program, 'tint');
if (tint === null) throw new Error('Expected active uniform');

const array = gl.createVertexArray();
gl.bindVertexArray(array);
const points = gl.createBuffer();
gl.bindBuffer(gl.ARRAY_BUFFER, points);
const positions = new Float32Array([99, 99, -1, 0, 1, 0, -1, 1, 1, 1, 99]);
const pointSource = gl.createBuffer();
gl.bindBuffer(gl.COPY_READ_BUFFER, pointSource);
gl.bufferData(gl.COPY_READ_BUFFER, positions.subarray(1), gl.STATIC_DRAW);
gl.bufferData(gl.ARRAY_BUFFER, 8 * Float32Array.BYTES_PER_ELEMENT, gl.STATIC_DRAW);
gl.copyBufferSubData(gl.COPY_READ_BUFFER, gl.ARRAY_BUFFER, Float32Array.BYTES_PER_ELEMENT,
  0, 8 * Float32Array.BYTES_PER_ELEMENT);
gl.deleteBuffer(pointSource);
const position = gl.getAttribLocation(program, 'position');
gl.vertexAttribPointer(position, 2, gl.FLOAT, false, 0, 0);
gl.enableVertexAttribArray(position);
const indices = gl.createBuffer();
const indexSource = gl.createBuffer();
gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, indexSource);
gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, new Uint16Array([0, 1, 2, 2, 1, 3]), gl.STATIC_DRAW);
gl.bindBuffer(gl.COPY_READ_BUFFER, indexSource);
gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, indices);
gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, 12, gl.STATIC_DRAW);
gl.copyBufferSubData(gl.ARRAY_BUFFER, gl.ELEMENT_ARRAY_BUFFER, 0, 0, 12);
if (gl.getError() !== gl.INVALID_OPERATION) throw new Error('Index and vertex copy was accepted');
gl.copyBufferSubData(gl.COPY_READ_BUFFER, gl.ELEMENT_ARRAY_BUFFER, 0, 0, 12);
gl.deleteBuffer(indexSource);
if (gl.getError() !== gl.NO_ERROR) throw new Error('Index buffer copy failed');

let startupComplete = false;
Promise.resolve().then(() => new Promise(resolve => setTimeout(resolve, 0)))
  .then(() => { startupComplete = true; });

function frame(ms) {
  if (!startupComplete) throw new Error('WebGL startup tasks ran after the first animation callback');
  if (ms >= 100 && ms < 200) surface.width = 320;
  gl.viewport(0, 0, 320, 180);
  gl.clearColor(0, 0, 0, 0);
  gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
  gl.uniform4f(tint, ms < 100 ? 1 : 0, ms < 100 ? 0 : 1, 0, 1);
  if (ms < 100) gl.drawElements(gl.TRIANGLES, 6, gl.UNSIGNED_SHORT, 0);
  else gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  if (gl.getError() !== gl.NO_ERROR) throw new Error('Valid WebGL2 frame rejected');
  gl.drawElements(gl.TRIANGLES, 7, gl.UNSIGNED_SHORT, 0);
  if (gl.getError() !== gl.INVALID_OPERATION) throw new Error('Index bounds validation failed');
  gl.drawArrays(gl.TRIANGLES, 0, 5);
  if (gl.getError() !== gl.INVALID_OPERATION) throw new Error('Vertex bounds validation failed');
  if (ms >= 300) {
    // Both source rectangles are inside the same solid region. Fractional
    // source coordinates at 400 ms exercise the GPU affine image path.
    const sampleX = ms < 400 ? 1 : 1.25;
    overlay.drawImage(surface, sampleX, 1, 1, 1, 2, 179, 1, 1);
    overlay.drawImage(surface, sampleX, 1, 1, 1, 4, 179, 1, 1);
    gl.uniform4f(tint, 1, 0, 0, 1);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    overlay.drawImage(surface, sampleX, 1, 1, 1, 3, 179, 1, 1);
    gl.uniform4f(tint, 0, 1, 0, 1);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  }
  overlay.fillStyle = 'yellow';
  overlay.fillRect(0, 0, 1, 1);
  requestAnimationFrame(frame);
}
requestAnimationFrame(frame);
