'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const boot = fs.readFileSync(path.join(__dirname, '../src/liveshell_web_boot.hpp'), 'utf8')
  .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const calls = [];
const sizes = new Map([[100,[6,3]]]);
const snapshots = [];
let nextHandle=0;
const context = vm.createContext({
  __ls_new: (w,h) => { sizes.set(++nextHandle,[w,h]);return nextHandle; },
  __ls_size: (handle,w,h) => { if(w!==undefined)sizes.set(handle,[w,h]);return sizes.get(handle); },
  __ls_asset: () => 100,
  __ls_pattern: handle => { snapshots.push(handle);return snapshots.length+100; },
  __ls_color: value => value,
  __ls_cmd: (...args) => { calls.push(args);return args[1]===9?{width:10}:args[1]===22||args[1]===23; },
});
const run = script => vm.runInContext(script, context);
run(boot);
run("const ctx = document.createElement('canvas').getContext('2d')");
run(`ctx.fillStyle=' LiMe\\t'; ctx.strokeStyle=' ReBeccAPurPle ';
 ctx.fillRect(0,0,1,1); ctx.strokeRect(0,0,1,1);`);
assert.equal(run('ctx.fillStyle'), '#00ff00');
assert.equal(run('ctx.strokeStyle'), '#663399');
const namedPaintCommands = calls.splice(0);
assert.equal(namedPaintCommands[0][6], '#00ff00');
assert.equal(namedPaintCommands[1][2], '#663399');
for (const [color, expected] of [
 [' RGB(100%, 50%, 0%) ', '#ff8000'],
 ['rgb(100% 128 0% / 25%)', 'rgba(255,128,0,0.25)'],
 ['rgba(10, 20, 30, 50%)', 'rgba(10,20,30,0.5)'],
 ['rgb(1e2 2e1 .5)', '#641401'],
 ['rgb(-10 120% 300 / 150%)', '#00ffff'],
 ['rgba(255 0 0 / -10%)', 'rgba(255,0,0,0)'],
 ['hsl(120, 100%, 50%)', '#00ff00'],
 ['hsl(-120deg 100% 50%)', '#0000ff'],
 ['hsla(200grad, 100%, 50%, 50%)', 'rgba(0,255,255,0.5)'],
 ['hsl(3.141592653589793rad 100% 50%)', '#00ffff'],
 ['hsla(1.5turn 100% 50% / .25)', 'rgba(0,255,255,0.25)'],
 ['hsl(120 100 50%)', '#00ff00'],
 ['rgb(none 50% 0 / none)', 'rgba(0,128,0,0)'],
 ['hsl(0 150% -10%)', '#000000'],
 ['#aBc', '#aabbcc'],
 ['#AbC3', 'rgba(170,187,204,0.2)'],
 ['#12345633', 'rgba(18,52,86,0.2)'],
]) {
 run(`ctx.fillStyle=ctx.strokeStyle=${JSON.stringify(color)};
  ctx.fillRect(0,0,1,1); ctx.strokeRect(0,0,1,1);`);
 const [fill, stroke] = calls.splice(0);
 assert.equal(fill[6], expected, color);
 assert.equal(stroke[2], expected, color);
}
run("ctx.fillStyle='#123456'; ctx.strokeStyle='#654321'");
for (const color of [
 '', '#12345', 'rgb(1, 2 3)', 'rgb(1 2 3, .5)', 'rgb(10%, 20, 30%)',
 'rgb(1, 2, 3 / .5)', 'rgb(1 2 3 /)', 'rgba(1 2 / .5)',
 'hsl(120px 100% 50%)', 'hsl(120, 100, 50%)', 'hsl(120, 100%, 50% / .5)',
]) {
 run(`ctx.fillStyle=ctx.strokeStyle=${JSON.stringify(color)}`);
 assert.equal(run('ctx.fillStyle'), '#123456', color);
 assert.equal(run('ctx.strokeStyle'), '#654321', color);
}
run("ctx.strokeStyle='black'");
run(`const conic = ctx.createConicGradient('-1', 15, {valueOf(){return 20;}});
 conic.addColorStop(0,'red'); conic.addColorStop(.5,' DarkSlateGrey\\n');
 conic.addColorStop(.75,'hsl(.5turn 100% 50% / 25%)');
 conic.addColorStop(1,' TRANSPARENT '); ctx.fillStyle=conic; ctx.fillRect(0,0,1,1);`);
const gradient = calls.pop()[6];
assert.deepEqual(JSON.parse(JSON.stringify(gradient)),{kind:'conic',args:[-1,15,20],
 stops:[[0,'#ff0000'],[.5,'#2f4f4f'],[.75,'rgba(0,255,255,0.25)'],[1,'transparent']]});
for(const code of ['ctx.createConicGradient(0,1)','ctx.createConicGradient(NaN,0,0)',
 'ctx.createConicGradient(0,Infinity,0)','ctx.createConicGradient(0,0,1n)'])
 assert.throws(()=>run(code),{name:'TypeError'});
