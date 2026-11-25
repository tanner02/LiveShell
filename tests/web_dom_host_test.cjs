'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const boot=fs.readFileSync(path.join(__dirname,'../src/liveshell_web_boot.hpp'),'utf8')
 .split('R"LSWEB(')[1].split(')LSWEB"')[0];
let handle=0;
const context=vm.createContext({__ls_new:()=>++handle,__ls_size:()=>[300,150]});
const run=source=>vm.runInContext(source,context);
const result=source=>JSON.parse(run('JSON.stringify('+source+')'));
const paint=()=>result('__ls_layers().map(row=>row[0])');
run(boot);
run(`
 __ls_initDom('<body><div id="left"><canvas id="a"></canvas><canvas id="b"></canvas></div><div id="right"></div></body>');
 const left=document.getElementById('left'),right=document.getElementById('right');
 const a=document.getElementById('a'),b=document.getElementById('b');
 const comment=document.createComment('outlet');
 const text=document.createTextNode('label');
 left.insertBefore(comment,b);
 left.insertBefore(text,comment);
`);
assert.deepEqual(paint(),[1,2]);
assert.deepEqual(result('left.childNodes.map(node=>node.nodeName)'),['CANVAS','#text','#comment','CANVAS']);
assert.deepEqual(result('left.children.map(node=>node.id)'),['a','b']);
assert.equal(run(`
 left.firstElementChild===a && left.lastElementChild===b && left.childElementCount===2 &&
 right.firstElementChild===null && right.lastElementChild===null && right.childElementCount===0 &&
 document.firstElementChild===document.documentElement && document.lastElementChild===document.documentElement &&
 document.childElementCount===1 && a.nextElementSibling===b && b.previousElementSibling===a &&
 a.previousElementSibling===null && b.nextElementSibling===null &&
 text.previousElementSibling===a && comment.nextElementSibling===b
`),true);
assert.deepEqual(result("document.querySelectorAll('canvas').map(node=>node.id)"),['a','b']);
assert.equal(run(`
 comment instanceof Node && comment.nodeType===Node.COMMENT_NODE && text.nodeType===Node.TEXT_NODE &&
 document.nodeType===Node.DOCUMENT_NODE && document.documentElement.parentNode===document &&
 document.documentElement.parentElement===null && document.firstChild===document.documentElement &&
 left.firstChild===a && left.lastChild===b && text.parentNode===left && text.parentElement===left &&
 a.nextSibling===text && text.previousSibling===a && text.nextSibling===comment && comment.nextSibling===b &&
 a.previousSibling===null && b.nextSibling===null
`),true);
run("text.nodeValue='updated';comment.textContent='anchor';left.childNodes.splice(0);left.children.reverse()");
assert.deepEqual(result('[text.textContent,comment.data,left.childNodes.length]'),['updated','anchor',4]);

assert.equal(run('left.insertBefore(b,a)===b'),true);
assert.deepEqual(paint(),[2,1]);
assert.equal(run('left.insertBefore(b,b)===b'),true);
assert.deepEqual(paint(),[2,1]);
assert.equal(run('right.appendChild(b)===b&&b.parentNode===right&&b.nextSibling===null'),true);
assert.deepEqual(paint(),[1,2]);
assert.equal(run("const c=document.createElement('canvas');c.id='c';right.insertBefore(c,b)===c"),true);
assert.deepEqual(paint(),[1,3,2]);
run('comment.remove();right.insertBefore(comment,c)');
assert.equal(run('comment.parentNode===right&&comment.nextSibling===c&&right.children.length===2'),true);
assert.deepEqual(paint(),[1,3,2]);
assert.throws(()=>run('left.insertBefore(c,b)'),{name:'NotFoundError'});
assert.throws(()=>run('right.insertBefore(document.body,c)'),{name:'HierarchyRequestError'});
assert.throws(()=>run('right.appendChild(document.documentElement)'),{name:'HierarchyRequestError'});
assert.throws(()=>run('right.appendChild({})'),/DOM child node/);
assert.throws(()=>run('left.removeChild(c)'),{name:'NotFoundError'});
assert.deepEqual(paint(),[1,3,2]);
assert.equal(run('right.removeChild(c)===c&&c.parentNode===null&&c.previousSibling===null'),true);
assert.equal(run(`
 c.previousElementSibling===null && c.nextElementSibling===null && right.childElementCount===1 &&
 right.firstElementChild===b && right.lastElementChild===b
`),true);
assert.deepEqual(paint(),[1,2]);
assert.equal(run("const full=document.createElement('div');for(let i=0;i<4096;i++)full.appendChild(document.createComment(''));full.childNodes.length"),4096);
assert.throws(()=>run('full.appendChild(b)'),/child node limit/);
assert.equal(run('b.parentNode===right'),true);
assert.equal(run('full.insertBefore(full.lastChild,full.firstChild)===full.firstChild'),true);
assert.equal(run('full.firstElementChild===null&&full.lastElementChild===null&&full.childElementCount===0'),true);

