const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');

const header = fs.readFileSync(path.join(__dirname, '../src/liveshell_web_boot.hpp'), 'utf8');
const source = header.split('R"LSWEB(')[1].split(')LSWEB"')[0];
function host(width = 640, height = 360) {
  const context = vm.createContext({innerWidth: width, innerHeight: height, __ls_new: () => 1,
    __ls_asset: name => Number(name), __ls_size: () => [40, 40]});
  vm.runInContext(source, context);
  return context;
}
function layers(context) {
  return JSON.parse(JSON.stringify(context.__ls_layers()));
}
function near(actual, expected) {
  assert.equal(actual.length, expected.length);
  expected.forEach((value, index) => assert.ok(Math.abs(actual[index] - value) < 1e-9,
    'component ' + index + ' expected ' + value + ' got ' + actual[index]));
}

const context = host();
assert.equal(context.document.body.style.backgroundColor, 'black');
const markup = `
  <style>
    body { background: radial-gradient(ellipse at bottom, rgb(48, 58, 73) 0, #151628 100%); }
    .sample .assembly { position: fixed; right: 0; bottom: 0; min-width: 100%; min-height: 100%; }
    .assembly div { position: absolute; top: 50%; left: 50%; border-radius: 1000px; }
    .assembly div:not(.core) { border: 1px solid rgba(102, 166, 229, .12); }
    .assembly div:not(.core)::before { left: 50%; border-radius: 50%; content: ""; position: absolute; }
    .assembly .core {
      width: 40px; height: 40px; margin-top: -20px; margin-left: -20px;
      background: radial-gradient(ellipse at center, #ffd000 1%, #f9b700 39%, #f9b700 39%, #e06317 100%) -28px -103px;
      background-clip: padding-box; background-size: 175%;
    }
    .assembly .track {
      width: 70px; height: 70px; margin-top: -35px; margin-left: -35px;
      animation: roll 4s linear infinite; animation-delay: -1000ms;
    }
    .track:before { width: 4px; height: 4px; margin-left: -2px; margin-top: -2px; background: #9f5e26;
      box-shadow: inset 0 6px 0 -2px rgba(0, 0, 0, .25); }
    .track:after { width: 99px; height: 99px; background: #fff; content: ""; }
    @keyframes roll { from { transform: rotate(0deg); } to { transform: rotate(-360deg); } }
  </style>
  <body>
    <div class="sample">
      <div class="assembly" id="model"><div class="core"></div><div class="track"></div></div>
    </div>
    <div class="assembly"><div class="track"></div></div>
  </body>`;
assert.equal(context.__ls_initDom(markup), 2);
const model = context.document.getElementById('model');
assert.equal(model.className, 'assembly');
const [background, shapeGroup] = layers(context);
assert.deepEqual(background, ['css-background', 1, 'source-over', [48, 58, 73, 21, 22, 40]]);
assert.deepEqual(shapeGroup.slice(0, 3), ['css-shapes', 1, 'source-over']);
assert.equal(shapeGroup[3].length, 3);
const solarStops = [[.01, 255, 208, 0], [.39, 249, 183, 0], [.39, 249, 183, 0], [1, 224, 99, 23]];
function sun(row, zoom) {
  near(row.slice(0, 9), [320, 180, 20 * zoom, 20 * zoom, 0, 255, 208, 0, 1]);
  const [kind, ...tile] = row[9];
  assert.equal(kind, 'radial');
  near(tile.slice(0, 6), [320 - 48 * zoom, 180 - 123 * zoom, 70 * zoom, 40 * zoom,
    35 * Math.SQRT2 * zoom, 20 * Math.SQRT2 * zoom]);
  assert.deepEqual(tile[6], solarStops);
}
function planet(row, circle, hole) {
  near(row.slice(0, 9), circle);
  const [kind, ...geometry] = row[9];
  assert.equal(kind, 'inset');
  near(geometry, hole);
}
sun(shapeGroup[3][0], 1);
assert.deepEqual(shapeGroup[3][1], [321, 181, 36, 36, 1, 102, 166, 229, 0.12]);
planet(shapeGroup[3][2], [286, 181, 2, 2, 0, 159, 94, 38, 1], [292, 181, 4, 4, .25]);
context.__ls_tick(1000);
planet(layers(context)[1][3][2], [321, 216, 2, 2, 0, 159, 94, 38, 1], [321, 210, 4, 4, .25]);
context.__ls_tick(4000);
assert.deepEqual(layers(context)[1][3][2], shapeGroup[3][2]);

model.style.opacity = '.4';
model.style.zoom = '150%';
context.document.body.style.background = 'rgb(128,204,255)';
assert.equal(context.__ls_background(), '#80ccff');
assert.deepEqual(layers(context)[0].slice(0, 3), ['css-shapes', .4, 'source-over']);
sun(layers(context)[0][3][0], 1.5);
assert.deepEqual(layers(context)[0][3][1], [321, 181, 53.5, 53.5, 1, 102, 166, 229, 0.12]);
planet(layers(context)[0][3][2], [268.5, 181, 3, 3, 0, 159, 94, 38, 1], [277.5, 181, 6, 6, .25]);
model.style.zoom = '0%';
assert.deepEqual(layers(context)[0][3], shapeGroup[3]);
model.style.opacity = '0';
assert.deepEqual(layers(context), []);
context.document.body.style.background = '';
assert.deepEqual(layers(context), [background]);

