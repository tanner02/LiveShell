'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
const boot=fs.readFileSync(path.join(__dirname,'../src/liveshell_web_gl_boot.hpp'),'utf8')
 .split('R"LSWEBGL(')[1].split(')LSWEBGL"')[0];
const calls=[];
const extensions=['EXT_color_buffer_float'];
const activeUniform={name:'weights[0]',size:2,type:0x8b52};
let usable=true;
const host=vm.createContext({__ls_gl(handle,operation,...args){
 calls.push([handle,operation,...args]);
 switch(operation){
 case 'create':return usable;
 case 'createShader':return 11;
 case 'createProgram':return 12;
 case 'createBuffer':return 13;
 case 'createVertexArray':return 14;
 case 'createTexture':return 15;
 case 'createFramebuffer':return 16;
 case 'createSampler':return 17;
 case 'isSampler':return args[0]===17;
 case 'deleteSampler':return true;
 case 'checkFramebufferStatus':return 0x8cd5;
 case 'getExtension':return extensions.includes(args[0]);
 case 'getSupportedExtensions':return handle===6?extensions:undefined;
 case 'getActiveUniform':return args[1]===0?activeUniform:null;
 case 'isContextLost':return handle===7;
 case 'getUniformLocation':return args[1]==='missing'?null:0;
 case 'getAttribLocation':return args[1]==='missing'?-1:0;
 case 'getShaderParameter':return args[1]===0x8b4f?0x8b31:1;
 case 'getProgramParameter':return args[1]===0x8b82?0:2;
 case 'getShaderInfoLog':return 'shader info';
 case 'getShaderSource':return 'shader source';
 case 'getProgramInfoLog':return 'program info';
 case 'getParameter':return args[0]===0x8869?16:args[0]===0x8919?17:'LiveShell';
 case 'getError':return 0;
 }
}});
const run=source=>vm.runInContext(source,host);
const result=source=>JSON.parse(run('JSON.stringify('+source+')'));
run(boot);
run(`
 const canvas={__h:6,width:640,height:360};
 const gl=__ls_getWebGL2(canvas,{alpha:0,depth:1,stencil:'yes',antialias:true});
 const shader=gl.createShader(gl.VERTEX_SHADER);
 const program=gl.createProgram();
 const buffer=gl.createBuffer();
 const vao=gl.createVertexArray();
 const location=gl.getUniformLocation(program,'time');
`);
assert.equal(run('gl instanceof WebGL2RenderingContext&&gl.canvas===canvas'),true);
assert.equal(run('__ls_getWebGL2(canvas,{alpha:true})===gl'),true);
assert.deepEqual(result('gl.getContextAttributes()'),{
 alpha:false,depth:true,stencil:true,antialias:false,premultipliedAlpha:false,preserveDrawingBuffer:true
});
assert.deepEqual(JSON.parse(JSON.stringify(calls[0])),[6,'create',{
 alpha:false,depth:true,stencil:true,antialias:false,premultipliedAlpha:false,preserveDrawingBuffer:true
}]);
run('gl.getContextAttributes().alpha=true;canvas.width=1280');
assert.deepEqual(result('[gl.drawingBufferWidth,gl.drawingBufferHeight,gl.getContextAttributes().alpha]'),
 [1280,360,false]);