run(`
 const datasetNode=document.createElement('div');
 const data=datasetNode.dataset;
 datasetNode.setAttribute('data-user-id','42');
 datasetNode.setAttribute('data-build.version','preview');
 datasetNode.setAttribute('aria-label','fixture');
`);
assert.equal(run(`
 datasetNode.dataset===data && data.userId==='42' && data['build.version']==='preview' &&
 data.missing===undefined && !('missing' in data)
`),true);
assert.deepEqual(result('Object.keys(data)'),['userId','build.version']);
assert.deepEqual(result(`(()=>{
 const entries=[];
 for(const key in data)entries.push([key,data[key]]);
 return entries;
})()`),[['userId','42'],['build.version','preview']]);
assert.equal(run(`
 data.userId=7;
 data.isReady=null;
 datasetNode.getAttribute('data-user-id')==='7' && datasetNode.getAttribute('data-is-ready')==='null' &&
 datasetNode.matches('[data-user-id="7"][data-is-ready]')
`),true);
assert.throws(()=>run("data['bad-key']='invalid'"),{name:'SyntaxError'});
assert.equal(run(`
 datasetNode.hasAttribute('data-bad-key')===false &&
 delete data.userId && datasetNode.getAttribute('data-user-id')===null &&
 !datasetNode.matches('[data-user-id]') && !Object.hasOwn(data,'userId')
`),true);
run("datasetNode.removeAttribute('data-is-ready')");
assert.deepEqual(result('Object.keys(data)'),['build.version']);
assert.equal(run(`
 data instanceof DOMStringMap && Object.prototype.toString.call(data)==='[object DOMStringMap]' &&
 Object.getOwnPropertyDescriptor(data,'build.version').enumerable
`),true);
assert.equal(run(`
 Object.defineProperty(data,'flag',{value:true});
 datasetNode.setAttribute('DATA-À-B','unicode');
 data['ÀB']==='unicode' && data.flag==='true' && datasetNode.getAttribute('data-flag')==='true' &&
 Reflect.deleteProperty(data,'ÀB') && !datasetNode.hasAttribute('data-À-b')
`),true);
assert.throws(()=>run("data['bad key']='invalid'"),{name:'InvalidCharacterError'});
assert.throws(()=>run("data.flag=Symbol('invalid')"),{name:'TypeError'});
assert.deepEqual(result(`(()=>{
 const observer=new MutationObserver(()=>{});
 observer.observe(datasetNode,{attributes:true,attributeOldValue:true});
 data.flag=false;
 delete data.flag;
 return observer.takeRecords().map(record=>[record.attributeName,record.oldValue]);
})()`),[['data-flag','true'],['data-flag','false']]);

assert.equal(run('a instanceof EventTarget && document instanceof EventTarget'),true);
assert.deepEqual(result(`(()=>{
 const trace=[];
 const expectedPath=[a,left,document.body,document.documentElement,document,window];
 function record(label,node){
  return function(event){
   const path=event.composedPath();
   trace.push([label,event.eventPhase,this===node&&event.currentTarget===node,event.target===a,
    path.length===expectedPath.length&&path.every((entry,i)=>entry===expectedPath[i]),event.detail.value]);
  };
 }
 window.addEventListener('probe',record('window capture',window),true);
 document.addEventListener('probe',record('document capture',document),true);
 left.addEventListener('probe',record('parent capture',left),true);
 a.addEventListener('probe',record('target bubble',a));
 a.addEventListener('probe',record('target capture',a),true);
 left.addEventListener('probe',record('parent bubble',left));
 document.addEventListener('probe',record('document bubble',document));
 window.addEventListener('probe',record('window bubble',window));
 a.dispatchEvent(new CustomEvent('probe',{bubbles:true,detail:{value:42}}));
 return trace;
})()`),[
 ['window capture',1,true,true,true,42],
 ['document capture',1,true,true,true,42],
 ['parent capture',1,true,true,true,42],
 ['target capture',2,true,true,true,42],
 ['target bubble',2,true,true,true,42],
 ['parent bubble',3,true,true,true,42],
 ['document bubble',3,true,true,true,42],
 ['window bubble',3,true,true,true,42],
]);