const fills = host(120, 80);
assert.equal(fills.__ls_initDom(`<style>
  .group { position: fixed; inset: 0; }
  .disk { position: absolute; border-radius: 50%; width: 20px; height: 10px; }
  .tile { background-repeat: no-repeat; background-position: 7px 8px;
    background: radial-gradient(ellipse at center, #000 0%, #888 100%) -2px -3px;
    background-image: radial-gradient(ellipse farthest-corner at center, #111 0%, #222 40%, #555 40%, #888 100%);
    background-size: 150% 200%; }
  .once { background: radial-gradient(ellipse at center, #00f 0%, #000 100%) 2px 3px; background-repeat: no-repeat; }
  .opaque { background: radial-gradient(ellipse at center, #00f 0%, #000a 100%); }
  .blurred:before { position: absolute; content: ''; width: 8px; height: 8px; border-radius: 50%; background: #f00;
    box-shadow: inset 0 6px 1px -2px rgba(0, 0, 0, .25); }
</style><div class="group"><div class="disk tile"></div><div class="disk once"></div>
<div class="disk opaque"></div><div class="disk blurred"></div></div>`), 1);
const [tile, once, opaque, blurred] = layers(fills)[0][3];
assert.deepEqual(tile.slice(0, 9), [10, 5, 10, 5, 0, 17, 17, 17, 1]);
assert.deepEqual(tile[9], ['radial', -2, -3, 30, 20, 30 * Math.SQRT1_2, 20 * Math.SQRT1_2,
  [[0, 17, 17, 17], [.4, 34, 34, 34], [.4, 85, 85, 85], [1, 136, 136, 136]]]);
assert.deepEqual(once, [10, 5, 10, 5, 0, 0, 0, 255, 1]);
assert.deepEqual(opaque, once);
assert.deepEqual(blurred, [4, 4, 4, 4, 0, 255, 0, 0, 1]);

const liveShapes = host(120, 80);
assert.equal(liveShapes.__ls_initDom(`<style>
  .group { position: fixed; inset: 0; }
  .disk { position: absolute; border-radius: 50%; width: 20px; height: 10px; }
  #live-disk { left: 12px; top: 8px; background: #123; }
  #live-border { left: 40px; border: 2px solid #345; }
  #live-border::before { position: absolute; content: ''; width: 4px; height: 4px;
    border-radius: 50%; background: #f80; box-shadow: inset 0 6px 0 -2px rgba(0, 0, 0, .25); }
  #live-empty { left: 80px; }
  #live-rectangle { border-radius: 2px; background: #f00; }
  #live-group.active #live-disk { left: 2px; width: 90px; background: #fed; opacity: .5; }
  #live-group.active #live-border { border: 6px solid rgba(9, 19, 29, .25); }
  #live-group.active #live-border::before { background: #000; }
  #live-group.active #live-empty { background-color: #246; }
  #live-group.hidden, #live-disk.hidden { display: none; }
  #live-group.dim { opacity: .3; }
</style><div class="group" id="live-group"><div class="disk" id="live-disk"></div>
  <div class="disk" id="live-border"></div><div class="disk" id="live-empty"></div>
  <div class="disk" id="live-rectangle"></div></div>`), 1);
const liveGroup = liveShapes.document.getElementById('live-group');
const liveDisk = liveShapes.document.getElementById('live-disk');
const liveBorder = liveShapes.document.getElementById('live-border');
const liveRows = () => layers(liveShapes)[0][3];
const [startupDisk, startupBorder, startupDot] = liveRows();
assert.deepEqual(startupDisk, [22, 13, 10, 5, 0, 17, 34, 51, 1]);
assert.deepEqual(startupBorder, [52, 7, 12, 7, 2, 51, 68, 85, 1]);
assert.deepEqual(startupDot, [44, 4, 2, 2, 0, 255, 136, 0, 1, ['inset', 44, 10, 4, 4, .25]]);
assert.equal(liveRows().length, 3);
const liveRectangle = liveShapes.document.getElementById('live-rectangle');
liveRectangle.style.borderRadius = '50%';
liveRectangle.style.width = '24px';
assert.deepEqual(liveRows(), [startupDisk, startupBorder, startupDot, [12, 5, 12, 5, 0, 255, 0, 0, 1]]);
liveRectangle.style.removeProperty('border-radius');
liveRectangle.style.removeProperty('width');
assert.deepEqual(liveRows(), [startupDisk, startupBorder, startupDot]);

liveGroup.className = 'group active dim';
const activeRows = [
  [47, 13, 45, 5, 0, 255, 238, 221, .5],
  [56, 11, 16, 11, 6, 9, 19, 29, .25],
  [48, 8, 2, 2, 0, 255, 136, 0, 1, ['inset', 48, 14, 4, 4, .25]],
  [90, 5, 10, 5, 0, 34, 68, 102, 1],
];
assert.deepEqual(layers(liveShapes), [['css-shapes', .3, 'source-over', activeRows]]);
liveDisk.classList.add('hidden');
assert.deepEqual(liveRows(), activeRows.slice(1));
liveDisk.classList.remove('hidden');
liveGroup.classList.add('hidden');
assert.deepEqual(layers(liveShapes), []);
liveGroup.className = 'group';
assert.deepEqual(liveRows(), [startupDisk, startupBorder, startupDot]);

liveBorder.style.borderColor = '#abc';
assert.deepEqual(liveRows(), [startupDisk, [52, 7, 12, 7, 2, 170, 187, 204, 1], startupDot]);
liveBorder.style.removeProperty('border-color');
assert.deepEqual(liveRows(), [startupDisk, startupBorder, startupDot]);

Object.assign(liveDisk.style, {left: '25%', top: '50%', width: '30px', height: '16px', marginLeft: '-3px', marginTop: '2px'});
assert.deepEqual(liveRows()[0], [42, 50, 15, 8, 0, 17, 34, 51, 1]);
liveGroup.style.zoom = '200%';
const zoomedRows = liveRows();
assert.deepEqual(zoomedRows[0], [54, 60, 30, 16, 0, 17, 34, 51, 1]);
liveDisk.style.borderRadius = '2px';
assert.deepEqual(liveRows(), zoomedRows.slice(1));
liveDisk.style.removeProperty('border-radius');
assert.deepEqual(liveRows(), zoomedRows);
liveGroup.style.removeProperty('zoom');
for (const property of ['left', 'top', 'width', 'height', 'margin-left', 'margin-top']) {
  liveDisk.style.removeProperty(property);
}
assert.deepEqual(liveRows(), [startupDisk, startupBorder, startupDot]);

const liveStyle = liveShapes.document.createElement('style');
liveStyle.textContent = `#live-disk { left: 16px; width: 24px; height: 12px;
  background: radial-gradient(ellipse at center, #456 0%, #789 100%) 2px 3px;
  background-size: 150% 200%; }`;
