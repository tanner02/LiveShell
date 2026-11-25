'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const boot = fs.readFileSync(path.join(__dirname, '../src/liveshell_web_boot.hpp'), 'utf8')
  .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const picture = { id: 'asset', width: 40, height: 20 };
let count = 0;
const context = vm.createContext({
  innerWidth: 320,
  innerHeight: 180,
  __ls_new: (width, height) => ({ id: ++count, width, height }),
  __ls_size: handle => [handle.width, handle.height],
  __ls_asset: () => picture,
});
const run = source => vm.runInContext(source, context);
run(boot);
context.__ls_configureImages('index.html', [
  { name: 'assets/tile.png', asset: 'asset', width: 40, height: 20 },
]);
context.__ls_initDom(`<html><head><style>
  .tile {
    position:absolute; left:20px; width:40px; height:20px;
    background:url(assets/tile.png) left top/40px 20px no-repeat;
    transform-origin:top left;
  }
  #move { top:30px; opacity:.95; animation:move 1s linear both }
  #delay {
    top:90px; opacity:.85; animation-name:fade; animation-duration:1s;
    animation-delay:500ms; animation-timing-function:linear; animation-fill-mode:backwards;
  }
  @keyframes move {
    from { opacity:.2; transform:translate(0px,0px) scale(1,1) }
    50% { opacity:.6; transform:translate(10px,4px) scale(1.5,1.25) }
    to { opacity:.8; transform:translate(20px,8px) scale(2,1.5) }
  }
  @keyframes fade { 0% { opacity:.3 } 100% { opacity:.7 } }
</style></head><body><div id="move" class="tile"></div><div id="delay" class="tile"></div></body></html>`);

const round = value => Math.round(value * 1e6) / 1e6;
function sample(ms, move, delayOpacity, message) {
  context.__ls_tick(ms);
  const rows = JSON.parse(JSON.stringify(context.__ls_layers()));
  assert.deepEqual(rows.map(row => row[0]), ['css-image', 'css-image'], message);
  const actual = rows.map(row => [round(row[1]), ...row[4].map(round)]);
  const [opacity, x, y, width, height] = move;
  assert.deepEqual(actual, [
    [opacity, 0, 0, 40, 20, x, y, width, height],
    [delayOpacity, 0, 0, 40, 20, 20, 90, 40, 20],
  ], message);
}

sample(0, [.2, 20, 30, 40, 20], .3, 'initial keyframes and backwards fill');
sample(250, [.4, 25, 32, 50, 22.5], .3, 'interpolation before the middle stop');
sample(500, [.6, 30, 34, 60, 25], .3, 'middle stop and the delayed animation start');
sample(750, [.7, 35, 36, 70, 27.5], .4, 'interpolation after the middle stop');
sample(1600, [.8, 40, 38, 80, 30], .85, 'forwards fill and fallback to authored opacity');

run(`
  const override = document.createElement('style');
  override.textContent = '@keyframes move {' +
    'from, to { opacity:.45; transform:translate(5px,2px) scale(1,1) }' +
    '}';
`);
sample(1600, [.8, 40, 38, 80, 30], .85, 'a detached stylesheet leaves keyframes unchanged');
run('document.head.appendChild(override)');
sample(1600, [.45, 25, 32, 40, 20], .85, 'a mounted definition takes precedence');
run('override.remove()');
sample(1600, [.8, 40, 38, 80, 30], .85, 'removal restores the earlier keyframes');

const spin = vm.createContext({
  innerWidth: 320, innerHeight: 180,
  __ls_new: (width, height) => ({ width, height }),
  __ls_size: handle => [handle.width, handle.height],
  __ls_asset: () => picture,
});
vm.runInContext(boot, spin);
spin.__ls_configureImages('index.html', [{ name: 'assets/tile.png', asset: 'asset', width: 40, height: 20 }]);
spin.__ls_initDom(`<style>
 #off { position:fixed; left:0; top:0; width:40px; height:20px;
  background:url(assets/tile.png) left top/40px 20px no-repeat; animation:fade 1s linear infinite }
 #parent { position:absolute; left:120px; top:30px; width:40px; height:40px;
  transform-origin:top left; animation:spin 1s linear infinite }
 #child { position:absolute; left:0; top:0; width:40px; height:20px; opacity:.75 !important;
  background:url(assets/tile.png) left top/40px 20px no-repeat; animation:fade 1s linear infinite }
 #outer { position:absolute; left:180px; top:80px; width:40px; height:20px; overflow:hidden }
 #inner { position:absolute; left:100px; top:0; width:40px; height:20px; overflow:hidden }
 #revealed { position:absolute; left:0; top:0; width:40px; height:20px;
  background:url(assets/tile.png) left top/40px 20px no-repeat; animation:fade 1s linear infinite }
 @keyframes fade { from { opacity:0 } to { opacity:100% } }
 @keyframes spin { from { transform:rotate(0turn) } to { transform:rotateZ(1turn) } }
</style><body><div id="off"></div><div id="parent"><div id="child"></div></div>
 <div id="outer"><div id="inner"><div id="revealed"></div></div></div></body>`);
