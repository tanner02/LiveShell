// Property-bound SceneScript instances inside an existing bounded QuickJS context.
#pragma once
#include "liveshell_content.hpp"
#include "liveshell_layers.hpp"
#include "liveshell_particle_content.hpp"
#include "liveshell_script_modules.hpp"
#include "liveshell_scenescript_math.hpp"
#include "liveshell_timeline_boot.hpp"
#include "liveshell_scenescript_boot.hpp"
#include "liveshell_scene_storage.hpp"
#include "liveshell_scenescript_storage_boot.hpp"
#include <cmath>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace liveshell_scripts {
class SceneRuntime {
    struct Value {
        JSContext* context; JSValue value;
        Value(JSContext* c,JSValue v):context(c),value(v){}
        ~Value(){JS_FreeValue(context,value);}
        Value(const Value&)=delete;
        Value& operator=(const Value&)=delete;
    };
    JSContext* context_;
    liveshell_layers::Scene& scene_;
    const std::vector<liveshell_source_shader::Program>& programs_;
    const std::vector<liveshell_source_shader::Graph>& graphs_;
    ModuleStore modules_;
    Value storageSnapshot_;
    Value audioUpdate_;
    std::optional<liveshell_web_audio::Spectrum> appliedSpectrum_;
    bool initialized_=false,allowEffectTargets_=false,allowGradientTargets_=false,allowGradientVisibility_=false;
    bool allowFontAssets_=false,allowBlendTargets_=false,allowShaderTargets_=false,allowShaderTimelines_=false;
    bool allowLayerParallax_=false;
    bool allowSharedShaderTimelines_=false,allowShaderMaterialProperties_=false;
    bool allowNamedEffects_=false,allowEffectVisibility_=false,allowEffectVisibilityUsers_=false;
    bool allowTintBindings_=false,allowBlurVisibility_=false,allowStockVisibility_=false,allowSourceVisibility_=false;
    bool allowShakeTimelines_=false,allowParticleAppearance_=false,allowParticleTiming_=false;
    bool skippedShaderModule_=false;
    std::vector<std::pair<int,int>> targetedEffects_,targetedGradients_;
    std::set<std::pair<int,int>> targetedShakeTimelines_;
    std::vector<std::array<bool,liveshell_source_shader::maxLayerEffects>> blendTargets_;
    using ShaderSlot = std::tuple<int,int,int,int>; // Native layer, effect, pass, uniform.
    struct ShaderTarget {
        ShaderSlot slot;
        liveshell_source_shader::Type type;
        bool required;
    };
    struct ShaderAdmission {
        liveshell_source_shader::Type type;
        unsigned sources;
    };
    using ShaderAdmissions = std::map<ShaderSlot,ShaderAdmission>;
    std::vector<ShaderTarget> shaderTargets_;
    std::size_t requiredShaderCount_=0;
    std::string diagnostics_;