run("ctx.fillStyle='black'");
assert.throws(() => run(`
 let matrixEntriesRead=0, matrixIteratorClosed=false;
 new DOMMatrix({*[Symbol.iterator](){
  try{for(;;){++matrixEntriesRead;yield 1;}}
  finally{matrixIteratorClosed=true;}
 }});
`), {name:'TypeError'});
assert.equal(run('matrixEntriesRead'),17);
assert.equal(run('matrixIteratorClosed'),true);
run("ctx.arcTo('1',2,3,4,5)");
assert.deepEqual(calls.pop(), [1,20,1,2,3,4,5]);
assert.throws(() => run('ctx.arcTo(1,2,3,4)'), {name:'TypeError'});
assert.throws(() => run('ctx.arcTo(1,2,3,4,-5)'), {name:'IndexSizeError'});
assert.deepEqual(calls.pop(), [1,20,1,2,3,4,-5]);
run('ctx.arcTo(NaN,2,3,4,-5)');
assert.equal(calls.length, 0);

const rounded = [1,21,10,20,-30,40];
run('ctx.roundRect(10,20,-30,40)');
assert.deepEqual(calls.pop(), [...rounded,0,0,0,0,0,0,0,0]);
run('ctx.roundRect(10,20,-30,40,[2,{x:4,y:5},{y:7}])');
assert.deepEqual(calls.pop(), [...rounded,2,2,4,5,0,7,4,5]);
run('ctx.roundRect(10,20,-30,40,new Set([1,2]))');
assert.deepEqual(calls.pop(), [...rounded,1,1,2,2,1,1,2,2]);
assert.throws(() => run('ctx.roundRect(1,2,3)'), {name:'TypeError'});
assert.throws(() => run('ctx.roundRect(1,2,3,4,[])'), {name:'RangeError'});
assert.throws(() => run('ctx.roundRect(1,2,3,4,[{x:4,y:-1}])'), {name:'RangeError'});
run('ctx.roundRect(1,2,3,4,[Infinity,-1])');
run('ctx.roundRect(NaN,2,3,4,[])');
assert.equal(calls.length, 0);
assert.throws(() => run(`
 let returned=false;
 const radii = {
   *[Symbol.iterator]() { try { for(;;) yield 1; } finally { returned=true; } }
 };
 ctx.roundRect(1,2,3,4,radii);
`), {name:'RangeError'});
assert.equal(run('returned'), true);
assert.equal(run("ctx.isPointInPath('2',3,'evenodd')"), true);
assert.deepEqual(calls.pop(), [1,22,2,3,true]);
assert.equal(run("ctx.lineWidth=5;ctx.lineCap='round';ctx.isPointInStroke(5,6)"), true);
assert.deepEqual(calls.pop(), [1,23,5,6,5,10,'round','miter']);
assert.equal(run('ctx.isPointInPath(NaN,3)'), false);
assert.equal(run('ctx.isPointInStroke(4,Infinity)'), false);
assert.throws(() => run("ctx.isPointInPath(2,3,'other')"), {name:'TypeError'});
assert.throws(() => run('ctx.isPointInStroke(2)'), {name:'TypeError'});
assert.equal(calls.length, 0);
run('const p = new Path2D(); p.rect(1,2,3,4); const copy = new Path2D(p);');
assert.deepEqual(calls.splice(0), [[2,14,1,2,3,4],[3,24,2,false,1,0,0,1,0,0]]);
run('copy.addPath(p,{m11:2,a:2,e:10});');
assert.deepEqual(calls.pop(), [3,24,2,true,2,0,0,1,10,0]);
run('copy.addPath(p,{m12:NaN,b:NaN})');
assert.throws(() => run('copy.addPath(p,{m11:2,a:3})'), {name:'TypeError'});
assert.throws(() => run('copy.addPath({})'), {name:'TypeError'});
run("const parsed = new Path2D('M0 0 Z')");
assert.deepEqual(calls.pop(), [4,25,'M0 0 Z']);
run("new Path2D({toString(){return 'M2 4'}})");
assert.deepEqual(calls.pop(), [5,25,'M2 4']);
assert.throws(() => run("new Path2D(' '.repeat(128*1024+1))"), {name:'RangeError'});
assert.throws(() => run('new Path2D(Symbol())'), {name:'TypeError'});
assert.equal(calls.length, 0);
run("ctx.fill(copy,'evenodd');ctx.stroke(copy);");
assert.equal(calls[0][1],18);assert.deepEqual(calls[0].slice(-2),[true,3]);
assert.equal(calls[1][1],19);assert.equal(calls[1].at(-1),3);
calls.length=0;
assert.equal(run("ctx.isPointInPath(copy,1,2,'evenodd')"),true);
assert.equal(run('ctx.isPointInStroke(p,2,3)'),true);
assert.deepEqual(calls.splice(0),[[1,22,1,2,true,3],[1,23,2,3,5,10,'round','miter',2]]);
const currentDash = () => Array.from(run('ctx.getLineDash()'));
assert.deepEqual(currentDash(),[]);
assert.equal(run('ctx.lineDashOffset'),0);
run(`const dashInput=['3',0,2];
 ctx.setLineDash(dashInput);
 dashInput[0]=99;
 ctx.getLineDash()[0]=99;
 ctx.lineDashOffset='-2.5';
`);
assert.deepEqual(currentDash(),[3,0,2,3,0,2]);
assert.equal(run('ctx.lineDashOffset'),-2.5);
run('ctx.setLineDash([-1,2]);ctx.setLineDash([Infinity]);ctx.lineDashOffset=NaN');
assert.deepEqual(currentDash(),[3,0,2,3,0,2]);
assert.equal(run('ctx.lineDashOffset'),-2.5);
for (const input of ['', 'null', "'12'", '{length:2}', '[1n]'])
  assert.throws(() => run(`ctx.setLineDash(${input})`), {name:'TypeError'});