spin.__ls_ready({});
assert.equal(spin.__ls_hasRenderStartup(), true);
spin.__ls_tick(250);
const quarterTurn = JSON.parse(JSON.stringify(spin.__ls_layers()));
assert.deepEqual(quarterTurn.map(row => row[1]), [.25,.75]);
assert.deepEqual(quarterTurn[1][5].map(value => round(value) || 0), [0,1,-1,0,150,-90]);
spin.__ls_tick(1000);
const hiddenAtLoop = JSON.parse(JSON.stringify(spin.__ls_layers()));
assert.deepEqual(hiddenAtLoop.map(row => row[1]), [.75], 'hidden raster suppresses its former fixed layer');
vm.runInContext("document.getElementById('inner').style.left='0px'",spin);
spin.__ls_tick(1100);
const revealed = JSON.parse(JSON.stringify(spin.__ls_layers()));
assert.deepEqual(revealed.map(row => round(row[1])), [.1,.75,.1], 'fully clipped images retain their animation phase');

const lists = vm.createContext({
  innerWidth: 320,
  innerHeight: 180,
  __ls_new: (width, height) => ({ width, height }),
  __ls_size: handle => [handle.width, handle.height],
  __ls_asset: () => picture,
});
vm.runInContext(boot, lists);
lists.__ls_configureImages('index.html', [{ name: 'assets/tile.png', asset: 'asset', width: 40, height: 20 }]);
lists.__ls_initDom(`<style>
  .tile { position:absolute; left:20px; width:40px; height:20px;
    background:url(assets/tile.png) left top/40px 20px no-repeat }
  #short { top:20px;
    animation:fade 1s cubic-bezier(0, 0, 1, 1) both, slide 1s linear both, cover 500ms linear 250ms }
  #long { top:60px; animation-name:none, fade, slide;
    animation-duration:1s, 2s; animation-timing-function:cubic-bezier(0, 0, 1, 1), linear;
    animation-fill-mode:both }
  #duplicate { top:100px; animation:fade 1s linear both }
  @keyframes fade { from { opacity:.2 } to { opacity:.6 } }
  @keyframes slide { from { transform:translateX(0px) } to { transform:translateX(40px) } }
  @keyframes cover { from { opacity:.8 } to { opacity:.9 } }
</style><body><div id="short" class="tile"></div><div id="long" class="tile"></div>
  <div id="duplicate" class="tile"></div></body>`);

function sampleLists(ms, expected, message) {
  lists.__ls_tick(ms);
  const rows = Array.from(lists.__ls_layers(), row => [row[0], round(row[1]), round(row[4][4])]);
  assert.deepEqual(rows, expected.map(([opacity, x]) => ['css-image', opacity, x]), message);
}

sampleLists(0, [[.2, 20], [.2, 20], [.2, 20]], 'shorthand and longhand list startup');
sampleLists(250, [[.8, 30], [.25, 30], [.3, 20]], 'later opacity starts and longhands repeat across a none slot');
vm.runInContext("document.getElementById('duplicate').style.animationName='fade, fade'", lists);
sampleLists(250, [[.8, 30], [.25, 30], [.3, 20]], 'adding a duplicate matches the existing animation to the rightmost slot');
sampleLists(500, [[.85, 40], [.3, 40], [.4, 20]], 'transform and opacity compose independently');
vm.runInContext("document.getElementById('duplicate').style.animationName='fade'", lists);
sampleLists(500, [[.85, 40], [.3, 40], [.4, 20]], 'removing a duplicate preserves the rightmost animation phase');
sampleLists(750, [[.5, 50], [.35, 50], [.5, 20]], 'earlier opacity resumes when the later animation ends without fill');
vm.runInContext("document.getElementById('long').style.animationPlayState='running, paused'", lists);
sampleLists(750, [[.5, 50], [.35, 50], [.5, 20]], 'pausing an item retains its phase');
sampleLists(1000, [[.6, 60], [.35, 60], [.6, 20]], 'a paused fade does not pause the moving item');
vm.runInContext("document.getElementById('long').style.animationPlayState='running'", lists);
sampleLists(1000, [[.6, 60], [.35, 60], [.6, 20]], 'resuming a CSS animation retains the elapsed pause');
sampleLists(1250, [[.6, 60], [.4, 60], [.6, 20]], 'each item advances on its own clock');
vm.runInContext(`
  const composed = document.createElement('style');
  composed.textContent = '@keyframes base { from { opacity:.2 } to { opacity:.6 } }' +
    '@keyframes terminal { to { opacity:1 } }';
  document.head.appendChild(composed);
  document.getElementById('duplicate').style.animation='base 1s linear both, terminal 1s linear both';
`, lists);
sampleLists(1250, [[.6, 60], [.4, 60], [.2, 20]], 'an implicit start keyframe uses the earlier active value');
sampleLists(1750, [[.6, 60], [.5, 60], [.7, 20]], 'a missing endpoint interpolates from the earlier animation');