assert.equal(run('shader instanceof WebGLShader&&shader instanceof WebGLObject&&program instanceof WebGLProgram&&buffer instanceof WebGLBuffer&&vao instanceof WebGLVertexArrayObject&&location instanceof WebGLUniformLocation'),true);
assert.deepEqual(result('Object.keys(buffer)'),[]);
for(const type of ['WebGLShader','WebGLProgram','WebGLBuffer','WebGLVertexArrayObject','WebGLTexture','WebGLFramebuffer',
 'WebGLSampler','WebGLUniformLocation','WebGL2RenderingContext']){
 assert.throws(()=>run('new '+type+'()'),/Illegal constructor/);
}
const samplerBegin=calls.length;
assert.equal(run(`
 const sampler=gl.createSampler();
 const samplerOther=__ls_getWebGL2({__h:8});
 samplerOther.bindSampler(0,sampler);
 samplerOther.getError()===gl.INVALID_OPERATION&&
  sampler instanceof WebGLSampler&&gl.isSampler(sampler)&&
  !samplerOther.isSampler(sampler)&&gl.getParameter(gl.SAMPLER_BINDING)===sampler
`),true);
run('gl.bindSampler(0,sampler);gl.samplerParameterf(sampler,gl.TEXTURE_MIN_LOD,-.5);gl.deleteSampler(sampler)');
assert.deepEqual(calls.slice(samplerBegin).filter(([handle])=>handle===6),[
 [6,'createSampler'],[6,'isSampler',17],[6,'getParameter',0x8919],
 [6,'bindSampler',0,17],[6,'samplerParameterf',17,0x813a,-.5],[6,'deleteSampler',17]
]);
assert.equal(run('gl.TRIANGLES===4&&WebGL2RenderingContext.TRIANGLES===4&&gl.COLOR_BUFFER_BIT===0x4000'),true);
assert.equal(run("gl.getExtension('WEBGL_lose_context')"),null);
assert.deepEqual(result('gl.getSupportedExtensions()'),extensions);
assert.equal(run(`
 const ext=gl.getExtension('EXT_color_buffer_float');
 !!ext&&ext===gl.getExtension('EXT_color_buffer_float')
`),true);
assert.equal(calls.filter(([,op,name])=>op==='getExtension'&&name==='EXT_color_buffer_float').length,1);
run('gl.getSupportedExtensions().pop()');
assert.deepEqual(extensions,['EXT_color_buffer_float']);
assert.equal(run('gl.isContextLost()'),false);
assert.equal(run('gl.getActiveUniform(program,0)'),activeUniform);
assert.equal(run('gl.getActiveUniform(program,1)'),null);
assert.equal(run('gl.getShaderParameter(shader,gl.COMPILE_STATUS)'),true);
assert.equal(run('gl.getShaderParameter(shader,gl.SHADER_TYPE)'),0x8b31);
assert.equal(run('gl.getShaderInfoLog(shader)'), 'shader info');
assert.equal(run('gl.getShaderSource(shader)'), 'shader source');
assert.equal(run('gl.getProgramParameter(program,gl.LINK_STATUS)'),false);
assert.equal(run('gl.getProgramParameter(program,gl.ACTIVE_UNIFORMS)'),2);
assert.equal(run('gl.getProgramInfoLog(program)'), 'program info');
assert.equal(run("gl.getAttribLocation(program,'position')"),0);
assert.equal(run("gl.getAttribLocation(program,'missing')"),-1);
assert.equal(run("gl.getUniformLocation(program,'missing')"),null);
assert.equal(run('gl.getParameter(gl.MAX_VERTEX_ATTRIBS)'),16);
assert.equal(run('gl.getParameter(gl.VENDOR)'), 'LiveShell');
assert.throws(()=>run('gl.attachShader(shader,program)'),/Expected WebGLProgram/);
assert.throws(()=>run('gl.bindBuffer(gl.ARRAY_BUFFER,13)'),/Expected WebGLBuffer/);