assert.throws(() => run('ctx.lineDashOffset=1n'), {name:'TypeError'});
assert.throws(() => run('ctx.setLineDash(Array(65).fill(1))'), {name:'RangeError'});
assert.throws(() => run(`
 let dashIteratorClosed=false;
 ctx.setLineDash({*[Symbol.iterator](){
  try{for(;;)yield 1;}finally{dashIteratorClosed=true;}
 }});
`), {name:'RangeError'});
assert.equal(run('dashIteratorClosed'),true);
assert.deepEqual(currentDash(),[3,0,2,3,0,2]);
const strokeStyle = ['#000000',1,'source-over',5,10,'round','miter'];
const dashStyle = args => args.map(value => Array.isArray(value) ? Array.from(value) : value);
run(`ctx.stroke();ctx.stroke(p);
 ctx.isPointInStroke(2,3);ctx.isPointInStroke(p,2,3);
 ctx.strokeRect('1',2,-3,0);
`);
assert.deepEqual(calls.splice(0).map(dashStyle),[
 [1,19,...strokeStyle,null,[3,0,2,3,0,2],-2.5],
 [1,19,...strokeStyle,2,[3,0,2,3,0,2],-2.5],
 [1,23,2,3,5,10,'round','miter',null,[3,0,2,3,0,2],-2.5],
 [1,23,2,3,5,10,'round','miter',2,[3,0,2,3,0,2],-2.5],
 [1,29,...strokeStyle,1,2,-3,0,[3,0,2,3,0,2],-2.5],
]);
run('ctx.strokeRect(1,2,0,-0);ctx.strokeRect(Infinity,2,3,4)');
assert.throws(() => run('ctx.strokeRect(1,2,3)'), {name:'TypeError'});
assert.throws(() => run('ctx.strokeRect(1,2,3,4n)'), {name:'TypeError'});
assert.equal(calls.length,0);
run('ctx.save();ctx.setLineDash(new Set([2,4]));ctx.lineDashOffset=9');
assert.deepEqual(currentDash(),[2,4]);
run('ctx.setLineDash(Array(128).fill(1))');
assert.equal(currentDash().length,128);
run('ctx.setLineDash([]);ctx.strokeRect(1,2,0,4);ctx.restore()');
assert.deepEqual(calls.splice(0),[[1,2],[1,29,...strokeStyle,1,2,0,4],[1,3]]);
assert.deepEqual(currentDash(),[3,0,2,3,0,2]);
assert.equal(run('ctx.lineDashOffset'),-2.5);
run("ctx.clip('evenodd');ctx.clip(copy);");
assert.deepEqual(calls.splice(0),[[1,26,true],[1,26,false,3]]);
assert.throws(() => run("ctx.clip(copy,'wrong')"), {name:'TypeError'});
run('ctx.lineWidth=9;ctx.reset()');
assert.equal(run('ctx.lineWidth'),1);
assert.deepEqual(currentDash(),[]);
assert.equal(run('ctx.lineDashOffset'),0);
run('ctx.setLineDash([3]);ctx.lineDashOffset=6;ctx.canvas.width=10');
assert.deepEqual(currentDash(),[]);
assert.equal(run('ctx.lineDashOffset'),0);
run("ctx.setTransform({m11:2,a:2,m21:0.5,f:7});ctx.transform('1',2,3,4,5,6)");
assert.deepEqual(calls.splice(0),[[1,7,2,0,0.5,1,0,7],[1,27,1,2,3,4,5,6]]);
run('ctx.setTransform();ctx.setTransform(null);ctx.resetTransform()');
assert.deepEqual(calls.splice(0),Array.from({length:3},()=>[1,7,1,0,0,1,0,0]));
run('ctx.setTransform(1,0,0,1,NaN,0);ctx.setTransform({e:Infinity});ctx.transform(1,0,0,1,0,Infinity)');
assert.throws(()=>run('ctx.setTransform({a:2,m11:3})'),{name:'TypeError'});
assert.throws(()=>run('ctx.setTransform(1)'),{name:'TypeError'});
assert.throws(()=>run('ctx.setTransform(1,2)'),{name:'TypeError'});
assert.throws(()=>run('ctx.transform(1,0,0,1,0)'),{name:'TypeError'});
assert.equal(calls.length,0);