const stepped = vm.createContext({
  innerWidth: 320,
  innerHeight: 180,
  __ls_new: (width, height) => ({ width, height }),
  __ls_size: handle => [handle.width, handle.height],
  __ls_asset: () => picture,
});
vm.runInContext(boot, stepped);
stepped.__ls_configureImages('index.html', [{ name: 'assets/tile.png', asset: 'asset', width: 40, height: 20 }]);
stepped.__ls_initDom(`<style>
  .tile { position:absolute; left:20px; width:40px; height:20px;
    background:url(assets/tile.png) left top/40px 20px no-repeat }
  #jump-start { top:10px; animation:fade 1s steps(4, jump-start) both }
  #jump-end { top:25px; animation:fade 1s steps(4, jump-end) both }
  #jump-none { top:40px; animation:fade 1s steps(4, jump-none) both }
  #jump-both { top:55px; animation:fade 1s steps(4, jump-both) both }
  #start { top:70px; animation:fade 1s step-start 250ms both }
  #end { top:85px; animation:fade 1s step-end both }
  #default { top:100px; animation:fade 1s steps(4) both }
  #keyframes { top:115px; animation:segments 1s linear both }
  #reverse { top:130px; animation:fade 1s steps(4, start) 1.5 reverse both }
  @keyframes fade { from { opacity:.2 } to { opacity:.8 } }
  @keyframes segments {
    from { opacity:.2; animation-timing-function:step-end }
    50% { opacity:.6; animation-timing-function:step-start }
    to { opacity:.8 }
  }
</style><body><div id="jump-start" class="tile"></div><div id="jump-end" class="tile"></div>
  <div id="jump-none" class="tile"></div><div id="jump-both" class="tile"></div>
  <div id="start" class="tile"></div><div id="end" class="tile"></div><div id="default" class="tile"></div>
  <div id="keyframes" class="tile"></div><div id="reverse" class="tile"></div></body>`);

function sampleSteps(ms, expected, message) {
  stepped.__ls_tick(ms);
  const rows = Array.from(stepped.__ls_layers(), row => [row[0], round(row[1])]);
  assert.deepEqual(rows, expected.map(opacity => ['css-image', opacity]), message);
}

sampleSteps(0, [.35, .2, .2, .32, .2, .2, .2, .2, .8], 'initial jumps and uneased backwards fill');
sampleSteps(249, [.35, .2, .2, .32, .2, .2, .2, .2, .8], 'hold values just before the first jump');
sampleSteps(250, [.5, .35, .4, .44, .8, .2, .35, .2, .8], 'jump at the exact boundary and at the end of the delay');
sampleSteps(499, [.5, .35, .4, .44, .8, .2, .35, .2, .65], 'per-keyframe step-end holds up to the middle keyframe');
sampleSteps(500, [.65, .5, .6, .56, .8, .2, .5, .8, .65], 'the middle keyframe starts its own step-start easing');
sampleSteps(750, [.8, .65, .8, .68, .8, .2, .65, .8, .5], 'jump-none reaches the endpoint one step early');
sampleSteps(1000, [.8, .8, .8, .8, .8, .8, .8, .8, .8], 'end values and the next reverse iteration');
sampleSteps(1500, [.8, .8, .8, .8, .8, .8, .8, .8, .5], 'reverse fractional endpoint uses its step timing');
sampleSteps(1700, [.8, .8, .8, .8, .8, .8, .8, .8, .5], 'forwards fill holds the eased reverse fractional endpoint');

