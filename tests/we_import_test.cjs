'use strict';
const assert=require('node:assert/strict'), fs=require('node:fs'),path=require('node:path');
const {safeName,parsePackage,lz4,parseTexture,importProject}=require('../tools/import_we.cjs');
for(const name of ['../a','a/../b','/a','C:/a','a\\..\\b','a/CON.txt','a//b'])assert.throws(()=>safeName(name));
assert.equal(safeName('materials/a.tex'),'materials/a.tex');
assert.equal(lz4(Buffer.from([0x50,104,101,108,108,111]),5).toString(),'hello');
assert.equal(lz4(Buffer.from([0x32,97,98,99,3,0]),9).toString(),'abcabcabc');
assert.throws(()=>lz4(Buffer.from([0,0,0]),4));assert.throws(()=>lz4(Buffer.from([0x50,1]),5));
function u32(n){const b=Buffer.alloc(4);b.writeUInt32LE(n);return b;}function str(s){const b=Buffer.from(s);return Buffer.concat([u32(b.length),b]);}
function pkg(entries,payload){return Buffer.concat([str('PKGV0019'),u32(entries.length),...entries.flatMap(e=>[str(e.name),u32(e.offset),u32(e.length)]),payload]);}
assert.equal(parsePackage(pkg([{name:'scene.json',offset:0,length:2}],Buffer.from('{}'))).files.get('scene.json').toString(),'{}');
assert.throws(()=>parsePackage(pkg([{name:'scene.json',offset:3,length:2}],Buffer.from('{}'))));
assert.throws(()=>parsePackage(pkg([{name:'../x',offset:0,length:0}],Buffer.alloc(0))));
assert.throws(()=>parsePackage(pkg([{name:'a',offset:0,length:0},{name:'A',offset:0,length:0}],Buffer.alloc(0))));
assert.throws(()=>parseTexture(Buffer.from('bad')));
const scratch=path.resolve(__dirname,'../../we-import-tests');fs.mkdirSync(scratch,{recursive:true});const fixture=fs.mkdtempSync(path.join(scratch,'fixture-'));
fs.writeFileSync(path.join(fixture,'project.json'),JSON.stringify({type:'web',title:'fixture',file:'index.html',general:{properties:{speed:{value:1}}}}));
fs.writeFileSync(path.join(fixture,'index.html'),'<canvas></canvas><link rel="stylesheet" href="index.css"><script src="index.js"></script><script src="standalone.js"></script>');
fs.writeFileSync(path.join(fixture,'index.css'),'canvas {width:100%;}');fs.writeFileSync(path.join(fixture,'index.js'),'var c = canvas.getContext("2d");');
const imported=importProject(fixture);assert.equal(imported.bundle.subarray(0,8).toString(),'LSWALL01');const manifestLength=imported.bundle.readUInt32LE(8);assert.equal(imported.bundle.length,12+manifestLength);assert.equal(imported.manifest.web.scripts.length,1);assert.match(imported.manifest.web.html,/<style>canvas/);assert.equal(imported.manifest.web.properties.speed.value,1);
assert.equal(imported.manifest.version,40);
assert.deepEqual(imported.manifest.web.resources,[{name:'index.css',type:'text/css',text:'canvas {width:100%;}'}]);
fs.writeFileSync(path.join(fixture,'index.html'),'<script src="https://evil.invalid/a.js"></script>');assert.throws(()=>importProject(fixture),/External resource/);
fs.writeFileSync(path.join(fixture,'index.html'),'<script src="../escape.js"></script>');assert.throws(()=>importProject(fixture),/Unsafe asset/);
fs.writeFileSync(path.join(fixture,'index.html'),'<script src="index.js"></script>');fs.writeFileSync(path.join(fixture,'index.js'),'var c=canvas.getContext("webgl2");');assert.throws(()=>importProject(fixture),/WebGL/);
const classicScript=`
 // Documentation can show import("module") and export default.
 const documentation = ["import(functions)", 'For modules: import {x} from "x"'];
 const key = /(?<import>word)/;
 const pattern = /import(functions)/;
 const range = /[h-import()]/;
 const library = {import /* method comment */ (value) { return value; }};
 library.import // member comment
 (1);
 library?.import(2);
 throw Error('The importer must never evaluate scripts.');
`;
fs.writeFileSync(path.join(fixture,'index.js'),classicScript);
assert.equal(importProject(fixture).manifest.web.scripts[0].source,classicScript);
for(const unsupported of [
 'import "local.js";',
 'import /* trivia */ {x} from "local.js";',
 'export default 1;',
 'import.meta.url;',
 'import("local.js");',
 '1-import("local.js");',
 'const dependency = import /* block comment */ ("local.js");',
 'const dependency = import // line comment\n ("local.js");',
 'const expression = `dependency: ${import("local.js")}`;'
]){
 fs.writeFileSync(path.join(fixture,'index.js'),unsupported);
 assert.throws(()=>importProject(fixture),/WebGL\/module imports unsupported/,unsupported);
}
fs.writeFileSync(path.join(fixture,'index.html'),'<div class="sun"></div>');assert(importProject(fixture).manifest.warnings.some(w=>w.includes('Unsupported CSS/DOM')));
fs.writeFileSync(path.join(fixture,'index.html'),'<style>body { background: #151628; }</style><div class="sun"></div>');
const cssOnly=importProject(fixture).manifest;
assert(cssOnly.warnings.some(w=>w.includes('CSS source imported')));
assert(!cssOnly.warnings.some(w=>w.includes('Unsupported CSS/DOM')));
fs.writeFileSync(path.join(fixture,'index.html'),`<canvas></canvas><link data-label="href='missing.css' > b" rel=stylesheet href="index.css?v=1"><script data-label="src='missing.js' type='module' > b" src=index.js?v=1></script>`);
fs.writeFileSync(path.join(fixture,'index.js'),'var c=canvas.getContext("2d");');
const quoted=importProject(fixture);assert.equal(quoted.manifest.web.scripts[0].name,'index.js');assert.equal(quoted.manifest.web.scripts[0].source,'var c=canvas.getContext("2d");');assert.equal(quoted.manifest.web.css[0].name,'index.css');
fs.writeFileSync(path.join(fixture,'literal%25.js'),'var c=canvas.getContext("2d");');
fs.writeFileSync(path.join(fixture,'index.html'),'<canvas></canvas><script src="literal%2525.js"></script>');
assert.equal(importProject(fixture).manifest.web.scripts[0].name,'literal%25.js');
fs.writeFileSync(path.join(fixture,'literal&name.js'),'var c=canvas.getContext("2d");');
fs.writeFileSync(path.join(fixture,'index.html'),'<canvas></canvas><script src="literal&amp;name.js"></script>');assert.equal(importProject(fixture).manifest.web.scripts[0].name,'literal&name.js');
fs.writeFileSync(path.join(fixture,'index.html'),'<script type=module src=index.js></script>');
const moduleImport=importProject(fixture).manifest;
assert.equal(moduleImport.version,41);
assert.deepEqual(moduleImport.web.modules.entries,['index.js']);
fs.writeFileSync(path.join(fixture,'index.html'),'<script src=""></script>');assert.throws(()=>importProject(fixture),/Empty web resource/);
// Option and CLI validation remains decoder-free for web imports.
fs.writeFileSync(path.join(fixture,'index.html'),'<canvas></canvas><script src="index.js"></script>');
fs.unlinkSync(path.join(fixture,'index.css'));
assert.deepEqual(importProject(fixture,{textureResolution:'cpu'}),importProject(fixture));
for(const textureResolution of ['native','',null,1])assert.throws(()=>importProject(fixture,{textureResolution}),/textureResolution/);
assert.throws(()=>importProject(fixture,{textureResolution:'original'}),/only for scene/);
const defaultWeb=importProject(fixture).manifest;
assert.equal(defaultWeb.version,9);
const rgbaFile=path.join(fixture,'font.rgba'),metricsFile=path.join(fixture,'font.metrics');
const glyphPixels=Buffer.alloc(33*33*4,255);
for(let i=3;i<glyphPixels.length;i+=4)glyphPixels[i]=0;
glyphPixels[(16*33+16)*4+3]=255;
fs.writeFileSync(rgbaFile,glyphPixels);
const atlas={
 schema:'liveshell-font-atlas-v1', rasterEm:32, ascent:24, descent:8,
 atlas:{width:33,height:33,format:'straight RGBA8',rows:'top-down',rgbAllPixels:255,gutter:16,
  sha256:require('node:crypto').createHash('sha256').update(glyphPixels).digest('hex')},
 glyphs:[{cp:0xff76,x:0,y:0,w:33,h:33,bearingX:-16,bearingY:20,advance:10}]
};
const fontOptions={webFontAtlases:{Test:{metricsFile,rgbaFile}}};
const saveAtlas=()=>fs.writeFileSync(metricsFile,JSON.stringify(atlas));
saveAtlas();
const unicodeFont=importProject(fixture,{...fontOptions,webgl:true}).manifest;
assert.equal(unicodeFont.version,96);
assert.equal(unicodeFont.web.fonts[0].glyphs[0].code,0xff76);
atlas.glyphs[0].cp=65;
saveAtlas();
assert.equal(importProject(fixture,fontOptions).manifest.version,13);
atlas.glyphs[0].cp=0xd800;
saveAtlas();
assert.throws(()=>importProject(fixture,fontOptions),/single-line Unicode glyph/);
fs.unlinkSync(rgbaFile);fs.unlinkSync(metricsFile);
assert(!Object.hasOwn(defaultWeb.web,'gpuResolution'));
const expectedWebGpu={...defaultWeb,version:16,width:320,height:180,web:{...defaultWeb.web,gpuResolution:'640x360'}};
assert.deepEqual(importProject(fixture,{webGpuResolution:'640x360'}).manifest,expectedWebGpu);
const expectedFullHd={...expectedWebGpu,version:105,web:{...expectedWebGpu.web,gpuResolution:'1920x1080'}};
assert.deepEqual(importProject(fixture,{webGpuResolution:'1920x1080'}).manifest,expectedFullHd);
for(const webGpuResolution of ['320x180','640X360','1280x720','',null,640]){
 assert.throws(()=>importProject(fixture,{webGpuResolution}),/webGpuResolution/);
}
const {spawnSync}=require('node:child_process');
const cliFile=path.resolve(__dirname,'../tools/import_we.cjs'),cliOut=path.join(scratch,path.basename(fixture)+'-resolution-option.lsw');
function cli(...args){return spawnSync(process.execPath,[cliFile,fixture,'--out',cliOut,...args],{encoding:'utf8'});}
assert.throws(()=>importProject(fixture,{sceneSettings:{speed:2}}),/only for scene projects/);
assert.deepEqual(importProject(fixture).manifest,defaultWeb);
for(const args of [['--texture-resolution'],['--texture-resolution','native'],['--texture-resolution','original']]){
 const result=cli(...args);assert.equal(result.status,1);assert.match(result.stderr,/Invalid CLI|textureResolution|only for scene/);
 assert(!fs.existsSync(cliOut));assert(!fs.existsSync(cliOut+'.report.json'));
}
assert.equal(cli('--texture-resolution','cpu').status,0);
fs.unlinkSync(cliOut);fs.unlinkSync(cliOut+'.report.json');
for(const args of [['--web-gpu-resolution'],['--web-gpu-resolution','320x180']]){
 const result=cli(...args);assert.equal(result.status,1);assert.match(result.stderr,/Invalid CLI|webGpuResolution/);
 assert(!fs.existsSync(cliOut));assert(!fs.existsSync(cliOut+'.report.json'));
}
assert.equal(cli('--web-gpu-resolution','640x360').status,0);
const gpuBundle=fs.readFileSync(cliOut);
assert.deepEqual(JSON.parse(gpuBundle.toString('utf8',12,12+gpuBundle.readUInt32LE(8))),expectedWebGpu);
fs.unlinkSync(cliOut);fs.unlinkSync(cliOut+'.report.json');
assert.equal(cli('--web-gpu-resolution','1920x1080').status,0);
const fullHdBundle=fs.readFileSync(cliOut);
assert.deepEqual(JSON.parse(fullHdBundle.toString('utf8',12,12+fullHdBundle.readUInt32LE(8))),expectedFullHd);
fs.unlinkSync(cliOut);fs.unlinkSync(cliOut+'.report.json');