const matrixEntries = expression => Array.from(run(`(${expression}).toFloat64Array()`));
for (const kind of ['Float32Array', 'Float64Array']) {
  const factory = `DOMMatrix.from${kind}`;
  const otherKind = kind === 'Float32Array' ? 'Float64Array' : 'Float32Array';
  assert.deepEqual(matrixEntries(`${factory}(new ${kind}([1,2,3,4,5,6]))`),
    [1,2,0,0,3,4,0,0,0,0,1,0,5,6,0,1]);
  assert.equal(run(`${factory}(new ${kind}(6)).is2D`), true);
  assert.equal(run(`${factory}(new ${kind}(16)).is2D`), false);
  assert.deepEqual(matrixEntries(`${factory}(${kind}.from({length:16}, (_,i)=>i+1))`),
    Array.from({length:16}, (_,i)=>i+1));
  assert.deepEqual(Array.from(run(`(() => {
    class Input extends ${kind} {
      get length(){throw Error('length getter called');}
      get buffer(){throw Error('buffer getter called');}
      get [Symbol.toStringTag](){throw Error('tag getter called');}
      [Symbol.iterator](){throw Error('iterator called');}
    }
    class Matrix extends DOMMatrix {}
    const values=new Input([1,0,0,1,7,8]);
    const matrix=Matrix.from${kind}(values);
    values[4]=12;
    matrix.f=9;
    return [Object.getPrototypeOf(matrix)===DOMMatrix.prototype,matrix.e,values[5]];
  })()`)), [true,7,8]);
  for (const input of ['', 'null', '[1,2,3,4,5,6]', `new ${otherKind}(6)`, `new ${kind}(0)`,
    `new ${kind}(7)`, `Object.create(${kind}.prototype)`, `new Proxy(new ${kind}(6), {})`,
    `Object.defineProperty(new Int32Array(6), Symbol.toStringTag, {value:'${kind}'})`,
    `new ${kind}(new SharedArrayBuffer(6 * ${kind}.BYTES_PER_ELEMENT))`]) {
    assert.throws(() => run(`${factory}(${input})`), {name:'TypeError'});
  }
  if (run("'resizable' in ArrayBuffer.prototype")) {
    assert.throws(() => run(`${factory}(new ${kind}(new ArrayBuffer(48,{maxByteLength:96}),0,6))`),
      {name:'TypeError'});
  }
  context.foreignMatrixArray = new globalThis[kind]([1,0,0,1,7,8]);
  assert.equal(run(`${factory}(foreignMatrixArray).e`), 7);
  structuredClone(context.foreignMatrixArray.buffer, {transfer:[context.foreignMatrixArray.buffer]});
  assert.throws(() => run(`${factory}(foreignMatrixArray)`), {name:'TypeError'});
}
run('const baseMatrix = new DOMMatrix([2,0,0,4,7,8]);');
assert.deepEqual(matrixEntries("baseMatrix.translate('2',3)"),
 [2,0,0,0,0,4,0,0,0,0,1,0,11,20,0,1]);
assert.deepEqual(matrixEntries('baseMatrix'),
 [2,0,0,0,0,4,0,0,0,0,1,0,7,8,0,1]);
assert.equal(run('baseMatrix.translate(0,0,-0).is2D'), true);
assert.equal(run('baseMatrix.translate(0,0,5).is2D'), false);
assert.equal(run('baseMatrix.translate(0,0,5).m43'), 5);
assert.equal(run('new DOMMatrix().translate(Infinity,2).m42'), 2);
assert.deepEqual(matrixEntries('new DOMMatrix().rotate(30).translate(Infinity)').slice(12),
 [Infinity,Infinity,NaN,NaN]);
assert.equal(run('new DOMMatrix().scale(Infinity).m12'), 0);
assert.equal(run('new DOMMatrix().scale(2,undefined).m22'), 2);
assert.equal(run('new DOMMatrix().scale(2,undefined,1).m22'), NaN);
assert.deepEqual(matrixEntries('baseMatrix.scale(NaN)'),
 [...Array(8).fill(NaN),0,0,1,0,7,8,0,1]);
assert.deepEqual(matrixEntries('new DOMMatrix([Infinity,NaN,0,4,7,8]).scale()'),
 [Infinity,NaN,0,0,0,4,0,0,0,0,1,0,7,8,0,1]);
assert.deepEqual(matrixEntries('new DOMMatrix().scale(2,3,4,5,6,7)'),
 [2,0,0,0,0,3,0,0,0,0,4,0,-5,-12,-21,1]);
assert.equal(run('new DOMMatrix().scale(1,1,1,0,0,1).is2D'), false);
assert.deepEqual(matrixEntries('baseMatrix.scaleNonUniform(3)'),
 [6,0,0,0,0,4,0,0,0,0,1,0,7,8,0,1]);
assert.deepEqual(matrixEntries('baseMatrix.scaleNonUniform(undefined,3)'),
 [2,0,0,0,0,12,0,0,0,0,1,0,7,8,0,1]);
assert.deepEqual(matrixEntries('baseMatrix.scale3d(2,3,4,5)'),
 [4,0,0,0,0,8,0,0,0,0,2,0,1,-8,-5,1]);