assert.deepEqual(result(`(()=>{
 const target=new EventTarget(),calls=[];
 const removed=()=>calls.push('removed');
 const listener={handleEvent(event){
  calls.push(this===listener&&event.currentTarget===target);
  event.preventDefault();
 }};
 target.addEventListener('probe',()=>{
  calls.push('once');
  target.removeEventListener('probe',removed);
 },{once:true});
 target.addEventListener('probe',removed);
 target.addEventListener('probe',listener);
 const cancelable=new Event('probe',{cancelable:true});
 const ordinary=new Event('probe');
 return [
  target.dispatchEvent(cancelable),cancelable.defaultPrevented,
  target.dispatchEvent(ordinary),ordinary.defaultPrevented,
  calls,cancelable.currentTarget,cancelable.eventPhase,
 ];
})()`),[false,true,true,false,['once',true,true],null,0]);

assert.deepEqual(result(`(()=>{
 const trace=[];
 const stop=event=>{trace.push('target');event.preventDefault();event.stopImmediatePropagation();};
 left.addEventListener('quiet',()=>trace.push('capture'),{capture:true});
 left.addEventListener('quiet',()=>trace.push('parent bubble'));
 a.addEventListener('quiet',stop,{passive:true});
 a.addEventListener('quiet',()=>trace.push('skipped'));
 a.addEventListener('uncaught',()=>{throw Error('synthetic failure');});
 a.addEventListener('uncaught',()=>trace.push('after exception'));
 const dispatched=a.dispatchEvent(new Event('quiet',{cancelable:true}));
 a.dispatchEvent(new Event('uncaught'));
 return [dispatched,trace];
})()`),[true,['capture','target','after exception']]);

assert.deepEqual(result(`(()=>{
 const lifecycle=[document.readyState];
 function record(label,target,currentTarget){
  return event=>lifecycle.push([label,document.readyState,event.target===target,event.currentTarget===currentTarget]);
 }
 document.addEventListener('readystatechange',record('readystatechange',document,document));
 document.addEventListener('DOMContentLoaded',record('document DOMContentLoaded',document,document));
 window.addEventListener('DOMContentLoaded',record('window DOMContentLoaded',document,window));
 window.addEventListener('load',record('window load',document,window));
 __ls_ready({});
 return lifecycle;
})()`),[
 'loading',
 ['readystatechange','interactive',true,true],
 ['document DOMContentLoaded','interactive',true,true],
 ['window DOMContentLoaded','interactive',true,true],
 ['readystatechange','complete',true,true],
 ['window load','complete',true,true],
]);

run(`
 const selectorFixture=document.createElement('section');
 selectorFixture.id='selector-fixture';
 document.body.appendChild(selectorFixture);
 function selectorNode(parent,tag,id,classes){
  const element=document.createElement(tag);
  element.id=id;
  element.className=classes;
  return parent.appendChild(element);
 }
 const outerBranch=selectorNode(selectorFixture,'div','','branch');
 const innerBranch=selectorNode(outerBranch,'div','','branch');
 selectorNode(innerBranch,'span','nested','item');
 selectorNode(selectorFixture,'span','lead','');
 selectorFixture.appendChild(document.createTextNode('text'));
 selectorFixture.appendChild(document.createComment('anchor'));
 const adjacent=selectorNode(selectorFixture,'span','adjacent','item candidate');
 selectorNode(selectorFixture,'span','intervening','candidate');
 selectorNode(selectorFixture,'span','later','item');
 adjacent.setAttribute('data-exact','Hello, world');
 adjacent.setAttribute('data-words','fast\tbright muted');
 adjacent.setAttribute('data-lang','en-US');
 adjacent.setAttribute('data-file','Scene.CSS');
 adjacent.setAttribute('data-accent','Ä');
`);
for(const [selector,expected] of [
 ['#selector-fixture>.item',['adjacent','later']],
 ['#selector-fixture > .branch .item',['nested']],
 ['#lead + .item',['adjacent']],
 ['#lead ~ .item',['adjacent','later']],
 ['#lead + .candidate ~ #later',['later']],
 ['span.item[data-exact="Hello, world"][data-words~=bright][data-lang|=en]',['adjacent']],
 ['[data-words~=right]',[]],
 ['[data-lang|=e]',[]],
 ['[data-file^="Scene"][data-file$=".CSS"][data-file*="ene."]',['adjacent']],
 ['[data-file^=""]',[]],
 ['[data-file$=""]',[]],
 ['[data-file*=""]',[]],
 ['[data-file="scene.css" i][data-lang|=EN i]',['adjacent']],
 ['[data-file$=".css" s]',[]],
 ['[data-accent="ä" i]',[]],
 ['[data-file="Scene.CSS" s]',['adjacent']],
 ['#later, [data-exact="Hello, world"], #adjacent',['adjacent','later']],
]){
 assert.deepEqual(result(`document.querySelectorAll(${JSON.stringify(selector)}).map(node=>node.id)`),expected,selector);
}
assert.equal(run(`selectorFixture.querySelector('#lead + [data-file$=".css" i]')===adjacent`),true);
assert.equal(run(`adjacent.matches('#selector-fixture > #lead + [data-exact="Hello, world"]')`),true);