liveShapes.document.head.appendChild(liveStyle);
assert.deepEqual(liveRows()[0], [28, 14, 12, 6, 0, 68, 85, 102, 1,
  ['radial', 18, 11, 36, 24, 36 * Math.SQRT1_2, 24 * Math.SQRT1_2, [[0, 68, 85, 102], [1, 119, 136, 153]]]]);
liveDisk.style.setProperty('background-image', 'radial-gradient(ellipse at center, #abc 0%, #def 100%)');
liveDisk.style.backgroundPosition = '4px 6px';
assert.deepEqual(liveRows()[0], [28, 14, 12, 6, 0, 170, 187, 204, 1,
  ['radial', 20, 14, 36, 24, 36 * Math.SQRT1_2, 24 * Math.SQRT1_2, [[0, 170, 187, 204], [1, 221, 238, 255]]]]);
liveDisk.style.background = '#cba';
assert.deepEqual(liveRows()[0], [28, 14, 12, 6, 0, 204, 187, 170, 1]);
liveDisk.style.removeProperty('background');
liveStyle.textContent = '#live-disk { background-color: #678; }';
assert.deepEqual(liveRows()[0], [22, 13, 10, 5, 0, 102, 119, 136, 1]);
liveStyle.remove();
assert.deepEqual(liveRows(), [startupDisk, startupBorder, startupDot]);

const runtimeShapes = host(120, 80);
runtimeShapes.__ls_initDom(`<style>
  .group { position: fixed; inset: 0; }
  .ellipse { position: absolute; left: 12px; top: 8px; width: 20px; height: 10px; border-radius: 50%; }
  .red { background: #f00; }
  .blue { background: #00f; }
  .green { background: #080; }
</style><div class="group" id="runtime-group"></div><div class="group"><div class="ellipse green"></div></div>`);
const runtimeGroup = runtimeShapes.document.getElementById('runtime-group');
const runtimeEllipse = (red, green, blue) => [22, 13, 10, 5, 0, red, green, blue, 1];
const redEllipse = runtimeEllipse(255, 0, 0);
const blueEllipse = runtimeEllipse(0, 0, 255);
const greenEllipse = runtimeEllipse(0, 136, 0);
const ellipseLayer = (...rows) => ['css-shapes', 1, 'source-over', rows];
const greenLayer = ellipseLayer(greenEllipse);
const firstEllipse = runtimeShapes.document.createElement('div');
const secondEllipse = runtimeShapes.document.createElement('div');
secondEllipse.className = 'ellipse blue';
assert.deepEqual(layers(runtimeShapes), [greenLayer]);
runtimeGroup.appendChild(firstEllipse);
assert.deepEqual(layers(runtimeShapes), [greenLayer]);
firstEllipse.className = 'ellipse red';
assert.deepEqual(layers(runtimeShapes), [ellipseLayer(redEllipse), greenLayer]);
runtimeGroup.appendChild(secondEllipse);
assert.deepEqual(layers(runtimeShapes), [ellipseLayer(redEllipse, blueEllipse), greenLayer]);
runtimeGroup.insertBefore(secondEllipse, firstEllipse);
assert.deepEqual(layers(runtimeShapes), [ellipseLayer(blueEllipse, redEllipse), greenLayer]);
firstEllipse.remove();
assert.deepEqual(layers(runtimeShapes), [ellipseLayer(blueEllipse), greenLayer]);
firstEllipse.className = 'ellipse green';
runtimeGroup.insertBefore(firstEllipse, secondEllipse);
assert.deepEqual(layers(runtimeShapes), [ellipseLayer(greenEllipse, blueEllipse), greenLayer]);
firstEllipse.classList.remove('ellipse');
assert.deepEqual(layers(runtimeShapes), [ellipseLayer(blueEllipse), greenLayer]);
secondEllipse.remove();
assert.deepEqual(layers(runtimeShapes), [greenLayer]);
const populatedGroup = runtimeShapes.document.body.children[1];
const authoredEllipse = populatedGroup.children[0];
for (let index = 0; index < 65; index++) {
  const addition = runtimeShapes.document.createElement('div');
  addition.className = 'ellipse blue';
  populatedGroup.insertBefore(addition, authoredEllipse);
}
assert.deepEqual(layers(runtimeShapes), [ellipseLayer(...Array(63).fill(blueEllipse), greenEllipse)]);

const pseudo = host(120, 80);
assert.equal(pseudo.__ls_initDom(`<style>
  .group { position: fixed; inset: 0; }
  .body { position: absolute; left: 20px; top: 10px; width: 40px; height: 40px;
    border: 1px solid #000; border-radius: 50%; transform: rotate(90deg); transform-origin: 0 0; }
  .body::before { position: absolute; content: ''; background: #fff; }
  .body::after { position: absolute; content: ''; left: 50%; top: 0; width: 12px; height: 8px;
    margin: -4px 0 0 -6px; border-radius: 50%; transform: rotate(90deg); transform-origin: 0 0;
    animation: turn 2s linear infinite; animation-delay: 1s;
    box-shadow: #987641 0 1px 0 1px, 3px 1px 0 rgb(152, 118, 65), -3px 1px #987641; }
  .mixed::after { box-shadow: 0 1px #987641, 1px 0 #fff; }
  .blurred::after { box-shadow: 0 1px 1px #987641; }
  .inset::after { box-shadow: inset 0 1px #987641; }
  .crowded::after { box-shadow: 0 1px #fff, 0 2px #fff, 0 3px #fff, 0 4px #fff, 0 5px #fff; }
  @keyframes turn { from { transform: rotate(0deg); } to { transform: rotate(180deg); } }
</style><div class="group"><div class="body"></div><div class="body mixed"></div>
<div class="body blurred"></div><div class="body inset"></div><div class="body crowded"></div></div>`), 1);
function outer(row, ellipse, orientation, components) {
  near(row.slice(0, 9), ellipse);
  const [kind, cos, sin, parts] = row[9];
  assert.equal(kind, 'outer');
  near([cos, sin], orientation);
  assert.equal(parts.length, components.length);
  parts.forEach((part, index) => near(part, components[index]));
}
const pseudoParts = [[0, 1, 7, 5], [3, 1, 6, 4], [-3, 1, 6, 4]];
assert.equal(layers(pseudo)[0][3].length, 6);
outer(layers(pseudo)[0][3][1], [17, 21, 6, 4, 0, 152, 118, 65, 1], [-1, 0], pseudoParts);
pseudo.__ls_tick(1000);
outer(layers(pseudo)[0][3][1], [19, 31, 6, 4, 0, 152, 118, 65, 1], [0, 1], pseudoParts);

