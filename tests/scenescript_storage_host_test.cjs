'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path'),vm=require('node:vm');
const header=fs.readFileSync(path.join(__dirname,'../src/liveshell_scenescript_storage_boot.hpp'),'utf8');
const boot=header.split('R"LSSTORAGE(')[1].split(')LSSTORAGE"')[0];

function create(serialized=''){
 const context=vm.createContext({});
 const run=source=>vm.runInContext(source,context);
 const configure=serialized=>run('__ls_scene_storage_configure('+JSON.stringify(serialized)+')');
 run(boot);
 configure(serialized);
 return {run,configure,snapshot:()=>run('__ls_scene_storage_snapshot()')};
}

{
 const {run,snapshot}=create();
 assert.equal(run('localStorage.get("missing")'),undefined);
 assert.equal(run('localStorage.delete("missing")'),false);
 assert.equal(run('localStorage.clear()'),undefined);
 assert.equal(snapshot(),undefined);
 assert.equal(run('localStorage.set("score",42)'),undefined);
 run('localStorage.set("score",14,localStorage.LOCATION_GLOBAL)');
 assert.equal(run('localStorage.get("score",localStorage.LOCATION_SCREEN)'),42);
 assert.equal(run('localStorage.get("score",localStorage.LOCATION_GLOBAL)'),14);
 const saved=snapshot();
 assert.deepEqual(JSON.parse(saved),{global:{score:14},screen:{score:42}});
 assert.equal(snapshot(),undefined);
 run('localStorage.set("score",42)');
 assert.equal(snapshot(),undefined);

 const restored=create(saved);
 assert.equal(restored.snapshot(),undefined);
 assert.equal(restored.run('localStorage.get("score")'),42);
 assert.equal(restored.run('localStorage.delete("score",localStorage.LOCATION_GLOBAL)'),true);
 assert.equal(restored.run('localStorage.get("score",localStorage.LOCATION_GLOBAL)'),undefined);
 assert.deepEqual(JSON.parse(restored.snapshot()),{global:{},screen:{score:42}});
 restored.run('localStorage.set("score",14,localStorage.LOCATION_GLOBAL);localStorage.clear()');
 assert.deepEqual(JSON.parse(restored.snapshot()),{global:{score:14},screen:{}});
 restored.run('localStorage.clear(localStorage.LOCATION_GLOBAL)');
 assert.deepEqual(JSON.parse(restored.snapshot()),{global:{},screen:{}});
}

{
 const {run,snapshot}=create();
 run(`
  const original=[1,{ok:true},null,"abc"];
  localStorage.set("__proto__",original);
  localStorage.set("constructor",false);
  localStorage.set("toJSON",{value:2});
  localStorage.set("",null);
  original[1].ok=false;
  localStorage.get("__proto__")[1].ok=false;
 `);
 assert.equal(run('localStorage.get("__proto__")[1].ok'),true);
 assert.equal(run('localStorage.get("")'),null);
 assert.equal(run('localStorage.get("constructor")'),false);
 assert.deepEqual(JSON.parse(snapshot()).screen,JSON.parse('{"__proto__":[1,{"ok":true},null,"abc"],"constructor":false,"toJSON":{"value":2},"":null}'));
 assert.equal(run('localStorage.delete("__proto__")'),true);
 assert.equal(run('localStorage.get("__proto__")'),undefined);
 assert.equal(run('localStorage.delete("__proto__")'),false);
 assert.deepEqual(JSON.parse(snapshot()).screen,{constructor:false,toJSON:{value:2},'':null});
 for(const expression of ['undefined','()=>{}','Symbol("x")','42n','circular']){
  run('globalThis.circular={};circular.self=circular');
  assert.throws(()=>run(`localStorage.set("constructor",${expression})`));
  assert.equal(run('localStorage.get("constructor")'),false);
  assert.equal(snapshot(),undefined);
 }
 assert.throws(()=>run('localStorage.get(1)'),/string key/);
 assert.throws(()=>run('localStorage.clear("unknown")'),/location/);
}

{
 const {run,snapshot,configure}=create();
 const key='🙂';
 const headerBytes=Buffer.byteLength(JSON.stringify({global:{a:true},screen:{[key]:''}}));
 const remaining=100*1024-headerBytes;
 const full='é'.repeat(Math.floor(remaining/2))+'x'.repeat(remaining%2);
 run(`localStorage.set("a",true,localStorage.LOCATION_GLOBAL);localStorage.set(${JSON.stringify(key)},${JSON.stringify(full)})`);
 const saved=snapshot();
 assert.equal(Buffer.byteLength(saved),100*1024);
 assert.throws(()=>run('localStorage.set("🙂",localStorage.get("🙂")+"a")'),/100 KiB/);
 assert.throws(()=>run('localStorage.set("b",true,localStorage.LOCATION_GLOBAL)'),/100 KiB/);
 assert.throws(()=>run('localStorage.set("huge",new Array(1e6))'),/100 KiB/);
 assert.equal(snapshot(),undefined);
 assert.equal(run('localStorage.get("🙂")'),full);
 assert.equal(run('localStorage.get("b",localStorage.LOCATION_GLOBAL)'),undefined);
 assert.throws(()=>configure('[]'),/snapshot/);
 assert.throws(()=>configure('{"global":0,"screen":{}}'),/snapshot/);
 assert.throws(()=>configure('{bad'));
 assert.throws(()=>configure(saved+' '),/100 KiB/);
 assert.equal(run('localStorage.get("🙂")'),full);
 configure(saved);
 assert.equal(snapshot(),undefined);
 run('localStorage.delete("a",localStorage.LOCATION_GLOBAL);localStorage.set("🙂",localStorage.get("🙂")+"a")');
 assert.equal(run('localStorage.get("🙂")'),full+'a');
 assert.ok(Buffer.byteLength(snapshot())<100*1024);
 configure('');
 assert.equal(run('localStorage.get("🙂")'),undefined);
 assert.equal(snapshot(),undefined);
}

console.log('SceneScript storage host tests passed');