run(`
 const structuralFixture=selectorNode(document.body,'section','structural-fixture','');
 const firstSibling=selectorNode(structuralFixture,'span','s1','x y');
 structuralFixture.appendChild(document.createTextNode('text'));
 const secondSibling=selectorNode(structuralFixture,'em','s2','y');
 structuralFixture.appendChild(document.createComment('anchor'));
 const thirdSibling=selectorNode(structuralFixture,'span','s3','');
 selectorNode(structuralFixture,'strong','s4','x');
 const lastSibling=selectorNode(structuralFixture,'span','s5','x');
 const singletonFixture=selectorNode(structuralFixture,'div','singleton-fixture','');
 singletonFixture.appendChild(document.createComment('before'));
 selectorNode(singletonFixture,'span','singleton','');
 singletonFixture.appendChild(document.createTextNode('after'));
`);
for(const [selector,expected] of [
 ['#structural-fixture > :first-child',['s1']],
 ['#structural-fixture > :last-child',['singleton-fixture']],
 ['#structural-fixture > :only-child',[]],
 ['#singleton-fixture > :only-child',['singleton']],
 ['#structural-fixture > span:first-of-type',['s1']],
 ['#structural-fixture > span:last-of-type',['s5']],
 ['#structural-fixture > :only-of-type',['s2','s4','singleton-fixture']],
 ['#structural-fixture > :nth-child(odd)',['s1','s3','s5']],
 ['#structural-fixture > :nth-child(EVEN)',['s2','s4','singleton-fixture']],
 ['#structural-fixture > :nth-child(-n + 3)',['s1','s2','s3']],
 ['#structural-fixture > :nth-child(+2n - 1)',['s1','s3','s5']],
 ['#structural-fixture > :nth-child(0n + 2)',['s2']],
 ['#structural-fixture > :nth-child(+2)',['s2']],
 ['#structural-fixture > :nth-child(-2)',[]],
 ['#structural-fixture > :nth-last-child(2n)',['s1','s3','s5']],
 ['#structural-fixture > span:nth-of-type(2)',['s3']],
 ['#structural-fixture > span:nth-last-of-type(-2n+3)',['s1','s5']],
 ['#structural-fixture > :nth-child(2 of .x, .y)',['s2']],
 ['#structural-fixture > :nth-last-child(2 of .x, .y)',['s4']],
 ['#structural-fixture > :nth-child(2 of :nth-child(odd))',['s3']],
 ['#structural-fixture > :nth-child(1 of #s3 + .x)',['s4']],
]){
 assert.deepEqual(result(`document.querySelectorAll(${JSON.stringify(selector)}).map(node=>node.id)`),expected,selector);
}
for(const invalid of [
 ':first-child()',':nth-child',':nth-child()',':nth-child(2 n+1)',':nth-child(n+-1)',
 ':nth-child(2 of)',':nth-child(2 of .x,)',':nth-of-type(1 of .x)',':nth-last-child(2',
]){
 assert.deepEqual(result(`document.querySelectorAll(${JSON.stringify('#s1, '+invalid)}).map(node=>node.id)`),[],invalid);
 assert.equal(run(`firstSibling.matches(${JSON.stringify(invalid)})`),false,invalid);
}
assert.equal(run(`structuralFixture.querySelector(':nth-child(2 of .x, .y)')===secondSibling`),true);
assert.equal(run(`thirdSibling.matches('#structural-fixture > span:nth-of-type(2):nth-last-of-type(2)')`),true);
for(const [selector,expected] of [
 ['#selector-fixture span:is(.branch > .item, #lead + .candidate, #later)',['nested','adjacent','later']],
 ['#selector-fixture span:WHERE(.branch .item, #lead + .item)',['nested','adjacent']],
 ['#selector-fixture span:not(.branch .item, #lead + .candidate, #later)',['lead','intervening']],
 ['#selector-fixture span:is(:where(.item, #lead):not(:is(#nested, .candidate)), #adjacent)',['lead','adjacent','later']],
 ['#selector-fixture span:is(:unsupported, [data-exact="Hello, world"], ::before)',['adjacent']],
 ['#selector-fixture span:where(> .item, .candidate, :not(.item, :unsupported))',['adjacent','intervening']],
 ['#selector-fixture span:is(:unsupported, ::before)',[]],
 ['#selector-fixture span:where(:unsupported, ::before)',[]],
 ['#selector-fixture span:not(.item, :unsupported)',[]],
 ['#selector-fixture span:not(.item, ::before)',[]],
 ['#selector-fixture span:not(.item,)',[]],
 ['#selector-fixture span:not()',[]],
 ['#selector-fixture span:is(.item',[]],
 ['#structural-fixture > :nth-child(2 of :is(.x, .y):not(#s1))',['s4']],
]){
 assert.deepEqual(result(`document.querySelectorAll(${JSON.stringify(selector)}).map(node=>node.id)`),expected,selector);
}
assert.equal(run(`selectorFixture.querySelector(':is(#lead + .candidate, #later)')===adjacent`),true);
assert.equal(run(`adjacent.matches('span:is(#lead + .candidate):not(#later, [missing])')`),true);
assert.equal(run(`adjacent.matches('span:not(:where(.candidate, #later))')`),false);
assert.equal(run(`adjacent.matches('span:not(.missing, :unsupported)')`),false);
for(const [selector,expected] of [
 ['#selector-fixture:has(.branch #nested)',['selector-fixture']],
 ['#selector-fixture:has(> #nested)',[]],
 ['#selector-fixture:HAS(> #adjacent)',['selector-fixture']],
 ['#selector-fixture > span:has(+ .item)',['lead','intervening']],
 ['#selector-fixture > span:has(~ #later)',['lead','adjacent','intervening']],
 ['#selector-fixture > span:has(+ .candidate ~ #later)',['lead','adjacent']],
 ['#selector-fixture > span:has(+ #later, + #adjacent)',['lead','intervening']],
 ['#selector-fixture:has(> .branch > #nested)',[]],
 ['#selector-fixture:has(> .branch > .branch > #nested)',['selector-fixture']],
]){
 assert.deepEqual(result(`document.querySelectorAll(${JSON.stringify(selector)}).map(node=>node.id)`),expected,selector);
}
for(const invalid of [
 ':has',':has()',':has(+ #adjacent,)',':has(+ #adjacent, >)',':has(+ #adjacent, :unsupported)',
 ':has(+ #adjacent, ::before)',':has(+ #adjacent, :has(~ #later))',
]){
 assert.deepEqual(result(`document.querySelectorAll(${JSON.stringify('#lead, '+invalid)}).map(node=>node.id)`),[],invalid);
 assert.equal(run(`document.getElementById('lead').matches(${JSON.stringify(invalid)})`),false,invalid);
}
assert.equal(run(`selectorFixture.querySelector('span:has(+ .item)')===document.getElementById('lead')`),true);
assert.equal(run(`adjacent.matches('span:has(+ .candidate ~ #later)')`),true);