const sheet = { width: 100, height: 40 };
const sprites = vm.createContext({
  innerWidth: 320,
  innerHeight: 300,
  __ls_new: (width, height) => ({ width, height }),
  __ls_size: handle => [handle.width, handle.height],
  __ls_asset: () => sheet,
});
vm.runInContext(boot, sprites);
sprites.__ls_configureImages('index.html', [{ name: 'assets/sheet.png', asset: 'sheet', width: 100, height: 40 }]);
sprites.__ls_initDom(`<style>
  .sprite { position:absolute; left:20px; width:20px; height:20px;
    background:url(assets/sheet.png) left top/100px 40px no-repeat }
  #strip { top:10px; animation:strip 1s steps(4, end) both }
  #mixed { top:40px; animation:mixed 1s linear both }
  #composed { top:70px; animation:base-position 1s linear both, later-position 500ms linear 250ms }
  #important { top:100px; background-position:-10px -5px !important;
    animation:strip 1s steps(4, end) both }
  #axes { top:130px; animation:mixed 1s linear both, x-position 1s linear both,
    y-position 1s linear both }
  #important-x { top:160px; background-position-x:-14px !important;
    animation:mixed 1s linear both }
  #reset { top:190px; background-position-x:-48px;
    background:url(assets/sheet.png) -12px -6px/100px 40px no-repeat;
    background-position-y:-9px }
  #reset-y { top:220px; background-position-y:-11px; background-position:-16px }
  #edge { top:250px; animation:edge-position 1s linear both }
  @keyframes strip {
    from { background-position:0 0; opacity:1 }
    to { background-position:100% 0; opacity:1 }
  }
  @keyframes mixed { from { background-position:25% 25% } to { background-position:-60px -15px } }
  @keyframes base-position { from, to { background-position:-20px 0 } }
  @keyframes later-position { to { background-position:-60px 0 } }
  @keyframes x-position { from { background-position-x:10% } to { background-position-x:90% } }
  @keyframes y-position { from { background-position-y:-3px } to { background-position-y:-15px } }
  @keyframes edge-position {
    from { background-position:right -12px bottom; background-position-y:bottom -4px }
    to { background-position:right -20px bottom -8px; background-position-x:right -24px }
  }
</style><body><div id="strip" class="sprite"></div><div id="mixed" class="sprite"></div>
  <div id="composed" class="sprite"></div><div id="important" class="sprite"></div>
  <div id="axes" class="sprite"></div><div id="important-x" class="sprite"></div>
  <div id="reset" class="sprite"></div><div id="reset-y" class="sprite"></div>
  <div id="edge" class="sprite"></div></body>`);

function sampleSprites(ms, expected, axes, message) {
  sprites.__ls_tick(ms);
  const rows = Array.from(sprites.__ls_layers(), row => [row[0], ...row[4].map(round)]);
  assert.deepEqual(rows, [...expected, ...axes].map(([x, y], index) => [
    'css-image', x, y, 20, 20, 20, 10 + 30 * index, 20, 20,
  ]), message);
}

sampleSprites(0, [[0, 0], [20, 5], [20, 0], [10, 5]],
  [[8, 3], [14, 5], [12, 9], [16, 10], [68, 16]], 'shorthands reset earlier axes and important applies per axis');
sampleSprites(249, [[0, 0], [29.96, 7.49], [20, 0], [10, 5]],
  [[23.936, 5.988], [14, 7.49], [12, 9], [16, 10], [65.012, 15.004]], 'the first sprite frame holds before the step boundary');
sampleSprites(250, [[20, 0], [30, 7.5], [20, 0], [10, 5]],
  [[24, 6], [14, 7.5], [12, 9], [16, 10], [65, 15]], 'the later animation starts from the earlier position');
sampleSprites(500, [[40, 0], [40, 10], [40, 0], [10, 5]],
  [[40, 9], [14, 10], [12, 9], [16, 10], [62, 14]], 'later animations compose by axis and physical edge offsets interpolate');
sampleSprites(750, [[60, 0], [50, 12.5], [20, 0], [10, 5]],
  [[56, 12], [14, 12.5], [12, 9], [16, 10], [59, 13]], 'the earlier position resumes when the later animation ends');
sampleSprites(1100, [[80, 0], [60, 15], [20, 0], [10, 5]],
  [[72, 15], [14, 15], [12, 9], [16, 10], [56, 12]], 'forwards fill retains the final sprite positions');

const reset = sprites.document.getElementById('reset');
reset.style.backgroundPositionX = '-22px';
reset.style.setProperty('background-position-y', '-18px');
sampleSprites(1200, [[80, 0], [60, 15], [20, 0], [10, 5]],
  [[72, 15], [14, 15], [22, 18], [16, 10], [56, 12]], 'both inline axis setters update the crop');
reset.style.removeProperty('background-position-x');
reset.style.removeProperty('background-position-y');
sampleSprites(1300, [[80, 0], [60, 15], [20, 0], [10, 5]],
  [[72, 15], [14, 15], [12, 9], [16, 10], [56, 12]], 'removing inline axes restores stylesheet cascade');

const sizes = vm.createContext({
  innerWidth: 320, innerHeight: 240,
  __ls_new: (width, height) => ({ width, height }),
  __ls_size: handle => [handle.width, handle.height],
  __ls_asset: () => picture,
});
vm.runInContext(boot, sizes);
sizes.__ls_configureImages('index.html', [{ name: 'assets/tile.png', asset: 'asset', width: 40, height: 20 }]);
sizes.__ls_initDom(`<style>
  .sized { position:absolute; left:20px; width:100px; height:60px;
    background:url(assets/tile.png) left top/40px 20px no-repeat }
  #mixed-size { top:10px; background-position-y:center;
    animation:grow 1s linear both, position-x 1s linear both }
  #discrete-size { top:80px; animation:discrete-size 1s linear both }
  #important-size { top:150px; background-position:center center; background-size:30px auto !important;
    animation:grow 1s linear both }
  @keyframes grow { from { background-size:20px } to { background-size:80% auto } }
  @keyframes position-x { from { background-position-x:0% } to { background-position-x:100% } }
  @keyframes discrete-size { from { background-size:contain } to { background-size:60px auto } }
</style><body><div id="mixed-size" class="sized"></div><div id="discrete-size" class="sized"></div>
  <div id="important-size" class="sized"></div></body>`);