const from=calls.length;
run(`
 const input=new Float32Array(12).subarray(2);
 const elements=new Uint16Array([0,1,2]).buffer;
 const matrix=new Float32Array(16);
 gl.shaderSource(shader,123); gl.compileShader(shader); gl.attachShader(program,shader);
 gl.linkProgram(program); gl.useProgram(program);
 gl.bindVertexArray(vao); gl.bindBuffer(gl.ARRAY_BUFFER,buffer);
 gl.bufferData(gl.ARRAY_BUFFER,input,gl.STATIC_DRAW);
 gl.bufferData(gl.ELEMENT_ARRAY_BUFFER,elements,gl.DYNAMIC_DRAW);
 gl.vertexAttribPointer(0,3,gl.FLOAT,0,12,4);
 gl.enableVertexAttribArray(0); gl.disableVertexAttribArray(1);
 gl.uniform1f(location,1); gl.uniform2f(location,1,2); gl.uniform3f(location,1,2,3); gl.uniform4f(location,1,2,3,4);
 gl.uniform1i(location,1); gl.uniform2i(location,1,2); gl.uniform3i(location,1,2,3); gl.uniform4i(location,1,2,3,4);
 gl.uniformMatrix4fv(location,false,matrix); gl.uniform1f(null,2);
 gl.viewport(0,0,1280,360); gl.scissor(2,3,4,5); gl.clearColor(.25,.5,.75,1);
 gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT);
 gl.drawArrays(gl.TRIANGLES,0,3); gl.drawElements(gl.TRIANGLES,3,gl.UNSIGNED_SHORT,0);
 gl.enable(gl.BLEND); gl.disable(gl.CULL_FACE); gl.blendFunc(gl.SRC_ALPHA,gl.ONE_MINUS_SRC_ALPHA); gl.depthFunc(gl.LEQUAL);
 gl.bindBuffer(gl.ARRAY_BUFFER,null); gl.bindVertexArray(null); gl.useProgram(null);
 gl.deleteShader(shader); gl.deleteProgram(program); gl.deleteBuffer(buffer); gl.deleteVertexArray(vao);
`);
assert.deepEqual(calls.slice(from),[
 [6,'shaderSource',11,'123'],[6,'compileShader',11],[6,'attachShader',12,11],
 [6,'linkProgram',12],[6,'useProgram',12],
 [6,'bindVertexArray',14],[6,'bindBuffer',0x8892,13],
 [6,'bufferData',0x8892,run('input'),0x88e4],[6,'bufferData',0x8893,run('elements'),0x88e8],
 [6,'vertexAttribPointer',0,3,0x1406,false,12,4],[6,'enableVertexAttribArray',0],[6,'disableVertexAttribArray',1],
 [6,'uniform1f',0,1],[6,'uniform2f',0,1,2],[6,'uniform3f',0,1,2,3],[6,'uniform4f',0,1,2,3,4],
 [6,'uniform1i',0,1],[6,'uniform2i',0,1,2],[6,'uniform3i',0,1,2,3],[6,'uniform4i',0,1,2,3,4],
 [6,'uniformMatrix4fv',0,false,run('matrix')],[6,'uniform1f',null,2],
 [6,'viewport',0,0,1280,360],[6,'scissor',2,3,4,5],[6,'clearColor',.25,.5,.75,1],
 [6,'clear',0x4100],[6,'drawArrays',4,0,3],[6,'drawElements',4,3,0x1403,0],
 [6,'enable',0x0be2],[6,'disable',0x0b44],[6,'blendFunc',0x0302,0x0303],[6,'depthFunc',0x0203],
 [6,'bindBuffer',0x8892,null],[6,'bindVertexArray',null],[6,'useProgram',null],
 [6,'deleteShader',11],[6,'deleteProgram',12],[6,'deleteBuffer',13],[6,'deleteVertexArray',14]
]);
assert.equal(calls[from+7][3],run('input'));
assert.equal(calls[from+8][3],run('elements'));
assert.equal(calls[from+20][4],run('matrix'));

run(`
 const texture=gl.createTexture(), framebuffer=gl.createFramebuffer();
 const bytes=new Uint8Array([0,1,2,3,4]).subarray(1);
 const halves=new Uint16Array([7,8,9,10,11,12,13]).subarray(1);
 const gains=new Float32Array([0,.25,.5,.75,1]).subarray(1);
`);
assert.equal(run('texture instanceof WebGLTexture&&framebuffer instanceof WebGLFramebuffer&&texture instanceof WebGLObject'),true);
assert.deepEqual(result('[gl.RGBA8,gl.RGBA16F,gl.RGBA32F,gl.RG,gl.RG16F,gl.RED,gl.R8,gl.UNPACK_ALIGNMENT,gl.MAX_TEXTURE_SIZE,gl.MAX_VIEWPORT_DIMS,gl.SCISSOR_TEST]'),
 [0x8058,0x881a,0x8814,0x8227,0x822f,0x1903,0x8229,0x0cf5,0x0d33,0x0d3a,0x0c11]);