for(const [selector,expected] of [
 [':scope',[]],
 [':SCOPE > .item',['adjacent','later']],
 [':scope .item',['nested','adjacent','later']],
 [':is(:scope, #lead) > .item',['adjacent','later']],
 [':scope > .item:not(:is(:scope, #later))',['adjacent']],
]){
 assert.deepEqual(result(`selectorFixture.querySelectorAll(${JSON.stringify(selector)}).map(node=>node.id)`),expected,selector);
}
assert.equal(run(`selectorFixture.querySelector(':scope > .item')===adjacent`),true);
assert.equal(run(`selectorFixture.querySelector(':scope')`),null);
assert.equal(run(`document.querySelector(':scope')===document.documentElement`),true);
assert.equal(run(`document.querySelector(':scope > body')===document.body`),true);
assert.equal(run(`document.querySelectorAll(':scope').length`),1);
assert.equal(run(`adjacent.matches('#selector-fixture > :is(:scope, #later)')`),true);
assert.equal(run(`adjacent.matches(':scope > .item')`),false);
assert.equal(run(`adjacent.closest(':scope')===adjacent`),true);
assert.equal(run(`adjacent.closest('#selector-fixture:not(:scope)')===selectorFixture`),true);
assert.equal(run(`adjacent.closest('#selector-fixture:scope')`),null);
run(`
 const detachedScope=document.createElement('div');
 const detachedChild=selectorNode(detachedScope,'div','scope-child','item');
 selectorNode(detachedChild,'span','scope-grandchild','item');
`);
assert.equal(run(`detachedScope.querySelector(':scope > .item')===detachedChild`),true);
assert.deepEqual(result(`detachedScope.querySelectorAll(':scope .item').map(node=>node.id)`),['scope-child','scope-grandchild']);
assert.equal(run(`detachedChild.matches('div > :scope')`),true);
assert.equal(run(`detachedChild.closest('div:not(:scope)')===detachedScope`),true);
for(const invalid of [':scope()', ':scope >']){
 const selector=JSON.stringify('.item, '+invalid);
 assert.equal(run(`selectorFixture.querySelector(${selector})`),null,invalid);
 assert.equal(run(`selectorFixture.querySelectorAll(${selector}).length`),0,invalid);
 assert.equal(run(`adjacent.matches(${selector})`),false,invalid);
 assert.equal(run(`adjacent.closest(${selector})`),null,invalid);
}

