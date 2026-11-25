'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const boot=fs.readFileSync(path.join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];

function fixture(){
 const context=vm.createContext({});
 const run=source=>vm.runInContext(source,context);
 run(boot);
 run(`
  const log=[];
  const spectrum=new Array(128).fill(0.25);
  __ls_initDom('<body></body>');
 `);
 return {run,log:()=>JSON.parse(run('JSON.stringify(log)'))};
}

{
 const {run,log}=fixture();
 run(`
  wallpaperRegisterAudioListener(samples=>{
   log.push(['first',Object.getPrototypeOf(samples)===Array.prototype,samples.length,
    samples[0],samples.every(value=>value===samples[0])]);
   samples[0]=1;
  });
  wallpaperRegisterAudioListener(samples=>log.push(['second',samples[0]]));
  const properties={e6Musicbool:{type:'bool',value:'true'},other:{value:5}};
  wallpaperPropertyListener={
   applyUserProperties:props=>log.push(['property',props.e6Musicbool.value,props.other?.value]),
   applyGeneralProperties:props=>log.push(['fps',props.fps]),
  };
  __ls_ready(properties);
  __ls_tick(1);
  __ls_tick(2,new Float32Array(128));
  __ls_tick(3,new Array(128));
  __ls_tick(4,spectrum.slice(1));
  for(const bad of [Infinity,NaN,-0.1,1.1,'0.25']){
   const invalid=spectrum.slice();
   invalid[127]=bad;
   __ls_tick(5,invalid);
  }
  __ls_webPlayback(true,30);
  __ls_tick(6,spectrum);
  __ls_webPlayback(false,30);
  setTimeout(()=>log.push(['timer']),0);
  __ls_tick(7,spectrum);
  __ls_tick(8);
  __ls_tick(9,spectrum);
  log.push(['sources',properties.e6Musicbool.value,spectrum[0]]);
 `);
 assert.deepEqual(log(),[
  ['first',true,128,0,true],['second',0],['property',false,5],['fps',30],
  ['property',true,null],['first',true,128,0.25,true],['second',0.25],['timer'],
  ['first',true,128,0.25,true],['second',0.25],['sources','true',0.25],
 ]);
}

for(const authoredValue of [false,true]){
 const {run,log}=fixture();
 run(`
  __ls_ready({e6Musicbool:{type:'bool',value:${authoredValue}}});
  __ls_tick(1,spectrum);
  wallpaperPropertyListener={applyUserProperties:props=>log.push(props.e6Musicbool.value)};
  __ls_tick(2);
  __ls_tick(3,spectrum);
 `);
 assert.deepEqual(log(),[false,authoredValue]);
}

{
 const {run,log}=fixture();
 run(`
  const subscribe=index=>wallpaperRegisterAudioListener(samples=>log.push([index,samples[0]]));
  for(let i=0;i<20;++i)subscribe(i);
  __ls_ready({});
  __ls_tick(1,spectrum);
 `);
 assert.deepEqual(log().slice(0,20),Array.from({length:20},(_,index)=>[index,0]));
 assert.deepEqual(log().slice(20),Array.from({length:16},(_,index)=>[index,0.25]));
}

console.log('Web audio host tests passed.');
