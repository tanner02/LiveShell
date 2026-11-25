// Synthetic curve samples and clock contracts against the shipped JS host. GPL-3.0.
'use strict';
const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict');
const read=(file,tag)=>fs.readFileSync(__dirname+'/../src/'+file,'utf8').match(new RegExp('R"'+tag+'\\(([\\s\\S]*?)\\)'+tag+'"'))[1];
const math=read('liveshell_scenescript_math.hpp','LSMATH'),boot=read('liveshell_timeline_boot.hpp','LSTIME');
const handle=(x=0,y=0,enabled=false)=>({x,y,enabled});
const key=(frame,value,extra={})=>({frame,value,step:false,front:handle(),back:handle(),...extra});
const curve=(property='alpha',extra={})=>({node:0,property,relative:false,channels:property==='alpha'?[[key(0,0),key(10,1)]]:[[key(0,0),key(10,100)],[],[]],options:{fps:10,length:10,mode:'single',wraploop:false,startpaused:false,name:'motion'},parent:null,...extra});
function create(records,n=1,allowTimelineEvents=false){
 const context=vm.createContext({});vm.runInContext(math,context);vm.runInContext(boot,context);
 vm.runInContext('globalThis.layers=Array.from({length:'+n+'},()=>({origin:new Vec3(10,20,30),scale:new Vec3(1,1,1),angles:new Vec3(),color:new Vec3(1),alpha:1}))',context);
 context.records=records;context.allowTimelineEvents=allowTimelineEvents;
 vm.runInContext('globalThis.warnings=[];globalThis.timelines=__ls_create_timelines(records,layers,text=>warnings.push(text),undefined,allowTimelineEvents)',context);
 return code=>vm.runInContext(code,context);
}
const near=(actual,expected)=>assert(Math.abs(actual-expected)<1e-6,actual+' != '+expected);
const readResult=(run,code)=>JSON.parse(run('JSON.stringify('+code+')'));
const delivered=(run,seconds)=>readResult(run,'timelines.advance('+seconds+').map(event=>event.name)');
{
 const run=create([curve()]);run('timelines.advance(.5);timelines.apply()');near(run('layers[0].alpha'),.5);
 near(run('timelines.get("motion").duration'),1);assert.equal(run('timelines.get("motion").fps'),10);
 run('timelines.advance(.5);timelines.apply()');near(run('layers[0].alpha'),1);assert.equal(run('timelines.get("motion").isPlaying()'),false);
 run('timelines.get("motion").play()');near(run('layers[0].alpha'),0);run('timelines.advance(.25);timelines.apply();timelines.get("motion").pause();timelines.advance(1);timelines.apply()');near(run('layers[0].alpha'),.25);
 run('timelines.get("motion").setFrame(7)');near(run('layers[0].alpha'),.7);run('timelines.get("motion").stop()');near(run('layers[0].alpha'),0);
}
{
 const record=curve('origin',{relative:true}),run=create([record]);run('timelines.advance(.5);timelines.apply();timelines.apply()');
 near(run('layers[0].origin.x'),60);near(run('layers[0].origin.y'),20);near(run('layers[0].origin.z'),30);
 const a=key(0,0,{front:handle(1,10,true)}),b=key(10,100,{back:handle(-1,-10,true)});
 const bezier=create([curve('alpha',{channels:[[a,b]]})]);bezier('timelines.get("motion").setFrame(2.96875)');near(bezier('layers[0].alpha'),18.4375);
 const stepped=create([curve('alpha',{channels:[[key(0,2),key(5,7,{step:true})]]})]);stepped('timelines.get("motion").setFrame(4.99)');near(stepped('layers[0].alpha'),2);stepped('timelines.get("motion").setFrame(5)');near(stepped('layers[0].alpha'),7);
}
{
 const record=curve();record.options.mode='loop';const run=create([record]);run('timelines.advance(1.25);timelines.apply()');near(run('layers[0].alpha'),.25);
 run('timelines.get("motion").rate=-1;timelines.advance(.5);timelines.apply()');near(run('layers[0].alpha'),.75);
 run('timelines.get("motion").rate=0;timelines.advance(10);timelines.apply()');near(run('layers[0].alpha'),.75);assert.equal(run('timelines.get("motion").isPlaying()'),true);
 record.options.mode='mirror';const mirror=create([record]);mirror('timelines.advance(1.5);timelines.apply()');near(mirror('layers[0].alpha'),.5);mirror('timelines.advance(.75);timelines.apply()');near(mirror('layers[0].alpha'),.25);
 const wrap=curve('alpha',{channels:[[key(0,0,{front:handle(1,4,true)}),key(5,10,{front:handle(1,2,true)})]]});wrap.options.mode='loop';wrap.options.wraploop=true;
 const wrapped=create([wrap]);wrapped('timelines.get("motion").setFrame(7.5)');near(wrapped('layers[0].alpha'),4.25);
}
{
 const root=curve('scale',{relative:true});root.options.startpaused=true;
 const child=curve('alpha',{parent:{node:0,property:'scale'}});child.options.name='ignored';
 const run=create([child,root]);run('timelines.advance(1);timelines.apply()');near(run('layers[0].scale.x'),1);near(run('layers[0].alpha'),0);
 assert.equal(run('timelines.get(undefined,0,"alpha")===timelines.get("motion")'),true);
 run('timelines.get("motion").play();timelines.advance(.5);timelines.apply()');near(run('layers[0].scale.x'),51);near(run('layers[0].alpha'),.5);
 assert.equal(run('timelines.get("missing")'),undefined);
 const other=curve('alpha',{node:1});const duplicate=create([curve(),other],2);assert.throws(()=>duplicate('timelines.get("motion")'),/Ambiguous/);assert.equal(duplicate('timelines.get("motion",1).name'),'motion');
}
{
 assert.throws(()=>create([curve(),curve()]),/Duplicate/);
 const parent=curve('origin',{parent:{node:0,property:'scale'}}),child=curve('scale',{parent:{node:0,property:'origin'}});assert.throws(()=>create([parent,child]),/Cyclic/);
 assert.throws(()=>create([parent]),/Missing/);
 assert.throws(()=>create([curve('alpha',{channels:[[key(1,0),key(0,1)]]})]),/Unordered/);
 assert.throws(()=>create([curve('alpha',{channels:[[key(0,1,{front:handle(3,0,true)})]]})]),/handle range/);
 assert.throws(()=>create(Array(513).fill(curve())),/count limit/);
 const run=create([curve()]);assert.throws(()=>run('timelines.advance(Infinity)'),/delta/);assert.throws(()=>run('timelines.get("motion").rate=101'),/rate limit/);
}
{
 const context=vm.createContext({});vm.runInContext(math,context);vm.runInContext(boot,context);
 vm.runInContext(read('liveshell_scenescript_boot.hpp','LSSCENE'),context);
 context.source={objects:[{node:0,id:100,name:'layer',parent:-1,origin:[0,0,0],scale:[1,1,1],angles:[0,0,0],visible:true,alpha:1,color:[1,1,1],size:[1,1],nativeLayer:0}],
  bindings:[{node:0,owner:'layer',property:'alpha'}],users:[],userProperties:{},animations:[curve()]};
 vm.runInContext('__ls_scene_configure({width:320,height:180,clearcolor:[0,0,0,1]},source);__ls_scene_prepare(0)',context);
 assert.equal(vm.runInContext('thisScene.getAnimation()===thisScene.getAnimation("")&&thisScene.getAnimation("")===thisObject.getAnimation("")',context),true);
}
{
 const record=curve();
 record.options.events=[{frame:5,name:'first'},{frame:0,name:'zero'},{frame:10,name:'end'},{frame:5,name:'second'}];
 record.options.startpaused=true;
 assert.throws(()=>create([record]),/schema permission/);
 const run=create([record],1,true);
 run('globalThis.clock=timelines.get("motion")');
 assert.deepEqual(delivered(run,1),[]);
 run('clock.play()');
 assert.deepEqual(delivered(run,0),[]);
 assert.deepEqual(delivered(run,.25),['zero']);
 run('clock.pause();clock.play()');
 assert.deepEqual(delivered(run,.25),['first','second']);
 assert.deepEqual(delivered(run,.5),['end']);
 run('clock.play()');
 assert.deepEqual(delivered(run,.5),['zero','first','second']);
 run('clock.setFrame(10);clock.rate=-1');
 assert.deepEqual(delivered(run,.5),['first','second']);
 assert.deepEqual(delivered(run,.5),['zero']);
 run('clock.stop();clock.play();clock.rate=1');
 assert.deepEqual(delivered(run,.25),['zero']);
 run('clock.setFrame(0)');
 assert.deepEqual(delivered(run,0),[]);
 assert.deepEqual(delivered(run,.25),['zero']);
 run('clock.pause();clock.play()');
 assert.deepEqual(delivered(run,.25),['first','second']);
}
{
 const record=curve();
 record.options.events=[{frame:10,name:'end'},{frame:0,name:'zero'},{frame:5,name:'first'},{frame:5,name:'second'}];
 record.options.mode='loop';
 const loop=create([record],1,true);
 assert.deepEqual(delivered(loop,1),['zero','first','second','end','zero']);
 assert.deepEqual(delivered(loop,.25),[]);
 loop('timelines.get("motion").rate=-1');
 assert.deepEqual(delivered(loop,.75),['zero','end','first','second']);
 assert.deepEqual(delivered(loop,1),['zero','end','first','second']);
 record.options.mode='mirror';
 const mirror=create([record],1,true);
 assert.deepEqual(delivered(mirror,1),['zero','first','second','end']);
 assert.deepEqual(delivered(mirror,1),['first','second','zero']);
 assert.deepEqual(delivered(mirror,.25),[]);
 mirror('timelines.get("motion").rate=-1');
 assert.deepEqual(delivered(mirror,1.25),['zero','first','second','end']);
 assert.deepEqual(delivered(mirror,.5),['first','second']);
 mirror('const clock=timelines.get("motion");clock.rate=1;timelines.advance(1);clock.rate=-1;clock.setFrame(0)');
 assert.deepEqual(delivered(mirror,.25),['zero']);

 record.options.mode='loop';record.options.events=[{frame:5,name:'each loop'}];
 const other=curve('scale',{options:{...record.options,name:'other',fps:1,length:1000,events:[]}});
 const bounded=create([record,other],1,true);
 assert.deepEqual(delivered(bounded,128),Array(128).fill('each loop'));
 assert.deepEqual(readResult(bounded,'warnings'),[]);
 assert.deepEqual(delivered(bounded,1e9),Array(128).fill('each loop'));
 assert.deepEqual(readResult(bounded,'warnings'),['Timeline event delivery limit reached']);
 assert.equal(bounded('timelines.get("motion").getFrame()'),0);
 assert.equal(bounded('timelines.get("other").getFrame()'),128);
}
{
 const root=curve('scale');
 root.options.length=20;root.options.events=[{frame:15,name:'root'}];
 const child=curve('alpha',{node:1,parent:{node:0,property:'scale'}});
 child.options.events=[{frame:15,name:'child'}];
 const another=curve('alpha');
 another.options.length=20;another.options.events=[{frame:1,name:'other clock'}];
 const run=create([child,another,root],2,true);
 assert.deepEqual(readResult(run,'timelines.advance(1.5)'),[
  {node:1,name:'child',frame:15},{node:0,name:'root',frame:15},{node:0,name:'other clock',frame:1}
 ]);
 for(const event of [{frame:21,name:'past parent'},{frame:-1,name:'negative'},{frame:Infinity,name:'infinite'},{frame:'5',name:'non-number'}]){
  child.options.events=[event];assert.throws(()=>create([child,root],2,true),/event frame/);
 }
 for(const name of ['',42,'x'.repeat(129),'\uD800']){
  child.options.events=[{frame:0,name}];assert.throws(()=>create([child,root],2,true),/event name/);
 }
 const atLimit=Array(128).fill({frame:0,name:'start'});
 child.options.events=[...atLimit,atLimit[0]];assert.throws(()=>create([child,root],2,true),/event count/);
 const many=Array.from({length:9},(_,node)=>curve('alpha',{node,options:{...root.options,events:atLimit}}));
 assert.throws(()=>create(many,9,true),/Total timeline event count/);
}
{
 const scene={width:320,height:180,clearcolor:[0,0,0,1],layers:[{node:0,effects:[
  {type:'sourceshader'},{type:'shadergraph'},{type:'shadergraph'}]}]};
 const object={node:0,id:100,name:'layer',parent:-1,origin:[0,0,0],scale:[1,1,1],
  angles:[0,0,0],visible:true,alpha:1,color:[1,1,1],size:[1,1],nativeLayer:0};
 const target=(effect,pass,uniform)=>({node:0,owner:'effect',property:'shaderUniform',effect,pass,uniform});
 const animated=target(1,1,0);
 const vector=curve('shaderUniform',{...animated,valueType:'vec4',initial:[10,20,30,40],relative:true,
  channels:[[key(0,2),key(10,6)],[],[key(0,0),key(10,-10)],[key(0,1),key(10,3)]]});
 const scalar=curve('shaderUniform',{...target(0,0,0),valueType:'float',initial:[.1],
  channels:[[key(0,.25),key(10,.75)]],parent:animated});
 const otherPass=curve('shaderUniform',{...target(1,0,0),valueType:'vec2',initial:[5,6],
  channels:[[],[key(0,0),key(10,8)]],parent:{node:0,property:'alpha'}});
 const otherEffect=curve('shaderUniform',{...target(2,1,0),valueType:'vec3',initial:[1,2,3],
  channels:[[],[key(0,0),key(10,4)],[]],parent:animated});
 const otherUniform={...scalar,...target(1,1,1),initial:[.1],channels:[[]]};
 const alpha=curve('alpha',{parent:animated});
 const alphaBinding={node:0,owner:'layer',property:'alpha'};
 const scriptUniform={...target(1,1,2),valueType:'bool',initial:[1]};
 function start(animations,bindings=[alphaBinding],allowShaderUniformTimelines=true,allowSharedShaderUniformTargets=false,
                allowShaderMaterialProperties=false,materials=undefined){
  const context=vm.createContext({});
  for(const script of [math,boot,read('liveshell_scenescript_boot.hpp','LSSCENE')])vm.runInContext(script,context);
  context.scene=scene;context.source={objects:[object],bindings,users:[],userProperties:{},animations,materials};
  context.allowShaderUniformTimelines=allowShaderUniformTimelines;
  context.allowSharedShaderUniformTargets=allowSharedShaderUniformTargets;
  context.allowShaderMaterialProperties=allowShaderMaterialProperties;
  vm.runInContext('__ls_scene_configure(scene,source,false,false,false,[],true,false,false,true,allowShaderUniformTimelines,allowSharedShaderUniformTargets,false,allowShaderMaterialProperties)',context);
  return code=>vm.runInContext(code,context);
 }
 const run=start([otherPass,scalar,otherEffect,otherUniform,alpha,vector],[alphaBinding,scriptUniform]);
 const snapshot=()=>JSON.parse(run('JSON.stringify(__ls_scene_values().objects[0])'));
 const uniform=(effect,pass,uniform,value)=>({effect,pass,uniform,value});
 assert.deepEqual(snapshot().shaderUniforms,[
  uniform(1,1,2,[1]),uniform(1,0,0,[5,0]),uniform(0,0,0,[.25]),
  uniform(2,1,0,[1,0,3]),uniform(1,1,1,[.1]),uniform(1,1,0,[12,20,30,41])
 ]);
 run('__ls_scene_prepare(0);globalThis.clock=thisScene.getAnimation("motion");');
 assert.equal(run('thisScene.getAnimation()===clock&&thisObject.getAnimation()===clock'),true);
 run('__ls_scene_add(1,{update:value=>!value});__ls_scene_init();__ls_scene_tick(.5);');
 near(snapshot().alpha,.5);
 assert.deepEqual(snapshot().shaderUniforms.map(entry=>entry.value),[[0],[5,4],[.5],[1,2,3],[.1],[14,20,25,42]]);
 run('clock.setFrame(7.5);clock.pause();__ls_scene_tick(1);');
 near(snapshot().alpha,.75);
 assert.deepEqual(snapshot().shaderUniforms.map(entry=>entry.value),[[1],[5,6],[.625],[1,3,3],[.1],[15,20,22.5,42.5]]);
 run('clock.stop();');
 near(snapshot().alpha,0);
 assert.deepEqual(snapshot().shaderUniforms.at(-1).value,[12,20,30,41]);
 run('__ls_scene_prepare(1)');
 assert.equal(run('thisObject.getAnimation()===undefined&&thisScene.getAnimation()===undefined'),true);
 assert.throws(()=>start([vector],[],false),/schema permission/);
 assert.throws(()=>start([vector,vector]),/Duplicate timeline target/);
 const coBinding={...animated,valueType:vector.valueType,initial:vector.initial};
 assert.throws(()=>start([vector],[coBinding]),/Duplicate SceneScript shader uniform/);
 assert.throws(()=>start([scalar]),/Missing timeline parent/);
 assert.throws(()=>start([alpha,{...vector,parent:{node:0,property:'alpha'}}]),/Cyclic/);
 assert.throws(()=>start([{...vector,owner:'layer'}]),/Invalid timeline target/);
 assert.throws(()=>start([{...vector,pass:8}]),/Invalid timeline target/);
 assert.throws(()=>start([{...vector,effect:0}]),/Invalid SceneScript shader uniform target/);
 assert.throws(()=>start([{...vector,channels:[[],[],[]]}]),/Invalid timeline channels/);
 assert.throws(()=>start([{...vector,initial:[0,0,0,Infinity]}]),/Invalid SceneScript shader uniform value/);
 for(const valueType of ['int','bool','sampler2D']){
  assert.throws(()=>start([{...scalar,valueType,parent:null}]),/Invalid shader uniform timeline type/);
 }

 const paused={...vector,options:{...vector.options,startpaused:true}};
 const neighbor={...otherPass,parent:null,options:{...otherPass.options,name:'neighbor'}};
 const shared=start([neighbor,paused],[coBinding,scriptUniform],true,true);
 const uniforms=()=>JSON.parse(shared('JSON.stringify(__ls_scene_values().objects[0].shaderUniforms)'));
 shared(`
  globalThis.samples=[];
  function update(value){
   samples.push([value.x,value.y,value.z,value.w]);
   return new Vec4(value.x+100,value.y,value.z,value.w);
  }
  __ls_scene_add(0,{
   init(value){
    const clock=thisObject.getAnimation();
    if(clock!==thisObject.getAnimation('motion')||clock!==thisScene.getAnimation('')||
       clock!==thisObject.getAnimation('')||clock===thisObject.getAnimation('neighbor')||clock.isPlaying())
     throw Error('Wrong animation controller for shader uniform');
    clock.play();
    return update(value);
   },
   update
  });
  __ls_scene_init();
 `);
 assert.deepEqual(uniforms(),[uniform(1,1,0,[112,20,30,41]),uniform(1,1,2,[1]),uniform(1,0,0,[5,0])]);
 shared('__ls_scene_tick(.5);__ls_scene_tick(.5);__ls_scene_prepare(1);');
 assert.deepEqual(uniforms(),[uniform(1,1,0,[114,20,25,42]),uniform(1,1,2,[1]),uniform(1,0,0,[5,4])]);
 assert.deepEqual(JSON.parse(shared('JSON.stringify(samples)')),[[12,20,30,41],[14,20,25,42],[14,20,25,42]]);
 assert.equal(shared('thisObject.getAnimation()===undefined&&thisScene.getAnimation()===undefined'),true);
 assert.throws(()=>start([vector,vector],[coBinding],true,true),/Duplicate timeline target/);
 assert.throws(()=>start([vector],[coBinding,coBinding],true,true),/Duplicate SceneScript shader uniform/);
 assert.throws(()=>start([vector],[{...coBinding,initial:[0,0,0,0]}],true,true),/Mismatched shared SceneScript shader uniform/);
 assert.throws(()=>start([vector],[{...coBinding,valueType:'vec3',initial:[10,20,30]}],true,true),/Mismatched shared SceneScript shader uniform/);

 const alias=(name,uniform,valueType,initial,options={})=>({name,uniform,valueType,initial,...options});
 const material=(effect,pass,properties)=>({node:0,effect,pass,properties});
 const properties=[
  alias('Amount',0,'vec4',coBinding.initial),
  alias('Linked gain',3,'vec3',[1,1,1],{linked:true}),
  alias('gain',3,'vec3',[1,1,1]),
  alias('steps',4,'int',[2]),
  alias('enabled?',2,'bool',[1]),
  alias('alpha',5,'float',[.2])
 ];
 const materialRecords=[material(1,1,properties),material(1,0,[alias('offset',0,'vec2',neighbor.initial)])];
 const peerBinding={...target(1,0,0),valueType:'vec2',initial:neighbor.initial};
 const thisMaterial=start([paused,neighbor],[coBinding,scriptUniform,peerBinding,alphaBinding],true,true,true,materialRecords);
 const projected=()=>readResult(thisMaterial,'__ls_scene_values().objects[0].shaderUniforms');
 assert.equal(thisMaterial(`
  __ls_scene_prepare(0);globalThis.retained=thisObject;
  retained!==thisLayer&&retained===thisObject&&thisLayer===thisScene.getLayer('layer')&&
   retained.getAnimation()===thisLayer.getAnimation()&&retained.getAnimation()===thisScene.getAnimation('motion')&&
   retained.getAnimation('neighbor')===thisLayer.getAnimation('neighbor')&&retained.amount===undefined
 `),true);
 assert.deepEqual(projected(),[uniform(1,1,0,[12,20,30,41]),uniform(1,1,2,[1]),uniform(1,0,0,[5,0])]);
 assert.equal(thisMaterial(`
  const gain=retained.gain;gain.x=50;
  __ls_scene_prepare(1);
  retained===thisObject&&retained.getAnimation()===undefined&&retained.gain.x===1&&retained['enabled?']===true
 `),true);
 assert.equal(thisMaterial(`
  __ls_scene_prepare(2);
  retained!==thisObject&&retained.getAnimation()===undefined&&thisObject.getAnimation()===retained.getAnimation('neighbor')&&
   retained.getAnimation('motion')===thisLayer.getAnimation('motion')&&thisObject.offset.x===5
 `),true);
 assert.equal(thisMaterial('__ls_scene_prepare(3);thisObject===thisLayer&&retained.getAnimation()===undefined'),true);
 thisMaterial(`
  retained['Linked gain']=3;
  retained.steps=4;retained['enabled?']=false;retained.alpha=.7;
  retained.Amount=new Vec4(7,8,9,10);
 `);
 assert.deepEqual(projected(),[
  uniform(1,1,0,[7,8,9,10]),uniform(1,1,3,[3,3,3]),uniform(1,1,4,[4]),
  uniform(1,1,2,[0]),uniform(1,1,5,[.7]),uniform(1,0,0,[5,0])
 ]);
 for(const assignment of ['gain=1','gain=[1,1,1]','gain=new Vec2(1)','steps=1.5','steps="4"','["enabled?"]=1','alpha=true','["Linked gain"]=Infinity']){
  const key=assignment.startsWith('[')?'retained':'retained.';
  assert.throws(()=>thisMaterial(key+assignment),/Invalid SceneScript shader uniform value/);
 }
 thisMaterial(`
  retained.gain=new Vec3(1);retained.alpha=.2;
  __ls_scene_add(0,{update(value){
   if(thisObject!==retained||value.x!==12||thisObject.Amount.x!==12)throw Error('Incorrect shader material during update');
   thisObject['enabled?']=true;
   return new Vec4(2,3,4,5);
  }});
  __ls_scene_init();__ls_scene_tick(.5)
 `);
 assert.deepEqual(projected(),[uniform(1,1,0,[2,3,4,5]),uniform(1,1,4,[4]),uniform(1,1,2,[1]),uniform(1,0,0,[5,4])]);
 assert.equal(thisMaterial('retained.Amount.w'),5);
 assert.equal(start([], [coBinding],true,true)('__ls_scene_prepare(0);thisObject===thisLayer'),true);
 assert.equal(start([], [coBinding],true,true,true)('__ls_scene_prepare(0);thisObject!==thisLayer&&Object.keys(thisObject).length===0'),true);
 assert.throws(()=>start([],[],true,true,false,[]),/schema permission/);
 assert.throws(()=>start([],[],true,true,true,[materialRecords[0],materialRecords[0]]),/Duplicate .* material pass/);
 assert.throws(()=>start([],[],true,true,true,[material(1,1,[properties[0],properties[0]])]),/Duplicate .* material property/);
 assert.throws(()=>start([],[],true,true,true,[material(1,1,[alias('constructor',0,'float',[0])])]),/Invalid .* material property/);
 assert.throws(()=>start([],[],true,true,true,[material(1,1,[alias('gain',0,'float',[0],{linked:1})])]),/Invalid .* material property/);
 assert.throws(()=>start([], [coBinding],true,true,true,[material(1,1,[alias('Amount',0,'vec4',[0,0,0,0])])]),/Mismatched shared/);
 assert.throws(()=>start([paused],[],true,true,true,[material(1,1,[alias('Amount',0,'vec2',[0,0])])]),/Mismatched shared/);

 const extra=Array.from({length:16},(_,i)=>alias('extra'+i,i+1,'float',[0]));
 const limit=start([],[coBinding],true,true,true,[material(1,1,extra)]);
 limit('__ls_scene_prepare(0);globalThis.retained=thisObject;for(let i=0;i<15;i++)retained["extra"+i]=i+1');
 assert.throws(()=>limit('retained.extra15=16'),/projection limit/);
 assert.equal(limit('retained.extra15'),0);
 assert.equal(limit('__ls_scene_values().objects[0].shaderUniforms.length'),16);
 limit('retained.extra0=0;retained.extra15=16');
 assert.equal(limit('retained.extra15'),16);
 assert.equal(limit('__ls_scene_values().objects[0].shaderUniforms.length'),16);
}
{
 const scene={width:320,height:180,clearcolor:[0,0,0,1],layers:[{node:0,effects:[
  {type:'shake',strength:.125},{type:'shake',strength:.25}]}]};
 const object={node:0,id:100,name:'layer',parent:-1,origin:[0,0,0],scale:[1,1,1],
  angles:[0,0,0],visible:true,alpha:1,color:[1,1,1],size:[1,1],nativeLayer:0};
 const shake=curve('shakeStrength',{owner:'effect',effect:0,channels:[[key(0,.25),key(10,.75)]]});
 const relative=curve('shakeStrength',{owner:'effect',effect:1,relative:true,parent:{
  node:0,owner:'effect',effect:0,property:'shakeStrength'
 },channels:[[key(0,.125),key(10,.375)]]});
 function start(allowShakeTimelines){
  const context=vm.createContext({});
  for(const script of [math,boot,read('liveshell_scenescript_boot.hpp','LSSCENE')])vm.runInContext(script,context);
  context.scene=scene;
  context.source={objects:[object],bindings:[],users:[],userProperties:{},animations:[shake,relative]};
  context.allowShakeTimelines=allowShakeTimelines;
  vm.runInContext(`__ls_scene_configure(scene,source,false,false,false,[],true,false,false,false,
   false,false,false,false,true,false,false,false,false,false,false,false,false,allowShakeTimelines)`,context);
  return code=>vm.runInContext(code,context);
 }
 assert.throws(()=>start(false),/schema permission/);
 const run=start(true);
 const strengths=()=>readResult(run,'__ls_scene_values().objects[0].effectShakeStrengths');
 assert.deepEqual(strengths(),[{effect:0,strength:.25},{effect:1,strength:.375}]);
 run('__ls_scene_init();__ls_scene_tick(.5)');
 assert.deepEqual(strengths(),[{effect:0,strength:.5},{effect:1,strength:.5}]);
 run('__ls_scene_tick(1)');
 assert.deepEqual(strengths(),[{effect:0,strength:.75},{effect:1,strength:.625}]);
}
console.log('Timeline cubic, relative, linked-clock, playback, events, lookup, shader uniforms, material properties, Shake strength and validation checks passed.');