assert.equal(run('baseMatrix.scale3d().is2D'), true);
assert.equal(run('baseMatrix.scale3d(2).is2D'), false);
assert.equal(run('baseMatrix.scale3d(1,0,0,1).is2D'), false);
run('const vectorMatrix = new DOMMatrix();');
assert.equal(run(`vectorMatrix.scale3dSelf({valueOf(){
  if (vectorMatrix.scaleValueRead) throw new Error('Scale converted twice');
  vectorMatrix.scaleValueRead=true;
  return 3;
 }}) === vectorMatrix`), true);
assert.equal(run('vectorMatrix.m33'), 3);
assert.equal(run('vectorMatrix.rotateFromVectorSelf(0,-1) === vectorMatrix'), true);
assert.equal(run('vectorMatrix.m12'), -3);
assert.equal(run('vectorMatrix.is2D'), false);
assert.deepEqual(matrixEntries('baseMatrix.rotateFromVector(0,"1")'),
 [0,4,0,0,-2,0,0,0,0,0,1,0,7,8,0,1]);
assert.equal(run('baseMatrix.rotateFromVector(-0,-0).a'), 2);
assert.equal(run('baseMatrix.rotateFromVector(3,4).is2D'), true);
assert.ok(Math.abs(run('baseMatrix.rotateFromVector(3,4).b')-3.2)<1e-12);
assert.deepEqual(matrixEntries('baseMatrix'),
 [2,0,0,0,0,4,0,0,0,0,1,0,7,8,0,1]);
run('const mutableMatrix = new DOMMatrix();');
assert.equal(run('mutableMatrix.translateSelf(3) === mutableMatrix'), true);
assert.equal(run('mutableMatrix.scaleSelf(2) === mutableMatrix'), true);
assert.equal(run('mutableMatrix.rotateSelf(90,undefined) === mutableMatrix'), true);
assert.deepEqual(matrixEntries('mutableMatrix'),
 [0,2,0,0,-2,0,0,0,0,0,1,0,3,0,0,1]);
assert.deepEqual(matrixEntries('new DOMMatrix().rotate(90,90,90)'),
 [0,0,-1,0,0,1,0,0,1,0,0,0,0,0,0,1]);
assert.equal(run('new DOMMatrix().rotate(360,0,0).is2D'), false);
assert.equal(run('new DOMMatrix().rotate(90,undefined,30).m11'), NaN);
assert.deepEqual(matrixEntries('new DOMMatrix().rotate(Infinity)'),
 [...Array(8).fill(NaN),0,0,1,0,0,0,0,1]);
assert.equal(run('new DOMMatrix().rotate(Infinity).is2D'), true);
assert.deepEqual(matrixEntries('baseMatrix.rotateAxisAngle(-0,0,"-8",90)'),
 matrixEntries('baseMatrix.rotate(-90)'));
assert.equal(run('baseMatrix.rotateAxisAngle(0,0,-8,90).is2D'), true);
assert.deepEqual(matrixEntries('baseMatrix.rotateAxisAngle(0,0,0,90)'), matrixEntries('baseMatrix'));
assert.deepEqual(matrixEntries('baseMatrix.rotateAxisAngle()'), matrixEntries('baseMatrix'));
assert.equal(run('baseMatrix.rotateAxisAngle(1,0,0).is2D'), false);
assert.equal(run('baseMatrix.is2D'), true);
assert.deepEqual(matrixEntries('baseMatrix.rotateAxisAngle(8,0,0,90)'),
 matrixEntries('baseMatrix.rotate(90,0,0)'));
assert.deepEqual(matrixEntries('baseMatrix.rotateAxisAngle(0,8,0,90)'),
 matrixEntries('baseMatrix.rotate(0,90,0)'));
run('const axisMatrix = new DOMMatrix().translate(5,6,7);');
assert.equal(run('axisMatrix.rotateAxisAngleSelf(1e308,1e308,1e308,120) === axisMatrix'), true);
assert.equal(run('axisMatrix.is2D'), false);
const axisPoint=run('axisMatrix.transformPoint(new DOMPoint(1,0,0))');
assert.ok(Math.abs(axisPoint.x-5)<1e-12);
assert.ok(Math.abs(axisPoint.y-7)<1e-12);
assert.ok(Math.abs(axisPoint.z-7)<1e-12);
assert.deepEqual(matrixEntries('baseMatrix.skewX(Infinity)'),
 [2,0,0,0,NaN,NaN,NaN,NaN,0,0,1,0,7,8,0,1]);
assert.ok(Math.abs(run('baseMatrix.skewX(45).c')-2)<1e-12);
assert.ok(Math.abs(run('baseMatrix.skewY(45).b')-4)<1e-12);
assert.equal(run('mutableMatrix.skewXSelf(0).skewYSelf(0) === mutableMatrix'), true);
assert.deepEqual(matrixEntries('baseMatrix.flipX().flipY()').map(value=>Object.is(value,-0)?0:value),
 [-2,0,0,0,0,-4,0,0,0,0,1,0,7,8,0,1]);
