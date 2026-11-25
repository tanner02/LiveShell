'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const boot=fs.readFileSync(path.join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
const context=vm.createContext({});
const run=source=>vm.runInContext(source,context);
const result=source=>JSON.parse(run('JSON.stringify('+source+')'));
run(boot);
context.__ls_configureWebResources('app/index.html',[
 {name:'app/data.txt',type:'text/plain',text:'entry-relative'},
 {name:'resources/data.txt',type:'text/plain',text:'base-relative'}
]);
const tick=()=>context.__ls_tick(0);
const read=async(url)=>{
 const pending=context.fetch(url);
 tick();
 return (await pending).text();
};
const location=()=>result('[location.href,location.pathname,location.search,location.hash]');
const events=()=>result('notifications');
const url=value=>'file:///wallpaper/'+value;

(async()=>{
 for (const query of ['', '?', '??x', '?preview&v=a+b&v=%2B&=unnamed&&loose&first=second=third#raw',
  '?snow=雪&astral=%F0%9F%98%80&bom=%EF%BB%BFhi&broken=%E2%82A&surrogate=%ED%A0%80&bad=%qA%',
  '?percent=%2525&nul=%00&encode=!*\'()~._-']){
  const reference=new URLSearchParams(query);
  const local=run('new URLSearchParams('+JSON.stringify(query)+')');
  assert.deepEqual(JSON.parse(JSON.stringify([...local])),[...reference]);
  assert.equal(local.toString(),reference.toString());
  assert.equal(local.size,reference.size);
 }
 const params=run(`new URLSearchParams([['v','+'],['v',' '],['x','?&']])`);
 assert.equal(params.get('v'),'+');
 assert.equal(params.get('missing'),null);
 assert.deepEqual([...params.getAll('v')],['+',' ']);
 assert.deepEqual([...params.getAll('missing')],[]);
 assert.equal(params.has('v',undefined),true);
 assert.equal(params.has('v',' '),true);
 assert.equal(params.has('v','missing'),false);
 assert.deepEqual([...params.keys()],['v','v','x']);
 assert.deepEqual([...params.values()],['+',' ','?&']);
 const entry=params.entries().next().value;
 entry[1]='changed';
 assert.equal(params.get('v'),'+');
 const marker={},callbacks=[];
 params.forEach(function(value,key,target){callbacks.push([this===marker,value,key,target===params]);},marker);
 assert.deepEqual(callbacks,[[true,'+','v',true],[true,' ','v',true],[true,'?&','x',true]]);
 assert.equal(run(`new URLSearchParams({b:'a+b',a:'x&y'}).toString()`),'b=a%2Bb&a=x%26y');
 assert.equal(params.toString(),'v=%2B&v=+&x=%3F%26');
 assert.equal(run(`new URLSearchParams(new URLSearchParams('?k=a&k=b')).toString()`),'k=a&k=b');
 assert.equal(run(`new URLSearchParams(null).toString()`),'null=');
 for (const code of [`new URLSearchParams([['one']])`,`new URLSearchParams([['one','two','three']])`,
  `new URLSearchParams(['ab'])`,`new URLSearchParams({[Symbol.iterator]:true})`,`new URLSearchParams().has()`])
  assert.throws(()=>run(code),{name:'TypeError'});
 run("history.replaceState(null,'','?%70review&count=1&count=2#root')");
 assert.equal(run("new URLSearchParams(location.search).has('preview')"),true);
 assert.deepEqual(result("new URLSearchParams(location.search).getAll('count')"),['1','2']);
 run("history.replaceState(null,'','/wallpaper/app/index.html')");
 assert.deepEqual(location(),[url('app/index.html'),'/wallpaper/app/index.html','','']);
 assert.equal(run('history.length'),1);
 assert.equal(run('history.state'),null);
 run(`
  let notifications=[];
  window.onpopstate=function(event){notifications.push([event.type,event.state,this===window]);};
  window.addEventListener('hashchange',event=>notifications.push([event.type,event.oldURL,event.newURL]));
  const state={visits:[1]};
  history.pushState(state,'','/wallpaper/first?count=2#before');
  state.visits.push(2);
  history.state.visits.push(3);
 `);
 assert.deepEqual(result('history.state'),{visits:[1]});
 assert.deepEqual(location(),[url('first?count=2#before'),'/wallpaper/first','?count=2','#before']);
 assert.equal(await read('data.txt'),'entry-relative');
 run("history.replaceState({screen:'first'},'','/first?count=3#after')");
 assert.deepEqual(location(),[url('first?count=3#after'),'/wallpaper/first','?count=3','#after']);
 assert.equal(run('history.length'),2);
 tick();
 assert.deepEqual(events(),[]);

 run('history.back()');
 assert.equal(run('location.hash'),'#after');
 tick();
 assert.deepEqual(location(),[url('app/index.html'),'/wallpaper/app/index.html','','']);
 assert.deepEqual(events(),[
  ['popstate',null,true],
  ['hashchange',url('first?count=3#after'),url('app/index.html')]
 ]);
 run('history.forward()');
 context.__ls_ready({});
 context.__ls_webPlayback(true,30);
 tick();
 assert.equal(run('location.hash'),'');
 context.__ls_webPlayback(false,30);
 tick();
 assert.deepEqual(events().slice(2),[
  ['popstate',{screen:'first'},true],
  ['hashchange',url('app/index.html'),url('first?count=3#after')]
 ]);
 run('history.go(0);history.go(-20)');
 tick();
 assert.equal(events().length,4);

 run("location.hash='target';");
 assert.equal(run('location.hash'),'#target');
 assert.equal(run('history.length'),3);
 assert.equal(run('history.state'),null);
 assert.equal(events().length,4);
 tick();
 assert.deepEqual(events().slice(4),[
  ['popstate',null,true],
  ['hashchange',url('first?count=3#after'),url('first?count=3#target')]
 ]);
 run('history.back()');
 tick();
 run("history.pushState(7,'','?filter=on')");
 assert.deepEqual(location(),[url('first?filter=on'),'/wallpaper/first','?filter=on','']);
 run('history.forward()');
 tick();
 assert.equal(run('history.state'),7);
 assert.equal(run('history.length'),3);
 run("location.pathname='/another';location.search='lang=en#x';");
 assert.deepEqual(location(),[url('another?lang=en%23x'),'/wallpaper/another','?lang=en%23x','']);
 run("location='/wallpaper/'");
 assert.deepEqual(location(),[url(''),'/wallpaper/','','']);
 assert.equal(await read('data.txt'),'entry-relative');

 run(`__ls_initDom('<head><base href="../resources/"></head><body></body>');history.pushState(undefined,'','preferences')`);
 assert.equal(run('history.state'),undefined);
 assert.equal(run('location.pathname'),'/wallpaper/resources/preferences');
 assert.equal(run('document.baseURI'),url('resources/'));
 assert.equal(await read('data.txt'),'base-relative');
 run("history.replaceState({nested:true},'','')");
 assert.equal(run('location.pathname'),'/wallpaper/resources/preferences');
 const before=location(),length=run('history.length');
 for(const invalid of [
  'https://example.com/','//example.com/','file:///etc/passwd','file://localhost/wallpaper/first',
  'file:///wallpaper/../escape','/wallpaper/%2e%2e/escape','/%77allpaper/%2E%2E/escape','/../escape',
  '/%2f%2fexample.com','/%5cescape','%00evil','/%bad','/wallpaper//file'
 ]){
  assert.throws(()=>context.history.pushState({},'',invalid),{name:'SecurityError'});
 }
 assert.throws(()=>run("location.href='https://example.com/'"),{name:'SecurityError'});
 assert.throws(()=>run("history.replaceState({fn(){}},'','/safe')"),{name:'DataCloneError'});
 assert.throws(()=>run("const circular={};circular.value=circular;history.pushState(circular,'','/safe')"),{name:'DataCloneError'});
 assert.throws(()=>run("history.pushState('é'.repeat(8200),'','/safe')"),/size limit/);
 assert.deepEqual(location(),before);
 assert.equal(run('history.length'),length);
 run("document.querySelector('base').href='https://example.com/'");
 assert.throws(()=>run("history.pushState(null,'','relative')"),{name:'SecurityError'});
 run("history.pushState(null,'','/safe')");
 assert.equal(run('location.pathname'),'/wallpaper/safe');

 run("for(let i=0;i<70;i++)history.pushState(i,'','/view/'+i)");
 assert.equal(run('history.length'),64);
 run('history.go(-63)');
 tick();
 assert.equal(run('location.pathname'),'/wallpaper/view/6');
 assert.equal(run('history.state'),6);
 console.log('Web history host tests passed.');
})().catch(error=>{console.error(error);process.exitCode=1;});