const texturesBegin=calls.length;
run(`
 gl.activeTexture(gl.TEXTURE0+1);
 gl.bindTexture(gl.TEXTURE_2D,texture);
 gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAX_LEVEL,0);
 gl.pixelStorei(gl.UNPACK_ALIGNMENT,1);
 gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA8,1,1,0,gl.RGBA,gl.UNSIGNED_BYTE,bytes);
 gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA16F,2,2,0,gl.RGBA,gl.HALF_FLOAT,null);
 gl.texSubImage2D(gl.TEXTURE_2D,0,1,2,1,1,gl.RG,gl.HALF_FLOAT,halves);
 gl.texSubImage2D(gl.TEXTURE_2D,0,2,3,1,1,gl.RG,gl.HALF_FLOAT,halves,2);
 gl.bindFramebuffer(gl.FRAMEBUFFER,framebuffer);
 gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,texture,0);
 gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,null,0);
 gl.bindFramebuffer(gl.FRAMEBUFFER,null);
 gl.bindTexture(gl.TEXTURE_2D,null);
 gl.deleteTexture(texture);
 gl.deleteFramebuffer(framebuffer);
 gl.bufferSubData(gl.ARRAY_BUFFER,4,gains);
 gl.bufferSubData(gl.ARRAY_BUFFER,16,gains,1,2);
 gl.vertexAttribDivisor(1,2);
 gl.drawArraysInstanced(gl.TRIANGLES,0,3,5);
 gl.drawElementsInstanced(gl.TRIANGLES,3,gl.UNSIGNED_SHORT,0,4);
 gl.blendEquation(gl.FUNC_ADD);
 gl.blendFuncSeparate(gl.SRC_ALPHA,gl.ONE_MINUS_SRC_ALPHA,gl.ONE,gl.ZERO);
 gl.colorMask(1,0,true,false);
 gl.uniform1fv(location,gains);gl.uniform2fv(location,[.25,.5]);gl.uniform3fv(location,[.25,.5,.75]);gl.uniform4fv(location,gains);
`);
const extended=calls.slice(texturesBegin);
assert.deepEqual(extended.slice(0,7),[
 [6,'activeTexture',0x84c1],[6,'bindTexture',0x0de1,15],
 [6,'texParameteri',0x0de1,0x813d,0],[6,'pixelStorei',0x0cf5,1],
 [6,'texImage2D',0x0de1,0,0x8058,1,1,0,0x1908,0x1401,run('bytes')],
 [6,'texImage2D',0x0de1,0,0x881a,2,2,0,0x1908,0x140b,null],
 [6,'texSubImage2D',0x0de1,0,1,2,1,1,0x8227,0x140b,run('halves')]
]);
assert.equal(extended[4].at(-1),run('bytes'));
assert.equal(extended[6].at(-1),run('halves'));
assert.equal(extended[7].length,11);
assert.deepEqual(extended[7].slice(0,-1),[6,'texSubImage2D',0x0de1,0,2,3,1,1,0x8227,0x140b]);
const upload=extended[7].at(-1);
assert.equal(upload.buffer,run('halves.buffer'));
assert.equal(upload.byteOffset,run('halves.byteOffset+4'));
assert.deepEqual(Array.from(upload),[10,11,12,13]);
assert.deepEqual(extended.slice(8,16),[
 [6,'bindFramebuffer',0x8d40,16],
 [6,'framebufferTexture2D',0x8d40,0x8ce0,0x0de1,15,0],
 [6,'framebufferTexture2D',0x8d40,0x8ce0,0x0de1,null,0],
 [6,'bindFramebuffer',0x8d40,null],[6,'bindTexture',0x0de1,null],
 [6,'deleteTexture',15],[6,'deleteFramebuffer',16],[6,'bufferSubData',0x8892,4,run('gains')]
]);
assert.equal(extended[15].at(-1),run('gains'));
assert.equal(extended[16].at(-1).byteOffset,run('gains.byteOffset+4'));
assert.deepEqual(Array.from(extended[16].at(-1)),[.5,.75]);
assert.deepEqual(extended.slice(17,23),[
 [6,'vertexAttribDivisor',1,2],[6,'drawArraysInstanced',4,0,3,5],[6,'drawElementsInstanced',4,3,0x1403,0,4],
 [6,'blendEquation',0x8006],[6,'blendFuncSeparate',0x0302,0x0303,1,0],[6,'colorMask',true,false,true,false]
]);
assert.deepEqual(extended.slice(23).map(([handle,op,id,view])=>[handle,op,id,Array.from(view)]),[
 [6,'uniform1fv',0,[.25,.5,.75,1]],[6,'uniform2fv',0,[.25,.5]],
 [6,'uniform3fv',0,[.25,.5,.75]],[6,'uniform4fv',0,[.25,.5,.75,1]]
]);
assert.equal(extended[23].at(-1),run('gains'));
assert.equal(extended[24].at(-1).constructor,run('Float32Array'));
assert.equal(extended[26].at(-1),run('gains'));
assert.equal(run('gl.checkFramebufferStatus(gl.FRAMEBUFFER)'),0x8cd5);
assert.deepEqual(calls.at(-1),[6,'checkFramebufferStatus',0x8d40]);
assert.equal(run('gl.TEXTURE5'),0x84c5);
assert.equal(run('gl.TEXTURE31'),0x84df);
const mipBegin=calls.length;
assert.deepEqual(result('[gl.NEAREST_MIPMAP_NEAREST,gl.LINEAR_MIPMAP_NEAREST,gl.NEAREST_MIPMAP_LINEAR,gl.LINEAR_MIPMAP_LINEAR]'),
 [0x2700,0x2701,0x2702,0x2703]);