function sampleSizes(ms, mixed, discrete, message) {
  sizes.__ls_tick(ms);
  const rows = Array.from(sizes.__ls_layers(), row => [row[0], ...row[4].map(round)]);
  assert.deepEqual(rows, [mixed, discrete, [55, 172.5, 30, 15]].map(destination => [
    'css-image', 0, 0, 40, 20, ...destination,
  ]), message);
}

sampleSizes(0, [20, 35, 20, 10], [20, 80, 100, 50], 'initial size keyframes and important size');
sampleSizes(250, [36.25, 31.25, 35, 17.5], [20, 80, 100, 50],
  'mixed units interpolate, auto preserves aspect ratio, and position uses the animated size');
sampleSizes(499, [44.97994, 27.515, 49.94, 24.97], [20, 80, 100, 50],
  'a mismatched size keyword holds until the midpoint');
sampleSizes(500, [45, 27.5, 50, 25], [20, 80, 60, 30], 'a mismatched size keyword switches at the midpoint');
sampleSizes(1100, [40, 20, 80, 40], [20, 80, 60, 30], 'forwards fill retains the final sizes');

const repeats = vm.createContext({
  innerWidth: 320, innerHeight: 240,
  __ls_new: (width, height) => ({ width, height }),
  __ls_size: handle => [handle.width, handle.height],
  __ls_asset: () => picture,
});
vm.runInContext(boot, repeats);
repeats.__ls_configureImages('index.html', [{ name: 'assets/tile.png', asset: 'asset', width: 40, height: 20 }]);
repeats.__ls_initDom(`<style>
  .tile { position:absolute; left:20px; width:100px; height:40px;
    background:url(assets/tile.png) right bottom/40px 20px space no-repeat }
  #space { top:10px }
  #single { top:60px; width:65px }
  #round { top:110px; width:90px; background-position:left bottom;
    background-size:40px auto; background-repeat:round no-repeat }
  #animated { top:160px; animation:change-repeat 1s linear both }
  @keyframes change-repeat {
    from { background-repeat:space no-repeat }
    to { background-repeat:no-repeat }
  }
</style><body><div id="space" class="tile"></div><div id="single" class="tile"></div>
  <div id="round" class="tile"></div><div id="animated" class="tile"></div></body>`);

function sampleRepeats(ms, animated, message) {
  repeats.__ls_tick(ms);
  const rows = Array.from(repeats.__ls_layers(), row => [row[0], ...row[4].map(round)]);
  assert.deepEqual(rows, [
    [20, 30, 40, 20], [80, 30, 40, 20],
    [45, 80, 40, 20],
    [20, 127.5, 45, 22.5], [65, 127.5, 45, 22.5],
    ...animated,
  ].map(destination => ['css-image', 0, 0, 40, 20, ...destination]), message);
}

sampleRepeats(0, [[20, 180, 40, 20], [80, 180, 40, 20]],
  'space ignores horizontal position with two tiles and honors it with one, and round scales the auto height');
sampleRepeats(499, [[20, 180, 40, 20], [80, 180, 40, 20]], 'repeat mode holds before the midpoint');
sampleRepeats(500, [[80, 180, 40, 20]], 'the discrete repeat mode switches at the midpoint');
sampleRepeats(1100, [[80, 180, 40, 20]], 'forwards fill retains the final repeat mode');

const backgroundAssets = {
  front: { id: 'front', width: 40, height: 20 },
  middle: { id: 'middle', width: 30, height: 20 },
  back: { id: 'back', width: 20, height: 20 },
};
const backgrounds = vm.createContext({
  innerWidth: 320, innerHeight: 240,
  __ls_new: (width, height) => ({ width, height }),
  __ls_size: handle => [handle.width, handle.height],
  __ls_asset: id => backgroundAssets[id],
});
vm.runInContext(boot, backgrounds);
backgrounds.__ls_configureImages('index.html', Object.values(backgroundAssets).map(({ id, width, height }) =>
  ({ name: `assets/${id}.png`, asset: id, width, height })));
