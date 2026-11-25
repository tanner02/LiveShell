'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const boot=fs.readFileSync(path.join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const context=vm.createContext({});
const run=source=>vm.runInContext(source,context);
const log=()=>JSON.parse(run('JSON.stringify(events)'));
run(boot);
run(`
 const events=[];
 __ls_initDom('<body></body>');
 const declarations={
  toggle:{type:'bool',value:'true'},
  size:{type:'slider',value:2,min:0,max:5},
  tint:{type:'color',value:'0 0 0'},
  choice:{type:'combo',value:'default',options:[{value:'default'},{value:2}]},
  label:{type:'textinput',value:'start'},
  e6Musicbool:{type:'bool',value:true},
 };
 __ls_ready(declarations);
 __ls_webPlayback(true,30);
 __ls_web_queue_settings({toggle:false,size:5});
 __ls_web_queue_settings({size:3,tint:'0.5 0.2 1',choice:2,label:'updated'});
 __ls_web_queue_settings({toggle:true,e6Musicbool:false});
 __ls_tick(0);
 const read=props=>Object.fromEntries(Object.entries(props).map(([key,prop])=>[key,prop.value]));
 wallpaperPropertyListener={applyUserProperties(props){
  events.push(read(props));
  // Mutating the startup delivery cannot change validation bounds.
  if(props.size?.max!==undefined)props.size.max=100;
 }};
`);
for(const batch of ['{size:4,unknown:true}','{toggle:1}','{choice:"2"}','{label:false}',
 '{tint:"0 0 1.1"}','{size:6}','[]','null']){
 assert.throws(()=>run(`__ls_web_queue_settings(${batch})`),{name:'TypeError'});
}
assert.deepEqual(log(),[]);
run(`
 __ls_webPlayback(false,30);
 __ls_tick(0);
 __ls_web_queue_settings({size:3,choice:2});
 __ls_tick(1);
`);
assert.deepEqual(log(),[
 {choice:'default',e6Musicbool:false,label:'start',size:2,tint:'0 0 0',toggle:true},
 {choice:2,label:'updated',size:3,tint:'0.5 0.2 1'},
]);
assert.throws(()=>run('__ls_web_queue_settings({size:6})'),{name:'TypeError'});
run(`
 const spectrum=new Array(128).fill(.25);
 __ls_tick(2,spectrum);
 __ls_web_queue_settings({e6Musicbool:true});
 __ls_tick(3);
`);
assert.deepEqual(log().slice(2),[{e6Musicbool:false},{e6Musicbool:true}]);
console.log('Live Web settings passed');