const glows = host(121, 80);
assert.equal(glows.__ls_initDom(`<style>
  .group { position: fixed; inset: 0; opacity: .4; }
  .disk { position: absolute; width: 20px; height: 20px; left: 50%; top: 50%;
    margin: -10px 0 0 -10px; border-radius: 50%; background: #f80; }
  .lit { box-shadow: rgba(250, 30, 0, .4) 0 0 10px 2px, 1px -2px 22px 11px #fc08; }
  .inset { box-shadow: inset 0 0 1px #fc0; }
  .crisp { box-shadow: 0 0 #fc0, 0 0 10px #fc0; }
  .wide { box-shadow: 0 0 10px 500px #fc0; }
  .large { box-shadow: 0 0 129px #fc0; }
  .too-many { box-shadow: 0 0 1px #fff, 0 0 2px #fff, 0 0 3px #fff, 0 0 4px #fff, 0 0 5px #fff; }
  .transparent { opacity: .5; }
  .transformed { transform: rotate(10deg); }
  .bordered { border: 1px solid #000; }
  .padded { padding: 1px; }
</style><div class="group" id="glow-group">
  <div class="disk lit" id="lit-disk"></div>
  ${['inset', 'crisp', 'wide', 'large', 'too-many', 'lit transparent', 'lit transformed', 'lit bordered', 'lit padded']
    .map(name => `<div class="disk ${name}"></div>`).join('')}
</div>`), 1);
const glowGroup = glows.__ls_layers()[0];
assert.deepEqual(Array.from(glowGroup.slice(0, 3)), ['css-shapes', .4, 'source-over']);
assert.equal(glowGroup[3].filter(row => row[0] === 'glow').length, 1);
assert.deepEqual(layers(glows)[0][3][0], ['glow', 6, -18, [
  [112, 112], [55, 58, 10, 10, 10], [[55, 58, 12, 12, 12, 10, 250, 30, 0, .4],
    [56, 56, 21, 21, 21, 22, 255, 204, 0, 136 / 255]]
]]);
assert.deepEqual(layers(glows)[0][3][1], [60.5, 40, 10, 10, 0, 255, 136, 0, 1]);
const glowConfig = glowGroup[3][0][3];
assert.ok(Object.isFrozen(glowConfig) && glowConfig.every(Object.isFrozen) && glowConfig[2].every(Object.isFrozen));
glows.__ls_tick(1234);
assert.equal(glows.__ls_layers()[0][3][0][3], glowConfig);
const litDisk = glows.document.getElementById('lit-disk');
litDisk.style.opacity = '.6';
assert.equal(layers(glows)[0][3][0][8], .6);
litDisk.style.opacity = '1';
assert.equal(glows.__ls_layers()[0][3][0][3], glowConfig);
litDisk.style.transform = 'rotate(15deg)';
assert.ok(layers(glows)[0][3].every(row => row[0] !== 'glow'));
litDisk.style.transform = 'none';
litDisk.style.width = '24px';
litDisk.style.height = '24px';
assert.deepEqual(Array.from(glows.__ls_layers()[0][3][0][3][1].slice(2)), [12, 12, 12]);
litDisk.style.border = '1px solid transparent';
assert.ok(layers(glows)[0][3].every(row => row[0] !== 'glow'));
for (const property of ['width', 'height', 'border']) litDisk.style.removeProperty(property);
assert.deepEqual(layers(glows)[0][3][0][3], JSON.parse(JSON.stringify(glowConfig)));
glows.document.getElementById('glow-group').style.zoom = '53%';
const zoomedRow = glows.__ls_layers()[0][3][0];
const zoomedGlow = zoomedRow[3];
assert.notEqual(zoomedGlow, glowConfig);
assert.deepEqual(Array.from(zoomedRow.slice(0, 3)), ['glow', 29, 8]);
near(zoomedGlow[0], [64, 62]);
near(zoomedGlow[1], [31.5, 32, 5.5, 5, 5]);
near(zoomedGlow[2][0], [31.5, 32, 6.56, 6.06, 6.06, 5.3, 250, 30, 0, .4]);
near(zoomedGlow[2][1], [32.03, 30.94, 11.33, 10.83, 10.83, 11.66, 255, 204, 0, 136 / 255]);