backgrounds.__ls_initDom(`<style>
  .stack { position:absolute; left:20px; width:100px; height:60px }
  #longhands { top:10px;
    background-image:url(assets/front.png), none, url(assets/middle.png), url(assets/missing.png), url(assets/back.png);
    background-position:left top, right bottom, center center;
    background-size:40px 20px, 20px 20px, 15px 10px;
    background-repeat:no-repeat }
  #shorthand { top:90px;
    background:url(assets/front.png) right top/40px 20px no-repeat,
      url(assets/back.png) 70px 10px/20px 20px no-repeat;
    animation:fade-stack 1s linear both }
  @keyframes fade-stack { from { opacity:1 } to { opacity:.5 } }
</style><body><div id="longhands" class="stack"></div><div id="shorthand" class="stack"></div></body>`);

const readBackgrounds = () => JSON.parse(JSON.stringify(backgrounds.__ls_layers()));
const describeImage = row => [row[0], row[1], row[3].id, ...row[4].map(round)];
const longhandImages = [
  ['css-image', 1, 'back', 0, 0, 20, 20, 100, 50, 20, 20],
  ['css-image', 1, 'middle', 0, 0, 30, 20, 62.5, 35, 15, 10],
  ['css-image', 1, 'front', 0, 0, 40, 20, 20, 10, 40, 20],
];
const shorthandImages = [
  ['css-image', 1, 'back', 0, 0, 20, 20, 90, 100, 20, 20],
  ['css-image', 1, 'front', 0, 0, 40, 20, 80, 90, 40, 20],
];

backgrounds.__ls_tick(0);
assert.deepEqual(readBackgrounds().map(describeImage), [...longhandImages, ...shorthandImages],
  'backgrounds paint back to front and longhands cycle across empty and unavailable images');

backgrounds.__ls_tick(500);
const rows = readBackgrounds();
assert.equal(rows.length, 4);
const group = rows[3];
assert.deepEqual(rows.slice(0, 3).map(describeImage), longhandImages);
assert.deepEqual(group.slice(0, 3), ['css-image-group', .75, 'source-over']);
assert.deepEqual(group[3].map(describeImage), shorthandImages, 'element opacity applies to the entire background stack');

const animatedBackgrounds = vm.createContext({
  innerWidth: 320, innerHeight: 240,
  __ls_new: (width, height) => ({ width, height }),
  __ls_size: handle => [handle.width, handle.height],
  __ls_asset: id => backgroundAssets[id],
});
vm.runInContext(boot, animatedBackgrounds);
animatedBackgrounds.__ls_configureImages('index.html', Object.values(backgroundAssets).map(({ id, width, height }) =>
  ({ name: `assets/${id}.png`, asset: id, width, height })));
animatedBackgrounds.__ls_initDom(`<style>
  .stack { position:absolute; left:20px; width:100px; height:60px; background-repeat:no-repeat }
  #cycling { top:10px; background-image:url(assets/front.png), url(assets/middle.png),
      url(assets/back.png), url(assets/front.png);
    animation:cycle-lists 1s linear both }
  #discrete { top:90px; background-image:url(assets/front.png), url(assets/back.png);
    animation:discrete-lists 1s linear both }
  @keyframes cycle-lists {
    from {
      background-position:0 0, 4px 0;
      background-position-y:0, 4px;
      background-size:20px 10px, 30px 20px;
    }
    to {
      background-position:12px 0, 20px 0, 28px 0;
      background-position-y:8px, 16px, 24px;
      background-size:40px 20px, 50px 30px, 60px 40px;
    }
  }
  @keyframes discrete-lists {
    from {
      background-position-x:0, 4px;
      background-size:20px 10px, contain;
      background-repeat:no-repeat, space no-repeat;
    }
    to {
      background-position-x:8px;
      background-size:40px 20px, 50px auto;
      background-repeat:space no-repeat;
    }
  }
</style><body><div id="cycling" class="stack"></div><div id="discrete" class="stack"></div></body>`);

function sampleLayeredBackgrounds(ms) {
  animatedBackgrounds.__ls_tick(ms);
  return Array.from(animatedBackgrounds.__ls_layers(), row => [
    row[3].id, ...row[4].slice(4).map(round),
  ]);
}

sampleLayeredBackgrounds(0);
assert.deepEqual(sampleLayeredBackgrounds(499).slice(4), [
  ['back', 25.996, 90, 60, 60],
  ['front', 23.992, 90, 20, 10],
], 'a mismatch in one size pair holds the entire size list before the midpoint');
assert.deepEqual(sampleLayeredBackgrounds(500), [
  ['front', 28, 16, 35, 20],
  ['back', 34, 22, 40, 25],
  ['middle', 32, 20, 40, 25],
  ['front', 26, 14, 30, 15],
  ['back', 20, 90, 50, 50],
  ['back', 70, 90, 50, 50],
  ['front', 20, 90, 40, 20],
  ['front', 80, 90, 40, 20],
], 'position and size lists repeat to a common length, and discrete size and repeat lists switch together');

