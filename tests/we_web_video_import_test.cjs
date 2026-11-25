'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { test } = require('node:test');
const { importProject } = require('../tools/import_we.cjs');

const cli = path.resolve(__dirname, '../tools/import_we.cjs');
function fixture(t) {
  const parent = fs.realpathSync(os.tmpdir());
  const scratch = fs.mkdtempSync(path.join(parent, 'we-video-test-'));
  const project = path.join(scratch, 'project');
  const out = path.join(scratch, 'wallpaper.lsw');
  fs.mkdirSync(project);
  t.after(() => {
    assert.equal(path.dirname(fs.realpathSync(scratch)), parent);
    assert(!fs.lstatSync(scratch).isSymbolicLink());
    fs.rmSync(scratch, { recursive: true });
  });
  const write = (name, content) => {
    const file = path.join(project, name);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, content);
  };
  write('project.json', JSON.stringify({ type: 'web', title: 'Video fixture', file: 'index.html' }));
  write('index.html', '<video muted loop></video>');
  return { write, out, run: options => importProject(project, { scratchRoot: scratch, ...options }),
    cli: (...args) => spawnSync(process.execPath, [cli, project, '--out', out, ...args], { encoding: 'utf8' }) };
}
function ffmpeg(args, input) {
  const windows = process.platform === 'win32';
  const result = spawnSync(windows ? 'wsl.exe' : 'ffmpeg', windows ? ['--exec', 'ffmpeg', ...args] : args, {
    input, maxBuffer: 1024 * 1024, timeout: 10000, windowsHide: true,
  });
  assert.equal(result.status, 0, String(result.stderr || result.error));
  return result.stdout;
}

test('opt-in packages consecutive JPEG frames, preserves a slower cadence and composes with WebGL', t => {
  const f = fixture(t);
  const clip = ffmpeg(['-v', 'error', '-nostdin', '-f', 'lavfi', '-i', 'testsrc2=size=24x48:rate=24000/1001',
    '-frames:v', '6', '-c:v', 'mpeg4', '-threads:v', '1', '-movflags', 'frag_keyframe+empty_moov', '-f', 'mp4', 'pipe:1']);
  f.write('clips/é.mp4', clip);
  f.write('clips/copy.M4V', clip);
  const rotated = ffmpeg(['-v', 'error', '-nostdin', '-display_rotation:v:0', '90', '-i', 'pipe:0',
    '-c:v', 'copy', '-movflags', 'frag_keyframe+empty_moov', '-f', 'mp4', 'pipe:1'], clip);
  f.write('clips/rotated.mp4', rotated);
  f.write('example.json', '{}');
  assert.equal(f.run().manifest.web.media, undefined);
  const result = f.run({ webVideo: true });
  const { bundle, manifest, report } = result;
  assert.equal(manifest.version, 44);
  assert.equal(report.webMedia.jpegQuality, 7);
  assert.deepEqual(manifest.web.media.map(({ name }) => name), ['clips/copy.M4V', 'clips/rotated.mp4', 'clips/é.mp4']);
  assert.deepEqual(manifest.web.resources, [{ name: 'example.json', type: 'application/json', text: '{}' }]);
  const payloadBase = 12 + bundle.readUInt32LE(8);
  let offset = manifest.assets.reduce((end, asset) => Math.max(end, asset.offset + asset.length), 0);
  for (const media of manifest.web.media) {
    const [width, height] = media.name === 'clips/rotated.mp4' ? [48, 24] : [24, 48];
    assert.deepEqual([media.width, media.height, media.videoWidth, media.videoHeight, media.fps, media.frames.length],
      [width, height, width, height, 24000 / 1001, 6]);
    assert.equal(media.offset, offset);
    assert.equal(media.length, media.frames.reduce((sum, size) => sum + size, 0));
    for (const size of media.frames) {
      assert(size > 0 && size <= 1024 * 1024);
      assert.equal(bundle.readUInt16BE(payloadBase + offset), 0xffd8);
      assert.equal(bundle.readUInt16BE(payloadBase + offset + size - 2), 0xffd9);
      offset += size;
    }
  }
  assert.equal(payloadBase + offset, bundle.length);
  assert.equal(report.files.find(file => file.name === 'clips/é.mp4').length, clip.length);
  const packed = f.cli('--web-video', '--webgl');
  assert.equal(packed.status, 0, packed.stderr);
  const gpu = f.run({ webVideo: true, webgl: true });
  assert.equal(gpu.manifest.web.context, 'webgl2');
  assert.equal(gpu.manifest.version, 44);
  assert.deepEqual(fs.readFileSync(f.out), gpu.bundle);
});

test('rejects empty, excessive, invalid and scene video opt-in', t => {
  const f = fixture(t);
  assert.throws(() => f.run({ webVideo: 'true' }), /webVideo must be boolean/);
  assert.throws(() => f.run({ webVideo: true }), /requires a project-local MP4/);
  f.write('broken.webm', 'malformed clip');
  assert.equal(f.run().manifest.web.media, undefined);
  assert.throws(() => f.run({ webVideo: true }), /ffprobe video processing failed for broken.webm/);
  for (let i = 0; i < 64; ++i) f.write('clips/' + i + '.ogv', 'too many clips');
  assert.throws(() => f.run({ webVideo: true }), /64 clip limit/);
  const rejected = f.cli('--web-video');
  assert.equal(rejected.status, 1);
  assert(!fs.existsSync(f.out));
  f.write('project.json', JSON.stringify({ type: 'scene', file: 'scene.json' }));
  assert.throws(() => f.run({ webVideo: true }), /Web video is supported only for web projects/);
});
