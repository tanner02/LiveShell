// GPL-3.0. Offline WE shader dialect bridge; no project script execution.
// Alias semantics informed by Almamu/linux-wallpaperengine ShaderUnit.cpp,
// revision a0ddce586e9ff12e9d31ca6b103f6036cc1b68fe. This is not WE runtime proof.
'use strict';
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const {spawnSync}=require('node:child_process');
const {collectShaderGraph}=require('./we_shader_graph.cjs');
const {comboName}=require('./we_shader_conditions.cjs');
const {lowerNumericCompatibility,matchFragmentInputWidth}=require('./we_shader_narrow.cjs');
const {dropUnusedTextureResolutionWrites}=require('./we_shader_unused_varying.cjs');
const {lowerMutableFragmentInput}=require('./we_shader_mutable_input.cjs');
const OUTPUT_LIMIT=4*1024*1024;
function check(ok,message){if(!ok)throw Error(message);}
const hash=text=>crypto.createHash('sha256').update(text).digest('hex');
function identifiers(source,replace){
 return source.replace(/\/\*[\s\S]*?\*\/|\/\/[^\r\n]*|"(?:\\.|[^"\\])*"|[A-Za-z_][A-Za-z_0-9]*/g,token=>Object.hasOwn(replace,token)?replace[token]:token);
}
function bridge(stage,combos){
 check(stage==='vert'||stage==='frag','Invalid shader stage');
 const lines=['#version 330 core','#extension GL_GOOGLE_include_directive : require','precision highp float;'];
 for(const name of Object.keys(combos).sort()){
  check(comboName.test(name)&&!name.startsWith('GL_')&&!['GLSL','CAST2','CAST3','CAST4','CAST3X3'].includes(name),'Invalid shader combo name');
  const value=typeof combos[name]==='boolean'?Number(combos[name]):combos[name];check(Number.isSafeInteger(value)&&Math.abs(value)<=1000000,'Invalid shader combo value: '+name);
  lines.push(`#define ${name} ${value}`);
 }
 // Explicit overloads support scalar-first vectors without reversing valid
 // vector-first calls or evaluating arguments multiple times.
 for(const [scalar,vector] of [['float','vec'],['int','ivec'],['uint','uvec']])for(const op of ['min','max']){
  const name='lsCompat'+op;lines.push(`${scalar} ${name}(${scalar} a,${scalar} b){return ${op}(a,b);}`);
  for(let n=2;n<=4;n++){
   const type=vector+n;lines.push(`${type} ${name}(${type} a,${type} b){return ${op}(a,b);}`,
    `${type} ${name}(${type} a,${scalar} b){return ${op}(a,b);}`,
    `${type} ${name}(${scalar} a,${type} b){return ${op}(${type}(a),b);}`);
  }
 }
 lines.push('float lsCompatFmod(float a,float b){return a-b*trunc(a/b);}');
 for(let n=2;n<=4;n++)for(const [a,b] of [[`vec${n}`,`vec${n}`],[`vec${n}`,'float'],['float',`vec${n}`]])
  lines.push(`vec${n} lsCompatFmod(${a} a,${b} b){return a-b*trunc(a/b);}`);
 lines.push('#define mul(a,b) ((b)*(a))','#define lerp mix','#define frac fract',
  '#define CAST2(x) vec2(x)','#define CAST3(x) vec3(x)','#define CAST4(x) vec4(x)',
  '#define CAST3X3(x) mat3(x)','#define float2 vec2','#define float3 vec3','#define float4 vec4',
  '#define int2 ivec2','#define int3 ivec3','#define int4 ivec4',
  '#define saturate(x) clamp((x),0.0,1.0)','#define texSample2D texture','#define texSample2DLod textureLod',
  '#define atan2 atan','#define fmod lsCompatFmod',
  '#define ddx dFdx','#define ddy(x) (-dFdy(x))','#define min lsCompatmin','#define max lsCompatmax','#define GLSL 1');
 if(stage==='vert')lines.push('#define attribute in','#define varying out');
 else lines.push('#define varying in','out vec4 ls_FragColor;');
 return lines.join('\n')+'\n#line 1 '+(stage==='vert'?1:2)+'\n';
}
function uniformMetadata(source){
 try{return JSON.parse(source);}catch(original){
  // Some authored uniforms use zero-padded decimal bounds for the editor.
  // Repair only top-level range pairs and keep binding fields strict JSON.
  const range=/\s*:\s*\[\s*(-?\d+)\s*,\s*(-?\d+)\s*\]/y;
  const normalize=value=>value.replace(/^(-?)0+(?=\d)/,'$1');
  let depth=0,offset=0,normalized='';
  for(const match of source.matchAll(/"(?:[^"\\]|\\[\s\S])*"|[\[\]{}]/g)){
   const token=match[0];
   if(token==='{'||token==='[')depth++;
   else if(token==='}'||token===']')depth--;
   else if(depth===1&&token==='"range"'){
    range.lastIndex=match.index+token.length;
    const pair=range.exec(source);
    if(!pair)continue;
    normalized+=source.slice(offset,match.index)+'"range":['+normalize(pair[1])+','+normalize(pair[2])+']';
    offset=range.lastIndex;
   }
  }
  if(!offset)throw original;
  return JSON.parse(normalized+source.slice(offset));
 }
}
function shaderMetadata(files,recordUniform){
 const combos={},uniforms=[];
 for(const file of files){
  const text=file.source.replace(/\/\*[\s\S]*?\*\/|\/\/[^\r\n]*|"(?:\\.|[^"\\])*"/g,token=>token.startsWith('/*')?token.replace(/[^\r\n]/g,' '):token);
  for(const [lineIndex,line] of text.split(/\r?\n/).entries()){
   const combo=line.match(/^\s*\/\/\s*\[COMBO\]\s*(\{.*\})\s*$/);
   if(combo){let config;try{config=JSON.parse(combo[1]);}catch{throw Error('Invalid shader combo metadata: '+file.logicalName);}
    const value=typeof config.default==='boolean'?Number(config.default):config.default;
    if(typeof config.combo==='string'&&Number.isSafeInteger(value)){
     check(!Object.hasOwn(combos,config.combo)||combos[config.combo]===value,'Conflicting shader combo defaults: '+config.combo);
     combos[config.combo]=value;
    }
   }
   const uniform=line.match(/^\s*uniform\s+(\w+)\s+(\w+)(?:\s*\[([^\]]+)\])?\s*;\s*(?:\/\/\s*(\{.*\}))?\s*$/);
   if(uniform){let metadata={};if(uniform[4])try{metadata=uniformMetadata(uniform[4]);}catch{throw Error('Invalid shader uniform metadata: '+file.logicalName);}
    const entry={type:uniform[1],name:uniform[2],...(uniform[3]?{array:uniform[3]}:{}),metadata,source:file.logicalName};
    uniforms.push(entry);
    recordUniform?.(file,lineIndex,line.indexOf(';'),entry);
   }
  }
 }
 return {combos,uniforms};
}
function trackUniformAnnotations(files){
 // glslang strips comments, so put a temporary identifier immediately after
 // each declaration we need to distinguish. Keeping it on the declaration's
 // line lets the preprocessor select branches without shifting diagnostics.
 const declarations=new Map();
 const metadata=shaderMetadata(files,(file,line,column,entry)=>{
  if(!declarations.has(entry.name))declarations.set(entry.name,[]);
  declarations.get(entry.name).push({file,line,column,entry});
 });
 const marked=new Map(),active=new Map();
 const ambiguous=[...declarations.values()].filter(group=>
  new Set(group.map(({entry})=>JSON.stringify(entry.metadata))).size>1).flat();
 if(!ambiguous.length)return {metadata,mark:(_,source)=>source,strip:source=>source,activeUniforms:()=>metadata.uniforms};
 let prefix='lsAnnotation'+hash(files.map(file=>file.source).join('\0')).slice(0,16)+'_';
 while(files.some(file=>file.source.includes(prefix)))prefix+='x';
 const byFile=new Map();
 for(const declaration of ambiguous){
  const {file,line}=declaration;
  if(!byFile.has(file))byFile.set(file,new Map());
  byFile.get(file).set(line,{...declaration,id:marked.size});
  marked.set(declaration.entry,marked.size);
 }
 const markers=new RegExp('[\\t ]*\\b'+prefix+'(\\d+)\\b','g');
 return {
  metadata,
  mark(file,source){
   const lines=byFile.get(file);
   if(!lines)return source;
   return source.split('\n').map((line,index)=>{
    const declaration=lines.get(index);
    if(!declaration)return line;
    const end=declaration.column+1;
    return line.slice(0,end)+' '+prefix+declaration.id+line.slice(end);
   }).join('\n');
  },
  strip(source,stage){
   return source.replace(markers,(_,id)=>{
    const key=Number(id);
    active.set(key,(active.get(key)||0)|stage);
    return '';
   });
  },
  activeUniforms(){
   return metadata.uniforms.filter(entry=>!marked.has(entry)||active.has(marked.get(entry)));
  },
  activeStages(){
   return new Map([...marked].filter(([,id])=>active.has(id)).map(([entry,id])=>[entry,active.get(id)]));
  }
 };
}
// WE includes can use externally bound variables declared later by the entry.
// Move independent builtin bindings only. Preserve function and initializer
// order, including overload visibility and custom-type/array dependencies.
function hoistGlobals(source){
 const version=source.match(/^\s*#\s*version[^\r\n]*/m);check(version,'Missing shader version');
 source=source.replace(/^[\t ]*#\s*version[^\r\n]*/gm,text=>text.replace(/[^\r\n]/g,' '));
 const visible=source.replace(/\/\*[\s\S]*?\*\/|\/\/[^\r\n]*|"(?:\\.|[^"\\])*"/g,token=>token.startsWith('/')?token.replace(/[^\r\n]/g,' '):token);
 const locations=[];let offset=0,line=1,file=0;
 for(const text of visible.split('\n')){
  locations.push({offset,line,file});
  const directive=text.match(/^[\t ]*#\s*line\s+(\d+)(?:\s+(\d+))?\s*$/);
  if(directive){line=Number(directive[1]);if(directive[2]!==undefined)file=Number(directive[2]);}
  else line++;
  offset+=text.length+1;
 }
 function at(position){let low=0,high=locations.length-1;while(low<high){const mid=Math.ceil((low+high)/2);if(locations[mid].offset<=position)low=mid;else high=mid-1;}return locations[low];}
 const mapped=(text,position)=>{const location=at(position);return `\n#line ${location.line} ${location.file}\n`+text;};
 const tokens=[],re=/\/\*[\s\S]*?\*\/|\/\/[^\r\n]*|^\s*#[^\r\n]*|"(?:\\.|[^"\\])*"|[A-Za-z_][A-Za-z_0-9]*|[^\s]/gm;
 let match;while((match=re.exec(source))){const token=match[0];if(token.startsWith('/*')||token.startsWith('//')||/^\s*#/.test(token))continue;tokens.push({text:token,start:match.index,end:re.lastIndex});}
 function declaresLog10(first,last){
  if(tokens[last]?.text!==')')return false;
  let depth=1;
  for(let i=last-1;i>first;i--){
   const token=tokens[i].text;
   if(token===')')depth++;
   if(token==='('&&--depth===0)
    return tokens[i-1].text==='log10'&&i-2>=first&&/^(?:[A-Za-z_]\w*|\])$/.test(tokens[i-2].text);
  }
  return false;
 }
 function binding(first,last){
  let parentheses=0,braces=0,index=-1;
  for(let j=first;j<=last;j++){
   const text=tokens[j].text;
   if(text==='(')parentheses++;else if(text===')')parentheses--;
   else if(text==='{')braces++;else if(text==='}')braces--;
   else if(!parentheses&&!braces&&['uniform','in','out','attribute','varying'].includes(text)){index=j;break;}
  }
  if(index<0)return false;
  let type=index+1;while(['lowp','mediump','highp','readonly','writeonly','coherent','volatile','restrict'].includes(tokens[type]?.text))type++;
  if(!/^(?:float|double|int|uint|bool|[biud]?vec[234]|d?mat[234](?:x[234])?|[iu]?sampler\w+|[iu]?image\w+|atomic_uint)$/.test(tokens[type]?.text||''))return false;
  let bracket=0;
  for(let j=type+1;j<=last;j++){
   const text=tokens[j].text;if(text==='=')return false;
   if(text==='[')bracket++;else if(text===']')bracket--;
   else if(bracket&&/^[A-Za-z_]/.test(text))return false;
  }
  return true;
 }
 const moved=[],ordered=[];let depth=0,functionBody=false,start=0,firstToken=0,authoredLog10=false;
 for(let i=0;i<tokens.length;i++){
  const token=tokens[i];
  if(token.text==='{'){
   if(depth===0){
    functionBody=tokens[i-1]?.text===')';
    if(functionBody&&!authoredLog10)authoredLog10=declaresLog10(firstToken,i-1);
   }
   depth++;
  }
  else if(token.text==='}'){
   check(depth>0,'Unbalanced shader braces');depth--;
   if(depth===0&&functionBody){
    ordered.push(mapped(source.slice(start,token.end),start));
    start=token.end;firstToken=i+1;functionBody=false;
   }
  }else if(token.text===';'&&depth===0){
   if(!authoredLog10)authoredLog10=declaresLog10(firstToken,i-1);
   (binding(firstToken,i)?moved:ordered).push(mapped(source.slice(start,token.end),start));
   start=token.end;firstToken=i+1;
  }
 }
 check(depth===0,'Unbalanced shader braces');
 // Resolve authored declarations after preprocessing chooses active includes
 // and branches. A fallback macro also works in GLSL constant expressions.
 const fallback=!authoredLog10&&tokens.some(token=>token.text==='log10')
  ? '#define log10(x) (log2(x)*0.301029995663981)\n' : '';
 return version[0].trim()+'\n'+fallback+moved.join('\n')+'\n'+ordered.join('\n')+'\n'+mapped(source.slice(start),start);
}
function normalizeLines(source,graph){
 const entries=[{id:0,name:'bridge',logicalName:'LiveShell shader bridge',generated:true},...graph.files.map((file,index)=>({id:index+1,name:file.name,logicalName:file.logicalName}))];
 const ids=new Map(entries.map(file=>[file.name,file.id]));
 source=source.replace(/^[\t ]*#[\t ]*extension[\t ]+GL_GOOGLE_include_directive[\t ]*:[\t ]*require[\t ]*\r?$/gm,'');
 source=source.replace(/^[\t ]*#[\t ]*line[\t ]+(\d+)[\t ]+"([^"\r\n]+)"[\t ]*\r?$/gm,(_,line,file)=>{
  const name=file.replace(/\\/g,'/').split('/').pop();check(ids.has(name),'Unexpected compiler source path');return `#line ${line} ${ids.get(name)}`;
 });
 return {source:hoistGlobals(source),sourceMap:entries};
}
function toWsl(file){const value=path.resolve(file);check(/^[a-z]:/i.test(value),'Offline shader preprocessing requires a Windows drive path');return '/mnt/'+value[0].toLowerCase()+value.slice(2).replace(/\\/g,'/');}
function broadcastPower(source){
 const firstLine=source.indexOf('\n')+1;
 const overloads=[2,3,4].flatMap(size=>{
  const type='vec'+size;
  return [`${type} lsCompatPow(${type} x,${type} y){return pow(x,y);}`,
   `${type} lsCompatPow(${type} x,float y){return pow(x,${type}(y));}`,
   `${type} lsCompatPow(float x,${type} y){return pow(${type}(x),y);}`];
 });
 return source.slice(0,firstLine)+'#line 1 0\nfloat lsCompatPow(float x,float y){return pow(x,y);}\n'+
  overloads.join('\n')+'\n#define pow lsCompatPow\n'+source.slice(firstLine);
}

function linkedUniformNames(output){
 const section=output.split('Uniform reflection:\n')[1]?.split('\n\n',1)[0]??'';
 return new Set([...section.matchAll(/^(\S+): offset /gm)].map(match=>match[1]));
}

function prepareShaderPair(options){
 const graph=collectShaderGraph(options),annotations=trackUniformAnnotations(graph.files);
 const {metadata}=annotations;
 const inferred=options.inferCombos?.(metadata);
 const combos=Object.fromEntries(Object.entries({...metadata.combos,...inferred,...options.combos}).map(([name,value])=>[name,typeof value==='boolean'?Number(value):value]));check(Object.keys(combos).length<=128,'Too many shader combos');
 const root=path.resolve(options.scratchRoot||path.join(__dirname,'../work'));fs.mkdirSync(root,{recursive:true});
 const realRoot=fs.realpathSync(root),scratch=fs.mkdtempSync(path.join(realRoot,'we-shaders-'));let result;
 try{
  for(const file of graph.files){
   let source=identifiers(annotations.mark(file,file.source).replace(/^\uFEFF/,''),{gl_FragColor:'ls_FragColor'});
   if(file.name==='entry.vert')source=bridge('vert',combos)+source;
   if(file.name==='entry.frag')source=bridge('frag',combos)+source;
   fs.writeFileSync(path.join(scratch,file.name),source,{flag:'wx'});
  }
  result={combos,uniforms:metadata.uniforms,sources:graph.sources,missingIncludes:graph.missing};
  for(const stage of ['vert','frag']){
   const args=['-d','Ubuntu-26.04','--exec','timeout','25s','prlimit','--as=536870912','--cpu=20','--','glslangValidator','-E','-S',stage,'-I'+toWsl(scratch),toWsl(path.join(scratch,'entry.'+stage))];
   const command=spawnSync('wsl.exe',args,{encoding:'utf8',timeout:30000,maxBuffer:OUTPUT_LIMIT+65536,windowsHide:true});
   check(command.status===0,'Shader preprocessing failed ('+stage+'): '+String(command.stderr||command.error?.message||command.stdout||'unknown').slice(0,2000));
   check(Buffer.byteLength(command.stdout)<=OUTPUT_LIMIT,'Preprocessed shader exceeds 4MiB');
   const normalized=normalizeLines(annotations.strip(command.stdout,stage==='vert'?1:2),graph);
   check(Buffer.byteLength(normalized.source)<=OUTPUT_LIMIT,'Normalized shader exceeds 4MiB');
   result[stage==='vert'?'vertex':'fragment']=normalized.source;result.sourceMap=normalized.sourceMap;
  }
  result.activeUniforms=annotations.activeUniforms();
  if(options.reflect){
   const stages=['normalized.vert','normalized.frag'];
   const keys=['vertex','fragment'];
   const writeStage=(index,flag)=>{
    const source=result[keys[index]];
    check(Buffer.byteLength(source)<=options.maxStageBytes,'Normalized shader exceeds stage byte budget');
    fs.writeFileSync(path.join(scratch,stages[index]),source,{flag});
   };
   for(const index of keys.keys())writeStage(index,'wx');
   const paths=stages.map(stage=>toWsl(path.join(scratch,stage)));
   const args=['-d','Ubuntu-26.04','--exec','timeout','25s','prlimit','--as=536870912','--cpu=20','--','glslangValidator','-l','-q'];
   const link=(inputs=paths)=>spawnSync('wsl.exe',[...args,...inputs],
    {encoding:'utf8',timeout:30000,maxBuffer:OUTPUT_LIMIT,windowsHide:true});
   const diagnostics=command=>(command.stdout||'').replace(/\r/g,'');
   let command=link();
   const broadcast=new Set(), lowered=new Set();
   for(let retry=0;retry<8&&command.status!==0&&!command.error;++retry){
    // Successful GLSL shaders and their bundled bytes take the original path.
    const changed=new Set();let index=-1;
    const output=diagnostics(command);
    for(const line of output.split('\n')){
     const stage=paths.indexOf(line);
     if(stage>=0){index=stage;continue;}
     if(index<0)continue;
     const issue=line.match(/^ERROR: (\d+):(\d+): (.+)$/);
     if(!issue)continue;
     const key=keys[index];
     if(/^'pow'\s*:\s*no matching overloaded function found\s*$/.test(issue[3])&&!broadcast.has(index)){
      result[key]=broadcastPower(result[key]);
      broadcast.add(index);changed.add(index);
     }else if(Number(issue[1])>0){
      const location=`${index}:${issue[1]}:${issue[2]}:${issue[3]}`;
      if(lowered.has(location))continue;
      const fileId=Number(issue[1]),lineNumber=Number(issue[2]);
      const original=result[key];
      let source=lowerNumericCompatibility(original,fileId,lineNumber,issue[3]);
      if(index===1&&source===original)
       source=lowerMutableFragmentInput(original,fileId,lineNumber,issue[3]);
      if(source===result[key])continue;
      result[key]=source;lowered.add(location);changed.add(index);
     }
    }
    const fragment=matchFragmentInputWidth(result.fragment,output);
    if(fragment!==result.fragment){
     result.fragment=fragment;changed.add(1);
    }
    if(!changed.size)break;
    for(const index of changed)writeStage(index,'w');
    command=link();
   }
   let output=diagnostics(command);
   check(command.status===0,'Shader linking failed: '+String(command.stderr||command.error?.message||
    output.split('\n').filter(line=>!paths.includes(line)).join('\n')||'unknown').slice(0,2000));
   if(options.missingTextureSlots?.length){
    const linked=linkedUniformNames(output);
    const eligible=new Set(options.missingTextureSlots.filter(slot=>{
     const name='g_Texture'+slot;
     return !linked.has(name)&&linked.has(name+'Resolution')&&
      !metadata.uniforms.some(uniform=>uniform.name===name&&Object.hasOwn(uniform.metadata,'default'));
    }));
    const original=result.vertex;
    const pruned=dropUnusedTextureResolutionWrites(original,result.fragment,eligible);
    if(pruned!==original){
     result.vertex=pruned;
     writeStage(0,'w');
     const relink=link();
     const next=diagnostics(relink);
     const active=linkedUniformNames(next);
     if(relink.status===0&&[...eligible].some(slot=>!active.has('g_Texture'+slot+'Resolution')))
      output=next;
     else {result.vertex=original;writeStage(0,'w');}
    }
   }
   result.reflection=output.split('\n').filter(line=>!paths.includes(line)).join('\n');
   const declaredStages=annotations.activeStages?.();
   if(declaredStages?.size){
    const declaredByName=new Map();
    for(const [entry,stage] of declaredStages)
     declaredByName.set(entry.name,(declaredByName.get(entry.name)||0)|stage);
    const linked=linkedUniformNames(output);
    const crossStage=[...declaredByName].filter(([name,stages])=>stages===3&&linked.has(name));
    if(crossStage.length){
     // Linked reflection merges uniform declarations across shader stages.
     // Reflect each final stage in isolation only when it can disambiguate
     // a conflicting annotation on a uniform that survived the full link.
     const perStage=paths.map(file=>link([file]));
     if(perStage.every(run=>run.status===0&&diagnostics(run).includes('Uniform reflection:'))){
      const [vertex,fragment]=perStage.map(run=>linkedUniformNames(diagnostics(run)));
      result.uniformUseStages=new Map(crossStage.map(([name])=>[name,Number(vertex.has(name))+2*Number(fragment.has(name))]));
      result.uniformDeclarationStages=declaredStages;
     }
    }
   }
  }
  result.vertexSha256=hash(result.vertex);result.fragmentSha256=hash(result.fragment);
  result.limitations=['Shader source preparation only; compilation/linking, resource bindings and native pixel compatibility require separate validation.',
   'Independent builtin bindings are hoisted with line controls; initialized, custom-typed and dependent-array bindings retain source order. Source file IDs are remapped to stable bundled IDs.',
   'Combo bootstrap uses editor annotations from all branches. Conflicting uniform annotations are resolved against preprocessed declarations.'];
  return result;
 }finally{
  const resolved=path.resolve(scratch);check(path.dirname(resolved)===realRoot&&!fs.lstatSync(resolved).isSymbolicLink()&&fs.realpathSync(resolved)===resolved,'Unsafe shader scratch cleanup');
  fs.rmSync(resolved,{recursive:true,force:false});
 }
}
module.exports={prepareShaderPair,bridge,identifiers,shaderMetadata,hoistGlobals,normalizeLines};
