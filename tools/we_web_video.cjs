'use strict';
const fs = require('node:fs');
const path = require('node:path');
const { spawnSync } = require('node:child_process');
const { verifyWebProjectFile } = require('./we_web_images.cjs');

const inputLimit = 32 * 1024 * 1024, sourceLimit = 128 * 1024 * 1024;
const frameLimit = 1024 * 1024, frameCountLimit = 30000, clipCountLimit = 64;
const extensions = new Set(['.mp4', '.webm', '.m4v', '.ogv']);
const formats = 'mov,mp4,m4a,3gp,3g2,mj2,matroska,webm,ogg';
const qualities = [7, 9, 10, 13, 16, 20, 24];

function check(condition, message) {
  if (!condition) throw Error(message);
}
function within(folder, file) {
  const relative = path.relative(folder, file);
  return relative === '' || (!path.isAbsolute(relative) && relative !== '..' && !relative.startsWith('..' + path.sep));
}
function toolPath(file) {
  if (process.platform !== 'win32') return file;
  check(/^[a-z]:[\\/]/i.test(file), 'WSL video conversion requires a Windows drive path');
  return '/mnt/' + file[0].toLowerCase() + file.slice(2).replace(/\\/g, '/');
}
function run(tool, args, maxBuffer, name, mayOverflow = false) {
  const windows = process.platform === 'win32';
  const result = spawnSync(windows ? 'wsl.exe' : tool, windows ? ['--exec', tool, ...args] : args, {
    timeout: 30000, maxBuffer, windowsHide: true,
  });
  if (mayOverflow && result.error?.code === 'ENOBUFS') return null;
  check(result.status === 0, tool + ' video processing failed for ' + name + ': ' +
    String(result.stderr || result.error?.message || 'unknown error').slice(0, 300));
  return result.stdout;
}
const inputArgs = ['-max_alloc', '134217728', '-protocol_whitelist', 'file,pipe', '-format_whitelist', formats];

function ratio(raw, separator, fallback) {
  const parts = String(raw).split(separator).map(Number);
  return parts.length === 2 && parts.every(Number.isSafeInteger) && parts.every(part => part > 0)
    ? { value: parts[0] / parts[1], expression: parts.join('/') } : fallback;
}
function describe(source, name) {
  const report = run('ffprobe', ['-v', 'error', ...inputArgs, '-select_streams', 'v:0',
    '-show_entries', 'stream=width,height,avg_frame_rate,r_frame_rate,sample_aspect_ratio,duration:stream_side_data=rotation',
    '-of', 'json', source], 1024 * 1024, name);
  const stream = JSON.parse(report.toString('utf8')).streams?.[0];
  check(stream && [stream.width, stream.height].every(axis => Number.isInteger(axis) && axis > 0 && axis <= 16384) &&
    stream.width * stream.height <= 4096 * 2160, 'Unsupported video dimensions: ' + name);
  let width = stream.width * ratio(stream.sample_aspect_ratio, ':', { value: 1 }).value;
  let height = stream.height;
  const rotation = Number(stream.side_data_list?.find(item => item.rotation !== undefined)?.rotation ?? 0);
  check(Number.isInteger(rotation) && rotation % 90 === 0, 'Unsupported non-right-angle video rotation: ' + name);
  const swapped = rotation % 180 !== 0;
  if (swapped) [width, height] = [height, width];
  const videoWidth = swapped ? stream.height : stream.width;
  const videoHeight = swapped ? stream.width : stream.height;
  const scale = width >= height ? Math.min(1, 640 / width, 360 / height) : Math.min(1, 360 / width, 640 / height);
  const sourceRate = ratio(stream.avg_frame_rate, '/', ratio(stream.r_frame_rate, '/', { value: 30, expression: '30' }));
  const rate = sourceRate.value < 1 ? { value: 1, expression: '1' }
    : sourceRate.value > 30 ? { value: 30, expression: '30' } : sourceRate;
  return { width: Math.max(1, Math.round(width * scale)), height: Math.max(1, Math.round(height * scale)),
    videoWidth, videoHeight, rate, duration: Number(stream.duration) };
}

// FFmpeg's MJPEG muxer emits consecutive JPEGs. Skip length-delimited marker
// segments and scan entropy data only after SOS, honoring stuffing/restarts.
function jpegFrameLengths(bytes, width, height, name, maximum, kind) {
  const frames = [];
  let at = 0;
  const valid = condition => check(condition, 'Invalid JPEG frame data in ' + name);
  while (at < bytes.length) {
    const start = at;
    valid(at + 2 <= bytes.length && bytes.readUInt16BE(at) === 0xffd8);
    at += 2;
    let dimensions = false, scan = false, scanned = false;
    for (;;) {
      if (scan) {
        at = bytes.indexOf(0xff, at);
        valid(at >= 0);
      }
      valid(bytes[at++] === 0xff);
      while (bytes[at] === 0xff) at++;
      const marker = bytes[at++];
      if (scan && (marker === 0 || (marker >= 0xd0 && marker <= 0xd7))) continue;
      scan = false;
      if (marker === 0xd9) break;
      valid(marker >= 0xc0 && marker <= 0xfe && marker !== 0xd8 && at + 2 <= bytes.length);
      const length = bytes.readUInt16BE(at);
      valid(length >= 2 && at + length <= bytes.length);
      if (marker === 0xc0) {
        valid(!dimensions && length >= 8 && bytes[at + 2] === 8 &&
          bytes.readUInt16BE(at + 3) === height && bytes.readUInt16BE(at + 5) === width);
        dimensions = true;
      } else if (marker === 0xda) {
        valid(dimensions);
        scan = scanned = true;
      }
      at += length;
    }
    valid(dimensions && scanned && at - start <= frameLimit);
    frames.push(at - start);
    check(frames.length <= maximum, kind + ' video exceeds the total 30000 frame limit: ' + name);
  }
  check(frames.length > 0, 'No video frames decoded: ' + name);
  return frames;
}

