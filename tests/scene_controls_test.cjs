// Exercise shipped control functions from both pages; no browser or PS5 required. GPL-3.0.
const fs = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const path = require('node:path');
for (const page of ['liveshell_page.html', 'liveshell_remote.html']) {
  const html = fs.readFileSync(path.join(__dirname, '../src', page), 'utf8');
  for (const m of html.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/g)) new vm.Script(m[1], {filename: page});
  for (const id of ['scenectl', 'scenespeed']) assert.equal((html.match(new RegExp('id="' + id + '"', 'g')) || []).length, 1);
  const calls = [], rows = [], requests = [], messages = [];
  const elements = {};
  for (const id of ['title', 'importedcontrols', 'importedcontrolsSide', 'importedcontrols-file', 'importedcontrols-select', 'importedcontrols-warnings', 'importedcontrolsSide-warnings']) {
    const attrs = {};
    elements[id] = {innerHTML: '', textContent: '', value: '', files: [], focus() {}, getAttribute(k) {return attrs[k];}, setAttribute(k, v) {attrs[k] = v;}};
  }
  function XHR() {requests.push(this);}
  XHR.prototype.open = function(method, url) {this.method = method; this.url = url;};
  XHR.prototype.setRequestHeader = function() {};
  XHR.prototype.send = function(body) {this.body = body;};
  XHR.prototype.respond = function(value, status = 200) {this.status = status; this.responseText = JSON.stringify(value); this.onload();};
  let callback, polls = 0;
  const context = vm.createContext({
    S: {animation: 2, animationspeed: 100, enabled: true, current: 'clip.mp4', videos: [{path: 'clip.mp4', name: 'clip.mp4'}]},
    busy: false,
    get(url, cb) {calls.push(url); callback = cb;},
    act(url) {calls.push(url);},
    poll() {polls++;}, toast(message) {messages.push(message);}, bare: x => x, nice: x => x,
    $(id) {return elements[id] || null;}, XMLHttpRequest: XHR,
    segRow(...args) {rows.push(args);}
  });
  const start = html.indexOf('var SCENES=');
  const end = html.indexOf('var TINTS=', start);
  assert.ok(start > 0 && end > start);
  vm.runInContext(html.slice(start, end), context);
  vm.runInContext(html.match(/function esc\(s\)\{[^\n]+/)[0], context);
  context.sceneControls();
  assert.equal(requests.length, 1, 'content list fetched on first render');
  assert.equal(requests[0].url, '/api/content');
  const evil = 'bundle\"<img src=x>.lsw';
  requests[0].respond({items: [{name: evil, title: '<script>alert(1)</script>', type: '<b>web</b>', warnings: ['<img onerror=bad>', 'Unsupported text']}]});
  assert.ok(elements.importedcontrols.innerHTML.includes('&lt;script&gt;'));
  assert.ok(elements.importedcontrols.innerHTML.includes('&quot;&lt;img'));
  assert.ok(!elements.importedcontrols.innerHTML.includes('<script>'));
  context.sceneControls();
  assert.equal(requests.length, 1, 'poll renders do not refetch content list');
  assert.equal(rows[0][2], 2);
  assert.equal(rows[1][2], 1);
  assert.deepEqual(Array.from(rows[0][1]), ['Video', 'Aurora', 'Waves', 'Starfield', 'Imported'], 'old builds keep five scene options');
  assert.ok(!elements.importedcontrols.innerHTML.includes('GPU helper'), 'capability hint absent on old builds');
  context.sceneSet(5);
  assert.equal(calls.length, 0, 'GPU guard prevents generic API call without capability');
  assert.equal(messages.at(-1), 'GPU playback is unavailable');
  context.S.gpurenderer = true;
  const rowCount = rows.length;
  context.sceneControls();
  assert.deepEqual(Array.from(rows[rowCount][1]), ['Video', 'Aurora', 'Waves', 'Starfield', 'Imported', 'Imported (GPU)']);
  assert.ok(elements.importedcontrols.innerHTML.includes('Compatibility playback continues if the GPU helper is closed.'));
  context.sceneSet(3);
  assert.equal(calls.pop(), '/api/animation?m=3&s=100');
  assert.equal(context.busy, true);
  context.sceneSet(1);
  assert.equal(calls.length, 0, 'busy blocks duplicate mutation');
  callback({ok: true});
  assert.equal(context.busy, false);
  assert.equal(polls, 1);
  context.sceneSpeed(2);
  assert.equal(calls.pop(), '/api/animation?m=2&s=200');
  callback({ok: false, error: 'test'});
  assert.equal(context.busy, false);
  assert.equal(polls, 2);
  const name = page === 'liveshell_page.html' ? 'pick' : 'play';
  const select = html.match(new RegExp('function ' + name + '\\(n\\)\\{[^\\n]+'));
  assert.ok(select);
  vm.runInContext(select[0], context);
  context[name](0);
  assert.equal(calls.pop(), '/api/select?i=0', 'retained video can restore video mode');
  context.busy = false; context.S.animation = 0;
  context[name](0);
  assert.equal(calls.length, 0, 'already playing video remains a no-op');
  context.S.animation = 4; context.S.content = evil;
  context.sceneSet(4);
  assert.equal(requests.at(-1).url, '/api/content_select?name=' + encodeURIComponent(evil), 'imported mode uses dedicated selection endpoint');
  assert.ok(elements['importedcontrols-warnings'].textContent.includes('<img onerror=bad>'), 'warnings assigned as text');
  requests.at(-1).respond({ok: true});
  context.sceneSet(5);
  assert.equal(calls.pop(), '/api/animation?m=5&s=100', 'CPU to GPU uses generic mode endpoint without reselection');
  callback({ok: true});
  context.S.animation = 5;
  const beforeSwitch = requests.length;
  context.sceneSet(4);
  assert.equal(calls.pop(), '/api/animation?m=4&s=100', 'GPU to CPU uses generic endpoint to retain VM state');
  assert.equal(requests.length, beforeSwitch, 'backend changes do not reselect the bundle');
  callback({ok: true});
  const beforeSpeed = requests.length;
  context.sceneSpeed(2);
  assert.equal(requests.length, beforeSpeed, 'GPU imported speed does not issue a request');
  assert.equal(calls.length, 0, 'GPU imported speed cannot change the mode or timing');
  context.S.animation = 4; context.sceneSpeed(0);
  assert.equal(calls.length, 0, 'CPU imported speed cannot change timing');
  context.S.content = '';
  context.sceneSet(4);
  assert.equal(requests.length, beforeSpeed, 'missing imported selection prompts without request');
  context.sceneSet(5);
  assert.equal(requests.length, beforeSpeed, 'missing GPU imported selection prompts without request');
  assert.equal(calls.length, 0);
  assert.equal(messages.at(-1), 'Choose an imported wallpaper in Picture settings');
  context.S.animation = 5; context.S.content = evil;
  context.contentSelect(evil);
  assert.equal(requests.at(-1).url, '/api/content_select?name=' + encodeURIComponent(evil), 'GPU mode retains the same dropdown endpoint');
  requests.at(-1).respond({ok: true});
  const beforeUpload = requests.length;
  const input = elements['importedcontrols-file'];
  input.files = [{name: 'wrong.zip', size: 12}]; context.contentUpload('importedcontrols');
  input.files = [{name: 'large.lsw', size: 32 * 1024 * 1024 + 1}]; context.contentUpload('importedcontrols');
  assert.equal(requests.length, beforeUpload, 'invalid or oversized uploads rejected locally');
  input.files = [{name: 'Matrix.lsw', size: 500}];
  context.contentUpload('importedcontrols');
  assert.equal(requests.at(-1).method, 'POST');
  assert.equal(requests.at(-1).url, '/api/content_upload?name=Matrix.lsw');
  assert.equal(requests.at(-1).body, input.files[0], 'raw selected blob is uploaded');
  requests.at(-1).onerror();
  assert.equal(context.busy, false, 'upload network failure releases busy state');
  context.contentUpload('importedcontrols'); requests.at(-1).ontimeout();
  assert.equal(context.busy, false, 'upload timeout releases busy state');
  context.contentUpload('importedcontrols'); requests.at(-1).onabort();
  assert.equal(context.busy, false, 'upload cancellation releases busy state');
  const beforeDuplicateEvent = polls;
  requests.at(-1).respond({ok: true});
  assert.equal(polls, beforeDuplicateEvent, 'late success after abort cannot run upload callback again');
  context.contentUpload('importedcontrols'); requests.at(-1).respond(null, 400);
  assert.equal(context.busy, false, 'invalid server upload response handled');
  context.contentUpload('importedcontrols'); requests.at(-1).respond({ok: false, error: 'bad bundle'}, 400);
  assert.equal(messages.at(-1), 'bad bundle');
  context.contentUpload('importedcontrols'); requests.at(-1).respond({ok: true});
  assert.equal(context.busy, false);
  assert.equal(requests.at(-1).url, '/api/content', 'successful upload refreshes list');
  requests.at(-1).respond({items: []});
  if (page === 'liveshell_page.html') {
    const stateStart = html.indexOf('function stateText(){');
    const stateEnd = html.indexOf('\n}', stateStart) + 2;
    vm.runInContext(html.slice(stateStart, stateEnd), context);
    context.S.animationstatus = 'state=failed mode=4 frames=0';
    assert.equal(context.stateText(), 'Imported wallpaper could not render');
    context.S.animationstatus = 'state=rendering mode=4 frames=29';
    context.S.animation = 4;
    assert.equal(context.stateText(), 'Imported wallpaper is rendering');
    context.S.animationstatus += ' backend=gpu';
    assert.equal(context.stateText(), 'Imported wallpaper is rendering', 'CPU mode does not use backend telemetry');
    context.S.animation = 5;
    assert.equal(context.SCENES[5], 'Imported (GPU)', 'title label exists for GPU mode');
    vm.runInContext(html.match(/\$\('title'\)\.textContent=[^\n]+/)[0], context);
    assert.equal(elements.title.textContent, 'Imported (GPU)', 'actual page title handles GPU mode');
    assert.equal(context.stateText(), 'Imported wallpaper is rendering on GPU');
    context.S.animationstatus = 'state=rendering mode=5 backend=cpu frames=30';
    assert.equal(context.stateText(), 'Imported wallpaper is rendering in compatibility mode');
    context.S.animationstatus = 'state=rendering mode=5';
    assert.equal(context.stateText(), 'Imported wallpaper is rendering', 'unknown backend does not invent GPU success');
    context.S.animationstatus = 'state=paused-hidden mode=5 backend=gpu';
    assert.equal(context.stateText(), 'Imported wallpaper paused');
    context.S.animationstatus = 'state=failed-content mode=5 backend=cpu';
    assert.equal(context.stateText(), 'Imported wallpaper could not render');
  }
}
console.log('Both scene control pages pass syntax and interaction checks.');