backgrounds.__ls_initDom(`<style>
  .stack { position:absolute; left:20px; width:100px; height:60px }
  #mixed { top:10px; background:
    url(assets/front.png) left top/40px 20px no-repeat,
    linear-gradient(to right, transparent, rgba(255, 64, 0, .5) 25%, blue)
      right bottom/50% 20px no-repeat,
    url(assets/back.png) right top/20px 20px no-repeat }
  #gradient { top:90px; background-image:linear-gradient(red, green, blue) }
</style><body><div id="mixed" class="stack"></div><div id="gradient" class="stack"></div></body>`);
backgrounds.__ls_tick(0);
const gradientRows = readBackgrounds();
assert.deepEqual(gradientRows.map(row => row[0]), [
  'css-image', 'css-gradient-image', 'css-image', 'css-gradient-image',
], 'bundled images and linear gradients paint in CSS background layer order');
assert.deepEqual(describeImage(gradientRows[0]), ['css-image', 1, 'back', 0, 0, 20, 20, 100, 10, 20, 20]);
assert.deepEqual(describeImage(gradientRows[2]), ['css-image', 1, 'front', 0, 0, 40, 20, 20, 10, 40, 20]);

const [, opacity, blend, [[startX, startY, endX, endY], mixedStops], gradientDestination] = gradientRows[1];
assert.equal(opacity, 1);
assert.equal(blend, 'source-over');
assert.deepEqual(gradientDestination, [70, 50, 50, 20], 'background size and position apply to the gradient tile');
assert.deepEqual([round(endX - startX), round(endY - startY)], [50, 0], 'to right spans the tile horizontally');
assert.deepEqual(mixedStops, [[0, 0, 0, 0, 0], [.25, 255, 64, 0, 128], [1, 0, 0, 255, 255]]);

const [[topX, topY, bottomX, bottomY], defaultStops] = gradientRows[3][3];
assert.deepEqual(gradientRows[3][4], [20, 90, 100, 60], 'an auto-sized gradient fills the background area');
assert.deepEqual([round(bottomX - topX), round(bottomY - topY)], [0, 60], 'default gradient direction is downward');
assert.deepEqual(defaultStops, [[0, 255, 0, 0, 255], [.5, 0, 128, 0, 255], [1, 0, 0, 255, 255]]);

const gradientOnly = vm.createContext({ innerWidth: 100, innerHeight: 60 });
vm.runInContext(boot, gradientOnly);
gradientOnly.__ls_initDom(`<style>
  body { background-color:#080; background-image:linear-gradient(to top right, #00f 10px, transparent) }
</style>`);
assert.equal(gradientOnly.__ls_background(), '#008800', 'transparent viewport gradient retains its background color');
const [[type, , , [cornerLine, cornerStops], viewport]] = JSON.parse(JSON.stringify(gradientOnly.__ls_layers()));
assert.equal(type, 'css-gradient-image', 'a viewport gradient requires no bundled raster');
assert.deepEqual(viewport, [0, 0, 100, 60]);
assert.equal(round((cornerLine[3] - cornerLine[1]) / (cornerLine[2] - cornerLine[0])), round(-100 / 60));
assert(cornerStops[0][0] > 0 && cornerStops[0][0] < .1, 'pixel stop resolves relative to the diagonal gradient line');

function describeRadialGradient(row) {
  const [, , , [[innerX, innerY, innerRadius, outerX, outerY, outerRadius]], rect, matrix] = row;
  assert.deepEqual([innerX, innerY, innerRadius, outerX, outerY], [0, 0, 0, 0, 0]);
  const [scaleX, skewY, skewX, scaleY, centerX, centerY] = matrix;
  assert.deepEqual([skewY, skewX], [0, 0]);
  return {
    center: [centerX, centerY].map(round),
    radii: [outerRadius * scaleX, outerRadius * scaleY].map(round),
    tile: [rect[0] * scaleX + centerX, rect[1] * scaleY + centerY,
      rect[2] * scaleX, rect[3] * scaleY].map(round),
  };
}

backgrounds.__ls_initDom(`<style>
  #radial { position:absolute; left:20px; top:10px; width:100px; height:60px;
    background:url(assets/front.png) left top/40px 20px no-repeat,
      radial-gradient(ellipse 30px 50% at 25% 75%, transparent, rgba(255, 64, 0, .5) 15px, blue)
        right bottom/80px 40px no-repeat,
      url(assets/back.png) right top/20px 20px no-repeat }
</style><body><div id="radial"></div></body>`);
backgrounds.__ls_tick(0);
const radialRows = readBackgrounds();
assert.deepEqual(radialRows.map(row => row[0]), ['css-image', 'css-gradient-image', 'css-image'],
  'the radial gradient paints between the two bundled backgrounds');