function encodeVideos(clips, options, kind) {
  for (const quality of qualities) {
    const media = [], payload = [];
    let offset = options.start, frames = 0;
    for (const { name, source, width, height, videoWidth, videoHeight, rate, duration } of clips) {
      const remaining = frameCountLimit - frames;
      check(remaining > 0 && !(duration * rate.value > remaining + 2),
        kind + ' video exceeds the total 30000 frame limit: ' + name);
      const room = options.available - (offset - options.start);
      if (room <= 0) break;
      const data = run('ffmpeg', ['-v', 'error', '-nostdin', '-xerror', '-threads', '1', '-filter_threads', '1',
        ...inputArgs, '-i', source, '-map', '0:v:0', '-an', '-sn', '-dn',
        '-vf', `fps=${rate.expression},scale=${width}:${height}:flags=bicubic:out_color_matrix=bt601:out_range=jpeg,setsar=1`,
        '-c:v', 'mjpeg', '-threads:v', '1', '-q:v', String(quality), '-pix_fmt', 'yuvj420p',
        '-frames:v', String(remaining + 1), '-f', 'mjpeg', 'pipe:1'], room, name, true);
      if (!data) break;
      const sizes = jpegFrameLengths(data, width, height, name, remaining, kind);
      frames += sizes.length;
      media.push({ name, offset, length: data.length, width, height, videoWidth, videoHeight, fps: rate.value, frames: sizes });
      payload.push(data);
      offset += data.length;
    }
    if (media.length === clips.length && options.fits(media, offset - options.start))
      return { media, payload, quality };
  }
  return null;
}

function collectWebVideos(folder, files, io, options) {
  const discovered = files.filter(file => extensions.has(path.extname(file.name).toLowerCase()));
  check(discovered.length > 0, '--web-video requires a project-local MP4, M4V, WebM or OGV clip');
  check(discovered.length <= clipCountLimit, 'Web video exceeds the 64 clip limit');
  for (const { name } of discovered)
    check(Buffer.byteLength(name) <= 1024 && !/[#\x7f]/.test(name), 'Unsupported Web video path: ' + name);
  check(options.available > 0, 'No room for Web videos within the 32 MiB bundle budget');
  const requested = path.resolve(options.scratchRoot ?? path.join(__dirname, '..', 'work'));
  let ancestor = requested;
  while (!fs.existsSync(ancestor)) ancestor = path.dirname(ancestor);
  check(!within(folder, path.resolve(fs.realpathSync(ancestor), path.relative(ancestor, requested))),
    'Video scratch directory must be outside project root');
  fs.mkdirSync(requested, { recursive: true });
  const scratchRoot = fs.realpathSync(requested);
  check(!within(folder, scratchRoot), 'Video scratch directory must be outside project root');
  const scratch = fs.mkdtempSync(path.join(scratchRoot, 'we-web-video-'));
  const inputFiles = [];
  try {
    let sourceBytes = 0;
    const clips = discovered.map((file, index) => {
      const stat = verifyWebProjectFile(folder, file);
      check(stat.size > 0 && stat.size <= inputLimit, 'Web video input exceeds 32 MiB or is empty: ' + file.name);
      sourceBytes += stat.size;
      check(sourceBytes <= sourceLimit, 'Web video input exceeds 128 MiB total');
      const local = path.join(scratch, 'clip-' + index + path.extname(file.name).toLowerCase());
      inputFiles.push(local);
      fs.writeFileSync(local, io.read(file, inputLimit, stat), { flag: 'wx' });
      const source = toolPath(local);
      return { name: file.name, source, ...describe(source, file.name) };
    });
    const result = encodeVideos(clips, options, 'Web');
    if (result) return result;
    throw Error('Web videos exceed the 32 MiB bundle budget even at JPEG quality ' + qualities.at(-1));
  } finally {
    check(fs.realpathSync(scratch) === scratch && within(scratchRoot, scratch) && !fs.lstatSync(scratch).isSymbolicLink(),
      'Unsafe video scratch cleanup');
    for (const file of inputFiles) if (fs.existsSync(file)) fs.unlinkSync(file);
    fs.rmdirSync(scratch);
  }
}

function stageSceneVideo(scratch, name, bytes, width, height) {
  check(bytes.length > 0 && bytes.length <= inputLimit, 'Scene video input exceeds 32 MiB or is empty: ' + name);
  const local = path.join(fs.mkdtempSync(path.join(scratch, 'video-')), 'clip.mp4');
  fs.writeFileSync(local, bytes, { flag: 'wx' });
  const source = toolPath(local);
  const clip = describe(source, name);
  check(clip.videoWidth === width && clip.videoHeight === height, 'Embedded video dimensions disagree with TEX: ' + name);
  return { name, source, ...clip };
}

module.exports = { collectWebVideos, stageSceneVideo, encodeVideos };