const shadowMasks = host(120, 80);
assert.equal(shadowMasks.__ls_initDom(`<style>
  .group { position: fixed; inset: 0; opacity: .4; }
  .guide { position: absolute; width: 5px; height: 5px; border-radius: 50%; background: #080; }
  .glow-overflow { position: absolute; width: 7px; height: 7px; border-radius: 50%; box-shadow: 0 0 3px #080; }
  .clip { position: absolute; left: 20px; top: 10px; width: 40px; height: 40px;
    border: 1px solid transparent; border-radius: 50%; overflow: hidden; opacity: .7;
    animation: turn 4s linear infinite; animation-delay: -1s; transform-origin: 10px 12px; }
  .clip::before { position: absolute; content: ''; top: 10px; left: 10px;
    width: 20px; height: 20px; border-radius: 50%;
    box-shadow: 14px 0 0 -9px #fff8, white 14px 0 0 -9px, 0 0 0 -9px #fff, 25px 0 0 -9px #fff; }
  .blur::before { box-shadow: 14px 0 1px white; }
  .mixed::before { box-shadow: 14px 0 white, -14px 0 black; }
  .inset::before { box-shadow: inset 14px 0 white; }
  .count::before { box-shadow: ${'14px 0 white,'.repeat(512)}14px 0 white; }
  .unclipped { overflow-y: visible; }
  @keyframes turn { from { transform: rotate(0deg); } to { transform: rotate(-360deg); } }
</style><div class="group" id="mask-group">
  <div class="guide"></div><div class="clip" id="first-mask"></div><div class="guide"></div>
  ${['blur', 'mixed', 'inset', 'count', 'unclipped'].map(name => `<div class="clip ${name}"></div>`).join('')}
  ${'<div class="clip"></div>'.repeat(4)}
  <div class="glow-overflow"></div>
</div>`), 1);
const maskGroup = shadowMasks.__ls_layers()[0];
assert.deepEqual(Array.from(maskGroup.slice(0, 3)), ['css-shapes', .4, 'source-over']);
assert.deepEqual(Array.from(maskGroup[3], row => row[0]), [2.5, 'mask', 2.5, 'mask', 'mask', 'mask']);
const maskRow = maskGroup[3][1];
assert.equal(maskRow[1], .7);
near(maskRow.slice(2, 6), [30, 22, 0, -1]);
const maskConfig = maskRow[6];
assert.ok(Object.isFrozen(maskConfig) && maskConfig.every(Object.isFrozen) && maskConfig[3].every(Object.isFrozen));
assert.deepEqual(layers(shadowMasks)[0][3][1][6], [
  [40, 40, 9, 11, 255, 255, 255], [20, 20, 20], [20, 20, 10],
  [[34, 20, 1, 1, 1, 136 / 255], [34, 20, 1, 1, 1, 1]]
]);
shadowMasks.__ls_tick(1000);
const moved = shadowMasks.__ls_layers()[0][3][1];
near(moved.slice(2, 6), [30, 22, -1, 0]);
assert.equal(moved[6], maskConfig);
shadowMasks.document.getElementById('first-mask').style.opacity = '0';
assert.deepEqual(layers(shadowMasks)[0][3].map(row => row[0]), [2.5, 2.5, 'mask', 'mask', 'mask']);
shadowMasks.document.getElementById('first-mask').style.opacity = '.25';
assert.equal(shadowMasks.__ls_layers()[0][3][1][1], .25);
assert.equal(shadowMasks.__ls_layers()[0][3][1][6], maskConfig);
const firstMaskStyle = shadowMasks.document.getElementById('first-mask').style;
firstMaskStyle.boxSizing = 'border-box';
firstMaskStyle.width = '46px';
firstMaskStyle.height = '46px';
assert.deepEqual(layers(shadowMasks)[0][3][1][6][0].slice(0, 2), [44, 44]);
firstMaskStyle.borderWidth = '3px';
assert.deepEqual(layers(shadowMasks)[0][3][1][6][0].slice(0, 2), [40, 40]);
for (const property of ['box-sizing', 'width', 'height', 'border-width']) firstMaskStyle.removeProperty(property);
assert.deepEqual(layers(shadowMasks)[0][3][1][6], JSON.parse(JSON.stringify(maskConfig)));
shadowMasks.document.getElementById('mask-group').style.zoom = '3000%';
assert.deepEqual(layers(shadowMasks)[0][3].map(row => row[0]), [75, 75]);

const matrix = host();
assert.equal(matrix.__ls_initDom(`<style>
  #shade { position: fixed; inset: 0; background: radial-gradient(ellipse at center, rgba(5, 10, 50, 0) 35%, rgba(5, 10, 50, 0.6) 100%); }
  ${Array.from({length: 520}, (_, i) => '.unrelated'+i+' {opacity: .5;}').join('')}
</style>${'<div></div>'.repeat(1030)}<canvas id="canvas"></canvas><div id="shade"></div>`), 2);
matrix.document.body.style.backgroundColor = 'rgb(1,2,3)';
assert.equal(matrix.__ls_background(), '#010203');
assert.deepEqual(layers(matrix), [[1, 1, 'source-over'], [null, 1, 'source-over', [5, 10, 50, .35, 1, 0, .6]]]);

const cssom = host();
const radial = 'radial-gradient(ellipse at center, rgba(5,10,50,0) 35%, rgba(5,10,50,.6) 100%)';
cssom.__ls_initDom(`<style>
  body { background: #123; }
  #overlay { position: fixed; inset: 0; background-image: ${radial}; }
</style><canvas id="surface" style="opacity: .6"></canvas><div id="overlay"></div>`);
const bodyStyle = cssom.document.body.style;
const surfaceStyle = cssom.document.getElementById('surface').style;
const overlayStyle = cssom.document.getElementById('overlay').style;
assert.deepEqual(Object.keys(surfaceStyle), ['opacity']);
assert.equal(surfaceStyle.getPropertyValue('opacity'), '.6');
surfaceStyle.setProperty('DISPLAY', 'none');
assert.equal(layers(cssom).length, 1);
assert.equal(surfaceStyle.removeProperty('display'), 'none');
assert.equal(surfaceStyle.removeProperty('display'), '');
assert.equal(layers(cssom)[0][1], .6);
surfaceStyle.setProperty('opacity', '.9', 'invalid');
assert.equal(layers(cssom)[0][1], .6);
surfaceStyle.setProperty('opacity', null);
assert.equal(layers(cssom)[0][1], 1);
surfaceStyle.setProperty('mix-blend-mode', 'multiply');
assert.equal(surfaceStyle.mixBlendMode, 'multiply');
surfaceStyle.mixBlendMode = 'screen';
assert.equal(surfaceStyle.getPropertyValue('MIX-BLEND-MODE'), 'screen');
assert.equal(surfaceStyle.removeProperty('mixBlendMode'), 'screen');
surfaceStyle.setProperty('--Accent', '#abc');
assert.equal(surfaceStyle.getPropertyValue('--accent'), '');
assert.equal(surfaceStyle.removeProperty('--Accent'), '#abc');
surfaceStyle.setProperty('set-property', 'bad');
assert.equal(typeof surfaceStyle.setProperty, 'function');