assert.deepEqual([radialRows[0][3].id, radialRows[2][3].id], ['back', 'front']);
assert.deepEqual(describeRadialGradient(radialRows[1]), {
  center: [60, 60], radii: [30, 20], tile: [40, 30, 80, 40],
}, 'explicit ellipse radii and position resolve against the gradient tile');
assert.deepEqual(radialRows[1][3][1], [[0, 0, 0, 0, 0], [.5, 255, 64, 0, 128], [1, 0, 0, 255, 255]],
  'radial stops retain alpha and use the horizontal radius for pixel offsets');

const radialSizingCases = [
  ['circle closest-side', [15, 15]],
  ['ellipse farthest-side', [75, 45]],
  ['ellipse closest-corner', [25 * Math.SQRT2, 15 * Math.SQRT2]],
  ['circle farthest-corner', [Math.hypot(75, 45), Math.hypot(75, 45)]],
];
backgrounds.__ls_initDom(`<style>
  .radial-sizing { position:absolute; left:20px; width:100px; height:60px;
    background-repeat:no-repeat }
</style><body>${radialSizingCases.map(([size], index) => `
  <div class="radial-sizing" style="top:${index * 60}px;
    background-image:radial-gradient(${size} at 25% 75%, red, blue), url(assets/back.png)"></div>
`).join('')}</body>`);
backgrounds.__ls_tick(0);
const radialSizingRows = readBackgrounds();
assert.equal(radialSizingRows.length, radialSizingCases.length * 2);
radialSizingCases.forEach(([size, radii], index) => {
  const rows = radialSizingRows.slice(index * 2, index * 2 + 2);
  const top = index * 60;
  assert.deepEqual(rows.map(row => row[0]), ['css-image', 'css-gradient-image'], size);
  assert.deepEqual(describeRadialGradient(rows[1]), {
    center: [45, top + 45], radii: radii.map(round), tile: [20, top, 100, 60],
  }, size);
});

const negativeRadialStop = vm.createContext({ innerWidth: 100, innerHeight: 60 });
vm.runInContext(boot, negativeRadialStop);
negativeRadialStop.__ls_initDom(`<style>
  body { background-image:radial-gradient(circle 20px, rgba(255, 0, 0, 0) -20px, blue 20px), none }
</style>`);
const [[, , , [, centerStops]]] = JSON.parse(JSON.stringify(negativeRadialStop.__ls_layers()));
assert.deepEqual(centerStops, [[0, 0, 0, 255, 128], [1, 0, 0, 255, 255]],
  'a negative stop contributes premultiplied color at the center of a radial gradient');

const conicOnly = vm.createContext({ innerWidth: 100, innerHeight: 60 });
vm.runInContext(boot, conicOnly);
conicOnly.__ls_initDom(`<style>
  body { background-image:conic-gradient(red, green, blue) }
</style>`);
const [[conicType, , , [defaultConic, defaultConicStops], conicViewport]] =
  JSON.parse(JSON.stringify(conicOnly.__ls_layers()));
assert.equal(conicType, 'css-gradient-image');
assert.deepEqual(defaultConic.map(round), [50, 30, round(-Math.PI / 2)],
  'the default conic gradient starts at the top and is centered in the viewport');
assert.deepEqual(conicViewport, [0, 0, 100, 60]);
assert.deepEqual(defaultConicStops, [[0, 255, 0, 0, 255], [.5, 0, 128, 0, 255], [1, 0, 0, 255, 255]]);

backgrounds.__ls_initDom(`<style>
  #conic { position:absolute; left:20px; top:10px; width:100px; height:60px;
    background:url(assets/front.png) left top/40px 20px no-repeat,
      conic-gradient(from .5turn at 25% 75%, rgba(255, 0, 0, 0) -90deg, blue 100grad,
        lime 75%, rgba(255, 0, 0, 0) 1.25turn) right bottom/80px 40px no-repeat,
      url(assets/back.png) right top/20px 20px no-repeat }
</style><body><div id="conic"></div></body>`);
backgrounds.__ls_tick(0);
const conicRows = readBackgrounds();
assert.deepEqual(conicRows.map(row => row[0]), ['css-image', 'css-gradient-image', 'css-image']);
assert.deepEqual([conicRows[0][3].id, conicRows[2][3].id], ['back', 'front']);
const [, , , [mixedConic, mixedConicStops], conicTile] = conicRows[1];
assert.deepEqual(mixedConic.map(round), [60, 60, round(Math.PI / 2)],
  'from sets the sweep start and at positions the center relative to the background tile');
assert.deepEqual(conicTile, [40, 30, 80, 40]);
assert.deepEqual(mixedConicStops, [
  [0, 0, 0, 255, 128], [.25, 0, 0, 255, 255], [.75, 0, 255, 0, 255], [1, 0, 255, 0, 128],
], 'angle stops resolve to fractions of a turn and out-of-range stops contribute premultiplied boundary colors');

console.log('Web CSS raster keyframes fixture passed.');
