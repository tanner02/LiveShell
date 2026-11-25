// Bounded WebGL2 bindings for the local Canvas host. GPL-3.0.
#pragma once
namespace liveshell_content {
constexpr const char* web_gl_boot = R"LSWEBGL(
(()=>{
'use strict';
const token={},objects=new WeakMap(),contexts=new WeakMap(),invalid=Symbol();
const legacyExtensionNames=new Map([
 ['oes_vertex_array_object','OES_vertex_array_object'],
 ['angle_instanced_arrays','ANGLE_instanced_arrays'],
 ['oes_element_index_uint','OES_element_index_uint'],
 ['oes_standard_derivatives','OES_standard_derivatives'],
 ['ext_shader_texture_lod','EXT_shader_texture_lod'],
 ['ext_frag_depth','EXT_frag_depth'],
 ['ext_blend_minmax','EXT_blend_minmax'],
]);
const anisotropyExtension='EXT_texture_filter_anisotropic';
const drawBuffersExtension='WEBGL_draw_buffers';
const depthTextureExtension='WEBGL_depth_texture';
const legacyFloatColorExtension='WEBGL_color_buffer_float';
const halfFloatTextureExtension='OES_texture_half_float';
const halfFloatColorExtension='EXT_color_buffer_half_float';
const floatLinearExtension='OES_texture_float_linear';
const s3tcExtension='WEBGL_compressed_texture_s3tc';
const s3tcSrgbExtension='WEBGL_compressed_texture_s3tc_srgb';
const rgtcExtension='EXT_texture_compression_rgtc';
const bptcExtension='EXT_texture_compression_bptc';
const compressedTextureEnums={
 [s3tcExtension]:{
  COMPRESSED_RGB_S3TC_DXT1_EXT:0x83f0,COMPRESSED_RGBA_S3TC_DXT1_EXT:0x83f1,
  COMPRESSED_RGBA_S3TC_DXT3_EXT:0x83f2,COMPRESSED_RGBA_S3TC_DXT5_EXT:0x83f3,
 },
 [s3tcSrgbExtension]:{
  COMPRESSED_SRGB_S3TC_DXT1_EXT:0x8c4c,COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT:0x8c4d,
  COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT:0x8c4e,COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT:0x8c4f,
 },
 [rgtcExtension]:{
  COMPRESSED_RED_RGTC1_EXT:0x8dbb,COMPRESSED_SIGNED_RED_RGTC1_EXT:0x8dbc,
  COMPRESSED_RED_GREEN_RGTC2_EXT:0x8dbd,COMPRESSED_SIGNED_RED_GREEN_RGTC2_EXT:0x8dbe,
 },
 [bptcExtension]:{
  COMPRESSED_RGBA_BPTC_UNORM_EXT:0x8e8c,COMPRESSED_SRGB_ALPHA_BPTC_UNORM_EXT:0x8e8d,
  COMPRESSED_RGB_BPTC_SIGNED_FLOAT_EXT:0x8e8e,COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_EXT:0x8e8f,
 },
};
const nativeLegacyExtensions=new Map([
 drawBuffersExtension,depthTextureExtension,legacyFloatColorExtension,'OES_texture_float',floatLinearExtension,
 halfFloatTextureExtension,'OES_texture_half_float_linear',halfFloatColorExtension,
 s3tcExtension,s3tcSrgbExtension,rgtcExtension,bptcExtension,
].map(name=>[name.toLowerCase(),name]));
const enums={
 DEPTH_BUFFER_BIT:0x0100,STENCIL_BUFFER_BIT:0x0400,COLOR_BUFFER_BIT:0x4000,
 POINTS:0,LINES:1,LINE_LOOP:2,LINE_STRIP:3,TRIANGLES:4,TRIANGLE_STRIP:5,TRIANGLE_FAN:6,
 NONE:0,FRONT:0x0404,BACK:0x0405,FRONT_AND_BACK:0x0408,
 CW:0x0900,CCW:0x0901,
 NEVER:0x0200,LESS:0x0201,EQUAL:0x0202,LEQUAL:0x0203,GREATER:0x0204,NOTEQUAL:0x0205,
 GEQUAL:0x0206,ALWAYS:0x0207,
 ZERO:0,ONE:1,SRC_COLOR:0x0300,ONE_MINUS_SRC_COLOR:0x0301,SRC_ALPHA:0x0302,
 ONE_MINUS_SRC_ALPHA:0x0303,DST_ALPHA:0x0304,ONE_MINUS_DST_ALPHA:0x0305,DST_COLOR:0x0306,
 ONE_MINUS_DST_COLOR:0x0307,SRC_ALPHA_SATURATE:0x0308,CONSTANT_COLOR:0x8001,
 ONE_MINUS_CONSTANT_COLOR:0x8002,CONSTANT_ALPHA:0x8003,ONE_MINUS_CONSTANT_ALPHA:0x8004,
 FUNC_ADD:0x8006,MIN:0x8007,MAX:0x8008,FUNC_SUBTRACT:0x800a,FUNC_REVERSE_SUBTRACT:0x800b,
 BLEND_COLOR:0x8005,BLEND_EQUATION:0x8009,BLEND_EQUATION_RGB:0x8009,BLEND_EQUATION_ALPHA:0x883d,
 BLEND_DST_RGB:0x80c8,BLEND_SRC_RGB:0x80c9,BLEND_DST_ALPHA:0x80ca,BLEND_SRC_ALPHA:0x80cb,
 CULL_FACE:0x0b44,BLEND:0x0be2,DITHER:0x0bd0,STENCIL_TEST:0x0b90,DEPTH_TEST:0x0b71,
 CULL_FACE_MODE:0x0b45,FRONT_FACE:0x0b46,
 DEPTH_RANGE:0x0b70,DEPTH_WRITEMASK:0x0b72,DEPTH_CLEAR_VALUE:0x0b73,
 COLOR_CLEAR_VALUE:0x0c22,
 DEPTH_BITS:0x0d56,STENCIL_BITS:0x0d57,
 STENCIL_CLEAR_VALUE:0x0b91,STENCIL_FUNC:0x0b92,STENCIL_VALUE_MASK:0x0b93,
 STENCIL_FAIL:0x0b94,STENCIL_PASS_DEPTH_FAIL:0x0b95,STENCIL_PASS_DEPTH_PASS:0x0b96,
 STENCIL_REF:0x0b97,STENCIL_WRITEMASK:0x0b98,
 STENCIL_BACK_FUNC:0x8800,STENCIL_BACK_FAIL:0x8801,
 STENCIL_BACK_PASS_DEPTH_FAIL:0x8802,STENCIL_BACK_PASS_DEPTH_PASS:0x8803,
 STENCIL_BACK_REF:0x8ca3,STENCIL_BACK_VALUE_MASK:0x8ca4,STENCIL_BACK_WRITEMASK:0x8ca5,
 KEEP:0x1e00,REPLACE:0x1e01,INCR:0x1e02,DECR:0x1e03,INVERT:0x150a,
 INCR_WRAP:0x8507,DECR_WRAP:0x8508,
 SCISSOR_TEST:0x0c11,POLYGON_OFFSET_FILL:0x8037,SAMPLE_ALPHA_TO_COVERAGE:0x809e,
 POLYGON_OFFSET_FACTOR:0x8038,POLYGON_OFFSET_UNITS:0x2a00,
 SAMPLE_COVERAGE:0x80a0,RASTERIZER_DISCARD:0x8c89,
 DONT_CARE:0x1100,FASTEST:0x1101,NICEST:0x1102,FRAGMENT_SHADER_DERIVATIVE_HINT:0x8b8b,
 VERTEX_ATTRIB_ARRAY_DIVISOR:0x88fe,
 BYTE:0x1400,UNSIGNED_BYTE:0x1401,SHORT:0x1402,UNSIGNED_SHORT:0x1403,INT:0x1404,
 UNSIGNED_SHORT_4_4_4_4:0x8033,UNSIGNED_SHORT_5_5_5_1:0x8034,UNSIGNED_SHORT_5_6_5:0x8363,
 UNSIGNED_INT_2_10_10_10_REV:0x8368,UNSIGNED_INT_10F_11F_11F_REV:0x8c3b,UNSIGNED_INT_5_9_9_9_REV:0x8c3e,
 UNSIGNED_INT:0x1405,FLOAT:0x1406,HALF_FLOAT:0x140b,
 FLOAT_VEC2:0x8b50,FLOAT_VEC3:0x8b51,FLOAT_VEC4:0x8b52,
 INT_VEC2:0x8b53,INT_VEC3:0x8b54,INT_VEC4:0x8b55,
 BOOL:0x8b56,BOOL_VEC2:0x8b57,BOOL_VEC3:0x8b58,BOOL_VEC4:0x8b59,
 FLOAT_MAT2:0x8b5a,FLOAT_MAT3:0x8b5b,FLOAT_MAT4:0x8b5c,
 FLOAT_MAT2x3:0x8b65,FLOAT_MAT2x4:0x8b66,FLOAT_MAT3x2:0x8b67,
 FLOAT_MAT3x4:0x8b68,FLOAT_MAT4x2:0x8b69,FLOAT_MAT4x3:0x8b6a,
 UNSIGNED_INT_VEC2:0x8dc6,UNSIGNED_INT_VEC3:0x8dc7,UNSIGNED_INT_VEC4:0x8dc8,
 READ_BUFFER:0x0c02,SCISSOR_BOX:0x0c10,VIEWPORT:0x0ba2,
 PACK_ROW_LENGTH:0x0d02,PACK_SKIP_ROWS:0x0d03,PACK_SKIP_PIXELS:0x0d04,PACK_ALIGNMENT:0x0d05,
 UNPACK_ROW_LENGTH:0x0cf2,UNPACK_SKIP_ROWS:0x0cf3,UNPACK_SKIP_PIXELS:0x0cf4,UNPACK_ALIGNMENT:0x0cf5,
 UNPACK_FLIP_Y_WEBGL:0x9240,UNPACK_PREMULTIPLY_ALPHA_WEBGL:0x9241,
 UNPACK_COLORSPACE_CONVERSION_WEBGL:0x9243,BROWSER_DEFAULT_WEBGL:0x9244,
 MAX_TEXTURE_SIZE:0x0d33,MAX_VIEWPORT_DIMS:0x0d3a,MAX_RENDERBUFFER_SIZE:0x84e8,MAX_TEXTURE_IMAGE_UNITS:0x8872,
 COMPRESSED_TEXTURE_FORMATS:0x86a3,
 MAX_VERTEX_TEXTURE_IMAGE_UNITS:0x8b4c,MAX_COMBINED_TEXTURE_IMAGE_UNITS:0x8b4d,
 RED:0x1903,ALPHA:0x1906,RGB:0x1907,RGBA:0x1908,LUMINANCE:0x1909,LUMINANCE_ALPHA:0x190a,
 RG:0x8227,R8:0x8229,RG8:0x822b,R16F:0x822d,R32F:0x822e,RG16F:0x822f,RG32F:0x8230,
 RGB8:0x8051,RGBA8:0x8058,RGBA16F:0x881a,RGB16F:0x881b,RGBA32F:0x8814,RGB32F:0x8815,
 R8_SNORM:0x8f94,RG8_SNORM:0x8f95,RGB8_SNORM:0x8f96,RGBA8_SNORM:0x8f97,SIGNED_NORMALIZED:0x8f9c,
 R11F_G11F_B10F:0x8c3a,RGB9_E5:0x8c3d,
 RGB565:0x8d62,RGBA4:0x8056,RGB5_A1:0x8057,RGB10_A2:0x8059,RGB10_A2UI:0x906f,SRGB8:0x8c41,SRGB8_ALPHA8:0x8c43,
 DEPTH_COMPONENT:0x1902,DEPTH_COMPONENT16:0x81a5,DEPTH_COMPONENT24:0x81a6,DEPTH_COMPONENT32F:0x8cac,
 DEPTH_STENCIL:0x84f9,UNSIGNED_INT_24_8:0x84fa,FLOAT_32_UNSIGNED_INT_24_8_REV:0x8dad,
 STENCIL_INDEX8:0x8d48,DEPTH24_STENCIL8:0x88f0,DEPTH32F_STENCIL8:0x8cad,
 RED_INTEGER:0x8d94,RG_INTEGER:0x8228,RGB_INTEGER:0x8d98,RGBA_INTEGER:0x8d99,
 R8I:0x8231,R8UI:0x8232,R16I:0x8233,R16UI:0x8234,R32I:0x8235,R32UI:0x8236,
 RG8I:0x8237,RG8UI:0x8238,RG16I:0x8239,RG16UI:0x823a,RG32I:0x823b,RG32UI:0x823c,
 RGB8I:0x8d8f,RGB8UI:0x8d7d,RGB16I:0x8d89,RGB16UI:0x8d77,RGB32I:0x8d83,RGB32UI:0x8d71,
 RGBA8I:0x8d8e,RGBA8UI:0x8d7c,RGBA16I:0x8d88,RGBA16UI:0x8d76,RGBA32I:0x8d82,RGBA32UI:0x8d70,
 TEXTURE_2D:0x0de1,TEXTURE_BINDING_2D:0x8069,ACTIVE_TEXTURE:0x84e0,
 TEXTURE_MAG_FILTER:0x2800,TEXTURE_MIN_FILTER:0x2801,TEXTURE_WRAP_S:0x2802,TEXTURE_WRAP_T:0x2803,
 TEXTURE_WRAP_R:0x8072,TEXTURE_MIN_LOD:0x813a,TEXTURE_MAX_LOD:0x813b,
 TEXTURE_COMPARE_MODE:0x884c,TEXTURE_COMPARE_FUNC:0x884d,COMPARE_REF_TO_TEXTURE:0x884e,SAMPLER_BINDING:0x8919,
 TEXTURE_BASE_LEVEL:0x813c,TEXTURE_MAX_LEVEL:0x813d,NEAREST:0x2600,LINEAR:0x2601,
 TEXTURE_IMMUTABLE_FORMAT:0x912f,TEXTURE_IMMUTABLE_LEVELS:0x82df,
 NEAREST_MIPMAP_NEAREST:0x2700,LINEAR_MIPMAP_NEAREST:0x2701,NEAREST_MIPMAP_LINEAR:0x2702,LINEAR_MIPMAP_LINEAR:0x2703,
 REPEAT:0x2901,CLAMP_TO_EDGE:0x812f,MIRRORED_REPEAT:0x8370,
 FRAMEBUFFER:0x8d40,READ_FRAMEBUFFER:0x8ca8,DRAW_FRAMEBUFFER:0x8ca9,
 FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE:0x8211,UNSIGNED_NORMALIZED:0x8c17,
 FRAMEBUFFER_BINDING:0x8ca6,DRAW_FRAMEBUFFER_BINDING:0x8ca6,READ_FRAMEBUFFER_BINDING:0x8caa,
 RENDERBUFFER:0x8d41,RENDERBUFFER_BINDING:0x8ca7,RENDERBUFFER_SAMPLES:0x8cab,
 MAX_SAMPLES:0x8d57,SAMPLE_BUFFERS:0x80a8,SAMPLES:0x80a9,
 RENDERBUFFER_WIDTH:0x8d42,RENDERBUFFER_HEIGHT:0x8d43,RENDERBUFFER_INTERNAL_FORMAT:0x8d44,
 RENDERBUFFER_RED_SIZE:0x8d50,RENDERBUFFER_GREEN_SIZE:0x8d51,RENDERBUFFER_BLUE_SIZE:0x8d52,
 RENDERBUFFER_ALPHA_SIZE:0x8d53,RENDERBUFFER_DEPTH_SIZE:0x8d54,RENDERBUFFER_STENCIL_SIZE:0x8d55,
 MAX_COLOR_ATTACHMENTS:0x8cdf,MAX_DRAW_BUFFERS:0x8824,
 DEPTH_ATTACHMENT:0x8d00,STENCIL_ATTACHMENT:0x8d20,DEPTH_STENCIL_ATTACHMENT:0x821a,
 FRAMEBUFFER_COMPLETE:0x8cd5,FRAMEBUFFER_INCOMPLETE_ATTACHMENT:0x8cd6,
 FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT:0x8cd7,FRAMEBUFFER_INCOMPLETE_DIMENSIONS:0x8cd9,
 FRAMEBUFFER_UNSUPPORTED:0x8cdd,FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:0x8d56,
 COPY_READ_BUFFER:0x8f36,COPY_WRITE_BUFFER:0x8f37,
 ARRAY_BUFFER:0x8892,ELEMENT_ARRAY_BUFFER:0x8893,ARRAY_BUFFER_BINDING:0x8894,ELEMENT_ARRAY_BUFFER_BINDING:0x8895,
 UNIFORM_BUFFER:0x8a11,ACTIVE_UNIFORM_BLOCKS:0x8a36,UNIFORM_BLOCK_BINDING:0x8a3f,UNIFORM_BLOCK_DATA_SIZE:0x8a40,
 MAX_UNIFORM_BUFFER_BINDINGS:0x8a2f,MAX_UNIFORM_BLOCK_SIZE:0x8a30,UNIFORM_BUFFER_OFFSET_ALIGNMENT:0x8a34,
 TRANSFORM_FEEDBACK:0x8e22,TRANSFORM_FEEDBACK_BINDING:0x8e25,
 TRANSFORM_FEEDBACK_ACTIVE:0x8e24,TRANSFORM_FEEDBACK_PAUSED:0x8e23,
 TRANSFORM_FEEDBACK_BUFFER:0x8c8e,MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS:0x8c8b,
 TRANSFORM_FEEDBACK_VARYINGS:0x8c83,TRANSFORM_FEEDBACK_BUFFER_MODE:0x8c7f,
 INTERLEAVED_ATTRIBS:0x8c8c,SEPARATE_ATTRIBS:0x8c8d,INVALID_INDEX:0xffffffff,
 PIXEL_PACK_BUFFER:0x88eb,PIXEL_UNPACK_BUFFER:0x88ec,PIXEL_PACK_BUFFER_BINDING:0x88ed,PIXEL_UNPACK_BUFFER_BINDING:0x88ef,
 STREAM_DRAW:0x88e0,STREAM_READ:0x88e1,STREAM_COPY:0x88e2,STATIC_DRAW:0x88e4,STATIC_READ:0x88e5,
 STATIC_COPY:0x88e6,DYNAMIC_DRAW:0x88e8,DYNAMIC_READ:0x88e9,DYNAMIC_COPY:0x88ea,
 BUFFER_SIZE:0x8764,BUFFER_USAGE:0x8765,VERTEX_ARRAY_BINDING:0x85b5,
 FRAGMENT_SHADER:0x8b30,VERTEX_SHADER:0x8b31,SHADER_TYPE:0x8b4f,DELETE_STATUS:0x8b80,
 LOW_FLOAT:0x8df0,MEDIUM_FLOAT:0x8df1,HIGH_FLOAT:0x8df2,LOW_INT:0x8df3,MEDIUM_INT:0x8df4,HIGH_INT:0x8df5,
 COMPILE_STATUS:0x8b81,LINK_STATUS:0x8b82,VALIDATE_STATUS:0x8b83,ATTACHED_SHADERS:0x8b85,
 ACTIVE_UNIFORMS:0x8b86,ACTIVE_ATTRIBUTES:0x8b89,CURRENT_PROGRAM:0x8b8d,MAX_VERTEX_ATTRIBS:0x8869,
 VENDOR:0x1f00,RENDERER:0x1f01,VERSION:0x1f02,SHADING_LANGUAGE_VERSION:0x8b8c,
 OBJECT_TYPE:0x9112,SYNC_CONDITION:0x9113,SYNC_STATUS:0x9114,SYNC_FLAGS:0x9115,SYNC_FENCE:0x9116,
 SYNC_GPU_COMMANDS_COMPLETE:0x9117,UNSIGNALED:0x9118,SIGNALED:0x9119,ALREADY_SIGNALED:0x911a,
 TIMEOUT_EXPIRED:0x911b,CONDITION_SATISFIED:0x911c,WAIT_FAILED:0x911d,SYNC_FLUSH_COMMANDS_BIT:1,
 TIMEOUT_IGNORED:-1,MAX_CLIENT_WAIT_TIMEOUT_WEBGL:0x9247,
 NO_ERROR:0,INVALID_ENUM:0x0500,INVALID_VALUE:0x0501,INVALID_OPERATION:0x0502,OUT_OF_MEMORY:0x0505,
 INVALID_FRAMEBUFFER_OPERATION:0x0506,CONTEXT_LOST_WEBGL:0x9242,
};
const maxIndexedBuffers=16;
for(let index=0;index<maxIndexedBuffers;index++){
 enums['COLOR_ATTACHMENT'+index]=0x8ce0+index;
 enums['DRAW_BUFFER'+index]=0x8825+index;
}
for(let index=0;index<32;index++)enums['TEXTURE'+index]=0x84c0+index;
class WebGLObject{
 constructor(secret){if(secret!==token)throw new TypeError('Illegal constructor');}
}
class WebGLShader extends WebGLObject{}
class WebGLProgram extends WebGLObject{}
class WebGLBuffer extends WebGLObject{}
class WebGLTransformFeedback extends WebGLObject{}
class WebGLSync extends WebGLObject{}
class WebGLVertexArrayObject extends WebGLObject{}
class WebGLTexture extends WebGLObject{}
class WebGLSampler extends WebGLObject{}
class WebGLFramebuffer extends WebGLObject{}
class WebGLRenderbuffer extends WebGLObject{}
class WebGLShaderPrecisionFormat{
 constructor(key,integer){
  if(key!==token)throw new TypeError('Illegal constructor');
  Object.defineProperties(this,{
   rangeMin:{value:integer?31:127,enumerable:true},
   rangeMax:{value:integer?30:127,enumerable:true},
   precision:{value:integer?0:23,enumerable:true},
  });
 }
}
class WebGLUniformLocation{
 constructor(secret){if(secret!==token)throw new TypeError('Illegal constructor');}
}
function contextAttributes(options){
 const boolean=(key,fallback)=>{const value=options?.[key];return value===undefined?fallback:Boolean(value);};
 return {alpha:boolean('alpha',true),depth:boolean('depth',true),stencil:boolean('stencil',false),
  antialias:false,premultipliedAlpha:false,preserveDrawingBuffer:true};
}
class RenderingContext{
 #canvas;#canvasHandle;#bridge;#attributes;#error=0;#extensions=new Map();#feedback=new Map();#buffers=new Map();#samplers=new Map();
 #framebuffers=new Map();#renderbuffers=new Map();#textures=new Map();#arrays=new Map();#legacy;
 constructor(secret,canvas,canvasHandle,bridge,attributes,legacy){
  if(secret!==token)throw new TypeError('Illegal constructor');
  this.#canvas=canvas;this.#canvasHandle=canvasHandle;this.#bridge=bridge;this.#attributes=attributes;
  this.#legacy=legacy;
 }
 get canvas(){return this.#canvas;}
 get drawingBufferWidth(){return this.#canvas.width;}
 get drawingBufferHeight(){return this.#canvas.height;}
 getContextAttributes(){return {...this.#attributes};}
 isContextLost(){return this.#call('isContextLost')===true;}
 getExtension(name){
  let key=String(name);
  const lower=key.replace(/[A-Z]/g,letter=>letter.toLowerCase());
  if(lower==='ext_texture_filter_anisotropic')key=anisotropyExtension;
  else if(lower==='oes_texture_float_linear')key=floatLinearExtension;
  else if(lower==='ext_color_buffer_half_float')key=halfFloatColorExtension;
  else if(lower==='webgl_compressed_texture_s3tc'||lower==='webkit_webgl_compressed_texture_s3tc'||
      lower==='moz_webgl_compressed_texture_s3tc')key=s3tcExtension;
  else if(lower==='webgl_compressed_texture_s3tc_srgb')key=s3tcSrgbExtension;
  else if(lower==='ext_texture_compression_rgtc')key=rgtcExtension;
  else if(lower==='ext_texture_compression_bptc')key=bptcExtension;
  else if(this.#legacy){
   if(lower==='webkit_webgl_depth_texture'||lower==='moz_webgl_depth_texture')
    key=depthTextureExtension;
   else key=legacyExtensionNames.get(lower)??nativeLegacyExtensions.get(lower);
   if(!key)return null;
  }
  if(!this.#extensions.has(key)){
   if(this.#call('getExtension',key)!==true)return null;
   const extension={};
   if(key==='OES_vertex_array_object'){
    Object.assign(extension,{
     VERTEX_ARRAY_BINDING_OES:enums.VERTEX_ARRAY_BINDING,
     createVertexArrayOES:()=>this.createVertexArray(),
     deleteVertexArrayOES:array=>this.deleteVertexArray(array),
     isVertexArrayOES:array=>this.isVertexArray(array),
     bindVertexArrayOES:array=>this.bindVertexArray(array),
    });
   }else if(key==='ANGLE_instanced_arrays'){
    Object.assign(extension,{
     VERTEX_ATTRIB_ARRAY_DIVISOR_ANGLE:enums.VERTEX_ATTRIB_ARRAY_DIVISOR,
     drawArraysInstancedANGLE:(...args)=>this.drawArraysInstanced(...args),
     drawElementsInstancedANGLE:(...args)=>this.drawElementsInstanced(...args),
     vertexAttribDivisorANGLE:(...args)=>this.vertexAttribDivisor(...args),
    });
   }else if(key==='OES_standard_derivatives'){
    extension.FRAGMENT_SHADER_DERIVATIVE_HINT_OES=enums.FRAGMENT_SHADER_DERIVATIVE_HINT;
   }else if(key==='EXT_blend_minmax'){
    extension.MIN_EXT=enums.MIN;extension.MAX_EXT=enums.MAX;
   }else if(key===depthTextureExtension){
    extension.UNSIGNED_INT_24_8_WEBGL=enums.UNSIGNED_INT_24_8;
   }else if(key===legacyFloatColorExtension){
    extension.RGBA32F_EXT=enums.RGBA32F;
    extension.FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE_EXT=enums.FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE;
    extension.UNSIGNED_NORMALIZED_EXT=enums.UNSIGNED_NORMALIZED;
   }else if(key===halfFloatTextureExtension){
    extension.HALF_FLOAT_OES=0x8d61;
   }else if(key===halfFloatColorExtension){
    extension.RGBA16F_EXT=enums.RGBA16F;extension.RGB16F_EXT=enums.RGB16F;
    extension.FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE_EXT=enums.FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE;
    extension.UNSIGNED_NORMALIZED_EXT=enums.UNSIGNED_NORMALIZED;
   }else if(Object.hasOwn(compressedTextureEnums,key)){
    Object.assign(extension,compressedTextureEnums[key]);
   }else if(key===anisotropyExtension){
    extension.TEXTURE_MAX_ANISOTROPY_EXT=0x84fe;
    extension.MAX_TEXTURE_MAX_ANISOTROPY_EXT=0x84ff;
   }else if(this.#legacy&&key===drawBuffersExtension){
    extension.MAX_COLOR_ATTACHMENTS_WEBGL=enums.MAX_COLOR_ATTACHMENTS;
    extension.MAX_DRAW_BUFFERS_WEBGL=enums.MAX_DRAW_BUFFERS;
    extension.drawBuffersWEBGL=buffers=>this.drawBuffers(buffers);
    for(let index=0;index<maxIndexedBuffers;index++){
     extension['COLOR_ATTACHMENT'+index+'_WEBGL']=enums['COLOR_ATTACHMENT'+index];
     extension['DRAW_BUFFER'+index+'_WEBGL']=enums['DRAW_BUFFER'+index];
    }
   }
   this.#extensions.set(key,Object.freeze(extension));
  }
  return this.#extensions.get(key);
 }
 getSupportedExtensions(){
  const names=this.#call('getSupportedExtensions');
  if(this.#legacy)return [...legacyExtensionNames.values(),
   ...[anisotropyExtension,...nativeLegacyExtensions.values()]
      .filter(name=>Array.isArray(names)&&names.includes(name))];
  return Array.isArray(names)?names.slice():[];
 }
 #call(operation,...args){
  if(args.includes(invalid))return undefined;
  return this.#bridge(this.#canvasHandle,operation,...args);
 }
 #wrap(Type,id){
  if(!Number.isSafeInteger(id)||id<(Type===WebGLUniformLocation?0:1))return null;
  const object=new Type(token);
  objects.set(object,{context:this,Type,id});
  return object;
 }
 #id(object,Type){
  if(object==null)return null;
  const record=objects.get(object);
  if(record?.Type!==Type)throw new TypeError('Expected '+Type.name);
  if(record.context!==this){this.#error=enums.INVALID_OPERATION;return invalid;}
  return record.id;
 }
 #status(value,pname,...flags){
  return value==null?null:flags.includes(pname)?Boolean(value):value;
 }
 #viewRange(data,offset,length=0){
  if(!ArrayBuffer.isView(data)||typeof data.subarray!=='function')
   throw new TypeError('A buffer range requires a typed array');
  if(!Number.isSafeInteger(offset)||offset<0||offset>data.length||
     !Number.isSafeInteger(length)||length<0||length>data.length-offset){
   this.#error=enums.INVALID_VALUE;return invalid;
  }
  return data.subarray(offset,length?offset+length:data.length);
 }
 createShader(type){return this.#wrap(WebGLShader,this.#call('createShader',type));}
 shaderSource(shader,source){this.#call('shaderSource',this.#id(shader,WebGLShader),String(source));}
 compileShader(shader){this.#call('compileShader',this.#id(shader,WebGLShader));}
 deleteShader(shader){this.#call('deleteShader',this.#id(shader,WebGLShader));}
 getShaderParameter(shader,pname){
  return this.#status(this.#call('getShaderParameter',this.#id(shader,WebGLShader),pname),
   pname,enums.COMPILE_STATUS,enums.DELETE_STATUS);
 }
 getShaderInfoLog(shader){return this.#call('getShaderInfoLog',this.#id(shader,WebGLShader))??null;}
 getShaderSource(shader){return this.#call('getShaderSource',this.#id(shader,WebGLShader))??null;}
 createProgram(){return this.#wrap(WebGLProgram,this.#call('createProgram'));}
 attachShader(program,shader){this.#call('attachShader',this.#id(program,WebGLProgram),this.#id(shader,WebGLShader));}
 linkProgram(program){this.#call('linkProgram',this.#id(program,WebGLProgram));}
 useProgram(program){this.#call('useProgram',this.#id(program,WebGLProgram));}
 deleteProgram(program){this.#call('deleteProgram',this.#id(program,WebGLProgram));}
 getProgramParameter(program,pname){
  return this.#status(this.#call('getProgramParameter',this.#id(program,WebGLProgram),pname),
   pname,enums.LINK_STATUS,enums.DELETE_STATUS,enums.VALIDATE_STATUS);
 }
 getProgramInfoLog(program){return this.#call('getProgramInfoLog',this.#id(program,WebGLProgram))??null;}
 getActiveUniform(program,index){return this.#call('getActiveUniform',this.#id(program,WebGLProgram),index)??null;}
 getActiveAttrib(program,index){return this.#call('getActiveAttrib',this.#id(program,WebGLProgram),index)??null;}
 bindAttribLocation(program,index,name){this.#call('bindAttribLocation',this.#id(program,WebGLProgram),index,String(name));}
 getAttribLocation(program,name){return this.#call('getAttribLocation',this.#id(program,WebGLProgram),String(name))??-1;}
 getUniformLocation(program,name){
  return this.#wrap(WebGLUniformLocation,this.#call('getUniformLocation',this.#id(program,WebGLProgram),String(name)));
 }
 getUniformBlockIndex(program,name){
  return this.#call('getUniformBlockIndex',this.#id(program,WebGLProgram),String(name))??enums.INVALID_INDEX;
 }
 getActiveUniformBlockName(program,index){
  return this.#call('getActiveUniformBlockName',this.#id(program,WebGLProgram),index)??null;
 }
 getActiveUniformBlockParameter(program,index,pname){
  return this.#call('getActiveUniformBlockParameter',this.#id(program,WebGLProgram),index,pname)??null;
 }
 uniformBlockBinding(program,index,binding){
  this.#call('uniformBlockBinding',this.#id(program,WebGLProgram),index,binding);
 }
 transformFeedbackVaryings(program,varyings,mode){
  const names=[];
  for(const varying of varyings){
   if(names.length===64){this.#error=enums.INVALID_VALUE;return;}
   names.push(String(varying));
  }
  this.#call('transformFeedbackVaryings',this.#id(program,WebGLProgram),mode,...names);
 }
 createTransformFeedback(){
  const id=this.#call('createTransformFeedback');
  const object=this.#wrap(WebGLTransformFeedback,id);
  if(object)this.#feedback.set(id,object);
  return object;
 }
 deleteTransformFeedback(object){
  const id=this.#id(object,WebGLTransformFeedback);
  if(this.#call('deleteTransformFeedback',id)===true)this.#feedback.delete(id);
 }
 isTransformFeedback(object){
  return objects.get(object)?.context===this&&objects.get(object)?.Type===WebGLTransformFeedback&&
   this.#call('isTransformFeedback',objects.get(object).id)===true;
 }
 bindTransformFeedback(target,object){
  this.#call('bindTransformFeedback',target,this.#id(object,WebGLTransformFeedback));
 }
 beginTransformFeedback(mode){this.#call('beginTransformFeedback',mode);}
 endTransformFeedback(){this.#call('endTransformFeedback');}
 pauseTransformFeedback(){this.#call('pauseTransformFeedback');}
 resumeTransformFeedback(){this.#call('resumeTransformFeedback');}
 getTransformFeedbackVarying(program,index){
  return this.#call('getTransformFeedbackVarying',this.#id(program,WebGLProgram),index)??null;
 }
 fenceSync(condition,flags){return this.#wrap(WebGLSync,this.#call('fenceSync',condition,flags));}
 isSync(object){
  const record=objects.get(object);
  return record?.context===this&&record.Type===WebGLSync&&this.#call('isSync',record.id)===true;
 }
 deleteSync(object){this.#call('deleteSync',this.#id(object,WebGLSync));}
 clientWaitSync(object,flags,timeout){
  return this.#call('clientWaitSync',this.#id(object,WebGLSync),flags,timeout)??enums.WAIT_FAILED;
 }
 waitSync(object,flags,timeout){this.#call('waitSync',this.#id(object,WebGLSync),flags,timeout);}
 getSyncParameter(object,pname){return this.#call('getSyncParameter',this.#id(object,WebGLSync),pname)??null;}
 flush(){this.#call('flush');}
 createBuffer(){
  const id=this.#call('createBuffer');
  const object=this.#wrap(WebGLBuffer,id);
  if(object)this.#buffers.set(id,object);
  return object;
 }
 bindBuffer(target,buffer){this.#call('bindBuffer',target,this.#id(buffer,WebGLBuffer));}
 bindBufferBase(target,index,buffer){this.#call('bindBufferBase',target,index,this.#id(buffer,WebGLBuffer));}
 bindBufferRange(target,index,buffer,offset,size){
  this.#call('bindBufferRange',target,index,this.#id(buffer,WebGLBuffer),offset,size);
 }
 bufferData(target,data,usage){this.#call('bufferData',target,data,usage);}
 bufferSubData(target,dstByteOffset,data,srcOffset,length=0){
  if(arguments.length>3)data=this.#viewRange(data,srcOffset,length);
  this.#call('bufferSubData',target,dstByteOffset,data);
 }
 copyBufferSubData(readTarget,writeTarget,readOffset,writeOffset,size){
  this.#call('copyBufferSubData',readTarget,writeTarget,readOffset,writeOffset,size);
 }
 getBufferSubData(target,srcByteOffset,destination,dstOffset=0,length=0){
  if(!ArrayBuffer.isView(destination))throw new TypeError('Expected an ArrayBuffer view');
  const bytes=destination instanceof DataView?
   new Uint8Array(destination.buffer,destination.byteOffset,destination.byteLength):destination;
  this.#call('getBufferSubData',target,srcByteOffset,bytes,dstOffset,length);
 }
 getBufferParameter(target,pname){return this.#call('getBufferParameter',target,pname)??null;}
 deleteBuffer(buffer){
  const id=this.#id(buffer,WebGLBuffer);
  if(this.#call('deleteBuffer',id)===true)this.#buffers.delete(id);
 }
 vertexAttribPointer(index,size,type,normalized,stride,offset){
  this.#call('vertexAttribPointer',index,size,type,Boolean(normalized),stride,offset);
 }
 enableVertexAttribArray(index){this.#call('enableVertexAttribArray',index);}
 disableVertexAttribArray(index){this.#call('disableVertexAttribArray',index);}
 vertexAttribDivisor(index,divisor){this.#call('vertexAttribDivisor',index,divisor);}
 getVertexAttrib(index,pname){return this.#call('getVertexAttrib',index,pname)??null;}
 createVertexArray(){
  const id=this.#call('createVertexArray');
  const array=this.#wrap(WebGLVertexArrayObject,id);
  if(array)this.#arrays.set(id,array);
  return array;
 }
 bindVertexArray(array){this.#call('bindVertexArray',this.#id(array,WebGLVertexArrayObject));}
 deleteVertexArray(array){
  const id=this.#id(array,WebGLVertexArrayObject);
  if(this.#call('deleteVertexArray',id)===true)this.#arrays.delete(id);
 }
 isVertexArray(array){
  const record=objects.get(array);
  return record?.context===this&&record.Type===WebGLVertexArrayObject&&this.#call('isVertexArray',record.id)===true;
 }
 createTexture(){
  const id=this.#call('createTexture');
  const texture=this.#wrap(WebGLTexture,id);
  if(texture)this.#textures.set(id,texture);
  return texture;
 }
 deleteTexture(texture){
  const id=this.#id(texture,WebGLTexture);
  if(this.#call('deleteTexture',id)===true)this.#textures.delete(id);
 }
 bindTexture(target,texture){this.#call('bindTexture',target,this.#id(texture,WebGLTexture));}
 activeTexture(unit){this.#call('activeTexture',unit);}
 texParameteri(target,pname,param){this.#call('texParameteri',target,pname,param);}
 texParameterf(target,pname,param){this.#call('texParameterf',target,pname,param);}
 getTexParameter(target,pname){return this.#call('getTexParameter',target,pname)??null;}
 createSampler(){
  const id=this.#call('createSampler');
  const sampler=this.#wrap(WebGLSampler,id);
  if(sampler)this.#samplers.set(id,sampler);
  return sampler;
 }
 deleteSampler(sampler){
  const id=this.#id(sampler,WebGLSampler);
  if(this.#call('deleteSampler',id)===true)this.#samplers.delete(id);
 }
 isSampler(sampler){
  const record=objects.get(sampler);
  return record?.context===this&&record.Type===WebGLSampler&&this.#call('isSampler',record.id)===true;
 }
 bindSampler(unit,sampler){this.#call('bindSampler',unit,this.#id(sampler,WebGLSampler));}
 samplerParameteri(sampler,pname,param){this.#call('samplerParameteri',this.#id(sampler,WebGLSampler),pname,param);}
 samplerParameterf(sampler,pname,param){this.#call('samplerParameterf',this.#id(sampler,WebGLSampler),pname,param);}
 getSamplerParameter(sampler,pname){return this.#call('getSamplerParameter',this.#id(sampler,WebGLSampler),pname)??null;}
 texStorage2D(target,levels,internalFormat,width,height){this.#call('texStorage2D',target,levels,internalFormat,width,height);}
 generateMipmap(target){this.#call('generateMipmap',target);}
 pixelStorei(pname,param){
  if(pname===enums.UNPACK_FLIP_Y_WEBGL||pname===enums.UNPACK_PREMULTIPLY_ALPHA_WEBGL)param=param|0;
  this.#call('pixelStorei',pname,param);
 }
 #imageSource(source){
  const raster=globalThis.__ls_web_image_source?.(source);
  if(raster===null)this.#error=enums.INVALID_VALUE;
  return raster;
 }
 #texUploadSource(data,count,srcOffset,allowNull){
  if(count===9&&(typeof data==='number'||(allowNull&&data===null)))return data;
  if(!ArrayBuffer.isView(data)||(count!==9&&count!==10))
   throw new TypeError('Expected an ArrayBufferView or the 9-argument pixel buffer offset form');
  return count===10?this.#viewRange(data,srcOffset):data;
 }
 texImage2D(target,level,internalFormat,width,height,border,format,type,data,srcOffset){
  const shortForm=arguments.length===6;
  if(shortForm||(!this.#legacy&&arguments.length===9&&data&&typeof data==='object'&&!ArrayBuffer.isView(data))){
   const raster=this.#imageSource(shortForm?border:data);
   if(raster===null)return;
   if(raster){
    const [sourceWidth,sourceHeight,pixels,video,bitmapAlpha]=raster;
    if(shortForm)[width,height,border,format,type]=[sourceWidth,sourceHeight,0,width,height];
    const args=[target,level,internalFormat,width,height,border,format,type,pixels,sourceWidth,sourceHeight];
    if(bitmapAlpha!==undefined)args.push(bitmapAlpha);
    this.#call(video?'texImage2DVideo':'texImage2DSource',...args);
    return;
   }
   if(shortForm)throw new TypeError('Expected a supported image source');
  }
  data=this.#texUploadSource(data,arguments.length,srcOffset,true);
  this.#call('texImage2D',target,level,internalFormat,width,height,border,format,type,data);
 }
 texSubImage2D(target,level,x,y,width,height,format,type,data,srcOffset){
  const shortForm=arguments.length===7;
  if(shortForm||(!this.#legacy&&arguments.length===9&&data&&typeof data==='object'&&!ArrayBuffer.isView(data))){
   const raster=this.#imageSource(shortForm?format:data);
   if(raster===null)return;
   if(raster){
    const [sourceWidth,sourceHeight,pixels,video,bitmapAlpha]=raster;
    if(shortForm)[width,height,format,type]=[sourceWidth,sourceHeight,width,height];
    const args=[target,level,x,y,width,height,format,type,pixels,sourceWidth,sourceHeight];
    if(bitmapAlpha!==undefined)args.push(bitmapAlpha);
    this.#call(video?'texSubImage2DVideo':'texSubImage2DSource',...args);
    return;
   }
   if(shortForm)throw new TypeError('Expected a supported image source');
  }
  data=this.#texUploadSource(data,arguments.length,srcOffset,false);
  this.#call('texSubImage2D',target,level,x,y,width,height,format,type,data);
 }
 #compressedSource(data,offset,length){
  if(!ArrayBuffer.isView(data))throw new TypeError('Expected an ArrayBufferView for compressed texture data');
  if(typeof data.subarray!=='function')data=new Uint8Array(data.buffer,data.byteOffset,data.byteLength);
  return this.#legacy||(offset===0&&length===0)?data:this.#viewRange(data,offset,length);
 }
 compressedTexImage2D(target,level,internalFormat,width,height,border,data,srcOffset=0,srcLength=0){
  if(!this.#legacy&&typeof data==='number'&&arguments.length===8){
   this.#call('compressedTexImage2D',target,level,internalFormat,width,height,border,data,srcOffset);
   return;
  }
  this.#call('compressedTexImage2D',target,level,internalFormat,width,height,border,this.#compressedSource(data,srcOffset,srcLength));
 }
 compressedTexSubImage2D(target,level,x,y,width,height,format,data,srcOffset=0,srcLength=0){
  if(!this.#legacy&&typeof data==='number'&&arguments.length===9){
   this.#call('compressedTexSubImage2D',target,level,x,y,width,height,format,data,srcOffset);
   return;
  }
  this.#call('compressedTexSubImage2D',target,level,x,y,width,height,format,this.#compressedSource(data,srcOffset,srcLength));
 }
 copyTexImage2D(target,level,internalFormat,x,y,width,height,border){
  this.#call('copyTexImage2D',target,level,internalFormat,x,y,width,height,border);
 }
 copyTexSubImage2D(target,level,xoffset,yoffset,x,y,width,height){
  this.#call('copyTexSubImage2D',target,level,xoffset,yoffset,x,y,width,height);
 }
 createRenderbuffer(){
  const id=this.#call('createRenderbuffer');
  const renderbuffer=this.#wrap(WebGLRenderbuffer,id);
  if(renderbuffer)this.#renderbuffers.set(id,renderbuffer);
  return renderbuffer;
 }
 deleteRenderbuffer(renderbuffer){
  const id=this.#id(renderbuffer,WebGLRenderbuffer);
  if(this.#call('deleteRenderbuffer',id)===true)this.#renderbuffers.delete(id);
 }
 isRenderbuffer(renderbuffer){
  const record=objects.get(renderbuffer);
  return record?.context===this&&record.Type===WebGLRenderbuffer&&this.#call('isRenderbuffer',record.id)===true;
 }
 bindRenderbuffer(target,renderbuffer){this.#call('bindRenderbuffer',target,this.#id(renderbuffer,WebGLRenderbuffer));}
 renderbufferStorage(target,internalFormat,width,height){
  this.#call('renderbufferStorage',target,internalFormat,width,height);
 }
 renderbufferStorageMultisample(target,samples,internalFormat,width,height){
  this.#call('renderbufferStorageMultisample',target,samples,internalFormat,width,height);
 }
 getInternalformatParameter(target,internalFormat,pname){
  const values=this.#call('getInternalformatParameter',target,internalFormat,pname);
  return Array.isArray(values)?new Int32Array(values):null;
 }
 getRenderbufferParameter(target,pname){return this.#call('getRenderbufferParameter',target,pname)??null;}
 createFramebuffer(){
  const id=this.#call('createFramebuffer');
  const framebuffer=this.#wrap(WebGLFramebuffer,id);
  if(framebuffer)this.#framebuffers.set(id,framebuffer);
  return framebuffer;
 }
 deleteFramebuffer(framebuffer){
  const id=this.#id(framebuffer,WebGLFramebuffer);
  if(this.#call('deleteFramebuffer',id)===true)this.#framebuffers.delete(id);
 }
 bindFramebuffer(target,framebuffer){this.#call('bindFramebuffer',target,this.#id(framebuffer,WebGLFramebuffer));}
 getFramebufferAttachmentParameter(target,attachment,pname){
  return this.#call('getFramebufferAttachmentParameter',target,attachment,pname)??null;
 }
 framebufferTexture2D(target,attachment,textarget,texture,level){
  this.#call('framebufferTexture2D',target,attachment,textarget,this.#id(texture,WebGLTexture),level);
 }
 framebufferRenderbuffer(target,attachment,renderbufferTarget,renderbuffer){
  this.#call('framebufferRenderbuffer',target,attachment,renderbufferTarget,this.#id(renderbuffer,WebGLRenderbuffer));
 }
 blitFramebuffer(srcX0,srcY0,srcX1,srcY1,dstX0,dstY0,dstX1,dstY1,mask,filter){
  this.#call('blitFramebuffer',srcX0,srcY0,srcX1,srcY1,dstX0,dstY0,dstX1,dstY1,mask,filter);
 }
 checkFramebufferStatus(target){return this.#call('checkFramebufferStatus',target);}
 drawBuffers(buffers){
  const values=[];
  for(const buffer of buffers){
   if(values.length===maxIndexedBuffers){this.#error=enums.INVALID_VALUE;return;}
   values.push(buffer>>>0);
  }
  this.#call('drawBuffers',...values);
 }
 readBuffer(mode){
  if(!arguments.length)throw new TypeError('readBuffer requires a buffer enum');
  this.#call('readBuffer',mode>>>0);
 }
 readPixels(x,y,width,height,format,type,data,dstOffset){
  if(typeof data==='number'&&dstOffset===undefined){
   this.#call('readPixels',x,y,width,height,format,type,data);
   return;
  }
  if(!ArrayBuffer.isView(data)||typeof data.subarray!=='function')
   throw new TypeError('readPixels requires a typed array destination');
  if(dstOffset!==undefined)data=this.#viewRange(data,dstOffset);
  this.#call('readPixels',x,y,width,height,format,type,data);
 }
 #uniform(operation,location,...args){this.#call(operation,this.#id(location,WebGLUniformLocation),...args);}
 uniform1f(location,x){this.#uniform('uniform1f',location,x);}
 uniform2f(location,x,y){this.#uniform('uniform2f',location,x,y);}
 uniform3f(location,x,y,z){this.#uniform('uniform3f',location,x,y,z);}
 uniform4f(location,x,y,z,w){this.#uniform('uniform4f',location,x,y,z,w);}
 uniform1i(location,x){this.#uniform('uniform1i',location,x);}
 uniform2i(location,x,y){this.#uniform('uniform2i',location,x,y);}
 uniform3i(location,x,y,z){this.#uniform('uniform3i',location,x,y,z);}
 uniform4i(location,x,y,z,w){this.#uniform('uniform4i',location,x,y,z,w);}
 uniform1ui(location,x){this.#uniform('uniform1ui',location,x>>>0);}
 uniform2ui(location,x,y){this.#uniform('uniform2ui',location,x>>>0,y>>>0);}
 uniform3ui(location,x,y,z){this.#uniform('uniform3ui',location,x>>>0,y>>>0,z>>>0);}
 uniform4ui(location,x,y,z,w){this.#uniform('uniform4ui',location,x>>>0,y>>>0,z>>>0,w>>>0);}
 #uniformUnsignedArray(operation,location,data,srcOffset,srcLength){
  if(!(data instanceof Uint32Array)){
   if(data===null||typeof data!=='object'||typeof data[Symbol.iterator]!=='function')
    throw new TypeError('Unsigned uniform data requires a Uint32Array or sequence');
   data=Uint32Array.from(data);
  }
  let offset=Math.trunc(+srcOffset)||0;
  if(!Number.isFinite(offset))offset=0;
  if(offset<0||offset>0xffffffff)offset=Number(BigInt.asUintN(64,BigInt(offset)));
  this.#uniform(operation,location,data,offset,srcLength>>>0);
 }
 uniform1uiv(location,data,srcOffset=0,srcLength=0){this.#uniformUnsignedArray('uniform1uiv',location,data,srcOffset,srcLength);}
 uniform2uiv(location,data,srcOffset=0,srcLength=0){this.#uniformUnsignedArray('uniform2uiv',location,data,srcOffset,srcLength);}
 uniform3uiv(location,data,srcOffset=0,srcLength=0){this.#uniformUnsignedArray('uniform3uiv',location,data,srcOffset,srcLength);}
 uniform4uiv(location,data,srcOffset=0,srcLength=0){this.#uniformUnsignedArray('uniform4uiv',location,data,srcOffset,srcLength);}
 #uniformArray(operation,location,data){
  this.#uniform(operation,location,Array.isArray(data)?new Float32Array(data):data);
 }
 uniform1fv(location,data){this.#uniformArray('uniform1fv',location,data);}
 uniform2fv(location,data){this.#uniformArray('uniform2fv',location,data);}
 uniform3fv(location,data){this.#uniformArray('uniform3fv',location,data);}
 uniform4fv(location,data){this.#uniformArray('uniform4fv',location,data);}
 uniformMatrix4fv(location,transpose,data){this.#uniform('uniformMatrix4fv',location,Boolean(transpose),data);}
 viewport(x,y,width,height){this.#call('viewport',x,y,width,height);}
 scissor(x,y,width,height){this.#call('scissor',x,y,width,height);}
 clearColor(r,g,b,a){this.#call('clearColor',r,g,b,a);}
 clearDepth(depth){this.#call('clearDepth',depth);}
 clearStencil(stencil){this.#call('clearStencil',stencil|0);}
 clear(mask){this.#call('clear',mask);}
 drawArrays(mode,first,count){this.#call('drawArrays',mode,first,count);}
 drawElements(mode,count,type,offset){this.#call('drawElements',mode,count,type,offset);}
 drawArraysInstanced(mode,first,count,instances){this.#call('drawArraysInstanced',mode,first,count,instances);}
 drawElementsInstanced(mode,count,type,offset,instances){this.#call('drawElementsInstanced',mode,count,type,offset,instances);}
 enable(capability){this.#call('enable',capability);}
 disable(capability){this.#call('disable',capability);}
 isEnabled(capability){return this.#call('isEnabled',capability)===true;}
 cullFace(mode){this.#call('cullFace',mode);}
 frontFace(mode){this.#call('frontFace',mode);}
 polygonOffset(factor,units){this.#call('polygonOffset',factor,units);}
 blendFunc(src,dst){this.#call('blendFunc',src,dst);}
 blendColor(red,green,blue,alpha){this.#call('blendColor',red,green,blue,alpha);}
 blendEquation(mode){this.#call('blendEquation',mode);}
 blendEquationSeparate(rgb,alpha){this.#call('blendEquationSeparate',rgb,alpha);}
 blendFuncSeparate(srcRGB,dstRGB,srcAlpha,dstAlpha){this.#call('blendFuncSeparate',srcRGB,dstRGB,srcAlpha,dstAlpha);}
 colorMask(red,green,blue,alpha){this.#call('colorMask',Boolean(red),Boolean(green),Boolean(blue),Boolean(alpha));}
 depthFunc(func){this.#call('depthFunc',func);}
 depthRange(near,far){this.#call('depthRange',near,far);}
 depthMask(flag){this.#call('depthMask',Boolean(flag));}
 stencilMask(mask){this.#call('stencilMask',mask>>>0);}
 stencilMaskSeparate(face,mask){this.#call('stencilMaskSeparate',face,mask>>>0);}
 stencilFunc(func,ref,mask){this.#call('stencilFunc',func,ref|0,mask>>>0);}
 stencilFuncSeparate(face,func,ref,mask){this.#call('stencilFuncSeparate',face,func,ref|0,mask>>>0);}
 stencilOp(fail,depthFail,depthPass){this.#call('stencilOp',fail,depthFail,depthPass);}
 stencilOpSeparate(face,fail,depthFail,depthPass){this.#call('stencilOpSeparate',face,fail,depthFail,depthPass);}
 getParameter(pname){
  const value=this.#call('getParameter',pname);
  if(pname===enums.TRANSFORM_FEEDBACK_BINDING)return this.#feedback.get(value)??null;
  if(pname===enums.SAMPLER_BINDING)return this.#samplers.get(value)??null;
  if(pname===enums.VERTEX_ARRAY_BINDING)return this.#arrays.get(value)??null;
  if(pname===enums.TEXTURE_BINDING_2D)return this.#textures.get(value)??null;
  if(pname===enums.DRAW_FRAMEBUFFER_BINDING||pname===enums.READ_FRAMEBUFFER_BINDING)
   return this.#framebuffers.get(value)??null;
  if(pname===enums.RENDERBUFFER_BINDING)return this.#renderbuffers.get(value)??null;
  if(pname===enums.PIXEL_PACK_BUFFER_BINDING||pname===enums.PIXEL_UNPACK_BUFFER_BINDING)
   return this.#buffers.get(value)??null;
  return this.#status(value,pname,enums.UNPACK_FLIP_Y_WEBGL,enums.UNPACK_PREMULTIPLY_ALPHA_WEBGL);
 }
 hint(target,mode){this.#call('hint',target,mode);}
 getError(){
  if(this.#error){const error=this.#error;this.#error=0;return error;}
  return this.#call('getError');
 }
 getShaderPrecisionFormat(stage,format){
  const shaderType=stage>>>0,precisionType=format>>>0;
  if((shaderType!==enums.VERTEX_SHADER&&shaderType!==enums.FRAGMENT_SHADER)||
      precisionType<enums.LOW_FLOAT||precisionType>enums.HIGH_INT){
   this.#error||=enums.INVALID_ENUM;
   return null;
  }
  // The desktop GLSL translator uses 32-bit scalars at every precision level.
  return new WebGLShaderPrecisionFormat(token,precisionType>=enums.LOW_INT);
 }
}
const descriptors=Object.fromEntries(Object.entries(enums).map(([name,value])=>[name,{value,enumerable:true}]));
class WebGLRenderingContext extends RenderingContext{}
class WebGL2RenderingContext extends RenderingContext{}
Object.defineProperties(RenderingContext,descriptors);
Object.defineProperties(RenderingContext.prototype,descriptors);
Object.assign(globalThis,{WebGLObject,WebGLShader,WebGLProgram,WebGLBuffer,WebGLVertexArrayObject,
 WebGLTexture,WebGLSampler,WebGLFramebuffer,WebGLRenderbuffer,WebGLUniformLocation,WebGLShaderPrecisionFormat,
 WebGLTransformFeedback,WebGLSync,WebGLRenderingContext,WebGL2RenderingContext});
globalThis.__ls_getWebGL2=(canvas,options,version=2)=>{
 const existing=contexts.get(canvas);
 if(existing)return existing.version===version?existing.context:null;
 const bridge=globalThis.__ls_gl,handle=canvas.__h,attributes=contextAttributes(options);
 const legacy=version===1;
 if(typeof bridge!=='function'||(legacy?bridge(handle,'create',attributes,1):bridge(handle,'create',attributes))!==true)return null;
 const Type=legacy?WebGLRenderingContext:WebGL2RenderingContext;
 const context=new Type(token,canvas,handle,bridge,attributes,legacy);
 contexts.set(canvas,{version,context});
 return context;
};
})();
)LSWEBGL";
}