assert.equal(bodyStyle.getPropertyValue('background-color'), '');
bodyStyle.setProperty('background-color', '#f00', 'important');
assert.equal(bodyStyle.backgroundColor, '#f00');
assert.equal(cssom.__ls_background(), '#ff0000');
assert.equal(bodyStyle.removeProperty('background-color'), '#f00');
assert.equal(bodyStyle.getPropertyValue('background-color'), '');
assert.equal(cssom.__ls_background(), '#112233');
bodyStyle.backgroundColor = '#0f0';
assert.equal(cssom.__ls_background(), '#00ff00');
bodyStyle.setProperty('background', '#00f');
assert.equal(cssom.__ls_background(), '#0000ff');
assert.equal(bodyStyle.removeProperty('background'), '#00f');
assert.equal(cssom.__ls_background(), '#00ff00');

overlayStyle.setProperty('background', 'none');
assert.equal(overlayStyle.getPropertyValue('background-image'), 'none');
assert.equal(layers(cssom).length, 1);
assert.equal(overlayStyle.removeProperty('background'), 'none');
assert.equal(Object.hasOwn(overlayStyle, 'backgroundImage'), false);
assert.equal(layers(cssom).length, 2);
overlayStyle.background = 'none';
assert.equal(overlayStyle.removeProperty('background-image'), 'none');
assert.deepEqual(layers(cssom)[1], [null, 1, 'source-over', [5, 10, 50, .35, 1, 0, .6]]);

const stars = host(10, 8);
assert.equal(stars.__ls_initDom(`<style>
  body { margin: 0; padding: 0; }
  .field { padding-left: 1px; }
  .space { height: 1px; }
  .points, .points::after { width: 2px; height: 2px; background: transparent;
    box-shadow: #080 2px 1px, 2px 1px 0 0px rgb(0, 136, 0), 3px 2px #008800; }
  .points { animation: scroll 2s linear infinite; }
  .points::after { content: ' '; position: absolute; top: 4px; }
  .marker { width: 2px; height: 1px; box-shadow: -2px 0 white, 0 0 white, 1px 0 white, 8px 1px #fff; }
  @keyframes scroll { 0% { transform: translateY(0); } 100% { transform: translateY(-4px); } }
  #foreground { position: absolute; }
</style><body><div class="field"><div class="space"></div><div id="points" class="points"></div>
<canvas id="foreground"></canvas><div class="marker"></div></div></body>`), 3);
const [points, canvas, marker] = layers(stars);
assert.deepEqual(points.slice(0, 3), ['css-rects', 1, 'source-over']);
assert.deepEqual(points[3], [
  [3, 2, 2, 1, 0, 136, 0, 1], [3, 3, 3, 1, 0, 136, 0, 1], [4, 4, 2, 1, 0, 136, 0, 1],
  [3, 6, 2, 1, 0, 136, 0, 1], [3, 7, 3, 1, 0, 136, 0, 1],
]);
assert.deepEqual(canvas, [1, 1, 'source-over']);
assert.deepEqual(marker[3], [
  [0, 3, 1, 1, 255, 255, 255, 1], [3, 3, 1, 1, 255, 255, 255, 1], [9, 4, 1, 1, 255, 255, 255, 1],
]);
stars.__ls_tick(250);
assert.deepEqual(layers(stars)[0][3].slice(0, 6), [
  [3, 1, 2, 1, 0, 136, 0, .5], [3, 2, 2, 1, 0, 136, 0, 1], [5, 2, 1, 1, 0, 136, 0, .5],
  [3, 3, 1, 1, 0, 136, 0, .5], [4, 3, 2, 1, 0, 136, 0, 1], [4, 4, 2, 1, 0, 136, 0, .5],
]);
stars.__ls_tick(1250);
assert.deepEqual(layers(stars)[0][3].slice(0, 2), [
  [3, 0, 2, 1, 0, 136, 0, 1], [5, 0, 1, 1, 0, 136, 0, .5],
]);
stars.__ls_tick(2000);
assert.deepEqual(layers(stars)[0], points);
const pointStyle = stars.document.getElementById('points').style;
pointStyle.animation = 'scroll 4s linear infinite';
stars.__ls_tick(500);
assert.equal(layers(stars)[0][3][0][7], .5);
pointStyle.animation = 'scroll 0s linear infinite';
stars.__ls_tick(12345);
const stationary = [...points.slice(0, 3), [
  ...points[3].slice(0, 3), [3, 5, 2, 1, 0, 136, 0, 1], [3, 6, 3, 1, 0, 136, 0, 1], [4, 7, 2, 1, 0, 136, 0, 1],
]];
assert.deepEqual(layers(stars)[0], stationary);
pointStyle.opacity = '.25';
assert.deepEqual(layers(stars)[0], ['css-rects', .25, 'source-over', stationary[3]]);
pointStyle.opacity = '0';
assert.deepEqual(layers(stars), [canvas, marker]);

const fullHd = host(1920, 1080);
const manyPoints = Array.from({ length: 300 }, (_, i) =>
  (2 + i % 30 * 4) + 'px ' + (3 + Math.floor(i / 30) * 5) + 'px white').join(',');
assert.equal(fullHd.__ls_initDom(`<style>
  .points { width: 1px; height: 1px; box-shadow: ${manyPoints}; animation: scroll 2s linear infinite; }
  @keyframes scroll { from { transform: translateY(0); } to { transform: translateY(-4px); } }
</style><div class="points"></div>`), 1);
const fullHdRows = () => layers(fullHd)[0][3];
assert.equal(fullHdRows().length, 300);
fullHd.__ls_tick(250);
assert.equal(fullHdRows().length, 300);
assert(fullHdRows().every(row => row[3] === 2 && row[7] === .5));