run('ctx.setTransform(baseMatrix.translate(2,3).rotate(90))');
run('ctx.setTransform(baseMatrix.translate(2,3).rotateAxisAngle(0,0,1,90))');
assert.deepEqual(calls.splice(0),[[1,7,0,4,-2,0,11,20],[1,7,0,4,-2,0,11,20]]);
run(`
 const patternCanvas=document.createElement('canvas'),patternSource=patternCanvas.__h;
 patternCanvas.width=8;patternCanvas.height=4;
 const pattern=ctx.createPattern(patternCanvas,'repeat-x');
 patternCanvas.width=6;
 ctx.fillStyle=ctx.strokeStyle=pattern;
 ctx.save();
 ctx.fillStyle=ctx.strokeStyle='red';
 ctx.restore();
 pattern.setTransform(new DOMMatrix([2,0,0,3,7,9]));
`);
assert.deepEqual(snapshots,[run('patternSource')]);
assert.equal(run('ctx.fillStyle===pattern&&ctx.strokeStyle===pattern&&pattern instanceof CanvasPattern'),true);
assert.equal(run('Object.prototype.toString.call(pattern)'),'[object CanvasPattern]');
assert.throws(() => run('new CanvasPattern()'), {name:'TypeError'});
assert.throws(() => run('CanvasPattern.prototype.setTransform.call(Object.create(CanvasPattern.prototype))'), {name:'TypeError'});
assert.throws(() => run('pattern.setTransform({a:2,m11:3})'), {name:'TypeError'});
assert.throws(() => run("ctx.createPattern(patternCanvas,'Repeat')"), {name:'SyntaxError'});
assert.throws(() => run("ctx.createPattern({},'repeat')"), {name:'TypeError'});
assert.throws(() => run('patternCanvas.height=0;ctx.createPattern(patternCanvas,null)'), {name:'InvalidStateError'});
run(`
 pattern.setTransform({e:Infinity});
 ctx.imageSmoothingEnabled=false;
 ctx.fillRect(0,0,20,20);ctx.fill(p);ctx.stroke(p);ctx.strokeRect(0,0,20,20);
 ctx.imageSmoothingEnabled=true;
 ctx.fillText('pattern',10,12);
`);
const snapshotPaint = paint => JSON.parse(JSON.stringify(paint));
const expectedPattern = {kind:'pattern',source:101,width:8,height:4,matrix:[2,0,0,3,7,9],
 repeat:[true,false],smoothing:false};
const patternCommands = calls.splice(0).filter(args=>[0,18,19,29,8].includes(args[1]));
assert.deepEqual(patternCommands.map(args=>args[1]),[0,18,19,29,8]);
for(const args of patternCommands){
 const paint=args[args[1]===0?6:args[1]===8?5:2];
 assert.deepEqual(snapshotPaint(paint),{...expectedPattern,smoothing:args[1]===8});
}
run(`
 __ls_configureImages('index.html',[{name:'tile.png',asset:'tile',width:12,height:6}]);
 const patternImage=new Image(3,2);
 patternImage.src='tile.png';
 const brokenPatternImage=new Image();
 brokenPatternImage.src='missing.png';
`);
assert.equal(run('ctx.createPattern(patternImage)'),null);
assert.equal(run("ctx.createPattern(patternImage,'invalid')"),null);
run('__ls_tick(0)');
assert.throws(() => run('ctx.createPattern(brokenPatternImage)'),{name:'InvalidStateError'});
for(const [repetition,repeat] of [['null',[true,true]],["''",[true,true]],["'repeat-y'",[false,true]],["'no-repeat'",[false,false]]]){
 run(`ctx.fillStyle=ctx.createPattern(patternImage,${repetition});ctx.fillRect(0,0,1,1)`);
 assert.equal(snapshots.at(-1),100);
 assert.deepEqual(snapshotPaint(calls.pop()[6]),{kind:'pattern',source:100+snapshots.length,width:12,height:6,
  matrix:[1,0,0,1,0,0],repeat,smoothing:true});
}
run(`
 ctx.fillStyle='red';
 ctx.globalAlpha=0.75;
 ctx.globalCompositeOperation='multiply';
 ctx.font='24px "Fixture Family", sans-serif';
 ctx.font='24px';
 ctx.textAlign='center';
 ctx.textBaseline='middle';
 ctx.measureText=()=>{throw Error('fillText must not call measureText');};
 ctx.fillText(123,'40','30','15');
 ctx.save();
 ctx.font='italic 16px serif';
 ctx.textAlign='end';
 ctx.textBaseline='top';
 ctx.fillText('top',40,30,Infinity);
 ctx.restore();
 ctx.fillText('restored',40,30);
 ctx.textAlign='start';
 ctx.textBaseline='alphabetic';
 ctx.fillText('start',40,30);
 for(const [x,y,maxWidth] of [[NaN,1,2],[1,Infinity,2],[1,2,0],[1,2,-1],[1,2,-Infinity],[1,2,NaN]]){
  ctx.fillText('invalid',x,y,maxWidth);
 }
 delete ctx.measureText;
`);
const textCommands = calls.splice(0).map(args=>args[1]===8
 ? [...args.slice(0,9),JSON.parse(JSON.stringify(args[9])),...args.slice(10)]
 : args);