run('structuralFixture.insertBefore(lastSibling,firstSibling); structuralFixture.removeChild(secondSibling)');
assert.deepEqual(result(`[lastSibling.matches(':first-child:first-of-type'),thirdSibling.matches(':last-of-type'),
 structuralFixture.querySelector(':nth-child(2 of .x, .y)').id]`),[true,true,'s1']);
run("firstSibling.className=''");
assert.equal(run(`structuralFixture.querySelector(':nth-child(2 of .x, .y)').id`),'s4');

for(const [input,escaped] of [
 ['',''],[42,'\\34 2'],['\0','\ufffd'],['\x01\x7f','\\1 \\7f '],
 ['0start','\\30 start'],['-9start','-\\39 start'],['-','\\-'],
 ['ui:panel,[x]','ui\\:panel\\,\\[x\\]'],['caf\u00e9-\u{1f600}','caf\u00e9-\u{1f600}'],
 ['ends ','ends\\ '],['one\\two','one\\\\two'],
]){
 assert.equal(run(`CSS.escape(${JSON.stringify(input)})`),escaped,JSON.stringify(input));
}
run(`
 const escapedFixture=selectorNode(document.body,'section','escaped-fixture','');
 const escapedIds=['0start','-9start','-','ui:panel,[x]','caf\u00e9-\u{1f600}','ends ','one\\\\two'];
 const escapedNodes=escapedIds.map(id=>selectorNode(escapedFixture,'div',id,''));
 const escapedAttributeNode=escapedNodes[0];
 escapedAttributeNode.setAttribute('data:key','value, [quoted]');
 escapedAttributeNode.className='ui:compact';
 const replacementNode=selectorNode(escapedFixture,'div','\ufffd','');
 const pseudoSuffix=selectorNode(escapedFixture,'div','literal:before','');
`);
assert.equal(run(`escapedFixture.querySelector('#'+CSS.escape(pseudoSuffix.id))===pseudoSuffix`),true);
assert.equal(run(`CSS.supports('selector(#'+CSS.escape('ends ')+')')`),true);
assert.equal(run(`escapedNodes.every(node=>{
 const selector='#'+CSS.escape(node.id);
 return escapedFixture.querySelector(selector)===node && node.matches(selector) && node.closest(selector)===node;
})`),true);
assert.deepEqual(result(`escapedFixture.querySelectorAll(escapedIds.map(id=>'#'+CSS.escape(id)).join(', ')).map(node=>node.id)`),
 ['0start','-9start','-','ui:panel,[x]','caf\u00e9-\u{1f600}','ends ','one\\two']);