const unsupported = host();
assert.equal(unsupported.__ls_initDom(`<style>
  div { width: 2px; height: 2px; background: transparent; }
  .blur { box-shadow: 0 0 1px white; }
  .spread { box-shadow: 0 0 0 1px white; }
  .inset { box-shadow: inset 0 0 white; }
  .colors { box-shadow: 0 0 white, 1px 1px black; }
  .alpha { box-shadow: 0 0 #fffa; }
  .fractional { box-shadow: .5px 0 white; }
  .big { box-shadow: ${'0 0 white,'.repeat(4096)}0 0 white; }
</style><body>${['blur', 'spread', 'inset', 'colors', 'alpha', 'fractional', 'big'].map(name => `<div class="${name}"></div>`).join('')}</body>`), 0);
assert.deepEqual(layers(unsupported), []);

if (process.argv[2]) {
  const authored = host();
  const read = name => fs.readFileSync(path.join(process.argv[2], name), 'utf8');
  const html = read('index.html').replace(/<link [^>]+href="\.(\/[^"]+)"[^>]*>/g,
    (_, name) => '<style>' + read(name.slice(1)) + '</style>');
  assert.equal(authored.__ls_initDom(html), 5);
  vm.runInContext(read('settings.js'), authored);
  authored.__ls_ready(JSON.parse(read('project.json')).general.properties);
  assert.deepEqual(layers(authored)[0], background);
  assert.deepEqual(layers(authored).map(layer => layer[0]),
    ['css-background', 'css-rects', 'css-rects', 'css-rects', 'css-shapes']);
  assert.equal(layers(authored).at(-1)[3].length, 23);
  const authoredShapes = layers(authored).at(-1)[3];
  assert.deepEqual(authoredShapes[0], ['glow', 254, 114, [
    [132, 132], [66, 66, 20, 20, 20], [[66, 66, 22, 22, 22, 10, 255, 107, 0, .4],
      [66, 66, 31, 31, 31, 22, 255, 203, 0, .13]]
  ]]);
  sun(authoredShapes[1], 1);
  const dots = authoredShapes.filter(row => row[9]?.[0] === 'inset');
  assert.equal(dots.length, 9);
  for (const row of dots) {
    const [, x, y, rx, ry, alpha] = row[9];
    near([Math.hypot(x - row[0], y - row[1]), rx, ry, alpha], [6, row[2] + 2, row[3] + 2, .25]);
  }
  function satellites(time, zoom) {
    authored.__ls_tick(time);
    const shapes = layers(authored).at(-1)[3];
    const earth = shapes.find(row => row[9]?.[0] === 'inset' && row[6] === 171);
    const saturn = shapes.find(row => row[9]?.[0] === 'inset' && row[6] === 193);
    const moon = shapes[shapes.indexOf(earth) + 1];
    const earthAngle = -2 * Math.PI * (((time + 90000) % 30000) / 30000 + ((time + 90000) % 2244.04) / 2244.04);
    near(moon, [earth[0] + 10 * zoom * Math.sin(earthAngle), earth[1] - 10 * zoom * Math.cos(earthAngle),
      zoom, zoom, 0, 128, 128, 128, 1]);
    const saturnAngle = -2 * Math.PI * ((time + 90000) % 882695.25) / 882695.25;
    const [c, s] = [Math.cos(saturnAngle), Math.sin(saturnAngle)];
    const [width, height] = [440 * .04676, 440 * .0234];
    const [pivotX, pivotY] = [width * .02, height * .1];
    const [dx, dy] = [width * .52 - 440 * .023, height * .60 - 440 * .012];
    const [rx, ry] = [width / 2, height / 2];
    const ring = shapes[shapes.indexOf(saturn) + 1];
    outer(ring, [saturn[0] + (dx * c - dy * s - pivotX) * zoom,
      saturn[1] + (dx * s + dy * c - pivotY) * zoom, rx * zoom, ry * zoom, 0, 152, 118, 65, 1], [1, 0],
    [[0, 1, rx + 1, ry + 1], [3, 1, rx, ry], [-3, 1, rx, ry]].map(part => part.map(value => value * zoom)));
  }
  for (const time of [0, 5000, 26000, 88800]) satellites(time, 1);
  const authoredMask = authoredShapes.at(-1);
  assert.equal(authoredMask[0], 'mask');
  const beltAngle = -2 * Math.PI * 90000 / 179955.83;
  near(authoredMask.slice(1, 6), [.7, 321, 181, Math.cos(beltAngle), Math.sin(beltAngle)]);
  assert.deepEqual(authoredMask[6].slice(0, 3), [
    [300, 300, 150, 150, 255, 255, 255], [150, 150, 150], [150, 150, 105]
  ]);
  assert.equal(authoredMask[6][3].length, 175);
  assert.equal(authoredMask[6][3].filter(([x, y]) => x === 104 && y === 250).length, 2);
  const fullConfig = authored.__ls_layers().at(-1)[3].at(-1)[6];
  authored.wallpaperPropertyListener.applyUserProperties({zoom: {value: 45}});
  authored.__ls_tick(0);
  const smallGlow = authored.__ls_layers().at(-1)[3][0];
  assert.deepEqual(Array.from(smallGlow.slice(0, 3)), ['glow', 289, 149]);
  near(smallGlow[3][0], [62, 62]);
  near(smallGlow[3][1], [31, 31, 9, 9, 9]);
  near(smallGlow[3][2][0], [31, 31, 9.9, 9.9, 9.9, 4.5, 255, 107, 0, .4]);
  near(smallGlow[3][2][1], [31, 31, 13.95, 13.95, 13.95, 9.9, 255, 203, 0, .13]);
  const smallMask = authored.__ls_layers().at(-1)[3].at(-1);
  near(smallMask.slice(1, 6), [.7, 321.5, 181.5, Math.cos(beltAngle), Math.sin(beltAngle)]);
  const smallConfig = smallMask[6];
  assert.notEqual(smallConfig, fullConfig);
  near(smallConfig[0], [135, 135, 67.5, 67.5, 255, 255, 255]);
  near(smallConfig[1], [67.5, 67.5, 67.5]);
  near(smallConfig[2], [67.5, 67.5, 47.5]);
  near(smallConfig[3][0], [118.35, 43.2, .7, .7, .7, .586]);
  authored.__ls_tick(5000);
  assert.equal(authored.__ls_layers().at(-1)[3].at(-1)[6], smallConfig);
  assert.equal(authored.__ls_layers().at(-1)[3][0][3], smallGlow[3]);
  authored.wallpaperPropertyListener.applyUserProperties({zoom: {value: 50}, themeOn: {value: true}, starsOn: {value: false},
    schemecolor: {value: '.5 .8 1'}});
  assert.equal(authored.__ls_background(), '#80ccff');
  assert.equal(layers(authored).length, 1);
  assert.deepEqual(layers(authored)[0][3][2], [321, 181, 18.5, 18.5, 1, 102, 166, 229, 0.12]);
  for (const time of [0, 26000]) satellites(time, .5);
  authored.wallpaperPropertyListener.applyUserProperties({solarOn: {value: false}});
  assert.deepEqual(layers(authored), []);
}

