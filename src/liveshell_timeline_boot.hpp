// Editor-compatible core 2D property curves; independent implementation. GPL-3.0.
#pragma once
inline const char scenescript_timeline_boot[]=R"LSTIME(
(function(){
 'use strict';
 const vectorProperties=new Set(['origin','scale','angles','color']);
 const properties=new Set([...vectorProperties,'alpha']);
 const timelineEventTickLimit=128;
 function finite(value,label){if(typeof value!=='number'||!Number.isFinite(value)||Math.abs(value)>1e9)throw RangeError('Invalid timeline '+label);return value;}
 const keyFor=(node,property)=>node+':'+property;
 function targetKey(target){
  if(!target||!Number.isInteger(target.node))return undefined;
  if(properties.has(target.property))return keyFor(target.node,target.property);
  const {node,owner,property,effect,pass,uniform}=target;
  if(property==='shakeStrength'&&owner==='effect'&&Number.isInteger(effect)&&effect>=0&&effect<24)
   return `${node}:${property}:${effect}`;
  if(property==='shaderUniform'&&owner==='effect'&&
     [effect,pass,uniform].every(Number.isInteger)&&effect>=0&&effect<16&&pass>=0&&pass<8&&uniform>=0&&uniform<48)
   return `${node}:${property}:${effect}:${pass}:${uniform}`;
 }
 const cubic=(a,b,c,d,t)=>{const s=1-t;return s*s*s*a+3*s*s*t*b+3*s*t*t*c+t*t*t*d;};
 function interpolate(a,b,frame,closing){
  if(b.step)return a.value;
  const span=b.frame-a.frame;if(span<=0)return b.value;
  const front=a.front,back=closing?{enabled:b.front.enabled,x:-b.front.x,y:-b.front.y}:b.back;
  if(!front.enabled&&!back.enabled)return a.value+(b.value-a.value)*(frame-a.frame)/span;
  const x1=front.enabled?front.x/2:0,x2=1+(back.enabled?back.x/2:0),x=(frame-a.frame)/span;
  let lo=0,hi=1;for(let i=0;i<32;i++){const t=(lo+hi)/2;if(cubic(0,x1,x2,1,t)<x)lo=t;else hi=t;}
  return cubic(a.value,a.value+(front.enabled?front.y:0),b.value+(back.enabled?back.y:0),b.value,(lo+hi)/2);
 }
 function sample(keys,frame,clock){
  if(!keys.length)return undefined;
  if(frame<=keys[0].frame)return keys[0].value;
  let lo=0,hi=keys.length;while(lo<hi){const mid=(lo+hi)>>>1;if(keys[mid].frame<=frame)lo=mid+1;else hi=mid;}
  const previous=keys[lo-1];
  if(lo<keys.length)return interpolate(previous,keys[lo],frame,false);
  if(clock.mode==='loop'&&clock.wrap&&previous.frame<clock.length&&frame<clock.length){
   const first=keys[0],end={...first,frame:clock.length};return interpolate(previous,end,frame,true);
  }return previous.value;
 }
 // A repeating clock visits the same marker phases each cycle. A mirror clock
 // visits interior frames on both legs and visits each turning point only once.
 function prepareEvents(clock){
  if(!clock.events.length)return;
  const {mode,length}=clock;
  clock.eventPeriod=mode==='loop'?length:mode==='mirror'?2*length:0;
  const visits=[];
  for(const event of clock.events){
   visits.push({phase:mode==='loop'&&event.frame===length?0:event.frame,event});
   if(mode==='mirror'&&event.frame>0&&event.frame<length)visits.push({phase:2*length-event.frame,event});
  }
  // The loop's two boundary frames share a phase. Visit the departing end
  // before the arriving end, while keeping authored order within each frame.
  const order=(direction)=>(a,b)=>direction*(a.phase-b.phase||b.event.frame-a.event.frame);
  clock.forwardEvents=visits.slice().sort(order(1));
  clock.reverseEvents=visits.sort(order(-1));
 }
 function collectEvents(clock,phase,distance,queue){
  const direction=distance>0?1:-1,period=clock.eventPeriod;
  if(clock.fresh){
   clock.fresh=false;
   if(phase===0&&(direction>0||clock.mode==='mirror')){
    for(const event of clock.events){
     if(event.frame!==0)continue;
     if(queue.length===timelineEventTickLimit)return true;
     queue.push({...event});
    }
   }
  }
  const visits=direction>0?clock.forwardEvents:clock.reverseEvents;
  const end=phase+distance;
  let index=visits.findIndex(visit=>direction*(visit.phase-phase)>0),offset=0;
  while(true){
   if(index<0||index===visits.length){
    if(!period)break;
    index=0;offset+=direction*period;
   }
   const visit=visits[index++];
   if(direction*(visit.phase+offset-end)>0)break;
   if(queue.length===timelineEventTickLimit)return true;
   queue.push({...visit.event});
  }
  return false;
 }
 function wrapPosition(phase,period){
  const remainder=phase%period;
  return remainder<0?(remainder+period)%period:remainder||0;
 }
 globalThis.__ls_create_timelines=function(source,layers,warn,registerShaderUniform,allowTimelineEvents=false,registerShakeStrength){
  if(!Array.isArray(source)||source.length>512)throw Error('Timeline count limit');
  const records=[],targets=new Map(),clocks=[],names=new Map();let totalKeys=0,totalEvents=0;
  function handle(raw,front){
   if(!raw||typeof raw!=='object')throw Error('Invalid timeline handle');
   const x=finite(raw.x,'handle x'),y=finite(raw.y,'handle y');
   if(x<(front?0:-2)||x>(front?2:0)||typeof raw.enabled!=='boolean')throw Error('Invalid timeline handle range');
   return {x,y,enabled:raw.enabled};
  }
  for(const raw of source){
   const target=targetKey(raw);
   if(target===undefined||!layers[raw.node])throw Error('Invalid timeline target');
   if(targets.has(target))throw Error('Duplicate timeline target');
   const {node,property,channels}=raw,shader=property==='shaderUniform',vector=vectorProperties.has(property);
   let values,write;
   if(shader){
    if(!registerShaderUniform)throw new TypeError('Shader uniform timelines require source schema permission');
    ({values,write}=registerShaderUniform(raw));
   }else if(property==='shakeStrength'){
    if(!registerShakeStrength)throw new TypeError('Shake strength timelines require source schema permission');
    ({values,write}=registerShakeStrength(raw));
   }else{
    const layer=layers[node],base=layer[property];
    values=vector?[base.x,base.y,base.z]:[base];
    write=result=>{layer[property]=vector?new Vec3(...result):result[0];};
   }
   if(!Array.isArray(channels)||channels.length!==values.length)throw Error('Invalid timeline channels');
   const normalized=channels.map(channel=>{
    if(!Array.isArray(channel)||channel.length>4096)throw Error('Timeline channel limit');
    totalKeys+=channel.length;if(totalKeys>8192)throw Error('Timeline key count limit');let previous=-Infinity;
    return channel.map(key=>{
     const frame=finite(key.frame,'key frame'),value=finite(key.value,'key value');
     if(frame<=previous||typeof key.step!=='boolean')throw Error('Unordered timeline keys');previous=frame;
     return {frame,value,step:key.step,front:handle(key.front,true),back:handle(key.back,false)};
    });
   });
   const options=raw.options;if(!options||!['loop','mirror','single'].includes(options.mode))throw Error('Invalid timeline mode');
   const fps=finite(options.fps,'fps'),length=finite(options.length,'length');
   if(fps<=0||fps>1000||length<=0||typeof options.wraploop!=='boolean'||typeof options.startpaused!=='boolean'||typeof options.name!=='string'||options.name.length>128||typeof raw.relative!=='boolean')throw Error('Invalid timeline options');
   let events=[];
   if(Object.prototype.hasOwnProperty.call(options,'events')){
    if(!allowTimelineEvents)throw new TypeError('Timeline events require source schema permission');
    if(!Array.isArray(options.events)||options.events.length>128)throw Error('Timeline event count limit');
    totalEvents+=options.events.length;if(totalEvents>1024)throw Error('Total timeline event count limit');
    events=Array.from(options.events,event=>{
     if(!event||typeof event!=='object'||typeof event.name!=='string'||!event.name.length||event.name.length>128||!event.name.isWellFormed())
      throw Error('Invalid timeline event name');
     return {node,name:event.name,frame:finite(event.frame,'event frame')};
    });
   }
   values.forEach(v=>finite(v,'base'));
   const record={node,relative:raw.relative,channels:normalized,base:values,write,events,
    options:{fps,length,mode:options.mode,wrap:options.wraploop,paused:options.startpaused,name:options.name},parent:raw.parent,clock:null};
   targets.set(target,record);records.push(record);
  }
  function resolve(record){
   if(record.clock)return record.clock;
   const chain=[],seen=new Set();let at=record;
   while(!at.clock){
    if(seen.has(at)||chain.length>=512)throw Error('Cyclic timeline attachment');seen.add(at);chain.push(at);
    if(at.parent===null){
     const o=at.options,clock={fps:o.fps,length:o.length,mode:o.mode,wrap:o.wrap,name:o.name,playing:!o.paused,completed:false,position:0,direction:1,rate:1,members:[],events:[],fresh:true};
     clocks.push(clock);at.clock=clock;break;
    }
    const parent=targetKey(at.parent);if(parent===undefined)throw Error('Invalid timeline parent');
    at=targets.get(parent);if(!at)throw Error('Missing timeline parent');
   }
   const clock=at.clock;for(const item of chain){item.clock=clock;clock.members.push(item);}return clock;
  }
  for(const record of records){
   const clock=resolve(record);
   for(const event of record.events){
    if(event.frame<0||event.frame>clock.length)throw RangeError('Invalid timeline event frame range');
    clock.events.push(event);
   }
  }
  function applyClock(clock){
   for(const record of clock.members){
    const result=record.base.slice();for(let i=0;i<result.length;i++){
     const value=sample(record.channels[i],clock.position,clock);
     if(value!==undefined)result[i]=value+(record.relative?record.base[i]:0);
     finite(result[i],'sample');
    }
    record.write(result);
   }
  }
  for(const clock of clocks){
   prepareEvents(clock);
   const controller={
    play(){if(clock.completed){clock.position=0;clock.direction=1;clock.completed=false;clock.fresh=true;}clock.playing=true;applyClock(clock);},
    pause(){clock.playing=false;},
    stop(){clock.playing=false;clock.completed=false;clock.position=0;clock.direction=1;clock.fresh=true;applyClock(clock);},
    isPlaying:()=>clock.playing,getFrame:()=>clock.position,
    setFrame(frame){
     clock.position=Math.max(0,Math.min(clock.length,finite(frame,'seek')));
     clock.completed=false;clock.fresh=clock.position===0;applyClock(clock);
    }
   };
   Object.defineProperties(controller,{fps:{get:()=>clock.fps},frameCount:{get:()=>clock.length},duration:{get:()=>clock.length/clock.fps},name:{get:()=>clock.name},rate:{get:()=>clock.rate,set(value){finite(value,'rate');if(Math.abs(value)>100)throw RangeError('Timeline rate limit');clock.rate=value;}}});
   clock.controller=controller;if(clock.name){if(!names.has(clock.name))names.set(clock.name,[]);names.get(clock.name).push(clock);}
  }
  return {
   apply(){for(const clock of clocks)applyClock(clock);},
   advance(seconds){
    finite(seconds,'delta');if(seconds<0)throw RangeError('Negative timeline delta');
    const events=[];let overflow=false;
    for(const clock of clocks){if(!clock.playing||clock.rate===0)continue;
     const distance=seconds*clock.fps*clock.rate;
     let phase=clock.position;
     if(clock.mode==='mirror'&&clock.direction<0&&phase>0)phase=2*clock.length-phase;
     if(clock.mode==='loop'&&phase===clock.length)phase=0;
     if(distance&&clock.events.length){
      if(!overflow)overflow=collectEvents(clock,phase,distance,events);
      clock.fresh=false;
     }
     if(clock.mode==='loop')clock.position=wrapPosition(phase+distance,clock.length);
     else if(clock.mode==='mirror'){
      const period=clock.length*2,next=wrapPosition(phase+distance,period);
      clock.direction=next<clock.length?1:-1;clock.position=next<=clock.length?next:period-next;
     }else{
      clock.position=Math.max(0,Math.min(clock.length,clock.position+distance));
      if((distance>0&&clock.position===clock.length)||(distance<0&&clock.position===0)){clock.playing=false;clock.completed=true;}
     }
    }
    if(overflow)warn('Timeline event delivery limit reached');
    return events;
   },
   get(name,node,target){
    if(name===undefined||name===''){
     const key=typeof target==='string'?keyFor(node,target):targetKey(target);
     return targets.get(key)?.clock.controller;
    }
    const found=(names.get(String(name))||[]).filter(clock=>node===undefined||clock.members.some(record=>record.node===node));
    if(found.length>1)throw Error('Ambiguous timeline name: '+String(name));return found.length?found[0].controller:undefined;
   }
  };
 };
})();
)LSTIME";