    bool fail(const char* message){JS_ThrowTypeError(context_,"%s",message);return false;}
    JSValue call(const char* name,int count=0,JSValueConst* arguments=nullptr){
        Value global(context_,JS_GetGlobalObject(context_));
        Value function(context_,JS_GetPropertyStr(context_,global.value,name));
        return JS_Call(context_,function.value,global.value,count,arguments);
    }
    bool evaluate(const char* source,const char* filename){
        Value result(context_,JS_Eval(context_,source,std::strlen(source),filename,JS_EVAL_TYPE_GLOBAL));
        return !JS_IsException(result.value);
    }
    bool configureAudio(){
        Value global(context_,JS_GetGlobalObject(context_));
        constexpr const char* name="__ls_sceneAudioSpectrum";
        audioUpdate_.value=JS_GetPropertyStr(context_,global.value,name);
        if(JS_IsException(audioUpdate_.value))return false;
        if(!JS_IsFunction(context_,audioUpdate_.value))return fail("Missing SceneScript audio update");
        const auto atom=JS_NewAtom(context_,name);
        if(atom==JS_ATOM_NULL)return false;
        const int removed=JS_DeleteProperty(context_,global.value,atom,JS_PROP_THROW);
        JS_FreeAtom(context_,atom);
        return removed>0;
    }
    bool updateAudio(const liveshell_web_audio::Spectrum& spectrum){
        if(appliedSpectrum_&&*appliedSpectrum_==spectrum)return true;
        Value bytes(context_,JS_NewArrayBufferCopy(context_,
            reinterpret_cast<const uint8_t*>(spectrum.data()),spectrum.size()*sizeof(float)));
        if(JS_IsException(bytes.value))return false;
        JSValueConst view[]={bytes.value,JS_NewUint32(context_,0),JS_NewUint32(context_,spectrum.size())};
        Value samples(context_,JS_NewTypedArray(context_,3,view,JS_TYPED_ARRAY_FLOAT32));
        if(JS_IsException(samples.value))return false;
        Value updated(context_,JS_Call(context_,audioUpdate_.value,JS_UNDEFINED,1,&samples.value));
        if(JS_IsException(updated.value))return false;
        appliedSpectrum_=spectrum;
        return true;
    }
    bool configureStorage(const std::string& stored,bool& resetStorage){
        if(!evaluate(scenescript_storage_boot,"scene-storage.js"))return false;
        Value global(context_,JS_GetGlobalObject(context_));
        Value configure(context_,JS_GetPropertyStr(context_,global.value,"__ls_scene_storage_configure"));
        if(JS_IsException(configure.value))return false;
        storageSnapshot_.value=JS_GetPropertyStr(context_,global.value,"__ls_scene_storage_snapshot");
        if(JS_IsException(storageSnapshot_.value))return false;
        for(const char* name:{"__ls_scene_storage_configure","__ls_scene_storage_snapshot"}){
            const auto atom=JS_NewAtom(context_,name);
            if(atom==JS_ATOM_NULL)return false;
            const int removed=JS_DeleteProperty(context_,global.value,atom,JS_PROP_THROW);
            JS_FreeAtom(context_,atom);
            if(removed<0)return false;
        }
        Value seed(context_,JS_NewStringLen(context_,stored.data(),stored.size()));
        if(JS_IsException(seed.value))return false;
        Value configured(context_,JS_Call(context_,configure.value,JS_UNDEFINED,1,&seed.value));
        if(!JS_IsException(configured.value))return true;
        if(stored.empty())return false;
        Value invalid(context_,JS_GetException(context_));
        resetStorage=true;
        Value empty(context_,JS_NewString(context_,""));
        if(JS_IsException(empty.value))return false;
        Value reset(context_,JS_Call(context_,configure.value,JS_UNDEFINED,1,&empty.value));
        return !JS_IsException(reset.value);
    }
    bool length(JSValueConst array,uint32_t maximum,uint32_t& result){
        if(!JS_IsArray(context_,array))return fail("Expected SceneScript array");
        Value size(context_,JS_GetPropertyStr(context_,array,"length"));
        if(JS_IsException(size.value)||JS_ToUint32(context_,&result,size.value)<0)return false;
        return result<=maximum||fail("SceneScript array limit");
    }
    bool number(JSValueConst object,const char* key,double& result){
        Value value(context_,JS_GetPropertyStr(context_,object,key));
        if(JS_IsException(value.value)||JS_ToFloat64(context_,&result,value.value)<0)return false;
        return (std::isfinite(result)&&std::abs(result)<=1e9)||fail("Nonfinite or excessive SceneScript result");
    }
    bool index(JSValueConst object,const char* key,int minimum,int maximum,int& result){
        double value;
        if(!number(object,key,value))return false;
        if(value!=std::floor(value)||value<minimum||value>maximum)return fail("Invalid SceneScript index");
        result=static_cast<int>(value);return true;
    }
    bool vector(JSValueConst object,const char* key,std::array<double,3>& output){
        Value array(context_,JS_GetPropertyStr(context_,object,key));uint32_t count;
        if(!length(array.value,3,count)||count!=3)return fail("Expected SceneScript color vector");
        for(uint32_t i=0;i<3;i++){
            Value item(context_,JS_GetPropertyUint32(context_,array.value,i));
            if(JS_IsException(item.value)||JS_ToFloat64(context_,&output[i],item.value)<0)return false;
            if(!std::isfinite(output[i])||std::abs(output[i])>1e9)return fail("Invalid SceneScript color component");
        }return true;
    }
    bool text(JSValueConst object,const char* key,std::string& output){
        Value value(context_,JS_GetPropertyStr(context_,object,key));
        if(JS_IsException(value.value))return false;
        if(JS_IsNumber(value.value)){
            double number;
            if(JS_ToFloat64(context_,&number,value.value)<0)return false;
            if(!std::isfinite(number))return fail("Invalid text number");
        }else if(!JS_IsString(value.value))return fail("Text requires a primitive string or finite number");
        size_t bytes=0;const char* data=JS_ToCStringLen(context_,&bytes,value.value);
        if(!data)return false;
        const bool valid=liveshell_text::validString(data,bytes,scene_.unicodeText);
        if(valid)output.assign(data,bytes);
        JS_FreeCString(context_,data);
        return valid||fail(scene_.unicodeText?"Text must contain at most 128 single-line Unicode scalars":
                          "Text must be printable ASCII within128 bytes");
    }
    bool noText(JSValueConst object){
        Value value(context_,JS_GetPropertyStr(context_,object,"text"));
        if(JS_IsException(value.value))return false;
        return JS_IsUndefined(value.value)||fail("Text requires a font-backed native layer");
    }
    bool textureAnimations(JSValueConst output){
        for(std::size_t i=0;i<scene_.layers.size();++i){
            const auto& layer=scene_.layers[i];
            if(layer.frames.empty())continue;
            if(layer.frames.size()>4096||!std::isfinite(layer.animationRate)||layer.animationRate<0)
                return fail("Invalid SceneScript texture animation");
            Value metadata(context_,JS_NewObject(context_));
            Value boundaries(context_,JS_NewArray(context_));
            if(JS_IsException(metadata.value)||JS_IsException(boundaries.value))return false;
            if(JS_SetPropertyUint32(context_,boundaries.value,0,JS_NewInt32(context_,0))<0)return false;
            double end=0;
            for(std::size_t frame=0;frame<layer.frames.size();++frame){
                const double next=end+layer.frames[frame].duration;
                if(!(next>end&&next<=1e9))return fail("Invalid SceneScript texture animation duration");
                end=next;
                if(JS_SetPropertyUint32(context_,boundaries.value,uint32_t(frame+1),JS_NewFloat64(context_,end))<0)return false;
            }
            if(JS_SetPropertyStr(context_,metadata.value,"frames",JS_DupValue(context_,boundaries.value))<0||
                JS_SetPropertyStr(context_,metadata.value,"rate",JS_NewFloat64(context_,layer.animationRate))<0||
                JS_SetPropertyUint32(context_,output,uint32_t(i),JS_DupValue(context_,metadata.value))<0)return false;
        }
        return true;
    }
    bool equals(JSValueConst value,const char* expected){
        if(!JS_IsString(value))return false;
        size_t size=0;const char* text=JS_ToCStringLen(context_,&size,value);if(!text)return false;
        const bool result=size==std::strlen(expected)&&std::memcmp(text,expected,size)==0;
        JS_FreeCString(context_,text);return result;
    }
    bool exactIndex(JSValueConst object,const char* key,int minimum,int maximum,int& result){
        Value value(context_,JS_GetPropertyStr(context_,object,key));
        double number;
        if(!JS_IsNumber(value.value)||JS_ToFloat64(context_,&number,value.value)<0||!std::isfinite(number)||std::abs(number)>1e9||number!=std::floor(number)||number<minimum||number>maximum)return fail("Effect target index must be an exact numeric integer");
        result=static_cast<int>(number);return true;
    }
    static bool unmaskedOpacity(const liveshell_layers::Effect& effect){
        return effect.type=="opacity"&&effect.mask==-1&&effect.maskFrames.empty();
    }
    bool gradientProperty(JSValueConst property){
        for(const char* key:{"amount","hueSpeed","oscillate","opacity","color1","color2"})
            if(equals(property,key))return true;
        return false;
    }
    bool gradientProjection(JSValueConst projection,liveshell_gradient_color::Params& p){
        const auto scalar=[&](JSValueConst value,double& out){
            return JS_IsNumber(value)&&JS_ToFloat64(context_,&out,value)>=0&&std::isfinite(out);
        };
        const auto color=[&](JSValueConst array,std::array<double,3>& out){
            uint32_t count;
            if(!length(array,3,count)||count!=3)return false;
            for(uint32_t i=0;i<3;i++){
                Value component(context_,JS_GetPropertyUint32(context_,array,i));
                if(!scalar(component.value,out[i]))return false;
            }
            return true;
        };
        Value amount(context_,JS_GetPropertyStr(context_,projection,"amount"));
        Value speed(context_,JS_GetPropertyStr(context_,projection,"hueSpeed"));
        Value oscillate(context_,JS_GetPropertyStr(context_,projection,"oscillate"));
        Value opacity(context_,JS_GetPropertyStr(context_,projection,"opacity"));
        Value color1(context_,JS_GetPropertyStr(context_,projection,"color1"));
        Value color2(context_,JS_GetPropertyStr(context_,projection,"color2"));
        return (scalar(amount.value,p.amount)&&scalar(speed.value,p.hueSpeed)&&
            scalar(oscillate.value,p.oscillate)&&scalar(opacity.value,p.opacity)&&
            color(color1.value,p.color1)&&color(color2.value,p.color2)&&
            liveshell_gradient_color::valid(p))||fail("Invalid projected Gradient Color controls");
    }
    bool shaderValue(JSValueConst row,const char* name,liveshell_source_shader::Type type,
                     std::array<double,4>& value){
        Value array(context_,JS_GetPropertyStr(context_,row,name));uint32_t count;
        if(!length(array.value,4,count)||count!=liveshell_source_shader::components(type))
            return fail("Invalid shader uniform component count");
        for(uint32_t i=0;i<count;++i){
            Value scalar(context_,JS_GetPropertyUint32(context_,array.value,i));
            if(!JS_IsNumber(scalar.value)||JS_ToFloat64(context_,&value[i],scalar.value)<0)
                return fail("Invalid shader uniform component");
        }
        return liveshell_source_shader::valid_value(type,value)||fail("Invalid shader uniform value");
    }
    bool shaderTarget(JSValueConst entry,const liveshell_layers::Effect& effect,int layer,int index,int pass,
                      ShaderTarget& target){
        using namespace liveshell_source_shader;
        if(effect.type!="sourceshader"&&effect.type!="shadergraph")return fail("Shader binding requires a shader effect");
        int uniform;
        if(!exactIndex(entry,"uniform",0,int(maxUniforms)-1,uniform))return false;
        const auto* binding=find_uniform(programs_,graphs_,effect.type=="shadergraph",effect.shaderProgram,pass,uniform);
        Value type(context_,JS_GetPropertyStr(context_,entry,"valueType"));
        constexpr const char* names[]{"float","int","bool","vec2","vec3","vec4"};
        std::array<double,4> initial{};
        if(!binding||!equals(type.value,names[unsigned(binding->type)])||
           !shaderValue(entry,"initial",binding->type,initial)||initial!=binding->value)
            return fail("Shader binding does not match immutable program metadata");
        target={{layer,index,pass,uniform},binding->type,false};
        return true;
    }
    bool materialTargets(JSValueConst scripting,JSValueConst objects,uint32_t objectCount,
                         ShaderAdmissions& candidates){
        using namespace liveshell_source_shader;
        Value records(context_,JS_GetPropertyStr(context_,scripting,"materials"));
        if(JS_IsUndefined(records.value))return true;
        if(!allowShaderMaterialProperties_)return fail("Material properties require source schema 39");
        uint32_t count;
        if(!length(records.value,1024,count))return false;
        std::set<std::tuple<int,int,int>> passes;
        for(uint32_t index=0;index<count;++index){
            Value entry(context_,JS_GetPropertyUint32(context_,records.value,index));
            int node,recordNode,layer,effect,pass;
            if(!exactIndex(entry.value,"node",0,int(objectCount)-1,node)||node>=int(scene_.nodes.size()))
                return fail("Invalid shader material owner node");
            Value object(context_,JS_GetPropertyUint32(context_,objects,node));
            if(!exactIndex(object.value,"node",node,node,recordNode)||
               !exactIndex(object.value,"nativeLayer",0,int(scene_.layers.size())-1,layer))return false;
            const auto& native=scene_.layers[layer];
            if(native.node!=node||!exactIndex(entry.value,"effect",0,int(native.effects.size())-1,effect)||
               !exactIndex(entry.value,"pass",0,maxGraphPasses-1,pass))
                return fail("Invalid shader material layer or pass");
            if(!passes.emplace(layer,effect,pass).second)return fail("Duplicate shader material pass");
            Value properties(context_,JS_GetPropertyStr(context_,entry.value,"properties"));
            uint32_t propertyCount;
            if(!length(properties.value,maxUniforms,propertyCount))return false;
            if(!propertyCount)return fail("Empty shader material properties");
            std::set<std::string> aliases;
            for(uint32_t at=0;at<propertyCount;++at){
                Value property(context_,JS_GetPropertyUint32(context_,properties.value,at));
                Value name(context_,JS_GetPropertyStr(context_,property.value,"name"));
                int nameSize;
                if(!JS_IsString(name.value)||!exactIndex(name.value,"length",1,128,nameSize))
                    return fail("Invalid shader material property name");
                size_t bytes;
                const char* text=JS_ToCStringLen(context_,&bytes,name.value);
                if(!text)return false;
                const std::string alias(text,bytes);JS_FreeCString(context_,text);
                if(alias=="getAnimation"||alias=="constructor"||alias=="prototype"||alias=="__proto__"||
                   !aliases.insert(alias).second)return fail("Reserved or duplicate shader material property");
                ShaderTarget target{};
                if(!shaderTarget(property.value,native.effects[effect],layer,effect,pass,target))return false;
                Value linked(context_,JS_GetPropertyStr(context_,property.value,"linked"));
                if(!JS_IsUndefined(linked.value)&&(!JS_IsBool(linked.value)||
                   (JS_ToBool(context_,linked.value)&&components(target.type)<2)))
                    return fail("Invalid linked shader material property");
                candidates.try_emplace(target.slot,ShaderAdmission{target.type,0});
            }
        }
        return true;
    }
    bool effectTargets(JSValueConst source,JSValueConst scripting){
        std::vector<std::pair<int,int>> candidate,candidateGradients;
        std::vector<std::array<bool,liveshell_source_shader::maxLayerEffects>> candidateBlends(allowBlendTargets_?scene_.layers.size():0);
        ShaderAdmissions candidateShaders;
        std::set<std::pair<int,int>> visibilitySlots;
        std::set<std::pair<int,int>> shakeTimelines;
        Value objects(context_,JS_GetPropertyStr(context_,scripting,"objects"));uint32_t objectCount;
        if(!length(objects.value,512,objectCount))return false;
        for(const char* key:{"bindings","users","animations"}){
            Value entries(context_,JS_GetPropertyStr(context_,scripting,key));uint32_t count;
            const bool users=std::strcmp(key,"users")==0;
            const bool timelines=std::strcmp(key,"animations")==0;
            if(JS_IsUndefined(entries.value)&&(users||timelines))continue;
            if(!length(entries.value,users?3072:512,count))return false;
            for(uint32_t i=0;i<count;i++){
                Value entry(context_,JS_GetPropertyUint32(context_,entries.value,i));
                Value owner(context_,JS_GetPropertyStr(context_,entry.value,"owner"));
                if(equals(owner.value,"layer")||(timelines&&JS_IsUndefined(owner.value)))continue;
                if(equals(owner.value,"particle")){
                    int node,layer;
                    if(!allowParticleAppearance_||timelines||
                       !exactIndex(entry.value,"node",0,int(objectCount)-1,node))return fail("Invalid particle appearance target");
                    Value object(context_,JS_GetPropertyUint32(context_,objects.value,node));
                    if(!exactIndex(object.value,"nativeLayer",0,int(scene_.layers.size())-1,layer))
                        return fail("Particle appearance requires a retained particle layer");
                    const auto& native=scene_.layers[layer];
                    const auto& controls=native.particleControls;
                    Value property(context_,JS_GetPropertyStr(context_,entry.value,"property"));
                    if(native.node!=node||!controls||
                       !((equals(property.value,"size")&&controls->size)||
                         (equals(property.value,"colorn")&&controls->colorn)||
                         (allowParticleTiming_&&equals(property.value,"rate")&&controls->rate)||
                         (allowParticleTiming_&&equals(property.value,"lifetime")&&controls->lifetime)))
                        return fail("Particle appearance target is undeclared");
                    continue;
                }
                if(!equals(owner.value,"effect"))return fail("Invalid SceneScript target owner");
                if(!allowEffectTargets_)return fail("Effect targets require source schema permission");
                Value property(context_,JS_GetPropertyStr(context_,entry.value,"property"));
                const bool alphaTarget=equals(property.value,"alpha");
                const bool blendTarget=equals(property.value,"multiply");
                const bool effectVisibility=equals(property.value,"effectVisible");
                const bool shader=equals(property.value,"shaderUniform");
                const bool shake=equals(property.value,"shakeStrength");
                const bool tint=equals(property.value,"tintColor")||equals(property.value,"tintAlpha");
                if(tint&&!allowTintBindings_)return fail("Tint targets require schema 119");
                if(blendTarget&&!allowBlendTargets_)return fail("Blend targets require source schema permission");
                if(shake&&(!timelines||!allowShakeTimelines_))return fail("Shake strength timelines require schema 137");
                if(timelines&&!shake&&(!allowShaderTimelines_||!shader))return fail("Effect timelines require schema 36 shader uniforms");
                if(shader&&(!allowShaderTargets_||users))return fail("Shader uniforms require a script or timeline binding");
                if(effectVisibility&&(!allowEffectVisibility_||timelines||(users&&!allowEffectVisibilityUsers_)))
                    return fail("Effect visibility requires a supported binding and source schema");
                if(!alphaTarget&&!blendTarget&&!shader&&!effectVisibility&&!tint&&!shake){
                    const bool visibility=equals(property.value,"visible");
                    if(!allowGradientTargets_||
                       (visibility?(!allowGradientVisibility_||!users):!gradientProperty(property.value)))
                        return fail("Unsupported SceneScript effect property for source schema");
                }
                int node,layer,effect,recordNode;
                if(!exactIndex(entry.value,"node",0,static_cast<int>(objectCount)-1,node)||node>=static_cast<int>(scene_.nodes.size()))return fail("Invalid effect owner node");
                Value object(context_,JS_GetPropertyUint32(context_,objects.value,node));
                if(!exactIndex(object.value,"node",node,node,recordNode)||!exactIndex(object.value,"nativeLayer",0,static_cast<int>(scene_.layers.size())-1,layer))return false;
                const auto& native=scene_.layers[layer];
                if(native.node!=node||native.effects.size()>liveshell_source_shader::maxLayerEffects||!exactIndex(entry.value,"effect",0,static_cast<int>(native.effects.size())-1,effect))return fail("Invalid effect native layer/slot");
                const auto& e=native.effects[effect];
                Value sourceLayers(context_,JS_GetPropertyStr(context_,source,"layers"));uint32_t sourceCount;
                if(!length(sourceLayers.value,scene_.layerLimit(),sourceCount)||sourceCount!=scene_.layers.size())return fail("Effect source layer count mismatch");
                Value sourceLayer(context_,JS_GetPropertyUint32(context_,sourceLayers.value,layer));
                Value sourceEffects(context_,JS_GetPropertyStr(context_,sourceLayer.value,"effects"));uint32_t effectCount;
                if(!length(sourceEffects.value,liveshell_source_shader::maxLayerEffects,effectCount)||effectCount!=native.effects.size())return fail("Effect source slot count mismatch");
                Value sourceEffect(context_,JS_GetPropertyUint32(context_,sourceEffects.value,effect));
                Value type(context_,JS_GetPropertyStr(context_,sourceEffect.value,"type"));
                if(shake){
                    if(e.type!="shake"||!equals(type.value,"shake")||!shakeTimelines.emplace(layer,effect).second)
                        return fail("Shake strength timeline requires a distinct retained Shake slot");
                    continue;
                }
                if(tint){
                    if(!e.scriptEffect||!e.tint||e.type!="tint"||!equals(type.value,"tint")||!liveshell_tint::valid(*e.tint))
                        return fail("Tint target requires a retained named Tint effect");
                    continue;
                }
                if(effectVisibility){
                    if(!e.scriptEffect||!equals(type.value,e.type.c_str()))
                        return fail("Effect visibility requires a retained named-effect slot");
                    if(allowEffectVisibilityUsers_&&!visibilitySlots.emplace(layer,effect).second)
                        return fail("Duplicate effect visibility binding");
                    if(users){
                        if(e.type=="blur"){
                            if(!allowBlurVisibility_)return fail("Blur visibility settings require schema 121");
                        }else if(e.type=="foliagesway"||e.type=="waterflow"||e.type=="godrays"){
                            if(!allowStockVisibility_)return fail("Stock effect visibility settings require schema 132");
                        }else if(e.type=="sourceshader"||e.type=="shadergraph"){
                            if(!allowSourceVisibility_)return fail("Source shader visibility settings require schema 136");
                            if(e.shaderProgram<0)return fail("Source shader visibility requires a retained shader program or graph");
                        }else if(e.type!="tint"&&e.type!="waterripple")
                            return fail("Effect visibility setting requires a supported named effect");
                        Value setting(context_,JS_GetPropertyStr(context_,entry.value,"setting"));
                        Value saved(context_,JS_GetPropertyStr(context_,setting.value,"value"));
                        if(!JS_IsBool(saved.value)||(JS_ToBool(context_,saved.value)>0)!=e.scriptVisible)
                            return fail("Effect visibility setting and saved slot state disagree");
                    }
                    continue;
                }
                if(shader){
                    ShaderTarget target{};
                    int pass;
                    if(!exactIndex(entry.value,"pass",0,liveshell_source_shader::maxGraphPasses-1,pass)||
                       !shaderTarget(entry.value,e,layer,effect,pass,target))return false;
                    if(timelines&&(target.type==liveshell_source_shader::Type::Int||target.type==liveshell_source_shader::Type::Bool))
                        return fail("Shader timelines require continuous uniform values");
                    constexpr unsigned scriptSource=1,timelineSource=2;
                    const unsigned sourceKind=timelines?timelineSource:scriptSource;
                    auto [it,inserted]=candidateShaders.try_emplace(target.slot,ShaderAdmission{target.type,sourceKind});
                    if(!inserted){
                        if(!allowSharedShaderTimelines_||(it->second.sources&sourceKind))
                            return fail("Duplicate shader uniform bindings");
                        it->second.sources|=sourceKind;
                    }
                    continue;
                }
                if(blendTarget){
                    Value multiply(context_,JS_GetPropertyStr(context_,sourceEffect.value,"multiply"));
                    double initial;
                    if(!equals(type.value,"textureblend")||e.type!="textureblend"||
                        !e.textureBlend||!JS_IsNumber(multiply.value)||
                        JS_ToFloat64(context_,&initial,multiply.value)<0||initial!=e.textureBlend->multiply)
                        return fail("Effect target requires a Blend multiplier");
                    candidateBlends[layer][effect]=true;
                    continue;
                }
                if(!alphaTarget){
                    if(!equals(type.value,"gradientcolor")||e.type!="gradientcolor"||
                       !e.gradientColor||!liveshell_gradient_color::valid(*e.gradientColor))
                        return fail("Effect target requires a Gradient Color control");
                    candidateGradients.emplace_back(layer,effect);
                    continue;
                }
                if(!unmaskedOpacity(e)||!std::isfinite(e.alpha)||std::abs(e.alpha)>1e9)return fail("Effect target requires unmasked opacity alpha");
                Value mask(context_,JS_GetPropertyStr(context_,sourceEffect.value,"mask"));
                Value frames(context_,JS_GetPropertyStr(context_,sourceEffect.value,"maskFrames"));
                if(!equals(type.value,"opacity"))return fail("Effect source kind mismatch");
                if(!JS_IsUndefined(mask.value)){int m;if(!exactIndex(sourceEffect.value,"mask",-1,-1,m))return fail("Effect source mask unsupported");}
                uint32_t frameCount;if(!JS_IsUndefined(frames.value)&&!length(frames.value,0,frameCount))return fail("Effect source mask frames unsupported");
                Value alpha(context_,JS_GetPropertyStr(context_,sourceEffect.value,"alpha"));double initial=1;
                if(!JS_IsUndefined(alpha.value)&&(!JS_IsNumber(alpha.value)||JS_ToFloat64(context_,&initial,alpha.value)<0||!std::isfinite(initial)||std::abs(initial)>1e9))return fail("Invalid effect initial alpha");
                if(initial!=e.alpha)return fail("Effect source/native alpha mismatch");
                candidate.emplace_back(layer,effect);
            }
        }
        if(!materialTargets(scripting,objects.value,objectCount,candidateShaders))return false;
        targetedEffects_.swap(candidate);
        targetedGradients_.swap(candidateGradients);
        targetedShakeTimelines_.swap(shakeTimelines);
        blendTargets_.swap(candidateBlends);
        std::pair<int,int> last{-1,-1};std::size_t effectUniforms=0,requiredCount=0;
        std::vector<ShaderTarget> uniqueShaders;
        uniqueShaders.reserve(candidateShaders.size());
        for(const auto& [slot,admission]:candidateShaders){
            const std::pair<int,int> effect{std::get<0>(slot),std::get<1>(slot)};
            if(effect!=last){last=effect;effectUniforms=0;}
            const bool required=admission.sources!=0;
            if(required){
                if(++effectUniforms>liveshell_source_shader::maxOverrides)return fail("Excessive shader uniform bindings");
                ++requiredCount;
            }
            uniqueShaders.push_back({slot,admission.type,required});
        }
        shaderTargets_.swap(uniqueShaders);
        requiredShaderCount_=requiredCount;
        return true;
    }
    bool textTargets(JSValueConst scripting,bool scriptTextAllowed){
        Value objects(context_,JS_GetPropertyStr(context_,scripting,"objects"));uint32_t objectCount;
        if(!length(objects.value,512,objectCount))return false;
        std::vector<bool> scriptText(objectCount);
        for(uint32_t i=0;i<objectCount;++i){
            Value object(context_,JS_GetPropertyUint32(context_,objects.value,i));
            Value value(context_,JS_GetPropertyStr(context_,object.value,"scriptText"));
            if(JS_IsException(value.value))return false;
            if(JS_IsUndefined(value.value))continue;
            int layer;
            if(!scriptTextAllowed||!JS_IsString(value.value)||
               !index(object.value,"nativeLayer",-1,-1,layer))return fail("Invalid script-only text layer");
            size_t bytes;
            const char* text=JS_ToCStringLen(context_,&bytes,value.value);
            if(!text)return false;
            JS_FreeCString(context_,text);
            if(bytes>2048)return fail("Script-only text exceeds its limit");
            scriptText[i]=true;
        }
        for(const char* key:{"bindings","users"}){
            Value entries(context_,JS_GetPropertyStr(context_,scripting,key));uint32_t count;
            if(JS_IsUndefined(entries.value)&&std::strcmp(key,"users")==0)continue;
            if(!length(entries.value,std::strcmp(key,"users")==0?3072:512,count))return false;
            for(uint32_t i=0;i<count;i++){
                Value entry(context_,JS_GetPropertyUint32(context_,entries.value,i));
                Value property(context_,JS_GetPropertyStr(context_,entry.value,"property"));
                if(JS_IsException(property.value))return false;
                if(!JS_IsString(property.value))continue;
                size_t bytes=0;const char* name=JS_ToCStringLen(context_,&bytes,property.value);
                if(!name)return false;
                const bool isText=bytes==4&&std::memcmp(name,"text",4)==0;JS_FreeCString(context_,name);
                if(!isText)continue;
                int node,layer;
                if(!index(entry.value,"node",0,static_cast<int>(objectCount)-1,node)||node>=static_cast<int>(scene_.nodes.size()))return fail("Invalid text binding node");
                if(scriptText[node])continue;
                Value object(context_,JS_GetPropertyUint32(context_,objects.value,node));
                if(!index(object.value,"nativeLayer",0,static_cast<int>(scene_.layers.size())-1,layer))return false;
                if(scene_.layers[layer].node!=node||scene_.layers[layer].font<0)return fail("Text binding requires a font-backed native layer");
            }
        }
        return true;
    }
    bool synchronize(){
        Value snapshot(context_,call("__ls_scene_values"));if(JS_IsException(snapshot.value))return false;
        Value objects(context_,JS_GetPropertyStr(context_,snapshot.value,"objects"));uint32_t count;
        if(!length(objects.value,512,count)||count!=scene_.nodes.size())return fail("SceneScript node count mismatch");
        auto nodes=scene_.nodes;auto layers=scene_.layers;
        bool missingTextGlyph=false;
        std::vector<std::array<bool,liveshell_source_shader::maxLayerEffects>> seenEffects(layers.size());
        std::vector<std::array<bool,liveshell_source_shader::maxLayerEffects>> seenGradients(allowGradientTargets_?layers.size():0);
        auto pendingBlends=blendTargets_;
        auto pendingShake=targetedShakeTimelines_;
        std::vector<bool> seenShaders(shaderTargets_.size());
        std::size_t seenRequiredShaders=0;
        if(!shaderTargets_.empty())
            for(auto& layer:layers)for(auto& effect:layer.effects)effect.shaderUniforms.clear();
        for(uint32_t i=0;i<count;i++){
            Value object(context_,JS_GetPropertyUint32(context_,objects.value,i));int node,layer;
            if(!index(object.value,"node",0,static_cast<int>(count)-1,node)||node!=static_cast<int>(i))return fail("SceneScript node order mismatch");
            auto& n=nodes[i];
            if(!index(object.value,"parent",-1,static_cast<int>(count)-1,n.parent)||
               !number(object.value,"x",n.x)||!number(object.value,"y",n.y)||
               !number(object.value,"scaleX",n.scaleX)||!number(object.value,"scaleY",n.scaleY)||!number(object.value,"angle",n.angle))return false;
            Value planar(context_,JS_GetPropertyStr(context_,object.value,"planarProjection"));
            if(!JS_IsBool(planar.value))return fail("Invalid SceneScript planar projection");
            n.planarProjection=JS_ToBool(context_,planar.value)>0;
            Value visible(context_,JS_GetPropertyStr(context_,object.value,"visible"));
            if(!JS_IsBool(visible.value))return fail("Invalid SceneScript visibility");n.visible=JS_ToBool(context_,visible.value)>0;
            if(allowLayerParallax_){
                Value depth(context_,JS_GetPropertyStr(context_,object.value,"parallaxDepth"));
                if(!JS_IsUndefined(depth.value)){
                    liveshell_parallax::Point point{};
                    uint32_t components;
                    if(!length(depth.value,point.size(),components)||components!=point.size())
                        return fail("Invalid SceneScript parallax depth");
                    for(uint32_t at=0;at<components;++at){
                        Value component(context_,JS_GetPropertyUint32(context_,depth.value,at));
                        if(!JS_IsNumber(component.value)||JS_ToFloat64(context_,&point[at],component.value)<0)
                            return fail("Invalid SceneScript parallax depth");
                    }
                    if(!liveshell_parallax::validDepth(point))return fail("Invalid SceneScript parallax depth");
                    n.parallaxDepth=point;
                }
            }
            if(!index(object.value,"nativeLayer",-1,static_cast<int>(layers.size())-1,layer))return false;
            if(layer>=0){
                if(layers[layer].node!=node)return fail("SceneScript layer mapping mismatch");
                if(!number(object.value,"alpha",layers[layer].alpha)||!vector(object.value,"color",layers[layer].color))return false;
                if(layers[layer].font>=0){
                    std::string nextText;
                    if(!text(object.value,"text",nextText))return false;
                    Value anchor(context_,JS_GetPropertyStr(context_,object.value,"textAnchor"));
                    if(!JS_IsString(anchor.value))return fail("Invalid SceneScript text anchor");
                    size_t anchorLength=0;
                    const char* anchorName=JS_ToCStringLen(context_,&anchorLength,anchor.value);
                    if(!anchorName)return false;
                    const bool anchorValid=liveshell_text::parseAnchor(
                        {anchorName,anchorLength},layers[layer].textAnchor);
                    JS_FreeCString(context_,anchorName);
                    if(!anchorValid)return fail("Invalid SceneScript text anchor");
                    int font=layers[layer].font;
                    if(allowFontAssets_){
                        if(!exactIndex(object.value,"font",0,static_cast<int>(scene_.fonts.size())-1,font))return false;
                    }
                    const bool changed=font!=layers[layer].font||nextText!=layers[layer].text;
                    if(scene_.unicodeText&&changed&&!liveshell_text::hasGlyphs(scene_.fonts[font].view(),nextText.data(),nextText.size(),true))
                        missingTextGlyph=true;
                    else {
                        layers[layer].text=std::move(nextText);
                        layers[layer].font=font;
                        layers[layer].asset=scene_.fonts[font].asset;
                    }
                }else if(!noText(object.value))return false;
            }else if(!noText(object.value))return false;
            {
                Value appearance(context_,JS_GetPropertyStr(context_,object.value,"particleControls"));
                const bool declared=layer>=0&&layers[layer].particleControls.has_value();
                if(declared!=!JS_IsUndefined(appearance.value)||JS_IsException(appearance.value))
                    return fail("Unexpected SceneScript particle appearance projection");
                if(declared){
                    liveshell_particle2d::InstanceControls next;
                    const auto& current=*layers[layer].particleControls;
                    if(!allowParticleAppearance_||!liveshell_particle_content::readControls(context_,appearance.value,next,allowParticleTiming_,
                                                                                           layers[layer].particleRateCeiling)||
                       next.size.has_value()!=current.size.has_value()||next.colorn.has_value()!=current.colorn.has_value()||
                       next.rate.has_value()!=current.rate.has_value()||next.lifetime.has_value()!=current.lifetime.has_value())
                        return fail("Invalid SceneScript particle appearance projection");
                    layers[layer].particleControls=next;
                }
            }
            Value textureFrame(context_,JS_GetPropertyStr(context_,object.value,"textureFrame"));
            if(JS_IsException(textureFrame.value))return false;
            if(JS_IsUndefined(textureFrame.value)){
                if(layer>=0)layers[layer].textureFrame=-1;
            }else {
                double frame;
                if(layer<0||!JS_IsNumber(textureFrame.value)||JS_ToFloat64(context_,&frame,textureFrame.value)<0||
                    !(frame>=0&&frame<double(layers[layer].frames.size())&&frame==std::floor(frame)))
                    return fail("Invalid SceneScript texture frame");
                layers[layer].textureFrame=int(frame);
            }
            Value effects(context_,JS_GetPropertyStr(context_,object.value,"effectAlphas"));uint32_t effectCount;
            if(!length(effects.value,liveshell_source_shader::maxLayerEffects,effectCount))return false;
            if((!allowEffectTargets_||layer<0)&&effectCount)return fail("Unexpected effect alpha projection");
            for(uint32_t at=0;at<effectCount;at++){
                Value projected(context_,JS_GetPropertyUint32(context_,effects.value,at));int effect;
                if(!exactIndex(projected.value,"effect",0,static_cast<int>(layers[layer].effects.size())-1,effect)||effect>=liveshell_source_shader::maxLayerEffects)return fail("Invalid projected effect slot");
                if(seenEffects[layer][effect]||!unmaskedOpacity(layers[layer].effects[effect]))return fail("Unsupported/duplicate effect alpha projection");
                Value alpha(context_,JS_GetPropertyStr(context_,projected.value,"alpha"));
                double scalar;
                if(!JS_IsNumber(alpha.value)||JS_ToFloat64(context_,&scalar,alpha.value)<0||!std::isfinite(scalar)||std::abs(scalar)>1e9)return fail("Invalid projected effect alpha");
                layers[layer].effects[effect].alpha=scalar;
                seenEffects[layer][effect]=true;
            }
            Value gradients(context_,JS_GetPropertyStr(context_,object.value,"effectGradients"));
            uint32_t gradientCount=0;
            if((allowGradientTargets_||!JS_IsUndefined(gradients.value))&&
               !length(gradients.value,liveshell_source_shader::maxLayerEffects,gradientCount))return false;
            if((!allowGradientTargets_||layer<0)&&gradientCount)return fail("Unexpected Gradient Color projection");
            for(uint32_t at=0;at<gradientCount;at++){
                Value projected(context_,JS_GetPropertyUint32(context_,gradients.value,at));
                int effect;
                if(!exactIndex(projected.value,"effect",0,static_cast<int>(layers[layer].effects.size())-1,effect)||
                   effect>=liveshell_source_shader::maxLayerEffects)return fail("Invalid projected Gradient Color slot");
                auto& target=layers[layer].effects[effect];
                if(seenGradients[layer][effect]||target.type!="gradientcolor"||!target.gradientColor)
                    return fail("Unsupported or duplicate Gradient Color projection");
                if(!gradientProjection(projected.value,*target.gradientColor))return false;
                if(allowGradientVisibility_){
                    Value enabled(context_,JS_GetPropertyStr(context_,projected.value,"visible"));
                    if(!JS_IsBool(enabled.value))return fail("Invalid projected Gradient Color visibility");
                    target.gradientVisible=JS_ToBool(context_,enabled.value)>0;
                }
                seenGradients[layer][effect]=true;
            }
            Value visibility(context_,JS_GetPropertyStr(context_,object.value,"effectVisibility"));
            uint32_t visibilityCount=0;
            if(!JS_IsUndefined(visibility.value)&&!length(visibility.value,liveshell_source_shader::maxLayerEffects,visibilityCount))return false;
            if((!allowNamedEffects_||layer<0)&&visibilityCount)return fail("Unexpected named effect projection");
            if(layer>=0){
                auto& source=layers[layer].effects;
                std::array<bool,liveshell_source_shader::maxLayerEffects> seen{};
                for(uint32_t at=0;at<visibilityCount;++at){
                    Value projected(context_,JS_GetPropertyUint32(context_,visibility.value,at));
                    int effect;
                    if(!exactIndex(projected.value,"effect",0,int(source.size())-1,effect)||effect>=liveshell_source_shader::maxLayerEffects||
                       !source[effect].scriptEffect||seen[effect])return fail("Unexpected or duplicate named effect slot");
                    Value enabled(context_,JS_GetPropertyStr(context_,projected.value,"visible"));
                    if(!JS_IsBool(enabled.value))return fail("Invalid named effect visibility");
                    source[effect].scriptVisible=JS_ToBool(context_,enabled.value)>0;
                    Value tint(context_,JS_GetPropertyStr(context_,projected.value,"tint"));
                    if(source[effect].tint){
                        auto& params=*source[effect].tint;
                        if(!JS_IsObject(tint.value)||!vector(tint.value,"color",params.color)||
                           !number(tint.value,"alpha",params.opacity)||!liveshell_tint::valid(params))
                            return fail("Invalid named Tint material projection");
                    }else if(!JS_IsUndefined(tint.value))return fail("Unexpected named Tint material projection");
                    seen[effect]=true;
                }
                for(std::size_t effect=0;effect<source.size();++effect)
                    if(source[effect].scriptEffect&&!seen[effect])return fail("Missing named effect projection");
            }
            Value blends(context_,JS_GetPropertyStr(context_,object.value,"blendMultipliers"));
            uint32_t blendCount=0;
            if((allowBlendTargets_||!JS_IsUndefined(blends.value))&&
               !length(blends.value,liveshell_source_shader::maxLayerEffects,blendCount))return false;
            if((!allowBlendTargets_||layer<0)&&blendCount)return fail("Unexpected Blend projection");
            for(uint32_t at=0;at<blendCount;++at){
                Value projected(context_,JS_GetPropertyUint32(context_,blends.value,at));
                int effect;
                if(!exactIndex(projected.value,"effect",0,static_cast<int>(layers[layer].effects.size())-1,effect)||
                   effect>=liveshell_source_shader::maxLayerEffects||!pendingBlends[layer][effect])return fail("Unexpected or duplicate Blend projection slot");
                auto& blend=*layers[layer].effects[effect].textureBlend;
                Value multiply(context_,JS_GetPropertyStr(context_,projected.value,"multiply"));
                if(!JS_IsNumber(multiply.value)||JS_ToFloat64(context_,&blend.multiply,multiply.value)<0||
                   !liveshell_texture_blend::valid(blend))
                    return fail("Invalid projected Blend multiplier");
                pendingBlends[layer][effect]=false;
            }
            Value shakeStrengths(context_,JS_GetPropertyStr(context_,object.value,"effectShakeStrengths"));
            uint32_t shakeCount=0;
            if(!JS_IsUndefined(shakeStrengths.value)&&
               !length(shakeStrengths.value,liveshell_source_shader::maxLayerEffects,shakeCount))return false;
            if((!allowShakeTimelines_||layer<0)&&shakeCount)return fail("Unexpected Shake strength projection");
            for(uint32_t at=0;at<shakeCount;++at){
                Value projected(context_,JS_GetPropertyUint32(context_,shakeStrengths.value,at));
                int effect;
                if(!exactIndex(projected.value,"effect",0,int(layers[layer].effects.size())-1,effect)||
                   !pendingShake.erase({layer,effect}))return fail("Unexpected or duplicate Shake strength projection");
                auto& shake=layers[layer].effects[effect].shake;
                if(!number(projected.value,"strength",shake.strength)||!liveshell_shake::prepare(shake))
                    return fail("Invalid projected Shake strength");
            }
            Value shaders(context_,JS_GetPropertyStr(context_,object.value,"shaderUniforms"));
            uint32_t shaderCount=0;
            if((allowShaderTargets_||!JS_IsUndefined(shaders.value))&&
               !length(shaders.value,16*liveshell_source_shader::maxOverrides,shaderCount))return false;
            if((!allowShaderTargets_||layer<0)&&shaderCount)return fail("Unexpected shader uniform projection");
            for(uint32_t at=0;at<shaderCount;++at){
                using namespace liveshell_source_shader;
                Value projected(context_,JS_GetPropertyUint32(context_,shaders.value,at));
                int effect,pass,uniform;
                if(!exactIndex(projected.value,"effect",0,int(layers[layer].effects.size())-1,effect)||
                   !exactIndex(projected.value,"pass",0,maxGraphPasses-1,pass)||
                   !exactIndex(projected.value,"uniform",0,int(maxUniforms)-1,uniform))return false;
                const ShaderSlot slot{layer,effect,pass,uniform};
                const auto target=std::lower_bound(shaderTargets_.begin(),shaderTargets_.end(),slot,
                    [](const ShaderTarget& target,const ShaderSlot& key){return target.slot<key;});
                if(target==shaderTargets_.end()||target->slot!=slot||seenShaders[target-shaderTargets_.begin()])
                    return fail("Unexpected or duplicate shader uniform projection slot");
                UniformOverride result{pass,uniform,target->type,{}};
                if(!shaderValue(projected.value,"value",target->type,result.value))return false;
                auto& overrides=layers[layer].effects[effect].shaderUniforms;
                if(overrides.size()>=maxOverrides)return fail("Excessive projected shader uniform overrides");
                overrides.push_back(result);
                seenShaders[target-shaderTargets_.begin()]=true;
                seenRequiredShaders+=target->required;
            }
        }
        for(const auto& target:targetedEffects_)if(!seenEffects[target.first][target.second])return fail("Missing bound effect alpha projection");
        for(const auto& target:targetedGradients_)if(!seenGradients[target.first][target.second])return fail("Missing bound Gradient Color projection");
        if(!pendingShake.empty())return fail("Missing Shake strength projection");
        for(const auto& pending:pendingBlends)
            if(std::any_of(pending.begin(),pending.end(),[](bool bound){return bound;}))
                return fail("Missing bound Blend projection");
        if(seenRequiredShaders!=requiredShaderCount_)
            return fail("Missing bound shader uniform projection");
        Value order(context_,JS_GetPropertyStr(context_,snapshot.value,"drawOrder"));
        if(JS_IsException(order.value))return false;
        std::vector<std::uint32_t> drawOrder;
        if(!JS_IsUndefined(order.value)){
            std::uint32_t count;
            if(!length(order.value,scene_.layerLimit(),count)||count!=layers.size())return fail("Invalid SceneScript draw order length");
            drawOrder.reserve(count);
            for(std::uint32_t i=0;i<count;i++){
                Value entry(context_,JS_GetPropertyUint32(context_,order.value,i));double index;
                if(!JS_IsNumber(entry.value)||JS_ToFloat64(context_,&index,entry.value)<0||
                    !(index>=0&&index<count&&index==std::floor(index)))return fail("Invalid SceneScript draw order index");
                drawOrder.push_back(std::uint32_t(index));
            }
            if(!liveshell_layers::validDrawOrder(drawOrder,layers.size()))return fail("Invalid SceneScript draw order permutation");
        }
        std::array<double,3> clear;
        if(!vector(snapshot.value,"clearcolor",clear))return false;
        Value camera(context_,JS_GetPropertyStr(context_,snapshot.value,"camera"));double cameraX,cameraY,cameraAngle;
        if(!number(camera.value,"x",cameraX)||!number(camera.value,"y",cameraY)||!number(camera.value,"angle",cameraAngle))return false;
        auto cameraShake=scene_.cameraShake;
        if(cameraShake){
            Value shake(context_,JS_GetPropertyStr(context_,snapshot.value,"cameraShake"));
            Value enabled(context_,JS_GetPropertyStr(context_,shake.value,"enabled"));
            if(!JS_IsBool(enabled.value)||
                !number(shake.value,"amplitude",cameraShake->amplitude)||
                !number(shake.value,"roughness",cameraShake->roughness)||
                !number(shake.value,"speed",cameraShake->speed)||!liveshell_camera_shake::valid(*cameraShake))
                return fail("Invalid SceneScript camera shake");
            cameraShake->enabled=JS_ToBool(context_,enabled.value)>0;
        }
        Value warnings(context_,JS_GetPropertyStr(context_,snapshot.value,"warnings"));uint32_t warningCount;
        if(!length(warnings.value,16,warningCount))return false;
        std::string note;
        if(skippedShaderModule_)note=allowSharedShaderTimelines_?
            "A shader script could not start. Its uniform uses the authored timeline or saved value.":
            "A shader script could not start. Its uniform retains the saved value.";
        if(missingTextGlyph){
            if(!note.empty())note+="; ";
            note+="SceneScript text used glyphs outside its atlas. The previous text is retained.";
        }
        if(std::any_of(nodes.begin(),nodes.end(),[](const auto& node){return !node.planarProjection;})&&
           std::any_of(layers.begin(),layers.end(),[&](const auto& layer){
                if(!liveshell_layers::compositionLayer(layer)||layer.shaderCapture>=0)return false;
                int at=layer.node;
                for(size_t depth=0;at>=0&&depth<nodes.size();++depth,at=nodes[at].parent)
                    if(!nodes[at].planarProjection)return true;
                return false;
           })){
            if(!note.empty())note+="; ";
            note+="Composition capture hidden while its transform chain is out of plane";
        }
        for(uint32_t i=0;i<warningCount;i++){
            Value warning(context_,JS_GetPropertyUint32(context_,warnings.value,i));
            const char* text=JS_ToCString(context_,warning.value);if(!text)return false;
            if(!note.empty())note+="; ";note+=text;JS_FreeCString(context_,text);
        }
        if(note.size()>400)note.resize(400);
        // No fallible validation/allocation follows this native-state commit.
        scene_.nodes.swap(nodes);scene_.layers.swap(layers);scene_.drawOrder.swap(drawOrder);
        scene_.cameraX=cameraX;scene_.cameraY=cameraY;scene_.cameraAngle=cameraAngle;
        scene_.cameraShake=cameraShake;
        for(size_t i=0;i<3;i++)scene_.clearcolor[i]=clear[i];
        diagnostics_=std::move(note);
        return true;
    }
public:
    SceneRuntime(JSContext* context,liveshell_layers::Scene& scene,
                 const std::vector<liveshell_source_shader::Program>& programs,
                 const std::vector<liveshell_source_shader::Graph>& graphs):
        context_(context),scene_(scene),programs_(programs),graphs_(graphs),modules_(context),
        storageSnapshot_(context,JS_UNDEFINED),audioUpdate_(context,JS_UNDEFINED){}
    // The engine releases this runtime before disposing its QuickJS context.
    ~SceneRuntime()=default;
    bool load(JSValueConst sourceScene,int sourceVersion,const std::string& stored,bool& resetStorage,
        const liveshell_content::SceneMediaThumbnail* initialThumbnail){
        Value scripting(context_,JS_GetPropertyStr(context_,sourceScene,"scripting"));
        if(!JS_IsObject(scripting.value))return fail("Missing SceneScript configuration");
        allowEffectTargets_=sourceVersion>=12;
        allowGradientTargets_=sourceVersion>=22;
        allowGradientVisibility_=sourceVersion>=23;
        allowFontAssets_=sourceVersion>=29;
        allowBlendTargets_=sourceVersion>=30;
        allowShaderTargets_=sourceVersion>=35;
        allowShaderTimelines_=sourceVersion>=36;
        allowSharedShaderTimelines_=sourceVersion>=37;
        allowShaderMaterialProperties_=sourceVersion>=39;
        allowNamedEffects_=sourceVersion>=liveshell_content::namedEffectManifestVersion;
        allowEffectVisibility_=sourceVersion>=liveshell_content::effectVisibilityScriptManifestVersion;
        allowEffectVisibilityUsers_=sourceVersion>=liveshell_content::effectVisibilityUserManifestVersion;
        allowTintBindings_=sourceVersion>=liveshell_content::sceneTintBindingsManifestVersion;
        allowBlurVisibility_=sourceVersion>=liveshell_content::sceneBlurVisibilityManifestVersion;
        allowStockVisibility_=sourceVersion>=liveshell_content::sceneStockVisibilityManifestVersion;
        allowSourceVisibility_=sourceVersion>=liveshell_content::sceneSourceVisibilityManifestVersion;
        allowShakeTimelines_=sourceVersion>=liveshell_content::sceneShakeTimelineManifestVersion;
        allowParticleAppearance_=sourceVersion>=liveshell_content::sceneParticleAppearanceManifestVersion;
        allowParticleTiming_=sourceVersion>=liveshell_content::sceneParticleTimingManifestVersion;
        allowLayerParallax_=sourceVersion>=liveshell_content::sceneScriptParallaxManifestVersion&&bool(scene_.parallax);
        if(!effectTargets(sourceScene,scripting.value)||!textTargets(scripting.value,sourceVersion>=25))return false;
        if(!configureStorage(stored,resetStorage)||
            !evaluate(scenescript_math_boot,"scene-math.js")||
            !evaluate(scenescript_timeline_boot,"scene-timelines.js")||
            !evaluate(scenescript_host_boot,"scene-host.js")||!configureAudio())return false;
        Value permission(context_,JS_NewBool(context_,allowEffectTargets_));
        Value gradientPermission(context_,JS_NewBool(context_,allowGradientTargets_));
        Value visibilityPermission(context_,JS_NewBool(context_,allowGradientVisibility_));
        Value textures(context_,JS_NewArray(context_));
        if(JS_IsException(textures.value)||!textureAnimations(textures.value))return false;
        Value lifecycle(context_,JS_NewBool(context_,sourceVersion>=25));
        Value fontPermission(context_,JS_NewBool(context_,allowFontAssets_));
        Value blendPermission(context_,JS_NewBool(context_,allowBlendTargets_));
        Value shaderPermission(context_,JS_NewBool(context_,allowShaderTargets_));
        Value shaderTimelinePermission(context_,JS_NewBool(context_,allowShaderTimelines_));
        Value sharedShaderTimelinePermission(context_,JS_NewBool(context_,allowSharedShaderTimelines_));
        Value timelineEventPermission(context_,JS_NewBool(context_,sourceVersion>=38));
        Value materialPropertyPermission(context_,JS_NewBool(context_,allowShaderMaterialProperties_));
        Value namedEffectPermission(context_,JS_NewBool(context_,allowNamedEffects_));
        Value effectVisibilityPermission(context_,JS_NewBool(context_,allowEffectVisibility_));
        Value effectVisibilityUserPermission(context_,JS_NewBool(context_,allowEffectVisibilityUsers_));
        Value layerParallaxPermission(context_,JS_NewBool(context_,allowLayerParallax_));
        Value unicodeTextPermission(context_,JS_NewBool(context_,scene_.unicodeText));
        Value tintBindingPermission(context_,JS_NewBool(context_,allowTintBindings_));
        Value blurVisibilityPermission(context_,JS_NewBool(context_,allowBlurVisibility_));
        Value stockVisibilityPermission(context_,JS_NewBool(context_,allowStockVisibility_));
        Value sourceVisibilityPermission(context_,JS_NewBool(context_,allowSourceVisibility_));
        Value shakeTimelinePermission(context_,JS_NewBool(context_,allowShakeTimelines_));
        Value particleAppearancePermission(context_,JS_NewBool(context_,allowParticleAppearance_));
        Value particleTimingPermission(context_,JS_NewBool(context_,allowParticleTiming_));
        Value rateCeilingPermission(context_,JS_NewBool(context_,sourceVersion>=liveshell_content::sceneParticleRateCeilingManifestVersion));
        JSValueConst arguments[]={sourceScene,scripting.value,permission.value,gradientPermission.value,visibilityPermission.value,
            textures.value,lifecycle.value,fontPermission.value,blendPermission.value,shaderPermission.value,shaderTimelinePermission.value,
            sharedShaderTimelinePermission.value,timelineEventPermission.value,materialPropertyPermission.value,namedEffectPermission.value,
            effectVisibilityPermission.value,effectVisibilityUserPermission.value,layerParallaxPermission.value,unicodeTextPermission.value,
            tintBindingPermission.value,blurVisibilityPermission.value,stockVisibilityPermission.value,sourceVisibilityPermission.value,
            shakeTimelinePermission.value,particleAppearancePermission.value,particleTimingPermission.value,rateCeilingPermission.value};
        Value configured(context_,call("__ls_scene_configure",sizeof(arguments)/sizeof(*arguments),arguments));if(JS_IsException(configured.value))return false;
        Value global(context_,JS_GetGlobalObject(context_));
        Value builtins(context_,JS_GetPropertyStr(context_,global.value,"__ls_scene_math_modules"));
        std::string error;
        for(const char* name:{"WEMath","WEVector","WEColor"}){
            Value value(context_,JS_GetPropertyStr(context_,builtins.value,name));
            const char* text=JS_ToCString(context_,value.value);if(!text)return false;
            bool ok=modules_.add(name,text,error);JS_FreeCString(context_,text);
            if(!ok){JS_ThrowTypeError(context_,"%s",error.c_str());return false;}
        }
        Value sources(context_,JS_GetPropertyStr(context_,scripting.value,"modules"));uint32_t sourceCount;
        if(!length(sources.value,128,sourceCount))return false;
        size_t sourceBytes=0;
        for(uint32_t i=0;i<sourceCount;i++){
            Value source(context_,JS_GetPropertyUint32(context_,sources.value,i));
            Value name(context_,JS_GetPropertyStr(context_,source.value,"name")),code(context_,JS_GetPropertyStr(context_,source.value,"source"));
            size_t nameLength=0,codeLength=0;
            const char* nameText=JS_ToCStringLen(context_,&nameLength,name.value);if(!nameText)return false;
            const char* codeText=JS_ToCStringLen(context_,&codeLength,code.value);if(!codeText){JS_FreeCString(context_,nameText);return false;}
            sourceBytes+=codeLength;
            bool ok=sourceBytes<=2u*1024*1024&&modules_.add(std::string(nameText,nameLength),std::string(codeText,codeLength),error);
            JS_FreeCString(context_,nameText);JS_FreeCString(context_,codeText);
            if(!ok){JS_ThrowTypeError(context_,"%s",error.empty()?"SceneScript source total exceeded":error.c_str());return false;}
        }
        modules_.attach();
        Value bindings(context_,JS_GetPropertyStr(context_,scripting.value,"bindings"));uint32_t bindingCount;
        if(!length(bindings.value,512,bindingCount))return false;
        for(uint32_t i=0;i<bindingCount;i++){
            JSValue indexValue=JS_NewUint32(context_,i);
            Value prepared(context_,call("__ls_scene_prepare",1,&indexValue));if(JS_IsException(prepared.value))return false;
            Value binding(context_,JS_GetPropertyUint32(context_,bindings.value,i));
            Value name(context_,JS_GetPropertyStr(context_,binding.value,"module"));
            Value property(context_,JS_GetPropertyStr(context_,binding.value,"property"));
            const char* text=JS_ToCString(context_,name.value);if(!text)return false;
            Value module(context_,modules_.evaluate(text,i));JS_FreeCString(context_,text);
            if(JS_IsException(module.value)){
                if(!equals(property.value,"shaderUniform"))return false;
                Value exception(context_,JS_GetException(context_));
                if(!JS_IsError(context_,exception.value)){JS_Throw(context_,JS_DupValue(context_,exception.value));return false;}
                Value kind(context_,JS_GetPropertyStr(context_,exception.value,"name"));
                if(!equals(kind.value,"RangeError")&&!equals(kind.value,"TypeError")&&!equals(kind.value,"ReferenceError")){
                    JS_Throw(context_,JS_DupValue(context_,exception.value));return false;
                }
                module.value=JS_NewObject(context_);
                if(JS_IsException(module.value))return false;
                skippedShaderModule_=true;
            }
            JSValueConst registration[2]={indexValue,module.value};Value added(context_,call("__ls_scene_add",2,registration));if(JS_IsException(added.value))return false;
        }
        Value thumbnail(context_,initialThumbnail?mediaThumbnail(*initialThumbnail):JS_UNDEFINED);
        if(JS_IsException(thumbnail.value))return false;
        Value initialized(context_,call("__ls_scene_init",1,&thumbnail.value));
        if(JS_IsException(initialized.value))return false;
        if(JS_IsJobPending(JS_GetRuntime(context_)))return fail("Queued asynchronous SceneScript work is not implemented");
        initialized_=true;return synchronize();
    }
    bool tick(double seconds,const std::optional<liveshell_web_audio::Spectrum>& spectrum){
        if(spectrum&&!updateAudio(*spectrum))return false;
        JSValue time=JS_NewFloat64(context_,seconds);Value result(context_,call("__ls_scene_tick",1,&time));
        if(JS_IsException(result.value))return false;
        if(JS_IsJobPending(JS_GetRuntime(context_)))return fail("Queued asynchronous SceneScript work is not implemented");
        return synchronize();
    }
    bool applyUserProperties(const std::vector<std::pair<std::string,liveshell_content::SceneUserPropertyValue>>& updates){
        if(updates.size()>512)return fail("Too many scene user properties");
        Value changes(context_,JS_NewObject(context_));
        if(JS_IsException(changes.value))return false;
        std::set<std::string> names;
        for(const auto& [name,property]:updates){
            if(name.empty()||name.size()>384||name.find('\0')!=std::string::npos||!names.insert(name).second)
                return fail("Invalid or duplicate scene user property name");
            const auto* token=std::get_if<std::string>(&property);
            if(token&&token->size()>128)return fail("Scene user property token exceeds limit");
            JSValue value;
            if(token)value=JS_NewStringLen(context_,token->data(),token->size());
            else if(const auto* flag=std::get_if<bool>(&property))value=JS_NewBool(context_,*flag);
            else if(const auto* slider=std::get_if<double>(&property)){
                if(!std::isfinite(*slider)||std::abs(*slider)>1e9)return fail("Invalid scene slider value");
                value=JS_NewFloat64(context_,*slider);
            }else{
                const auto& color=std::get<std::array<double,3>>(property);
                if(!std::all_of(color.begin(),color.end(),[](double channel){return channel>=0&&channel<=1;}))
                    return fail("Invalid scene RGB value");
                Value array(context_,JS_NewArray(context_));
                if(JS_IsException(array.value))return false;
                for(uint32_t channel=0;channel<color.size();++channel)
                    if(JS_SetPropertyUint32(context_,array.value,channel,JS_NewFloat64(context_,color[channel]))<0)
                        return false;
                value=JS_DupValue(context_,array.value);
            }
            if(JS_IsException(value)||JS_DefinePropertyValueStr(context_,changes.value,name.c_str(),value,JS_PROP_C_W_E)<0)
                return false;
        }
        Value result(context_,call("__ls_scene_apply",1,&changes.value));
        if(JS_IsException(result.value))return false;
        if(JS_IsJobPending(JS_GetRuntime(context_)))return fail("Queued asynchronous SceneScript work is not implemented");
        return synchronize();
    }
    JSValue mediaThumbnail(const liveshell_content::SceneMediaThumbnail& thumbnail) {
        Value event(context_,JS_NewObject(context_));
        if(JS_IsException(event.value)||
           JS_SetPropertyStr(context_,event.value,"hasThumbnail",JS_NewBool(context_,thumbnail.hasThumbnail))<0)
            return JS_EXCEPTION;
        if(thumbnail.hasThumbnail&&thumbnail.artworkRevision){
            Value revision(context_,JS_NewBigUint64(context_,thumbnail.artworkRevision));
            if(JS_IsException(revision.value)||
               JS_SetPropertyStr(context_,event.value,"artworkRevision",JS_DupValue(context_,revision.value))<0)
                return JS_EXCEPTION;
        }
        const std::pair<const char*,const std::array<double,3>*> colors[]{
            {"primaryColor",&thumbnail.primaryColor},{"secondaryColor",&thumbnail.secondaryColor},
            {"tertiaryColor",&thumbnail.tertiaryColor},{"textColor",&thumbnail.textColor},
            {"highContrastColor",&thumbnail.highContrastColor}
        };
        for(const auto& [name,rgb]:colors) {
            Value values(context_,JS_NewArray(context_));
            if(JS_IsException(values.value))return JS_EXCEPTION;
            for(std::uint32_t i=0;i<rgb->size();++i) {
                const auto component=(*rgb)[i];
                if(!(component>=0&&component<=1))
                    return JS_ThrowRangeError(context_,"Invalid SceneScript thumbnail color");
                if(JS_SetPropertyUint32(context_,values.value,i,JS_NewFloat64(context_,component))<0)return JS_EXCEPTION;
            }
            if(JS_SetPropertyStr(context_,event.value,name,JS_DupValue(context_,values.value))<0)return JS_EXCEPTION;
        }
        return JS_DupValue(context_,event.value);
    }
    bool media(const liveshell_content::SceneMediaUpdate& update){
        Value status(context_,update.enabled?JS_NewObject(context_):JS_UNDEFINED);
        Value properties(context_,update.properties?JS_NewObject(context_):JS_UNDEFINED);
        Value playback(context_,update.playback?JS_NewObject(context_):JS_UNDEFINED);
        Value timeline(context_,update.timeline?JS_NewObject(context_):JS_UNDEFINED);
        Value thumbnail(context_,update.thumbnail?mediaThumbnail(*update.thumbnail):JS_UNDEFINED);
        JSValueConst events[]{status.value,properties.value,playback.value,timeline.value,thumbnail.value};
        for(const auto& event:events)if(JS_IsException(event))return false;
        if(update.enabled&&JS_SetPropertyStr(context_,status.value,"enabled",JS_NewBool(context_,*update.enabled))<0)
            return false;
        if(update.properties){
            const auto& data=*update.properties;
            const std::pair<const char*,const std::string*> fields[]{
                {"title",&data.title},{"artist",&data.artist},{"contentType",&data.contentType},
                {"albumTitle",&data.albumTitle},{"subTitle",&data.subTitle},{"albumArtist",&data.albumArtist},{"genres",&data.genres}
            };
            for(const auto& [name,text]:fields){
                if(text->size()>2048)return fail("Scene media property exceeds text limit");
                if(JS_SetPropertyStr(context_,properties.value,name,JS_NewStringLen(context_,text->data(),text->size()))<0)
                    return false;
            }
        }
        if(update.playback){
            const int state=static_cast<int>(*update.playback);
            if(state<0||state>2)return fail("Invalid scene media playback state");
            if(JS_SetPropertyStr(context_,playback.value,"state",JS_NewInt32(context_,state))<0)return false;
        }
        if(update.timeline){
            const auto [position,duration]=*update.timeline;
            if(!std::isfinite(position)||!std::isfinite(duration)||position<0||duration<0||position>1e9||duration>1e9)
                return fail("Invalid scene media timeline");
            if(JS_SetPropertyStr(context_,timeline.value,"position",JS_NewFloat64(context_,position))<0||
               JS_SetPropertyStr(context_,timeline.value,"duration",JS_NewFloat64(context_,duration))<0)return false;
        }
        Value delivered(context_,call("__ls_scene_media",int(std::size(events)),events));
        if(JS_IsException(delivered.value))return false;
        if(JS_IsJobPending(JS_GetRuntime(context_)))return fail("Queued asynchronous SceneScript work is not implemented");
        return synchronize();
    }
    bool captureStorage(std::string& snapshot){
        Value saved(context_,JS_Call(context_,storageSnapshot_.value,JS_UNDEFINED,0,nullptr));
        if(JS_IsException(saved.value))return false;
        if(JS_IsUndefined(saved.value))return true;
        size_t length=0;
        const char* text=JS_ToCStringLen(context_,&length,saved.value);
        if(!text)return false;
        const bool valid=length<=liveshell_scene_storage::maxBytes;
        if(valid)snapshot.assign(text,length);
        JS_FreeCString(context_,text);
        return valid||fail("SceneScript storage size limit");
    }
    bool destroy(){
        if(!initialized_)return false;
        Value result(context_,call("__ls_scene_destroy"));
        initialized_=false;
        if(!JS_IsException(result.value))return !JS_IsJobPending(JS_GetRuntime(context_));
        Value error(context_,JS_GetException(context_));
        return false;
    }
    const std::string& diagnostics()const{return diagnostics_;}
};
} // namespace liveshell_scripts