for(const selector of [String.raw`.ui\:compact`,String.raw`[data\:key="value\2c  \[quoted\]"]`,
 String.raw`[data\:key=value\,\ \[quoted\]]`]){
 assert.equal(run(`escapedFixture.querySelector(${JSON.stringify(selector)})===escapedAttributeNode`),true,selector);
}
for(const selector of [String.raw`#\0`,String.raw`#\d800`,String.raw`#\110000`]){
 assert.equal(run(`escapedFixture.querySelector(${JSON.stringify(selector)})===replacementNode`),true,selector);
}
for(const newline of ['\n','\r\n','\f']){
 const selector=JSON.stringify('#escaped-fixture, #0\\'+newline+'start');
 assert.equal(run(`document.querySelectorAll(${selector}).length`),0);
}
const repeatedHex=JSON.stringify('[data-key='+String.raw`\123abc`.repeat(64));
assert.equal(run(`document.querySelector(${repeatedHex})`),null);

run(`
 __ls_initDom('<label for="toggle-control" id="toggle-label"></label><input id="toggle-control" type="checkbox" checked>'+
  '<input id="range-control" type="range" min="0" max="3" step="0.05" value="1">'+
  '<select id="select-control"><option disabled>Unavailable<option>Default &amp; plain<option selected value="alt"> Alternate </select>');
 const checkbox=document.getElementById('toggle-control'),label=document.getElementById('toggle-label');
 const range=document.getElementById('range-control'),select=document.getElementById('select-control');
 const formEvents=[];
 for(const type of ['click','input','change']) document.body.addEventListener(type,event=>{
  if(event.target===checkbox)formEvents.push([type,checkbox.checked,event.isTrusted]);
 });
`);
assert.deepEqual(result('[checkbox instanceof HTMLInputElement,label.control===checkbox,checkbox.value,checkbox.checked]'),
 [true,true,'on',true]);
run('label.click()');
assert.deepEqual(result('formEvents'),[['click',false,false],['input',false,true],['change',false,true]]);
run(`
 checkbox.indeterminate=true;
 checkbox.addEventListener('click',event=>event.preventDefault(),{once:true});
 checkbox.click();
`);
assert.deepEqual(result('[checkbox.checked,checkbox.indeterminate,formEvents.length]'),[false,true,4]);
run('checkbox.disabled=true;checkbox.click();checkbox.defaultChecked=false;checkbox.defaultChecked=true');
assert.deepEqual(result('[checkbox.checked,checkbox.defaultChecked,formEvents.length]'),[false,true,4]);

assert.deepEqual(result('[range.value,range.valueAsNumber,range.min,range.max,range.step]'),['1',1,'0','3','0.05']);
run("range.value='2.531';range.defaultValue='0.1'");
assert.deepEqual(result('[range.value,range.defaultValue]'),['2.55','0.1']);
run('range.max=2;range.max=3');
assert.equal(run('range.value'),'2');
assert.equal(run("range.value='invalid';range.value"),'1.5');
assert.equal(run("const colorControl=document.createElement('input');colorControl.type='color';colorControl.value='#A1B2C3';colorControl.value"),'#a1b2c3');
assert.equal(run("colorControl.value='purple';colorControl.value"),'#000000');

assert.deepEqual(result('[select instanceof HTMLSelectElement,select.length,select.selectedIndex,select.value,select.options[1].text]'),
 [true,3,2,'alt','Default & plain']);
run(`
 const extraOption=new Option('Extra',42);
 select.add(extraOption,1);
 select.value=42;
`);
assert.deepEqual(result('[extraOption instanceof HTMLOptionElement,extraOption.value,select.selectedIndex,select.value,extraOption.selected]'),
 [true,'42',1,'42',true]);
run("select.value='missing'");
assert.deepEqual(result('[select.selectedIndex,select.value]'),[-1,'']);
run('select.options[2].selected=true;select.removeChild(select.options[2])');
assert.deepEqual(result('[select.selectedIndex,select.value]'),[1,'42']);
run("const wrapper=document.createElement('div');wrapper.append('label ',colorControl);document.body.append(wrapper)");
assert.deepEqual(result('[wrapper.textContent,wrapper.firstChild.nodeType,wrapper.children[0]===colorControl]'),['label ',3,true]);
console.log('Web DOM host tests passed.');