run('gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR_MIPMAP_LINEAR);gl.generateMipmap(gl.TEXTURE_2D)');
assert.deepEqual(calls.slice(mipBegin),[[6,'texParameteri',0x0de1,0x2801,0x2703],[6,'generateMipmap',0x0de1]]);
const storageBegin=calls.length;
run('gl.texStorage2D(gl.TEXTURE_2D,3,gl.RGBA8,4,4);gl.getTexParameter(gl.TEXTURE_2D,gl.TEXTURE_IMMUTABLE_FORMAT);gl.getTexParameter(gl.TEXTURE_2D,gl.TEXTURE_IMMUTABLE_LEVELS)');
assert.deepEqual(calls.slice(storageBegin),[[6,'texStorage2D',0x0de1,3,0x8058,4,4],
 [6,'getTexParameter',0x0de1,0x912f],[6,'getTexParameter',0x0de1,0x82df]]);
const blockBegin=calls.length;
run(`
 gl.getUniformBlockIndex(program,'Palette');
 gl.uniformBlockBinding(program,0,1);
 gl.getActiveUniformBlockName(program,0);
 gl.getActiveUniformBlockParameter(program,0,gl.UNIFORM_BLOCK_DATA_SIZE);
 gl.bindBufferBase(gl.UNIFORM_BUFFER,1,buffer);
 gl.bindBufferRange(gl.UNIFORM_BUFFER,2,buffer,16,32);
 gl.transformFeedbackVaryings(program,['gl_Position','color'],gl.INTERLEAVED_ATTRIBS);
`);
assert.deepEqual(calls.slice(blockBegin),[
 [6,'getUniformBlockIndex',12,'Palette'],[6,'uniformBlockBinding',12,0,1],
 [6,'getActiveUniformBlockName',12,0],[6,'getActiveUniformBlockParameter',12,0,0x8a40],
 [6,'bindBufferBase',0x8a11,1,13],[6,'bindBufferRange',0x8a11,2,13,16,32],
 [6,'transformFeedbackVaryings',12,0x8c8c,'gl_Position','color']
]);
assert.throws(()=>run('gl.bindTexture(gl.TEXTURE_2D,buffer)'),/Expected WebGLTexture/);
assert.throws(()=>run('gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA8,1,1,0,gl.RGBA,gl.UNSIGNED_BYTE)'),/9-argument/);
assert.throws(()=>run('gl.texSubImage2D(gl.TEXTURE_2D,0,0,0,1,1,gl.RGBA,gl.UNSIGNED_BYTE,null)'),/ArrayBufferView/);
const invalidBegin=calls.length;
run('gl.bufferSubData(gl.ARRAY_BUFFER,0,gains,3,2);gl.texSubImage2D(gl.TEXTURE_2D,0,0,0,1,1,gl.RG,gl.HALF_FLOAT,halves,-1)');
assert.equal(calls.length,invalidBegin);
assert.equal(run('gl.getError()'),0x0501);

run('const other=__ls_getWebGL2({__h:7,width:1,height:1})');
assert.deepEqual(result('other.getSupportedExtensions()'),[]);
assert.equal(run('other.isContextLost()'),true);
const otherCalls=calls.length;
run('other.bindBuffer(other.ARRAY_BUFFER,buffer);other.uniform1f(location,1);other.bindFramebuffer(other.FRAMEBUFFER,framebuffer);other.bindTexture(other.TEXTURE_2D,texture)');
assert.equal(calls.length,otherCalls);
assert.equal(run('other.getError()'),0x0502);
assert.equal(run('other.getError()'),0);
assert.deepEqual(calls.at(-1),[7,'getError']);
usable=false;
assert.equal(run('const retry={__h:8,width:1,height:1};__ls_getWebGL2(retry)'),null);
usable=true;
assert.equal(run('__ls_getWebGL2(retry) instanceof WebGL2RenderingContext'),true);
delete host.__ls_gl;
assert.equal(run('__ls_getWebGL2({__h:9,width:1,height:1})'),null);
console.log('WebGL2 facade host tests passed.');