// Web settings retain declarations and reach the startup callback in its expected types.
const webProjectFile=path.join(fixture,'project.json');
const originalWebProject=fs.readFileSync(webProjectFile,'utf8');
const webProject=JSON.parse(originalWebProject);
const webDeclarations={
 speed:{type:'slider',value:1,min:0,max:10}, enabled:{type:'bool',value:1},
 accent:{type:'color',value:'0 0 0'}, mode:{type:'combo',value:'a',options:[{value:'a'},{value:'b'}]},
 caption:{type:'textinput',value:'original'}, media:{type:'file',value:''}
};
webProject.general.properties=webDeclarations;
fs.writeFileSync(webProjectFile,JSON.stringify(webProject));
fs.writeFileSync(path.join(fixture,'index.js'),`
 var observed;
 window.wallpaperPropertyListener={applyUserProperties(properties){
  observed=[properties.speed.value,properties.enabled.value,
   ...properties.accent.value.split(' ').map(Number),properties.mode.value,properties.caption.value];
 }};
`);
const webUntouched=importProject(fixture);
assert.deepEqual(webUntouched.manifest.web.properties,webDeclarations);
assert.deepEqual(importProject(fixture,{webSettings:{}}),webUntouched);
const webSettings={speed:7,enabled:false,accent:[.25,.5,1],mode:'b',caption:'new text'};
const configuredWeb=importProject(fixture,{webSettings});
const expectedWebProperties=Object.fromEntries(Object.entries(webDeclarations).map(([name,definition])=>[
 name,Object.hasOwn(webSettings,name)?{...definition,value:name==='accent'?'0.25 0.5 1':webSettings[name]}:definition
]));
assert.deepEqual(configuredWeb.manifest.web.properties,expectedWebProperties);
assert.equal(configuredWeb.manifest.version,webUntouched.manifest.version);
assert.equal(configuredWeb.report.projectSHA256,webUntouched.report.projectSHA256);
assert.deepEqual(configuredWeb.report.files,webUntouched.report.files);
assert.deepEqual(importProject(fixture).manifest,webUntouched.manifest);
assert.equal(importProject(fixture,{webSettings:{accent:'  0.250  0.50 1 '}}).manifest.web.properties.accent.value,'0.25 0.5 1');
for(const [settings,reason] of [
 [null,/JSON object/],[{unknown:true},/Unknown web setting/],[{speed:11},/declared range/],
 [{enabled:0},/boolean/],[{accent:[1,0,2]},/RGB components/],[{mode:'c'},/declared combo/],
 [{caption:32},/requires text/],[{media:'local.png'},/Unsupported type/]
])assert.throws(()=>importProject(fixture,{webSettings:settings}),reason);
const webSettingsFile=path.join(scratch,path.basename(fixture)+'-web-settings.json');
fs.writeFileSync(webSettingsFile,JSON.stringify(webSettings));
const webSettingsCli=cli('--web-settings',webSettingsFile);
assert.equal(webSettingsCli.status,0,webSettingsCli.stderr);
const settingsOutput=fs.readFileSync(cliOut);
assert.deepEqual(settingsOutput,configuredWeb.bundle);
fs.unlinkSync(cliOut);fs.unlinkSync(cliOut+'.report.json');
fs.writeFileSync(webSettingsFile,'{"speed":11}');
const badWebSettingsCli=cli('--web-settings',webSettingsFile);
assert.equal(badWebSettingsCli.status,1);
assert.match(badWebSettingsCli.stderr,/declared range/);
assert(!fs.existsSync(cliOut));assert(!fs.existsSync(cliOut+'.report.json'));
fs.unlinkSync(webSettingsFile);
const vm=require('node:vm');
const webBoot=fs.readFileSync(path.join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8').split('R"LSWEB(')[1].split(')LSWEB"')[0];
const webContext=vm.createContext({});
vm.runInContext(webBoot,webContext);
for(const {source} of configuredWeb.manifest.web.scripts)vm.runInContext(source,webContext);
webContext.__ls_ready(configuredWeb.manifest.web.properties);
assert.deepEqual(Array.from(webContext.observed),[7,false,.25,.5,1,'b','new text']);
fs.writeFileSync(webProjectFile,originalWebProject);
fs.writeFileSync(path.join(fixture,'index.js'),'var c=canvas.getContext("2d");');

// Authored scene plus injected converter tests policy forwarding and importer budgets without WSL.
const converterPath=require.resolve('../tools/we_texture_frames.cjs'),importerPath=require.resolve('../tools/import_we.cjs');
const originalConverter=require.cache[converterPath].exports,originalImporter=require.cache[importerPath];
let conversionOptions,large;
try{
 require.cache[converterPath].exports={convertTextureFrames(parsed,dir,options){
  conversionOptions=options;
  // Alternating alpha values hash to the same QOI index and require RGBA chunks.
  const alternating=Buffer.from([0,0,0,63,0,0,0,255]);
  const images=['auto','overflow'].includes(large)&&options.maxWidth?[{width:1,height:1,data:Buffer.alloc(4,37)}]:
   ['overflow','same-coverage'].includes(large)?[{width:1800,height:1800,data:Buffer.alloc(1800*1800*4,37)}]:
   large?[0,1].map(i=>({width:2048,height:2048,
   data:Buffer.alloc(16*1024*1024,i===0&&large==='mixed'?0:alternating)})):
   [{width:640,height:360,data:Buffer.alloc(640*360*4,37)}];
  return {width:640,height:360,images,frames:[]};
 }};
 delete require.cache[importerPath];const mockedImport=require(importerPath).importProject;
 fs.mkdirSync(path.join(fixture,'materials'));
 fs.writeFileSync(path.join(fixture,'project.json'),JSON.stringify({type:'scene',file:'scene.json'}));
 assert.throws(()=>mockedImport(fixture,{webSettings:{}}),/only for web projects/);
 assert.throws(()=>importProject(fixture,{webGpuResolution:'640x360'}),/only for web projects/);
 const sceneGpu=cli('--web-gpu-resolution','640x360');
 assert.equal(sceneGpu.status,1);assert.match(sceneGpu.stderr,/only for web projects/);
 fs.writeFileSync(path.join(fixture,'scene.json'),JSON.stringify({general:{orthogonalprojection:{width:1920,height:1080}},objects:[{id:1,image:'model.json'}]}));
 fs.writeFileSync(path.join(fixture,'model.json'),JSON.stringify({material:'material.json'}));
 fs.writeFileSync(path.join(fixture,'material.json'),JSON.stringify({passes:[{shader:'genericimage',textures:['source']}]}));
 const pixels=Buffer.alloc(4);
 fs.writeFileSync(path.join(fixture,'materials/source.tex'),Buffer.concat([Buffer.from('TEXV0005\0TEXI0001\0'),
  ...[0,0,1,1,1,1,0].map(u32),Buffer.from('TEXB0001\0'),...[1,1,1,1,4].map(u32),pixels]));
 const defaults=mockedImport(fixture,{scratchRoot:scratch});assert.deepEqual(conversionOptions,{});
 const original=mockedImport(fixture,{scratchRoot:scratch,textureResolution:'original'});
 assert.deepEqual(conversionOptions,{preserveResolution:true});assert.deepEqual(original.manifest,defaults.manifest);
 assert.equal(original.manifest.version,5);assert.equal(original.manifest.width,320);assert.equal(original.manifest.height,180);
 assert.equal(original.manifest.assets[0].width,640);assert.equal(original.manifest.assets[0].height,360);
 assert.equal(original.manifest.scene.width,1920);assert.equal(original.manifest.scene.layers[0].width,640);
 const assetStart=12+original.bundle.readUInt32LE(8);assert.equal(original.bundle[assetStart],37);
 large='mixed';
 const packed=mockedImport(fixture,{scratchRoot:scratch,textureResolution:'original'});
 const [compressed,raw]=packed.manifest.assets;
 const packedStart=12+packed.bundle.readUInt32LE(8);
 assert.equal(packed.manifest.version,69);
 assert.equal(compressed.encoding,'qoi');assert.equal(compressed.offset,0);
 assert.equal(packed.bundle.toString('ascii',packedStart,packedStart+4),'qoif');
 assert.equal(raw.encoding,undefined);assert.equal(raw.offset,compressed.length);
 assert.equal(raw.length,16*1024*1024);assert.equal(packed.bundle[packedStart+raw.offset+3],63);
 assert.equal(packed.bundle.length,packedStart+compressed.length+raw.length);
 large='raw';assert.throws(()=>mockedImport(fixture,{scratchRoot:scratch,textureResolution:'original'}),/Bundle exceeds 32MiB/);
 large='auto';
 assert.throws(()=>mockedImport(fixture,{scratchRoot:scratch,textureResolution:'cpu'}),/Bundle exceeds 32MiB/);
 const automatic=mockedImport(fixture,{scratchRoot:scratch});
 assert.equal(automatic.manifest.scene.layers.length,1);
 assert.equal(automatic.manifest.assets[0].width,1);
 assert.deepEqual(conversionOptions,{maxWidth:256,maxHeight:256});
 assert.match(automatic.manifest.warnings.join('\n'),/Automatic texture sizing used compact textures/);
 assert.deepEqual(mockedImport(fixture,{scratchRoot:scratch,textureResolution:'auto'}).bundle,automatic.bundle);
 const sceneFile=path.join(fixture,'scene.json');
 const singleLayer=fs.readFileSync(sceneFile);
 const extraModels=['second','third'];
 for(const name of extraModels)
  fs.copyFileSync(path.join(fixture,'materials/source.tex'),path.join(fixture,'materials',name+'.tex'));
 const grouped=JSON.parse(singleLayer);
 grouped.objects.push(...extraModels.map((name,index)=>({id:index+2,image:'model.json',instance:{textures:[name]}})));
 fs.writeFileSync(sceneFile,JSON.stringify(grouped));
 large='overflow';
 const partialOptions={scratchRoot:scratch,partial:true};
 const cpuLimited=mockedImport(fixture,{...partialOptions,textureResolution:'cpu'});
 assert.equal(cpuLimited.manifest.scene.layers.length,2);
 assert.match(cpuLimited.manifest.warnings.join('\n'),/Asset payload exceeds budget/);
 const compactRecovered=mockedImport(fixture,partialOptions);
 assert.equal(compactRecovered.manifest.scene.layers.length,3);
 assert.match(compactRecovered.manifest.warnings.join('\n'),/Automatic texture sizing used compact textures/);
 large='same-coverage';
 assert.deepEqual(mockedImport(fixture,partialOptions).bundle,cpuLimited.bundle);
 fs.writeFileSync(sceneFile,singleLayer);
 for(const name of extraModels)fs.unlinkSync(path.join(fixture,'materials',name+'.tex'));
 assert(!fs.readdirSync(scratch).some(name=>name.startsWith('we-import-')));
 large=false;
 const declarations={
  colormode:{type:'combo',value:'0',options:['0','3','4'].map(value=>({value}))},
  theme:{type:'combo',value:'8',options:[{value:'6'},{value:'8'}]},
  alpha:{type:'slider',value:.9,min:0,max:1},accent:{type:'color',value:'0 0 1'},
  show:{type:'bool',value:true},caption:{type:'textinput',value:'Original'},
  media:{type:'scenetexture',value:'example'}
 };
 const projectFile=path.join(fixture,'project.json');
 fs.writeFileSync(projectFile,JSON.stringify({type:'scene',file:'scene.json',general:{properties:declarations}}));
 const scene={general:{orthogonalprojection:{width:1920,height:1080}},objects:[
  {id:1,image:'model.json',visible:{value:true,user:'show'}}
 ]};
 fs.writeFileSync(path.join(fixture,'scene.json'),JSON.stringify(scene));
 const untouched=mockedImport(fixture,{scratchRoot:scratch});
 assert.deepEqual(untouched.manifest.scene.scripting.userProperties,declarations);
 assert.deepEqual(mockedImport(fixture,{scratchRoot:scratch,sceneSettings:{}}),untouched);
 const sceneSettings={colormode:'3',theme:'6',alpha:.25,accent:[1,.5,0],show:false,caption:'Adjusted'};
 const configured=mockedImport(fixture,{scratchRoot:scratch,sceneSettings});
 const expected=Object.fromEntries(Object.entries(declarations).map(([key,definition])=>[
  key,Object.hasOwn(sceneSettings,key)?{...definition,value:sceneSettings[key]}:definition
 ]));
 assert.deepEqual(configured.manifest.scene.scripting.userProperties,expected);
 assert.equal(configured.report.projectSHA256,untouched.report.projectSHA256);
 assert.deepEqual(mockedImport(fixture,{scratchRoot:scratch}).manifest,untouched.manifest);
 for(const [settings,reason] of [
  [null,/JSON object/],[[],/JSON object/],[new Date(0),/JSON object/],[{unknown:1},/Unknown scene setting/],
  [{colormode:3},/declared combo/],[{colormode:'2'},/declared combo/],[{theme:'v3 Dark'},/declared combo/],
  [{show:'false'},/boolean/],[{alpha:NaN},/finite number/],[{alpha:'0.5'},/finite number/],
  [{alpha:1.01},/declared range/],[{accent:[0,,1]},/RGB components/],[{accent:'1 0 -1'},/RGB components/],
  [{caption:1},/requires text/],[{media:1},/local still-image path/],[{media:'changed'},/no compatible image layer/]
 ])assert.throws(()=>mockedImport(fixture,{scratchRoot:scratch,sceneSettings:settings}),reason);
 assert.equal(mockedImport(fixture,{scratchRoot:scratch,sceneSettings:{accent:'1 0 0'}})
  .manifest.scene.scripting.userProperties.accent.value,'1 0 0');

 const settingsFile=path.join(fixture,'settings.json');
 fs.writeFileSync(settingsFile,JSON.stringify(sceneSettings));
 scene.objects[0]={...scene.objects[0],size:'32 32',color:'1 1 1',alpha:1};
 fs.writeFileSync(path.join(fixture,'scene.json'),JSON.stringify(scene));
 fs.writeFileSync(path.join(fixture,'model.json'),JSON.stringify({material:'material.json',solidlayer:true}));
 fs.writeFileSync(path.join(fixture,'material.json'),JSON.stringify({passes:[
  {shader:'flat',cullmode:'nocull',depthtest:'disabled',depthwrite:'disabled',blending:'translucent'}
 ]}));
 const settingsCli=cli('--flat-solids','--scene-settings',settingsFile);
 assert.equal(settingsCli.status,0,settingsCli.stderr);
 const settingsBundle=fs.readFileSync(cliOut);
 assert.deepEqual(JSON.parse(settingsBundle.toString('utf8',12,12+settingsBundle.readUInt32LE(8)))
  .scene.scripting.userProperties,expected);
 fs.unlinkSync(cliOut);fs.unlinkSync(cliOut+'.report.json');
 fs.writeFileSync(settingsFile,'{"colormode":"99"}');
 const badSettingsCli=cli('--flat-solids','--scene-settings',settingsFile);
 assert.equal(badSettingsCli.status,1);
 assert.match(badSettingsCli.stderr,/declared combo/);
 assert(!fs.existsSync(cliOut));assert(!fs.existsSync(cliOut+'.report.json'));
}finally{
 require.cache[converterPath].exports=originalConverter;require.cache[importerPath]=originalImporter;
}
fs.unlinkSync(path.join(fixture,'materials/source.tex'));fs.rmdirSync(path.join(fixture,'materials'));
for(const name of fs.readdirSync(fixture))fs.unlinkSync(path.join(fixture,name));fs.rmdirSync(fixture);
console.log('WE importer binary/path/LZ4/web checks passed.');