const fixtureFont = {families:['fixture family','sans-serif'],regular:true};
assert.deepEqual(textCommands,[
 [1,8,'123',40,42,'#ff0000',24,0.75,'multiply',fixtureFont,0.5,15],
 [1,2],
 [1,8,'top',40,46,'#ff0000',16,0.75,'multiply',{families:['serif'],regular:false},1,null],
 [1,3],
 [1,8,'restored',40,42,'#ff0000',24,0.75,'multiply',fixtureFont,0.5,null],
 [1,8,'start',40,30,'#ff0000',24,0.75,'multiply',fixtureFont,0,null],
]);
const setFilter = value => run(`ctx.filter = ${JSON.stringify(value)}`);
const currentFilter = () => run('ctx.filter');
const takeFilterCalls = () => calls.splice(0).map(args =>
  args[1] === 32 ? [args[0], args[1], Array.from(args[2], pair => Array.from(pair))] : args);
assert.equal(currentFilter(), 'none');
const colorFilters = 'BrIgHtNeSs(150%) contrast(.5) grayscale(25%) hue-rotate(180DEG) ' +
  'invert(75%) opacity(.5) saturate(2) sepia(10%)';
setFilter(colorFilters);
assert.equal(currentFilter().toLowerCase(), colorFilters.toLowerCase());
assert.deepEqual(takeFilterCalls(), [
  [1,32,[[0,1.5],[1,0.5],[2,0.25],[3,Math.PI],[4,0.75],[5,0.5],[6,2],[7,0.1]]],
]);
const blurFilters = 'blur() brightness(2) BLUR(2.5PX) opacity(50%) blur(0) blur(200px)';
setFilter(blurFilters);
assert.equal(currentFilter(), blurFilters);
assert.deepEqual(takeFilterCalls(), [[1,32,[[8,0],[0,2],[8,2.5],[5,0.5],[8,0],[8,128]]]]);
setFilter('blur(.5em) blur(1ex) blur(1vw) blur(1pc)');
assert.deepEqual(takeFilterCalls(), [[1,32,[[8,5],[8,5],[8,3.2],[8,16]]]]);
setFilter('blur(10dvmin) blur(10SVI)');
assert.deepEqual(takeFilterCalls(), [[1,32,[[8,18],[8,32]]]]);
run(`document.body.appendChild(ctx.canvas); ctx.canvas.style.fontSize='24px'; ctx.filter='blur(.5em)'`);
assert.deepEqual(takeFilterCalls(), [[1,32,[[8,12]]]]);
run(`ctx.canvas.style.fontSize='32px'; ctx.filter='blur(.5em)'`);
assert.deepEqual(takeFilterCalls(), [[1,32,[[8,16]]]]);
run(`ctx.canvas.style.color='purple'; ctx.filter='drop-shadow(-.5em +2px)'`);
assert.deepEqual(takeFilterCalls(), [[1,32,[[9,0,-16,2,128,0,128,255]]]]);
run(`document.body.style.color='#369'; ctx.canvas.style.color='inherit';
  ctx.filter='drop-shadow(currentColor 0 0 .25em)'`);
assert.deepEqual(takeFilterCalls(), [[1,32,[[9,8,0,0,51,102,153,255]]]]);
run('ctx.canvas.remove()');
setFilter('drop-shadow(1px 2px ReBeccaPurple)');
assert.deepEqual(takeFilterCalls(), [[1,32,[[9,0,1,2,102,51,153,255]]]]);
setFilter('drop-shadow(1px 2px rgb(20% 40% 60% / 25%))');
assert.deepEqual(takeFilterCalls(), [[1,32,[[9,0,1,2,51,102,153,63.75]]]]);
const shadowFilters = 'contrast(2) DrOp-ShAdOw(RGBA(12, 34, 56, .5) -2px +3px 4px) ' +
  'drop-shadow(1pc -1vw #abc8) opacity(.5) drop-shadow(512px -512px 200px)';
