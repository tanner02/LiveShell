// Strict normalized flat-puppet manifest reader. GPL-3.0.
#pragma once
#include "liveshell_puppet2d.hpp"
extern "C" {
#include "quickjs.h"
}
#include <limits>

namespace liveshell_puppet2d {
namespace manifest_detail {
struct Value {
 JSContext* context;JSValue value;
 Value(JSContext* c,JSValue v):context(c),value(v){}
 ~Value(){JS_FreeValue(context,value);}
 Value(const Value&)=delete;Value& operator=(const Value&)=delete;
};
class Reader {
 JSContext* context_;std::string& error_;
public:
 Reader(JSContext* c,std::string& error):context_(c),error_(error){}
 bool fail(const char* why){error_=std::string("scene manifest: ")+why;return false;}
 bool array(JSValueConst value,uint32_t limit,uint32_t& length){
  if(!JS_IsArray(context_,value))return fail("expected array");
  Value n(context_,JS_GetPropertyStr(context_,value,"length"));
  if(JS_ToUint32(context_,&length,n.value)<0||length>limit)return fail("array limit");return true;
 }
 bool number(JSValueConst value,double& result){
  if(!JS_IsNumber(value)||JS_ToFloat64(context_,&result,value)<0||!std::isfinite(result)||std::abs(result)>1e9)return fail("invalid numeric component");return true;
 }
 bool integer(JSValueConst value,int minimum,int maximum,int& result){
  double n;if(!number(value,n))return false;
  if(n!=std::floor(n)||n<minimum||n>maximum)return fail("invalid index/count");result=static_cast<int>(n);return true;
 }
 bool integerProperty(JSValueConst object,const char* key,int minimum,int maximum,int& result){
  Value value(context_,JS_GetPropertyStr(context_,object,key));return integer(value.value,minimum,maximum,result);
 }
 bool numberProperty(JSValueConst object,const char* key,double& result){
  Value value(context_,JS_GetPropertyStr(context_,object,key));return number(value.value,result);
 }
 bool text(JSValueConst object,const char* key,std::string& result){
  Value value(context_,JS_GetPropertyStr(context_,object,key));if(!JS_IsString(value.value))return fail("expected clip string");
  size_t length=0;const char* bytes=JS_ToCStringLen(context_,&length,value.value);if(!bytes)return fail("clip string allocation");
  result.assign(bytes,length);JS_FreeCString(context_,bytes);return length<=1024||fail("clip string limit");
 }
 template<size_t N>bool tuple(JSValueConst value,std::array<double,N>& result){
  uint32_t length=0;if(!array(value,N,length)||length!=N)return fail("tuple size");
  for(uint32_t i=0;i<N;i++){Value component(context_,JS_GetPropertyUint32(context_,value,i));if(!number(component.value,result[i]))return false;}return true;
 }
 bool playback(JSValueConst layer,std::vector<Playback>& output){
  Value raw(context_,JS_GetPropertyStr(context_,layer,"puppetAnimations"));if(JS_IsUndefined(raw.value)){output.clear();return true;}
  uint32_t count=0;if(!array(raw.value,32,count))return false;std::vector<Playback> candidate;
  for(uint32_t i=0;i<count;i++){
   Value item(context_,JS_GetPropertyUint32(context_,raw.value,i));Playback value;
   if(!integerProperty(item.value,"clip",0,31,value.clip)||!numberProperty(item.value,"rate",value.rate)||!numberProperty(item.value,"blend",value.blend))return false;
   Value visible(context_,JS_GetPropertyStr(context_,item.value,"visible")),additive(context_,JS_GetPropertyStr(context_,item.value,"additive"));
   if(!JS_IsBool(visible.value)||!JS_IsBool(additive.value))return fail("playback flags");
   value.visible=JS_ToBool(context_,visible.value)>0;value.additive=JS_ToBool(context_,additive.value)>0;candidate.push_back(value);
  }output.swap(candidate);return true;
 }
 bool models(JSValueConst scene,std::vector<Model>& output){
  Value raw(context_,JS_GetPropertyStr(context_,scene,"puppets"));if(JS_IsUndefined(raw.value)){output.clear();return true;}
  uint32_t count=0;if(!array(raw.value,128,count))return false;
  size_t verticesTotal=0,indicesTotal=0,bonesTotal=0,clipsTotal=0,posesTotal=0;std::vector<Model> candidate;
  for(uint32_t modelIndex=0;modelIndex<count;modelIndex++){
   Value source(context_,JS_GetPropertyUint32(context_,raw.value,modelIndex));Model model;
   Value vertices(context_,JS_GetPropertyStr(context_,source.value,"vertices"));uint32_t length=0;
   if(!array(vertices.value,16384,length)||(verticesTotal+=length)>16384)return fail("scene vertex limit");
   for(uint32_t i=0;i<length;i++){
    Value rawVertex(context_,JS_GetPropertyUint32(context_,vertices.value,i));std::array<double,12> tupleValue;
    if(!tuple(rawVertex.value,tupleValue))return false;WeightedVertex vertex;
    vertex.x=tupleValue[0];vertex.y=tupleValue[1];vertex.u=tupleValue[2];vertex.v=tupleValue[3];
    for(size_t slot=0;slot<4;slot++){double index=tupleValue[4+slot];if(index!=std::floor(index)||index< -1||index>127)return fail("vertex bone index");vertex.bones[slot]=static_cast<int>(index);vertex.weights[slot]=tupleValue[8+slot];}
    model.vertices.push_back(vertex);
   }
   Value indices(context_,JS_GetPropertyStr(context_,source.value,"indices"));
   if(!array(indices.value,32768*3,length)||(indicesTotal+=length)>32768*3)return fail("scene index limit");
   for(uint32_t i=0;i<length;i++){Value rawIndex(context_,JS_GetPropertyUint32(context_,indices.value,i));int index;if(!integer(rawIndex.value,0,16383,index))return false;model.indices.push_back(static_cast<uint32_t>(index));}
   Value bones(context_,JS_GetPropertyStr(context_,source.value,"bones"));
   if(!array(bones.value,128,length)||(bonesTotal+=length)>512)return fail("scene bone limit");
   for(uint32_t i=0;i<length;i++){
    Value rawBone(context_,JS_GetPropertyUint32(context_,bones.value,i));Bone bone;std::array<double,6> matrix;
    if(!integerProperty(rawBone.value,"parent",-1,127,bone.parent))return false;
    Value rawMatrix(context_,JS_GetPropertyStr(context_,rawBone.value,"bind"));if(!tuple(rawMatrix.value,matrix))return false;
    bone.bind={matrix[0],matrix[1],matrix[2],matrix[3],matrix[4],matrix[5]};model.bones.push_back(bone);
   }
   Value clips(context_,JS_GetPropertyStr(context_,source.value,"clips"));
   if(!array(clips.value,32,length)||(clipsTotal+=length)>32)return fail("scene clip limit");
   for(uint32_t i=0;i<length;i++){
    Value rawClip(context_,JS_GetPropertyUint32(context_,clips.value,i));Clip clip;
    if(!integerProperty(rawClip.value,"id",0,1000000000,clip.id)||!integerProperty(rawClip.value,"frameCount",0,4096,clip.frameCount)||
       !numberProperty(rawClip.value,"fps",clip.fps)||!text(rawClip.value,"name",clip.name)||!text(rawClip.value,"mode",clip.mode))return false;
    Value samples(context_,JS_GetPropertyStr(context_,rawClip.value,"samples"));uint32_t sampleCount=0;
    if(!array(samples.value,65536,sampleCount)||(posesTotal+=sampleCount)>65536)return fail("scene pose limit");
    if(size_t(sampleCount)!=(size_t(clip.frameCount)+1)*model.bones.size())return fail("clip sample count mismatch");
    for(uint32_t j=0;j<sampleCount;j++){
     Value rawPose(context_,JS_GetPropertyUint32(context_,samples.value,j));std::array<double,5> p;if(!tuple(rawPose.value,p))return false;
     clip.samples.push_back({p[0],p[1],p[2],p[3],p[4]});
    }model.clips.push_back(std::move(clip));
   }
   if(!prepare(model,error_))return false;candidate.push_back(std::move(model));
  }output.swap(candidate);return true;
 }
};
} // namespace manifest_detail
inline bool readModels(JSContext* context,JSValueConst scene,std::vector<Model>& output,std::string& error){return manifest_detail::Reader(context,error).models(scene,output);}
inline bool readPlayback(JSContext* context,JSValueConst layer,std::vector<Playback>& output,std::string& error){return manifest_detail::Reader(context,error).playback(layer,output);}
inline bool readCamera(JSContext* context,JSValueConst scene,double& x,double& y,double& angle,std::string& error){
 manifest_detail::Value camera(context,JS_GetPropertyStr(context,scene,"camera"));if(JS_IsUndefined(camera.value))return true;
 manifest_detail::Reader reader(context,error);std::array<double,3> eye,center,up;
 manifest_detail::Value rawEye(context,JS_GetPropertyStr(context,camera.value,"eye")),rawCenter(context,JS_GetPropertyStr(context,camera.value,"center")),rawUp(context,JS_GetPropertyStr(context,camera.value,"up"));
 if(!reader.tuple(rawEye.value,eye)||!reader.tuple(rawCenter.value,center)||!reader.tuple(rawUp.value,up))return false;
 if(std::abs(center[0]-eye[0])>1e-5||std::abs(center[1]-eye[1])>1e-5||center[2]>=eye[2]||std::abs(up[2])>1e-5||std::hypot(up[0],up[1])<1e-9)return reader.fail("only planar orthographic cameras are implemented");
 x=eye[0];y=eye[1];angle=std::atan2(up[1],up[0])*180/3.14159265358979323846-90;return true;
}
} // namespace liveshell_puppet2d