const masks = host(320, 200);
masks.__ls_configureImages('pages/index.html', [
  {name: 'tiles/emblem.svg', asset: '2', width: 40, height: 20},
  {name: 'tiles/track.svg', asset: '3', width: 40, height: 40},
  {name: 'tiles/picture.png', asset: '4', width: 40, height: 20},
]);
assert.equal(masks.__ls_initDom(`<style>
  .assembly { position: fixed; left: 40%; top: 8%; width: 48vh; height: 48vh;
    display: flex; justify-content: center; align-items: center; opacity: .8; }
  .tile { position: absolute; width: 50%; height: 50%; background-color: black; }
  .badge { -webkit-mask-image: url('../tiles/emblem.svg'); mask-repeat: no-repeat; }
  .track { width: 75%; height: 75%; mask-image: url(../tiles/track.svg);
    -webkit-animation: rotation 4s linear infinite; }
  .off-center { left: 4px; bottom: 6px; width: 48px; height: 24px; mask-position: center;
    mask-size: contain; mask-image: url(../tiles/track.svg); mask-repeat: no-repeat;
    transform: rotate(90deg); transform-origin: 0 0; }
  .picture { mask-image: url(../tiles/picture.png); mask-repeat: no-repeat; }
  .external { mask-image: url(https://example.test/tiles/track.svg); }
  .fragment { mask-image: url(../tiles/track.svg#mask); }
  .escape { mask-image: url(../../tiles/track.svg); }
  .missing { mask-image: url(../tiles/missing.svg); }
  .luminance { mask-image: url(../tiles/track.svg); mask-mode: luminance; }
  #overlay-picture { position: fixed; left: 50%; top: 10%; right: 0; height: 80%;
    background-image: url(../tiles/picture.png); background-size: contain; background-repeat: no-repeat; }
  @-webkit-keyframes rotation { from { -webkit-transform: rotate(360deg); }
    to { -webkit-transform: rotate(0deg); } }
</style><body><div class="assembly" id="mask-group">
  <div class="tile badge" id="badge"></div><div class="tile track" id="track"></div>
  <div class="tile off-center"></div><div class="tile picture"></div>
  <div class="tile external"></div><div class="tile fragment"></div><div class="tile escape"></div>
  <div class="tile missing"></div><div class="tile luminance"></div>
  <section><div class="tile badge"></div></section>
</div><div id="overlay-picture"></div><canvas id="flow"></canvas></body>`), 2);
const [flow, maskLayer, fixedPicture] = layers(masks);
assert.deepEqual(flow, [1, 1, 'source-over']);
assert.deepEqual(maskLayer.slice(0, 3), ['css-shapes', .8, 'source-over']);
assert.equal(maskLayer[3].length, 4);
assert.deepEqual(maskLayer[3][0], ['asset-mask', 1, 176, 52, 48, 24, 1, 0, 2, 'rgba(0,0,0,1)']);
assert.deepEqual(maskLayer[3][2].slice(0, 6), ['asset-mask', 1, 120, 106, 24, 24]);
assert.deepEqual(maskLayer[3][3], ['asset-mask', 1, 172, 50, 40, 20, 1, 0, 4, 'rgba(0,0,0,1)']);
assert.deepEqual(fixedPicture, [4, 1, 'source-over', [160, 20, 160, 80, 1]]);
masks.wallpaperPropertyListener = {applyUserProperties(properties) {
  assert.equal(properties.showBadge.value, true);
  assert.equal(properties.showBadge.text, 'Show badge');
  assert.equal(properties.showTrack.value, false);
  assert.equal(properties.showPicture.value, false);
  assert.equal(properties.untyped.value, 'true');
  assert.equal(properties.invalid.value, 'unknown');
}};
const showBadge = Object.freeze({type: 'bool', value: 'true', text: 'Show badge'});
masks.__ls_ready({showBadge, showTrack: {type: 'bool', value: 'false'},
  showPicture: {type: 'bool', value: false}, untyped: {value: 'true'},
  invalid: {type: 'bool', value: 'unknown'}});
assert.equal(showBadge.value, 'true');
masks.__ls_tick(1000);
near(layers(masks)[1][3][1].slice(1, 8), [1, 176, 64, 72, 72, 0, -1]);

const badgeStyle = masks.document.getElementById('badge').style;
badgeStyle.backgroundColor = 'rgba(21, 42, 63, 0.5)';
badgeStyle.width = '75%';
badgeStyle.height = '75%';
badgeStyle.opacity = .4;
masks.document.getElementById('track').style.display = 'none';
masks.innerWidth = 400;
masks.innerHeight = 251;
const resized = layers(masks)[1][3];
assert.equal(resized.length, 3);
near(resized[0].slice(1, 8), [.4, 220.24, 57.73, 90.36, 45.18, 1, 0]);
assert.deepEqual(resized[0].slice(8), [2, 'rgba(21,42,63,0.5)']);
masks.document.getElementById('track').style.display = 'block';
near(layers(masks)[1][3][1].slice(1, 8), [1, 220.24, 80.32, 90.36, 90.36, 0, -1]);
masks.document.getElementById('mask-group').style.display = 'none';
assert.deepEqual(layers(masks).map(layer => layer[0]), [1, 4]);

console.log('web CSS shapes host tests passed');