setFilter(shadowFilters);
assert.equal(currentFilter(), shadowFilters);
assert.deepEqual(takeFilterCalls(), [[1,32,[
  [1,2],[9,4,-2,3,12,34,56,127.5],[9,0,16,-3.2,170,187,204,136],[5,0.5],
  [9,128,512,-512,0,0,0,255],
]]]);
const savedFilter = currentFilter();
for (const invalid of ['', 'brightness(-1)', 'hue-rotate(2px)', 'brightness(1) trailing',
  'contrast(2) url(#filter)', 'none sepia(1)', 'brightness(1, 2)', 'brightness(1)/*',
  'blur(-1px)', 'blur(2)', 'blur(0%)', 'blur(0bogus)', 'blur(1 px)', 'blur(1px, 2px)',
  'blur(1e999px)', colorFilters + ' blur(1px)', colorFilters + ' drop-shadow(1px 2px)',
  'drop-shadow()', 'drop-shadow(1px)', 'drop-shadow(1 2px)', 'drop-shadow(0% 0)',
  'drop-shadow(red 1px 2px blue)', 'drop-shadow(1px red 2px)', 'drop-shadow(1px 2px, red)',
  'drop-shadow(1px 2px -3px)', 'drop-shadow(1px 2px 0 1px #000)', 'drop-shadow(inset 1px 2px)',
  'drop-shadow(513px 0)', 'drop-shadow(0 -513px)', 'drop-shadow(1e999px 0)',
  'drop-shadow(rgba(1, 2 3) 1px 2px)', 'drop-shadow(rgb((1, 2, 3)) 1px 2px)',
  'contrast(2) drop-shadow(1px 2px invalid)', 'drop-shadow(1px 2px) blur(-1px)']) {
  setFilter(invalid);
  assert.equal(currentFilter(), savedFilter, invalid);
}
assert.deepEqual(takeFilterCalls(), []);
run(`ctx.save(); ctx.filter='opacity(25%)';`);
assert.equal(currentFilter(), 'opacity(25%)');
run('ctx.restore()');
assert.equal(currentFilter(), savedFilter);
assert.deepEqual(takeFilterCalls(), [[1,2],[1,32,[[5,0.25]]],[1,3]]);
setFilter('none');
assert.equal(currentFilter(), 'none');
assert.deepEqual(takeFilterCalls(), [[1,32,[]]]);
run(`ctx.filter='invert(1)'; ctx.reset()`);
assert.equal(currentFilter(), 'none');
assert.deepEqual(takeFilterCalls(), [[1,32,[[4,1]]]]);
run(`ctx.filter='drop-shadow(1px 2px transparent)'; ctx.save(); ctx.canvas.width=ctx.canvas.width; ctx.restore()`);
assert.equal(currentFilter(), 'none');
assert.deepEqual(takeFilterCalls(), [[1,32,[[9,0,1,2,0,0,0,0]]],[1,2],[1,3]]);
const shadowState = () => Array.from(run('[ctx.shadowOffsetX,ctx.shadowOffsetY,ctx.shadowBlur,ctx.shadowColor]'));
const takeShadowCalls = () => calls.splice(0).map(args =>
  args[1] === 33 ? [args[0], args[1], Array.from(args[2])] : args);
const defaultShadow = [0,0,0,'rgba(0, 0, 0, 0)'];
assert.deepEqual(shadowState(), defaultShadow);
run(`ctx.shadowOffsetX='-2.5'; ctx.shadowOffsetY=3; ctx.shadowBlur=4;
  ctx.shadowColor=' RGBA(12, 34, 56, .5) ';`);
const activeShadow = [-2.5,3,4,'rgba(12, 34, 56, 0.5)'];
assert.deepEqual(shadowState(), activeShadow);
assert.deepEqual(takeShadowCalls(), [
  [1,33,[-2.5,0,0,0,0,0,0]], [1,33,[-2.5,3,0,0,0,0,0]],
  [1,33,[-2.5,3,4,0,0,0,0]], [1,33,[-2.5,3,4,12,34,56,127.5]],
]);
run(`ctx.shadowOffsetX=NaN; ctx.shadowOffsetY=-Infinity; ctx.shadowBlur=-1;
  ctx.shadowBlur=Infinity; ctx.shadowColor='invalid';`);
assert.deepEqual(shadowState(), activeShadow);
assert.deepEqual(takeShadowCalls(), []);
run(`ctx.save(); document.body.appendChild(ctx.canvas); ctx.canvas.style.color='inherit';
  ctx.shadowColor='CurrentColor'; ctx.canvas.style.color='red'; ctx.shadowBlur=1e100;`);
assert.deepEqual(shadowState(), [-2.5,3,1e100,'#336699']);
run('ctx.restore(); ctx.canvas.remove()');
assert.deepEqual(shadowState(), activeShadow);
assert.deepEqual(takeShadowCalls(), [[1,2],[1,33,[-2.5,3,4,51,102,153,255]],
  [1,33,[-2.5,3,1e100,51,102,153,255]],[1,3]]);
run('ctx.save(); ctx.reset(); ctx.restore()');
assert.deepEqual(shadowState(), defaultShadow);
assert.deepEqual(takeShadowCalls(), [[1,2],[1,3]]);
run(`ctx.shadowColor='#abc8'; ctx.save(); ctx.canvas.height=ctx.canvas.height; ctx.restore()`);
assert.deepEqual(shadowState(), defaultShadow);
assert.deepEqual(takeShadowCalls(), [[1,33,[0,0,0,170,187,204,136]],[1,2],[1,3]]);
run(`ctx.shadowColor=' PaLeGreen\\t';`);
assert.equal(run('ctx.shadowColor'), '#98fb98');
assert.deepEqual(takeShadowCalls(), [[1,33,[0,0,0,152,251,152,255]]]);
run("ctx.shadowColor='hsla(.5turn 100% 50% / 25%)'");
assert.equal(run('ctx.shadowColor'), 'rgba(0, 255, 255, 0.25)');
assert.deepEqual(takeShadowCalls(), [[1,33,[0,0,0,0,255,255,63.75]]]);
run("ctx.shadowColor='hsl(180 100% 50%, .25)'");
assert.equal(run('ctx.shadowColor'), 'rgba(0, 255, 255, 0.25)');
assert.deepEqual(takeShadowCalls(), []);
console.log('Web Canvas2D path, pattern, text, filter, and shadow dispatch passed.');
