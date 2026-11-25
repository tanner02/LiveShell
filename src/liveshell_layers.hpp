/* Portable normalized 2D layers. GPL-3.0.
 * Named operations are independently expressed from inspected WE parameter
 * semantics. Supports unmasked noiseless color-pulse and repeat-spin variants,
 * plus opacity, waterwaves, waterflow, waterripple and non-audio shake.
 * Arbitrary shaders and color-space equivalence are not implemented.
 * Pulse uses the vertex non-audio phase-in-turns branch; the original shader
 * also contains a different conditional fragment branch. Bilinear RGBA8
 * intermediates approximate its framebuffer passes and preserve effect order.
 */
#pragma once
#include "liveshell_canvas.hpp"
#include "liveshell_web_audio.hpp"
#include "liveshell_color_blend.hpp"
#include "liveshell_foliagesway.hpp"
#include "liveshell_gradient_color.hpp"
#include "liveshell_tint.hpp"
#include "liveshell_texture_blend.hpp"
#include "liveshell_shine_cpu.hpp"
#include "liveshell_source_shader.hpp"
#include "liveshell_blur3.hpp"
#include "liveshell_precise_blur.hpp"
#include "liveshell_local_contrast.hpp"
#include "liveshell_puppet2d.hpp"
#include "liveshell_waterwaves.hpp"
#include "liveshell_waterflow.hpp"
#include "liveshell_waterripple.hpp"
#include "liveshell_shake.hpp"
#include "liveshell_text.hpp"
#include "liveshell_particle2d.hpp"
#include "liveshell_particle_rope.hpp"
#include "liveshell_particle_pose.hpp"
#include "liveshell_parallax.hpp"
#include "liveshell_camera_shake.hpp"
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

namespace liveshell_layers {
using liveshell_canvas::Canvas;
inline constexpr std::size_t legacyLayerLimit=128;
inline constexpr std::size_t denseLayerLimit=256;
inline constexpr std::size_t maxOrdinaryLayers=liveshell_source_shader::maxSceneLayers;
struct Frame { int asset=0; double duration=.1; };
inline constexpr unsigned maxShaderHistoryKey=liveshell_source_shader::maxHistoryKey;
struct Effect {
 std::string type;
 liveshell_scene_artwork::Provider mediaArtwork=liveshell_scene_artwork::Provider::None;
 int shaderProgram=-1;
 std::uint16_t historyKey=0;
 std::vector<liveshell_source_shader::UniformOverride> shaderUniforms;
 int blurKernel=13;
 std::array<double,2> blurScale{1,1};
 bool preserveBlurAlpha=false;
 std::optional<liveshell_quarter_blur::Params> quarterBlur;
 double speed=1,phase=0,amount=1,power=1;
 std::array<double,2> center{.5,.5};
 double ratio=1,masksize=.1,feather=.002,axis=0;
 std::array<double,2> bounds{0,1};
 std::array<double,3> tintlow{1,1,1},tinthigh{1,1,1};
 double alpha=1;
 int mask=-1;
 std::vector<Frame> maskFrames;
 double maskAnimationRate=1;
 liveshell_waterwaves::Params water;
 int timeOffset=-1;
 std::vector<Frame> timeOffsetFrames;
 double timeOffsetAnimationRate=1;
 std::array<double,2> timeOffsetUvScale{1,1};
 liveshell_shake::Params shake;
 int flow=-1;
 std::vector<Frame> flowFrames;
 double flowAnimationRate=1;
 std::array<double,2> flowUvScale{1,1},maskUvScale{1,1};
 liveshell_waterflow::Params waterflow;
 liveshell_waterripple::Params waterripple;
 liveshell_foliagesway::Params foliage;
 int foliageNoise=-1;
 std::optional<liveshell_shine::Params> shine;
 int shineNoise=-1,shineMask=-1;
 bool shineCopyBackground=false;
 std::optional<liveshell_gradient_color::Params> gradientColor;
 std::optional<liveshell_tint::Params> tint;
 std::optional<liveshell_texture_blend::Params> textureBlend;
 int gradientMask=-1;
 bool gradientVisible=true; // Source-only. Preparation removes disabled passes.
 bool scriptEffect=false, scriptVisible=true;
};
inline bool effectVisible(const Effect& effect) {return effect.gradientVisible&&effect.scriptVisible;}
// The distinct name has one fixed meaning: KERNEL2, unit texel scale, no mask,
// and all RGBA channels filtered. Reject extra prepared controls as well as
// rejecting extra manifest keys, rather than silently accepting another blur.
enum class EffectMaps {None, Flow, Ripple, Mask};
inline bool plain_effect_controls(const Effect& e,double amount,EffectMaps maps) {
 const Effect d;
 const auto& w=e.water;const auto& a=d.water;
 const auto& s=e.shake;const auto& b=d.shake;
 return e.speed==d.speed&&e.phase==d.phase&&e.amount==amount&&e.power==d.power&&
  e.center==d.center&&e.ratio==d.ratio&&e.masksize==d.masksize&&e.feather==d.feather&&e.axis==d.axis&&
  e.bounds==d.bounds&&e.tintlow==d.tintlow&&e.tinthigh==d.tinthigh&&e.alpha==d.alpha&&
  e.maskFrames.empty()&&e.maskAnimationRate==d.maskAnimationRate&&
  e.timeOffsetFrames.empty()&&e.timeOffsetAnimationRate==d.timeOffsetAnimationRate&&
  e.timeOffsetUvScale==d.timeOffsetUvScale&&e.flowFrames.empty()&&e.flowAnimationRate==d.flowAnimationRate&&
  (maps==EffectMaps::Ripple||maps==EffectMaps::Mask||(e.mask==d.mask&&e.maskUvScale==d.maskUvScale))&&
  (maps==EffectMaps::Flow||(e.timeOffset==d.timeOffset&&e.flowUvScale==d.flowUvScale))&&
  (maps==EffectMaps::Flow||maps==EffectMaps::Ripple||e.flow==d.flow)&&
  w.speed==a.speed&&w.scale==a.scale&&w.exponent==a.exponent&&w.strength==a.strength&&w.direction==a.direction&&
  w.dualWaves==a.dualWaves&&w.speed2==a.speed2&&w.scale2==a.scale2&&w.offset2==a.offset2&&
  w.exponent2==a.exponent2&&w.direction2==a.direction2&&w.perspective==a.perspective&&w.points==a.points&&
  s.speed==b.speed&&s.strength==b.strength&&s.friction==b.friction&&s.bounds==b.bounds&&
  s.noise==b.noise&&s.direction==b.direction;
}
inline bool plain_blur_controls(const Effect& e,double amount=1) {
 return plain_effect_controls(e,amount,EffectMaps::None);
}
inline bool default_blur_options(const Effect& e) {
 return e.blurKernel==13&&e.blurScale==std::array<double,2>{1,1};
}
inline bool valid_precise_blur(const Effect& e) {
 return e.type=="blurprecise"&&plain_blur_controls(e)&&
  (e.blurKernel==3||e.blurKernel==7||e.blurKernel==13)&&
  std::isfinite(e.blurScale[0])&&std::isfinite(e.blurScale[1])&&
  e.blurScale[0]>=.01&&e.blurScale[0]<=2&&e.blurScale[1]>=.01&&e.blurScale[1]<=2;
}
inline bool fixed_blur3(const Effect& e) {
 return e.type=="blurprecise3"&&plain_blur_controls(e)&&default_blur_options(e);
}
inline bool valid_foliagesway(const Effect& e) {
 return e.type=="foliagesway"&&default_blur_options(e)&&plain_effect_controls(e,1,EffectMaps::Mask)&&
  e.foliageNoise>=0&&e.mask>=-1&&
  (e.mask<0?e.maskUvScale==std::array<double,2>{1,1}:
   std::all_of(e.maskUvScale.begin(),e.maskUvScale.end(),[](double n){return n>0&&n<=1;}))&&
  liveshell_foliagesway::valid(e.foliage);
}
inline bool valid_waterflow(const Effect& e) {
 const auto& params=e.waterflow;
 return e.type=="waterflow"&&liveshell_waterflow::prepare(params)&&
  std::abs(params.speed)<=64&&std::abs(params.strength)<=16&&params.phaseScale<=64&&
  e.timeOffset>=0&&e.flow>=0&&
  e.flowUvScale[0]>0&&e.flowUvScale[0]<=1&&e.flowUvScale[1]>0&&e.flowUvScale[1]<=1&&
  !e.gradientColor&&e.gradientMask==-1&&e.gradientVisible&&
  !e.shine&&e.shineNoise==-1&&e.shineMask==-1&&!e.shineCopyBackground&&
  e.foliageNoise==-1&&e.foliage==liveshell_foliagesway::Params{}&&
  default_blur_options(e)&&plain_effect_controls(e,1,EffectMaps::Flow);
}
inline bool valid_waterripple(const Effect& e) {
 liveshell_homography2d::Matrix inverse;
 return e.type=="waterripple"&&liveshell_waterripple::prepare(e.waterripple,inverse)&&e.mask>=-1&&e.flow>=0&&
  e.maskUvScale[0]>0&&e.maskUvScale[0]<=1&&e.maskUvScale[1]>0&&e.maskUvScale[1]<=1&&
  (e.mask>=0||e.maskUvScale==std::array<double,2>{1,1})&&
  !e.gradientColor&&e.gradientMask==-1&&e.gradientVisible&&
  !e.shine&&e.shineNoise==-1&&e.shineMask==-1&&!e.shineCopyBackground&&
  e.foliageNoise==-1&&e.foliage==liveshell_foliagesway::Params{}&&
  default_blur_options(e)&&plain_effect_controls(e,1,EffectMaps::Ripple);
}
inline bool valid_filter_options(const Effect& e) {
 if(e.preserveBlurAlpha&&e.type!="blurprecise")return false;
 if(e.historyKey&&(e.historyKey>maxShaderHistoryKey||e.type!="shadergraph"))return false;
 if(e.type!="sourceshader"&&e.type!="shadergraph"&&(e.shaderProgram!=-1||!e.shaderUniforms.empty()))return false;
 if(e.quarterBlur.has_value()!=(e.type=="blur"))return false;
 if(e.type=="textureblend")return e.textureBlend&&liveshell_texture_blend::valid(*e.textureBlend)&&
   e.flow>=0&&e.timeOffset==-1&&e.flowUvScale[0]>0&&e.flowUvScale[0]<=1&&
   e.flowUvScale[1]>0&&e.flowUvScale[1]<=1&&!e.tint&&
   !e.gradientColor&&e.gradientMask==-1&&e.gradientVisible&&
   !e.shine&&e.shineNoise==-1&&e.shineMask==-1&&!e.shineCopyBackground&&
   e.foliageNoise==-1&&e.foliage==liveshell_foliagesway::Params{}&&
   e.waterflow==liveshell_waterflow::Params{}&&e.waterripple==liveshell_waterripple::Params{}&&
   default_blur_options(e)&&plain_effect_controls(e,1,EffectMaps::Flow);
 if(e.textureBlend)return false;
 if(e.type=="tint")return e.tint&&liveshell_tint::valid(*e.tint)&&e.mask>=-1&&
   e.maskUvScale[0]>0&&e.maskUvScale[0]<=1&&e.maskUvScale[1]>0&&e.maskUvScale[1]<=1&&
   (e.mask>=0||e.maskUvScale==std::array<double,2>{1,1})&&
   !e.gradientColor&&e.gradientMask==-1&&e.gradientVisible&&
   !e.shine&&e.shineNoise==-1&&e.shineMask==-1&&!e.shineCopyBackground&&
   e.foliageNoise==-1&&e.foliage==liveshell_foliagesway::Params{}&&
   e.waterflow==liveshell_waterflow::Params{}&&e.waterripple==liveshell_waterripple::Params{}&&
   default_blur_options(e)&&plain_effect_controls(e,1,EffectMaps::Mask);
 if(e.tint)return false;
 if(e.type!="waterripple"&&!(e.waterripple==liveshell_waterripple::Params{}))return false;
 if(e.type!="waterflow"&&!(e.waterflow==liveshell_waterflow::Params{}))return false;
 if(e.type=="waterflow")return valid_waterflow(e);
 if(e.type=="waterripple")return valid_waterripple(e);
 if(e.type=="gradientcolor")return e.gradientColor&&liveshell_gradient_color::valid(*e.gradientColor)&&
     e.gradientMask>=-1&&!e.shine&&e.shineNoise==-1&&e.shineMask==-1&&!e.shineCopyBackground&&
     e.foliageNoise==-1&&e.foliage==liveshell_foliagesway::Params{}&&default_blur_options(e)&&plain_blur_controls(e);
 if(e.gradientColor||e.gradientMask!=-1||!e.gradientVisible)return false;
 if(e.type=="shine"||e.type=="godrays")return e.shine&&e.shine->godRays.has_value()==(e.type=="godrays")&&
  liveshell_shine::valid(*e.shine)&&e.shineNoise>=-1&&e.shineMask>=-1&&
     e.foliageNoise==-1&&e.foliage==liveshell_foliagesway::Params{}&&default_blur_options(e)&&plain_blur_controls(e);
 if(e.shine||e.shineNoise!=-1||e.shineMask!=-1||e.shineCopyBackground)return false;
 if(e.type=="foliagesway")return valid_foliagesway(e);
 if(e.foliageNoise!=-1||!(e.foliage==liveshell_foliagesway::Params{}))return false;
 if(e.type=="sourceshader"||e.type=="shadergraph")
  return e.shaderProgram>=0&&e.shaderProgram<(e.type=="shadergraph"?liveshell_source_shader::maxGraphs:
   liveshell_source_shader::maxPrograms)&&liveshell_source_shader::valid_overrides(e.shaderUniforms,e.type=="shadergraph")&&
   default_blur_options(e)&&plain_blur_controls(e);
 if(e.quarterBlur)return liveshell_quarter_blur::valid(*e.quarterBlur)&&e.mask>=-1&&
  liveshell_quarter_blur::valid_mask_coordinates(e.mask>=0,e.maskUvScale)&&
  default_blur_options(e)&&plain_effect_controls(e,1,EffectMaps::Mask);
 if(e.type=="blurprecise")return valid_precise_blur(e);
 if(e.type=="blurprecise3")return fixed_blur3(e);
 if(e.type=="localcontrast")
  return e.blurKernel==13&&plain_blur_controls(e,e.amount)&&liveshell_local_contrast::valid({e.amount,e.blurScale});
 return default_blur_options(e);
}
struct Node {
 int parent=-1;
 double x=0,y=0,scaleX=1,scaleY=1,angle=0;
 bool visible=true;
 std::optional<liveshell_parallax::Point> parallaxDepth{};
 bool planarProjection=true;
};
struct ParticleQuadBasis {
 std::array<double,2> right, up;
 double determinant() const { return right[0]*up[1]-right[1]*up[0]; }
 bool valid() const {
  return std::isfinite(right[0])&&std::isfinite(right[1])&&std::isfinite(up[0])&&std::isfinite(up[1])&&
    std::isfinite(determinant())&&determinant()!=0;
 }
};
struct ParticleSheetSample {
 std::array<double,2> first{},next{},extent{};
 bool repeat=false;
};
struct ParticleAudioResponse {
 unsigned mode=0,frequencyMin=0,frequencyMax=15;
 std::array<double,2> bounds{0,1};
 double exponent=1;

 bool valid() const noexcept {
  return mode>=1&&mode<=3&&frequencyMin<=frequencyMax&&frequencyMax<16&&
      bounds[0]>=0&&bounds[0]<bounds[1]&&bounds[1]<=1&&exponent>0&&exponent<=64;
 }

 double multiplier(const std::optional<liveshell_web_audio::Spectrum>& spectrum) const {
  if(!spectrum)return 0;
  // As in SceneScript's 16-band view, each band averages four adjacent FFT bins.
  const auto first=frequencyMin*4,end=(frequencyMax+1)*4;
  double sum=0;
  for(auto bin=first;bin<end;++bin){
   if(mode!=2)sum+=(*spectrum)[bin];
   if(mode!=1)sum+=(*spectrum)[64+bin];
  }
  const double mean=sum/((end-first)*(mode==3?2:1));
  const auto weight=std::clamp((mean-bounds[0])/(bounds[1]-bounds[0]),0.,1.);
  return std::pow(weight*weight*(3.-2.*weight),exponent);
 }
};
struct ParticleObjectProjection {
 double angleX=0,angleY=0,depthScale=1;

 bool valid() const {
  constexpr double pi=3.14159265358979323846;
  return (angleX==0)!=(angleY==0)&&std::abs(angleX)<=pi&&std::abs(angleY)<=pi&&
      depthScale>0&&depthScale<=1e6&&std::abs(std::cos(angleX+angleY))>=1e-6;
 }
};
struct Layer {
 // Negative source constants select generated input instead of a raster asset.
 int asset=0;
 liveshell_scene_artwork::Provider mediaArtwork=liveshell_scene_artwork::Provider::None;
 int node=-1;
 int puppet=-1;
 std::vector<liveshell_puppet2d::Playback> puppetAnimations;
 std::vector<Frame> frames;
 double animationRate=1;
 // SceneScript may resolve the source frame independently of the scene clock.
 int textureFrame=-1;
 double x=0,y=0,width=0,height=0,scaleX=1,scaleY=1,angle=0,alpha=1;
 std::array<double,3> color{1,1,1};
 bool visible=true;
 std::string blend="source-over";
 int colorBlendMode=0;
 bool copyBackground=false;
 std::vector<Effect> effects;
 // Source-only text. Preparation resolves glyphs into the existing mesh path.
 int font=-1;
 std::string text;
 double fontSizePx=128,textPadding=0;
 liveshell_text::Horizontal textHorizontal=liveshell_text::Horizontal::Center;
 liveshell_text::Vertical textVertical=liveshell_text::Vertical::Center;
 double textMaxWidth=0;
 std::size_t textMaxRows=0;
 bool textEllipsis=false;
 liveshell_text::Anchor textAnchor;
 // Source-only static emitter. Preparation expands it into ordinary quads;
 // the source Scene and its layer indices remain the script/timeline owners.
 std::optional<liveshell_particle2d::Emitter> emitter;
 std::optional<liveshell_particle2d::InstanceControls> particleControls;
 std::optional<ParticleAudioResponse> particleAudio;
 double particleRateCeiling=1; // Source emitter period is already normalized at this rate.
 std::uint32_t particleWarmupUs=0;
 std::optional<liveshell_particle2d::Atlas> particleAtlas;
 std::vector<liveshell_particle2d::SpawnChild> particleChildren;
 bool particleChildrenOnly=false;
 bool particleWorldSpace=false; // Resolve the emitter pose at each particle's birth.
 std::optional<ParticleObjectProjection> particleProjection;
 int nextFrameAsset=-1;
 double nextFrameWeight=0;
 bool atlasBorder=false;
 std::optional<ParticleSheetSample> particleSheet;
 bool particleSprite=false;
 bool particleRibbon=false,particleRibbonRepeat=false;
 std::optional<ParticleQuadBasis> particleQuadBasis; // Prepared affine sprite geometry.
 double particleOverbright=1;
 std::optional<double> particleSoftness;
 std::optional<liveshell_particle2d::Refraction> particleRefraction;
 bool particleCaptureStart=false;
 int shaderCapture=-1;
 bool captureWhenHidden=false;
 bool captureEffectOutput=false;
 bool fullscreenComposition=false; // Source-only viewport capture.
 bool viewportCapture=false; // Capture the viewport independently of the final quad scale.
 std::optional<std::array<double,4>> vertexSkew; // Source-only top, bottom, left, right.
 bool planarMesh=false; // Prepared ordinary image quad with displaced corners.
 bool rasterText=false; // Prepared text box with local glyph geometry and a font atlas.
};
inline bool compositionLayer(const Layer& layer) { return layer.asset==-1; }
inline constexpr int solidSourceAsset=-3;
inline bool solidLayer(const Layer& layer) { return layer.asset==solidSourceAsset; }
inline bool validSolidLayer(const Layer& layer) {
 const auto validAxis=[](double size) {
  return size>=1&&size<=Canvas::standardAxisLimit&&std::floor(size)==size;
 };
 return solidLayer(layer)&&validAxis(layer.width)&&validAxis(layer.height)&&
   layer.font==-1&&layer.text.empty()&&layer.puppet==-1&&layer.puppetAnimations.empty()&&
   layer.frames.empty()&&layer.animationRate==1&&layer.textureFrame==-1&&
   layer.mediaArtwork==liveshell_scene_artwork::Provider::None&&
   !layer.emitter&&!layer.particleWarmupUs&&!layer.particleAtlas&&layer.particleChildren.empty()&&
   !layer.particleChildrenOnly&&!layer.particleSprite&&!layer.particleRibbon&&!layer.particleQuadBasis&&
   !layer.particleRefraction&&!layer.particleCaptureStart&&!layer.atlasBorder&&layer.nextFrameAsset==-1&&
   !layer.copyBackground&&layer.shaderCapture==-1&&!layer.captureWhenHidden&&!layer.vertexSkew&&
   !layer.planarMesh&&!layer.rasterText&&layer.colorBlendMode==0&&layer.blend=="source-over";
}
inline std::array<int,2> solidExtent(const Layer& layer) {
 return {int(layer.width),int(layer.height)};
}
inline bool validPlanarMeshLayer(const Layer& layer) {
 return layer.asset>=0&&layer.puppet==-1&&layer.font==-1&&!layer.emitter&&
   layer.shaderCapture==-1&&!layer.colorBlendMode&&layer.effects.empty()&&!layer.particleSprite&&
   !layer.particleRibbon&&!layer.particleRefraction&&!layer.particleQuadBasis&&!layer.atlasBorder&&
   layer.nextFrameAsset==-1&&(layer.blend=="source-over"||(!layer.copyBackground&&layer.blend=="lighter"));
}
inline bool validVertexSkew(const Layer& layer) {
 return layer.vertexSkew&&validPlanarMeshLayer(layer)&&!layer.planarMesh&&layer.frames.empty()&&
   layer.animationRate==1&&layer.puppetAnimations.empty()&&
   std::all_of(layer.vertexSkew->begin(),layer.vertexSkew->end(),[](double value){return std::abs(value)<=2;});
}
inline constexpr std::array<unsigned,6> planarQuadIndices{0,1,2,2,1,3};
inline bool validPlanarMesh(const Layer& layer,const liveshell_mesh2d::Mesh& mesh) {
 return !layer.vertexSkew&&(!layer.planarMesh||(validPlanarMeshLayer(layer)&&mesh.vertices.size()==4&&
   mesh.indices.size()==planarQuadIndices.size()&&std::equal(mesh.indices.begin(),mesh.indices.end(),planarQuadIndices.begin())));
}
inline constexpr std::array<unsigned,6> textGlyphIndices{0,1,2,0,2,3};
inline bool validRasterTextMesh(const liveshell_mesh2d::Mesh& mesh) {
 if(mesh.vertices.size()>512||mesh.vertices.size()%4||
    mesh.indices.size()!=mesh.vertices.size()/4*6||!mesh.colors.empty())return false;
 for(const auto& v:mesh.vertices)
  for(double value:{v.x,v.y,v.u,v.v})if(!(value>=0&&value<=1))return false;
 for(size_t i=0;i<mesh.vertices.size();i+=4){
  const auto& a=mesh.vertices[i];const auto& b=mesh.vertices[i+1];
  const auto& c=mesh.vertices[i+2];const auto& d=mesh.vertices[i+3];
  if(!(a.x<b.x&&a.y>d.y&&a.u<b.u&&a.v>d.v)||a.x!=d.x||b.x!=c.x||a.y!=b.y||c.y!=d.y||
     a.u!=d.u||b.u!=c.u||a.v!=b.v||c.v!=d.v)return false;
  for(size_t j=0;j<textGlyphIndices.size();++j)
   if(mesh.indices[i/4*6+j]!=i+textGlyphIndices[j])return false;
 }
 return true;
}
inline bool validRasterText(const Layer& layer,const liveshell_mesh2d::Mesh& mesh) {
 return layer.rasterText&&layer.asset>=0&&layer.puppet==-1&&layer.font==-1&&!layer.effects.empty()&&
    !layer.emitter&&layer.shaderCapture==-1&&!layer.colorBlendMode&&
    !layer.particleSprite&&!layer.particleRibbon&&!layer.particleRefraction&&!layer.particleQuadBasis&&
    !layer.atlasBorder&&layer.nextFrameAsset==-1&&!layer.planarMesh&&!layer.vertexSkew&&
    layer.blend=="source-over"&&validRasterTextMesh(mesh);
}
inline std::array<double,4> projectedRefractionTangents(const Layer& layer,double c,double s) {
 const double sx=std::copysign(1.,layer.scaleX),sy=std::copysign(1.,layer.scaleY);
 // The quad carries projected tangents with object scale and sprite size applied.
 // Undo those lengths without normalizing away the foreshortening from X/Y rotation.
 const auto unscale=[&](const std::array<double,2>& tangent,double size){
  const double x=tangent[0]/size,y=tangent[1]/size;
  const double localX=std::clamp((c*x+s*y)/layer.scaleX,-1.,1.);
  const double localY=std::clamp((-s*x+c*y)/layer.scaleY,-1.,1.);
  return std::array<double,2>{c*localX-s*localY,s*localX+c*localY};
 };
 const auto right=unscale(layer.particleQuadBasis->right,layer.width);
 const auto up=unscale(layer.particleQuadBasis->up,layer.height);
 return {right[0]*sx,-up[0]*sx,-right[1]*sy,up[1]*sy};
}
inline bool validSpriteSampling(const Layer& layer,std::size_t assets) {
 if(layer.particleSoftness&&(!(*layer.particleSoftness>=0&&*layer.particleSoftness<=1)||
    !layer.particleSprite||layer.blend!="lighter"||layer.particleRibbon||layer.particleQuadBasis||
    layer.particleRefraction||layer.atlasBorder||layer.particleSheet||layer.nextFrameAsset!=-1||
    layer.copyBackground||layer.particleOverbright!=1))return false;
 if(layer.particleRibbonRepeat&&!layer.particleRibbon)return false;
 if(layer.particleRibbon&&(layer.particleSprite||layer.particleQuadBasis||layer.particleRefraction||
     layer.nextFrameAsset!=-1||layer.atlasBorder||layer.copyBackground))return false;
 if(layer.particleQuadBasis&&(!layer.particleSprite||
    !layer.particleQuadBasis->valid()))return false;
 if(layer.particleCaptureStart&&!layer.particleRefraction)return false;
 if(layer.particleRefraction&&(!layer.particleSprite||(layer.blend!="source-over"&&layer.blend!="lighter")||
       layer.atlasBorder||layer.nextFrameAsset!=-1||
       (layer.particleQuadBasis&&(!(layer.width>0&&layer.height>0)||layer.scaleX==0||layer.scaleY==0))||
       !layer.particleRefraction->valid()||(layer.particleRefraction->normalAsset>=0&&
       size_t(layer.particleRefraction->normalAsset)>=assets)))return false;
 if(layer.particleOverbright!=1&&((!layer.particleSprite&&!layer.particleRibbon)||
       !(layer.particleOverbright>=0&&layer.particleOverbright<=liveshell_particle2d::max_overbright)))return false;
 const bool mixed=layer.nextFrameAsset>=0;
 if(mixed ? std::size_t(layer.nextFrameAsset)>=assets||!(layer.nextFrameWeight>0&&layer.nextFrameWeight<1)
          : layer.nextFrameAsset!=-1||layer.nextFrameWeight!=0) return false;
 if(layer.particleSheet){
  const auto& sheet=*layer.particleSheet;
  if(!layer.particleSprite||layer.atlasBorder||layer.particleRibbon||layer.particleRefraction||layer.copyBackground||
     (mixed?layer.nextFrameAsset!=layer.asset:sheet.next!=sheet.first)||
     !liveshell_particle2d::validSheetOrigin(sheet.first)||!liveshell_particle2d::validSheetOrigin(sheet.next)||
     !liveshell_particle2d::validSheetExtent(sheet.extent))return false;
 }
 if(!mixed&&!layer.atlasBorder&&!layer.particleSprite&&!layer.particleRibbon&&!layer.particleRefraction)return true;
 return layer.asset>=0&&std::size_t(layer.asset)<assets&&layer.puppet==-1&&!layer.emitter&&!layer.particleAtlas&&
   !layer.particleWarmupUs&&layer.particleChildren.empty()&&layer.font==-1&&layer.effects.empty()&&layer.colorBlendMode==0&&layer.shaderCapture==-1&&
   (layer.blend=="source-over"||layer.blend=="lighter");
}
inline double atlasCoordinate(double coordinate,int extent) {
 return (1.+coordinate*(extent-2))/extent;
}
inline bool validLayerColorBlend(const Layer& layer) {
 return layer.colorBlendMode==0||(liveshell_color_blend::valid_mode(layer.colorBlendMode)&&
   layer.blend=="source-over"&&layer.asset>=0&&layer.puppet==-1&&layer.font==-1&&
   !layer.emitter&&layer.shaderCapture==-1);
}
inline bool skipZeroLayerAlpha(const Layer& layer) {
 // A local shader can synthesize opacity from a transparent solid input.
 if(solidLayer(layer)&&!layer.effects.empty())return false;
 // The stock darker/lighter color branches ignore the opacity argument.
 return layer.colorBlendMode!=5&&layer.colorBlendMode!=10&&
   (layer.blend=="source-over"||layer.blend=="copy"||layer.blend=="lighter");
}
inline bool validCompositionLayer(const Layer& layer) {
 return compositionLayer(layer)&&layer.puppet==-1&&layer.puppetAnimations.empty()&&layer.frames.empty()&&
     layer.animationRate==1&&!layer.emitter&&layer.particleWarmupUs==0&&layer.font==-1&&layer.text.empty();
}
inline bool validViewportCapture(const Layer& layer) {
 return validCompositionLayer(layer)&&!layer.fullscreenComposition&&!layer.copyBackground&&
     !layer.captureWhenHidden&&!layer.vertexSkew&&!layer.planarMesh&&!layer.rasterText&&
     layer.scaleX>0&&layer.scaleY>0;
}
inline bool validCopyBackgroundLayer(const Layer& layer) {
 const bool compatible=layer.asset>=0&&layer.puppet==-1&&layer.puppetAnimations.empty()&&layer.frames.empty()&&
   layer.animationRate==1&&layer.textureFrame==-1&&!layer.emitter&&!layer.particleSprite&&
   layer.nextFrameAsset==-1&&!layer.atlasBorder&&layer.colorBlendMode==0;
 if(!compatible)return false;
 if(layer.font>=0||layer.rasterText){
  return layer.blend=="source-over"&&!layer.effects.empty()&&layer.shaderCapture==-1&&
    !layer.captureWhenHidden&&!layer.captureEffectOutput&&!layer.vertexSkew&&!layer.planarMesh&&
    std::none_of(layer.effects.begin(),layer.effects.end(),[](const Effect& effect){
     return effect.shaderProgram>=0||effect.shineCopyBackground;
    });
 }
 return layer.font==-1&&layer.text.empty()&&
    (!layer.effects.empty()||layer.shaderCapture>=0||layer.vertexSkew||layer.planarMesh)&&
    (layer.blend=="source-over"||layer.blend=="copy");
}
inline bool validShaderCaptureLayer(const Layer& layer) {
 if(layer.shaderCapture<0||layer.vertexSkew||layer.planarMesh||layer.rasterText)return false;
 if(layer.captureEffectOutput)
  return layer.copyBackground&&validCopyBackgroundLayer(layer)&&layer.effects.size()>=(layer.captureWhenHidden?2:3);
 if(layer.captureWhenHidden)
  return validCompositionLayer(layer)&&layer.effects.empty()&&!layer.copyBackground;
 return compositionLayer(layer)?validCompositionLayer(layer):
     validCopyBackgroundLayer(layer)&&(layer.copyBackground||layer.effects.size()>=3);
}
inline bool capturesProcessedRaster(const Layer& layer) {
 return layer.shaderCapture>=0&&(layer.captureEffectOutput||(!compositionLayer(layer)&&!layer.copyBackground));
}
inline std::size_t layerCaptureEffectCount(const Layer& layer,bool captureOnly) {
 const auto count=layer.effects.size();
 return (count-std::size_t(count!=0&&!captureOnly))&~std::size_t{1};
}
inline bool drawsCopyBackground(const Layer& layer) {
 return layer.copyBackground&&(!layer.effects.empty()||layer.planarMesh);
}
inline liveshell_shine::BackdropTransform layerProjection(const Layer& layer,double width,double height) {
 constexpr double radians=3.14159265358979323846/180.;
 const double angle=std::remainder(layer.angle,360.)*radians;
 const double c=std::cos(angle),s=std::sin(angle);
 const double x=layer.width*layer.scaleX,y=layer.height*layer.scaleY;
 const double ux=x*c/width,uv=y*s/width,vx=-x*s/height,vv=y*c/height;
 return {{ux,uv,layer.x/width-.5*(ux+uv)},
         {vx,vv,1.-layer.y/height-.5*(vx+vv)}};
}
inline liveshell_shine::BackdropTransform captureProjection(const Layer& layer,double width,double height) {
 return layer.viewportCapture?liveshell_shine::BackdropTransform{}:layerProjection(layer,width,height);
}
inline std::array<int,2> compositionExtent(const Layer& layer,int outputWidth,int outputHeight,
                                           double authoredWidth,double authoredHeight) {
 if(layer.viewportCapture)return {outputWidth,outputHeight};
 const double width=std::abs(layer.width*layer.scaleX)/authoredWidth*outputWidth;
 const double height=std::abs(layer.height*layer.scaleY)/authoredHeight*outputHeight;
 return {int(std::ceil(std::clamp(width,1.,2048.))),int(std::ceil(std::clamp(height,1.,2048.)))};
}
inline std::array<int,2> textRasterExtent(const Layer& layer,int outputWidth,int outputHeight,
                                          double authoredWidth,double authoredHeight) {
 auto extent=compositionExtent(layer,outputWidth,outputHeight,authoredWidth,authoredHeight);
 if(extent[0]*extent[1]>(1<<20)){
  const double scale=std::sqrt(double(1<<20)/(extent[0]*extent[1]));
  for(int& size:extent)size=std::max(1,int(size*scale));
 }
 return extent;
}
inline bool identityProjection(const liveshell_shine::BackdropTransform& projection) {
 return projection.u==std::array<double,3>{1,0,0}&&projection.v==std::array<double,3>{0,1,0};
}
struct Font {
 int asset=-1,atlasWidth=0,atlasHeight=0;
 double em=0,ascent=0,descent=0;
 std::vector<liveshell_text::Glyph> glyphs;
 liveshell_text::Font view() const {return {atlasWidth,atlasHeight,em,ascent,descent,glyphs.data(),glyphs.size()};}
};
struct Scene {
 double width=0,height=0;
 double cameraX=0,cameraY=0,cameraAngle=0,cameraZoom=1;
 std::optional<liveshell_camera_shake::Settings> cameraShake;
 std::array<double,4> clearcolor{0,0,0,1};
 std::vector<Layer> layers;
 std::vector<Node> nodes;
 std::vector<liveshell_puppet2d::Model> puppets;
 std::vector<Font> fonts;
 bool unicodeText=false;
 // Empty uses the import order. Script bindings continue to use stable indices.
 std::vector<std::uint32_t> drawOrder;
 std::optional<liveshell_parallax::Settings> parallax{};
 liveshell_parallax::Point parallaxPointer{};
 liveshell_particle_pointer::Trace particlePointer;
 std::optional<liveshell_web_audio::Spectrum> particleAudioSpectrum;
 std::size_t particleCapacity=liveshell_particle2d::max_particles;
 std::size_t particleEmitterCapacity=liveshell_particle2d::legacy_root_emitters;
 bool expandedParticleSceneBudgets=false;
 bool projectedStaticParticleChildren=false;
 bool expandedParticleFollow=false;
 bool expandedParticleMotion=false;
 bool composedParticleTilt=false;
 bool independentSpawnLifetime=false;
 bool worldSpaceSpawn=false;
 bool deathParticleEvents=false;
 bool spacedTurbulence=false;
 bool timedSpacedTurbulence=false;
 bool wideTrailRate=false;
 bool signedParticleRopeScale=false;
 std::size_t sourceLayerLimit=legacyLayerLimit;
 std::size_t layerLimit() const {return sourceLayerLimit;}
 bool usesParticlePointer() const {
  return std::any_of(layers.begin(),layers.end(),[](const Layer& layer){
   return (layer.emitter&&layer.emitter->usesPointer())||
       std::any_of(layer.particleChildren.begin(),layer.particleChildren.end(),[](const auto& child){
        return child.emitter.usesPointer();
       });
  });
 }
};
enum class PrepareTarget { Software, Gpu };
struct ParticlePlaybackEntry {
 liveshell_particle2d::PoolPlayback pool;
 liveshell_particle2d::MotionPlayback motion;
 std::unique_ptr<liveshell_particle2d::TimingPlayback> timing;
 std::unique_ptr<liveshell_particle_pose::Trace> poses;
};
using ParticlePlayback = std::vector<std::array<ParticlePlaybackEntry, 1 + liveshell_particle2d::max_child_emitters>>;
inline std::uint64_t particleClock(const Layer& layer,std::uint64_t sceneUs) {
 return sceneUs>=layer.emitter->start_us?sceneUs+layer.particleWarmupUs:sceneUs;
}
inline bool usesParticleTiming(const Layer& layer) {
 return layer.emitter&&(layer.emitter->rate_hz||layer.particleAudio||
     (layer.particleControls&&layer.particleControls->timed()));
}
inline bool usesParticlePoseHistory(const Layer& layer) {
 using liveshell_particle2d::ChildMode;
 return layer.particleWorldSpace||std::any_of(layer.particleChildren.begin(),layer.particleChildren.end(),
     [](const auto& child){return (child.mode==ChildMode::Spawn||child.mode==ChildMode::Death)&&child.worldSpace;});
}
inline bool usesParticleFollowHistory(const Layer& layer) {
 return std::any_of(layer.particleChildren.begin(),layer.particleChildren.end(),
     [](const auto& child){return child.mode==liveshell_particle2d::ChildMode::Follow&&child.worldSpace;});
}
inline bool advanceParticleTiming(const Layer& layer,liveshell_particle2d::TimingPlayback& timing,
                                  std::uint64_t time,const std::optional<liveshell_web_audio::Spectrum>& spectrum,
                                  const char*& error) {
 const auto rate=layer.particleControls?layer.particleControls->rate.value_or(1.):1.;
 const auto lifetime=layer.particleControls?layer.particleControls->lifetime.value_or(1.):1.;
 const auto audioRate=layer.particleAudio?layer.particleAudio->multiplier(spectrum):1.;
 return timing.advance(*layer.emitter,time,rate*audioRate/layer.particleRateCeiling,lifetime,error);
}
inline bool advanceTimedParticles(const Scene& scene,double seconds,ParticlePlayback& playback,std::string& error) {
 for(size_t i=0;i<scene.layers.size();++i){
  const auto& layer=scene.layers[i];
  if(!usesParticleTiming(layer))continue;
  if(!(seconds>=0&&seconds<=1e9)){error="particle scene time outside supported range";return false;}
  if(playback.size()!=scene.layers.size())playback.resize(scene.layers.size());
  auto& timing=playback[i][0].timing;
  if(!timing)timing=std::make_unique<liveshell_particle2d::TimingPlayback>();
  const char* reason=nullptr;
  const auto time=particleClock(layer,static_cast<std::uint64_t>(seconds*1000000.0));
  if(!advanceParticleTiming(layer,*timing,time,scene.particleAudioSpectrum,reason)){
   error=reason;return false;
  }
 }
 return true;
}
inline bool validDrawOrder(const std::vector<std::uint32_t>& order,size_t count) {
 if(order.empty())return true;
 if(count>maxOrdinaryLayers||order.size()!=count)return false;
 std::array<bool,maxOrdinaryLayers> seen{};
 for(const auto index:order){
  if(index>=count||seen[index])return false;
  seen[index]=true;
 }
 return true;
}
struct ShaderPointer {
 std::array<double,2> position{.5,.5};
 bool pressed=false;
};
inline bool validShaderPointer(const ShaderPointer& pointer) {
 return std::all_of(pointer.position.begin(),pointer.position.end(),[](double value){return value>=0&&value<=1;});
}
// Owns an evaluated frame. Asset indices refer to the caller's asset list;
// geometry is aligned with layers and uses output pixels, positive y down.
struct PreparedScene {
 std::vector<Layer> layers;
 std::vector<liveshell_mesh2d::Mesh> geometry;
 size_t scratchBytes=0;
 bool meshMaskNeeded=false;
 int outputWidth=0,outputHeight=0;
 double authoredWidth=0,authoredHeight=0;
 std::array<double,4> clearcolor{0,0,0,1};
 double effectTime=0;
 std::optional<ShaderPointer> shaderPointer;
 std::optional<liveshell_web_audio::Spectrum> audioSpectrum;
 liveshell_scene_artwork::Pair artwork;
};
inline constexpr std::size_t maxPreparedLayers=maxOrdinaryLayers+liveshell_particle2d::max_prepared_particles;

inline bool validPreparedLayerBudget(const std::vector<Layer>& layers) {
 if(layers.size()>maxPreparedLayers)return false;
 std::size_t sprites=0;
 for(const auto& layer:layers)sprites+=layer.particleSprite||layer.particleRibbon;
 return sprites<=liveshell_particle2d::max_prepared_particles&&layers.size()-sprites<=maxOrdinaryLayers;
}
inline bool validParticleCaptures(const std::vector<Layer>& layers) {
 const liveshell_particle2d::Refraction* capture=nullptr;
 std::size_t count=0;
 for(const auto& layer:layers){
  if(!layer.particleRefraction){
   if(layer.particleCaptureStart)return false;
   capture=nullptr;
   continue;
  }
  const auto& profile=*layer.particleRefraction;
  if(layer.particleCaptureStart){
   if(++count>8)return false;
   capture=&profile;
  }
  else if(!capture||capture->normalAsset!=profile.normalAsset||capture->amount!=profile.amount)return false;
 }
 return true;
}
namespace detail {
constexpr double pi=3.14159265358979323846;
inline bool finite(double x) { return std::isfinite(x)&&std::abs(x)<=1e9; }
template<size_t N> inline bool finite(const std::array<double,N>& a) { for(double x:a)if(!finite(x))return false;return true; }
inline bool valid(const Canvas& c) { return c.width>0&&c.height>0&&c.width<=2048&&c.height<=2048&&c.pixels.size()==size_t(c.width)*c.height*4; }
inline double clamp(double x) { return std::clamp(x,0.0,1.0); }
inline double smooth(double a,double b,double x) { const double t=clamp((x-a)/(b-a));return t*t*(3-2*t); }
inline double spin_coverage(const Effect& e,double ax,double ay,double ca,double sa) {
 return 1-smooth(e.masksize-e.feather,e.masksize+e.feather+.00001,std::hypot(ax*ca+ay*sa,-ax*sa+ay*ca));
}
inline std::array<double,4> sample(const uint8_t* data,int w,int h,double u,double v,bool repeat=false) {
 return liveshell_canvas::sample_straight_rgba(data,w,h,u,v,repeat);
}
inline double phase(double speed,double seconds,double turns) {
 // Inputs are bounded before multiplication. Reduce the angle, not time: scenes
 // remain continuous across long runs and huge finite timestamps stay safe.
 return std::remainder(speed*seconds+turns*2*pi,2*pi);
}
inline void effect(const Effect& e,const uint8_t* src,uint8_t* dst,int w,int h,double aspect,double time,const Canvas* mask=nullptr,const Canvas* timeOffset=nullptr,const Canvas* flow=nullptr,const Canvas* foliageNoise=nullptr,const Canvas* gradientMask=nullptr) {
 if(e.textureBlend){
  for(int y=0;y<h;++y)for(int x=0;x<w;++x){
   const size_t at=(size_t(y)*w+x)*4;
   const auto texture=sample(flow->pixels.data(),flow->width,flow->height,
       (x+.5)/w*e.flowUvScale[0],(y+.5)/h*e.flowUvScale[1]);
   const auto color=liveshell_texture_blend::apply(*e.textureBlend,
       {src[at]/255.,src[at+1]/255.,src[at+2]/255.,src[at+3]/255.},texture);
   for(int k=0;k<4;++k)dst[at+k]=liveshell_canvas::byte(color[k]*255);
  }
  return;
 }
 if(e.tint){
  for(int y=0;y<h;++y)for(int x=0;x<w;++x){
   const size_t at=(size_t(y)*w+x)*4;
   const double coverage=mask?sample(mask->pixels.data(),mask->width,mask->height,
       (x+.5)/w*e.maskUvScale[0],(y+.5)/h*e.maskUvScale[1])[0]:1;
   const auto color=liveshell_tint::apply(*e.tint,{src[at]/255.,src[at+1]/255.,src[at+2]/255.,src[at+3]/255.},coverage);
   for(int k=0;k<4;++k)dst[at+k]=liveshell_canvas::byte(color[k]*255);
  }
  return;
 }
 if(e.gradientColor){
  const auto& p=*e.gradientColor;
  const auto clock=liveshell_gradient_color::clock(p,time);
  const int extent=p.axis==1?h:w;
  struct GradientSample {std::array<double,3> rgb;std::array<double,2> hs;};
  std::vector<GradientSample> gradient(extent);
  for(int i=0;i<extent;++i){
   const double coordinate=(i+.5)/extent;
   gradient[i].rgb=liveshell_gradient_color::gradient(p,clock,coordinate,coordinate);
   if(p.blendMode==28)gradient[i].hs=liveshell_gradient_color::hue_saturation(gradient[i].rgb);
  }
  for(int y=0;y<h;++y)for(int x=0;x<w;++x){
   const size_t at=(size_t(y)*w+x)*4;
   const double alpha=src[at+3]/255.;
   const double coverage=gradientMask?
       sample(gradientMask->pixels.data(),gradientMask->width,gradientMask->height,(x+.5)/w,(y+.5)/h)[0]:1.;
   const auto& color=gradient[p.axis==1?y:x];
   std::array<double,3> base;
   for(int c=0;c<3;++c)base[c]=color.rgb[c]*(1-alpha)+src[at+c]/255.*alpha;
   const auto overlay=p.blendMode==28?liveshell_gradient_color::hsl_color(
      color.hs,liveshell_gradient_color::lightness(base)):color.rgb;
   const double weight=p.opacity*coverage;
   const double baseWeight=p.blendMode==31?1.:1-weight;
   for(int c=0;c<3;++c){
    dst[at+c]=liveshell_canvas::byte(255.*(base[c]*baseWeight+overlay[c]*weight));
   }
   dst[at+3]=src[at+3];
  }
  return;
 }
 if(e.type=="foliagesway"){
  if(!foliageNoise||e.foliage.strength==0){std::memcpy(dst,src,size_t(w)*h*4);return;}
  const auto& p=e.foliage;
  const auto f=liveshell_foliagesway::frame(p,w,h,time);
  const auto noise=[&](double u,double v){
   return sample(foliageNoise->pixels.data(),foliageNoise->width,foliageNoise->height,u,v,true)[1];
  };
  const double fixedNoise=p.noiseScale==0?noise(0,0):0;
  for(int y=0;y<h;y++)for(int x=0;x<w;x++){
   const double u=(x+.5)/w,v=(y+.5)/h;
   const double green=p.noiseScale==0?fixedNoise:noise(u*p.noiseScale,v*p.noiseScale);
   const auto offset=liveshell_foliagesway::displacement(p,f,u,v,green);
   const double coverage=mask?sample(mask->pixels.data(),mask->width,mask->height,
     u*e.maskUvScale[0],v*e.maskUvScale[1])[0]:1;
   const auto color=sample(src,w,h,u+offset[0]*coverage,v+offset[1]*coverage);
   const size_t at=(size_t(y)*w+x)*4;
   for(int k=0;k<4;k++)dst[at+k]=liveshell_canvas::byte(clamp(color[k])*255);
  }
  return;
 }
 if(e.type=="shake"){
  const auto clock=liveshell_shake::frame(e.shake,time);
  for(int y=0;y<h;y++)for(int x=0;x<w;x++){
   const double u=(x+.5)/w,v=(y+.5)/h;
   const double mapU=u*e.flowUvScale[0],mapV=v*e.flowUvScale[1];
   const auto direction=flow?sample(flow->pixels.data(),flow->width,flow->height,mapU,mapV):std::array<double,4>{.498,.498,0,0};
   const double phase=timeOffset?sample(timeOffset->pixels.data(),timeOffset->width,timeOffset->height,mapU,mapV)[0]:0;
   const auto offset=liveshell_shake::displacement(e.shake,clock,phase,direction[0],direction[1]);
   auto color=sample(src,w,h,u+offset[0],v+offset[1]);
   if(mask){
    const double coverage=sample(mask->pixels.data(),mask->width,mask->height,(u+offset[0])*e.maskUvScale[0],(v+offset[1])*e.maskUvScale[1])[0];
    const auto original=sample(src,w,h,u,v);
    for(int k=0;k<4;k++)color[k]=original[k]+(color[k]-original[k])*coverage;
   }
   const size_t at=(size_t(y)*w+x)*4;
   for(int k=0;k<4;k++)dst[at+k]=liveshell_canvas::byte(clamp(color[k])*255);
  }
  return;
 }
 if(e.type=="waterwaves"){
  const auto clock=liveshell_waterwaves::frame(e.water,time);
  for(int y=0;y<h;y++)for(int x=0;x<w;x++){
   const double u=(x+.5)/w,v=(y+.5)/h;
   const double coverage=mask?sample(mask->pixels.data(),mask->width,mask->height,u,v)[0]:1;
   const double phase=timeOffset?sample(timeOffset->pixels.data(),timeOffset->width,timeOffset->height,u*e.timeOffsetUvScale[0],v*e.timeOffsetUvScale[1])[0]:0;
   const auto offset=liveshell_waterwaves::displacement(e.water,clock,u,v,coverage,phase);
   const auto color=sample(src,w,h,u+offset[0],v+offset[1]);
   const size_t at=(size_t(y)*w+x)*4;
   for(int k=0;k<4;k++)dst[at+k]=liveshell_canvas::byte(clamp(color[k])*255);
  }
  return;
 }
 if(e.type=="waterflow"){
  const auto& params=e.waterflow;
  if(params.strength==0){std::memcpy(dst,src,size_t(w)*h*4);return;}
  const auto clock=liveshell_waterflow::frame(params,time);
  const auto source=[&](double u,double v){return sample(src,w,h,u,v);};
  for(int y=0;y<h;++y)for(int x=0;x<w;++x){
   const double u=(x+.5)/w,v=(y+.5)/h;
   const auto direction=sample(flow->pixels.data(),flow->width,flow->height,u*e.flowUvScale[0],v*e.flowUvScale[1]);
   const double phase=sample(timeOffset->pixels.data(),timeOffset->width,timeOffset->height,
       u*params.phaseScale,v*params.phaseScale,true)[0];
   const auto color=liveshell_waterflow::sample(params,clock,u,v,direction[0],direction[1],phase,source);
   const size_t at=(size_t(y)*w+x)*4;
   for(int k=0;k<4;++k)dst[at+k]=liveshell_canvas::byte(clamp(color[k])*255);
  }
  return;
 }
 if(e.type=="waterripple"){
  const auto& params=e.waterripple;
  if(params.strength==0&&!params.specular){std::memcpy(dst,src,size_t(w)*h*4);return;}
  liveshell_homography2d::Matrix inverse;
  liveshell_waterripple::prepare(params,inverse);
  const auto clock=liveshell_waterripple::frame(params,w,h,time);
  const auto source=[&](double u,double v){return sample(src,w,h,u,v);};
  const auto normal=[&](double u,double v){
   return sample(flow->pixels.data(),flow->width,flow->height,u,v,true);
  };
  for(int y=0;y<h;++y)for(int x=0;x<w;++x){
   const double u=(x+.5)/w,v=(y+.5)/h;
   const double coverage=mask?sample(mask->pixels.data(),mask->width,mask->height,
       u*e.maskUvScale[0],v*e.maskUvScale[1])[0]:1;
   const auto color=liveshell_waterripple::sample(params,clock,inverse,u,v,coverage,normal,source);
   const size_t at=(size_t(y)*w+x)*4;
   for(int k=0;k<4;++k)dst[at+k]=liveshell_canvas::byte(clamp(color[k])*255);
  }
  return;
 }
 if(e.type=="opacity") {
  // Mask assets have been cropped to their logical content by the importer.
  // Their normalized UV domain therefore excludes source storage padding.
  for(int y=0;y<h;y++)for(int x=0;x<w;x++) {
   const size_t at=(size_t(y)*w+x)*4;
   const double coverage=mask?sample(mask->pixels.data(),mask->width,mask->height,(x+.5)/w,(y+.5)/h)[0]:1;
   std::memcpy(dst+at,src+at,3);
   dst[at+3]=liveshell_canvas::byte(clamp(src[at+3]/255.0*e.alpha*coverage)*255);
  }
  return;
 }
 const double angle=phase(e.speed,time,e.phase),ca=std::cos(e.axis),sa=std::sin(e.axis),c=std::cos(angle),s=std::sin(angle);
 const double pulse=std::pow(std::max(0.0,smooth(e.bounds[0],e.bounds[1],std::sin(phase(e.speed,time,e.phase-.25))*.5+.5)*e.amount),e.power);
 for(int y=0;y<h;y++)for(int x=0;x<w;x++){
  const double u=(x+.5)/w,v=(y+.5)/h;std::array<double,4> color;
  if(e.type=="spin"){
   double dx=(u-e.center[0])*aspect,dy=v-e.center[1];
   double ax=(dx*ca-dy*sa)*e.ratio,ay=dx*sa+dy*ca;
   const double rx=(ax*c-ay*s)/e.ratio,ry=ax*s+ay*c;
   const double nu=(rx*ca+ry*sa)/aspect+e.center[0],nv=-rx*sa+ry*ca+e.center[1];
   const double mask=spin_coverage(e,ax,ay,ca,sa);
   color=sample(src,w,h,u,v);const auto rotated=sample(src,w,h,nu,nv,true);
   for(int k=0;k<4;k++)color[k]+=(rotated[k]-color[k])*mask;
  }else{
   color=sample(src,w,h,u,v);
   for(int k=0;k<3;k++)color[k]*=e.tintlow[k]+(e.tinthigh[k]-e.tintlow[k])*pulse;
  }
  const size_t at=(size_t(y)*w+x)*4;for(int k=0;k<4;k++)dst[at+k]=liveshell_canvas::byte(clamp(color[k])*255);
 }
}
// Componentwise TRS matches the upstream image hierarchy (no shear).
inline Node compose(const Node& parent,const Node& child) {
 const double angle=std::remainder(parent.angle,360.0)*pi/180.0;
 const double c=std::cos(angle),s=std::sin(angle),x=child.x*parent.scaleX,y=child.y*parent.scaleY;
 Node world;
 world.x=parent.x+x*c-y*s;world.y=parent.y+x*s+y*c;
 world.scaleX=parent.scaleX*child.scaleX;world.scaleY=parent.scaleY*child.scaleY;
 world.angle=parent.angle+child.angle;world.visible=parent.visible&&child.visible;
 world.parallaxDepth=child.parallaxDepth?child.parallaxDepth:parent.parallaxDepth;
 world.planarProjection=parent.planarProjection&&child.planarProjection;
 return world;
}
inline bool validTransform(const Node& n) {
 return finite(n.x)&&finite(n.y)&&finite(n.scaleX)&&finite(n.scaleY)&&finite(n.angle);
}
// Modular multiplication stays finite even when finite time*rate overflows.
inline double animationPosition(double seconds,double rate,double total) {
 if(rate==0||seconds==0)return 0;
 int timeExponent=0,rateExponent=0;
 const double timePart=std::frexp(seconds,&timeExponent),ratePart=std::frexp(rate,&rateExponent);
 const int exponent=timeExponent+rateExponent;
 double position=timePart*ratePart;
 if(exponent<0)position=std::fmod(std::ldexp(position,exponent),total);
 else {
  position=std::fmod(position,total);
  for(int i=0;i<exponent;i++) {
   // Doubling a remainder can overflow when total is huge; our total is bounded.
   position=std::fmod(position*2,total);
  }
 }
 return position<0?position+total:position;
}
inline void composite(uint8_t* dst,const std::array<double,4>& src,const Layer& layer) {
 const double sa=clamp(src[3]*layer.alpha),da=dst[3]/255.0;
 if(layer.colorBlendMode) {
  liveshell_color_blend::Rgb backdrop{}, foreground{};
  for(int k=0;k<3;k++) {
   backdrop[k]=dst[k]/255.0;
   foreground[k]=clamp(src[k]*layer.color[k]);
  }
  const auto result=liveshell_color_blend::apply(layer.colorBlendMode,backdrop,foreground,sa);
  for(int k=0;k<3;k++)dst[k]=liveshell_canvas::byte(255*result[k]);
  return;
 }
 if(layer.blend=="multiply"||layer.blend=="screen") {
  const double alpha=sa+da*(1-sa);
  for(int k=0;k<3;k++) {
   const double source=clamp(src[k]*layer.color[k]),backdrop=dst[k]/255.0;
   const double blend=layer.blend=="multiply"?source*backdrop:source+backdrop-source*backdrop;
   const double premul=sa*(1-da)*source+da*(1-sa)*backdrop+sa*da*blend;
   dst[k]=liveshell_canvas::byte(alpha>0?255*premul/alpha:0);
  }
  dst[3]=liveshell_canvas::byte(alpha*255);return;
 }
 double fs=1,fd=1-sa;
 if(layer.blend=="copy")fd=0;
 else if(layer.blend=="lighter")fd=1;
 else if(layer.blend=="source-in"){fs=da;fd=0;}
 else if(layer.blend=="destination-in"){fs=0;fd=sa;}
 else if(layer.blend=="destination-out"){fs=0;fd=1-sa;}
 const double alpha=std::min(1.0,sa*fs+da*fd);
 for(int k=0;k<3;k++){
  const double source=clamp(src[k]*layer.color[k])*layer.particleOverbright;
  dst[k]=liveshell_canvas::byte(alpha>0?(source*sa*fs+dst[k]/255.0*da*fd)/alpha*255:0);
 }
 dst[3]=liveshell_canvas::byte(alpha*255);
}
} // namespace detail

inline void normalizeTextMesh(liveshell_mesh2d::Mesh& mesh,double width,double height) {
 liveshell_mesh2d::Mesh clipped;
 clipped.vertices.reserve(mesh.vertices.size());clipped.indices.reserve(mesh.indices.size());
 for(size_t i=0;i<mesh.vertices.size();i+=4){
  const auto& bottomLeft=mesh.vertices[i];const auto& topRight=mesh.vertices[i+2];
  const double left=.5+bottomLeft.x/width,right=.5+topRight.x/width;
  const double top=.5-topRight.y/height,bottom=.5-bottomLeft.y/height;
  const double x0=std::max(0.,left),x1=std::min(1.,right);
  const double y0=std::max(0.,top),y1=std::min(1.,bottom);
  if(!(x0<x1&&y0<y1))continue;
  const auto between=[](double at,double low,double high,double start,double end){
   return std::clamp(start+(end-start)*((at-low)/(high-low)),start,end);
  };
  const double u0=between(x0,left,right,bottomLeft.u,topRight.u);
  const double u1=between(x1,left,right,bottomLeft.u,topRight.u);
  const double v0=between(y0,top,bottom,topRight.v,bottomLeft.v);
  const double v1=between(y1,top,bottom,topRight.v,bottomLeft.v);
  if(!(u0<u1&&v0<v1))continue;
  const auto first=static_cast<unsigned>(clipped.vertices.size());
  clipped.vertices.insert(clipped.vertices.end(),{{x0,y1,u0,v1},{x1,y1,u1,v1},{x1,y0,u1,v0},{x0,y0,u0,v0}});
  for(auto index:textGlyphIndices)clipped.indices.push_back(first+index);
 }
 mesh=std::move(clipped);
}

inline bool textGlyphWork(const liveshell_mesh2d::Mesh& mesh,int width,int height,size_t& work) {
 constexpr size_t limit=8u<<20;
 for(size_t i=0;i<mesh.vertices.size();i+=4){
  const auto& a=mesh.vertices[i];const auto& c=mesh.vertices[i+2];
  const size_t w=size_t(std::ceil(c.x*width)-std::floor(a.x*width));
  const size_t h=size_t(std::ceil(a.y*height)-std::floor(c.y*height));
  const size_t pixels=2*w*h; // Both triangles can visit the glyph rectangle.
  if(pixels>limit-work)return false;
  work+=pixels;
 }
 return true;
}

inline bool rasterTextPixels(Canvas& out,const Canvas& atlas,const liveshell_mesh2d::Mesh& normalized,std::string& error) {
 if(!detail::valid(out)||!detail::valid(atlas)||&out==&atlas||!validRasterTextMesh(normalized)){
  error="Invalid text raster extent, atlas or glyphs";return false;
 }
 size_t work=0;
 if(!textGlyphWork(normalized,out.width,out.height,work)){error="Text glyph raster work budget exceeded";return false;}
 auto mesh=normalized;
 for(auto& v:mesh.vertices){v.x*=out.width;v.y*=out.height;}
 std::fill(out.pixels.begin(),out.pixels.end(),0);
 const Layer sourceOver;
 return liveshell_mesh2d::rasterize(out.width,out.height,mesh,[&](int x,int y,double u,double v){
  const auto sample=liveshell_canvas::sample_straight_rgba(atlas.pixels.data(),atlas.width,atlas.height,u,v);
  detail::composite(out.pixels.data()+(size_t(y)*out.width+x)*4,sample,sourceOver);
 },error);
}

// Shared CPU/GPU per-frame work bound for the distinct parameterized operation.
// Count actual stored/proxy pixels, not authored layer dimensions. Validate all
// referenced layouts first, including hidden layers, before summing work.
inline bool scaled_blur_work(const std::vector<Layer>& layers,const std::vector<const Canvas*>& assets,std::string& error,
                             int outputWidth=0,int outputHeight=0,double authoredWidth=0,double authoredHeight=0) {
 constexpr size_t limit=128u<<20;
 for(const Layer& l:layers) {
  if(!validCompositionLayer(l)&&!validSolidLayer(l)&&
     (l.asset<0||size_t(l.asset)>=assets.size()||!assets[l.asset]||!detail::valid(*assets[l.asset]))){
   error="invalid scaled blur work asset";return false;
  }
  if((compositionLayer(l)||l.rasterText)&&(outputWidth<1||outputHeight<1||authoredWidth<1e-6||authoredHeight<1e-6)){
   error="missing composition work extent";return false;
  }
  if(!detail::finite(l.scaleX)||!detail::finite(l.scaleY)||!detail::finite(l.alpha)){error="invalid scaled blur work transform";return false;}
  for(const Effect& e:l.effects)if(!valid_filter_options(e)){error="invalid named filter work parameters";return false;}
 }
 size_t used=0;
 for(const Layer& l:layers) {
  if(!l.visible||(l.alpha<=0&&skipZeroLayerAlpha(l))||std::abs(l.scaleX)<1e-12||std::abs(l.scaleY)<1e-12)continue;
  const auto extent=l.rasterText?textRasterExtent(l,outputWidth,outputHeight,authoredWidth,authoredHeight):
      compositionLayer(l)?compositionExtent(l,outputWidth,outputHeight,authoredWidth,authoredHeight):
      solidLayer(l)?solidExtent(l):
                                        std::array<int,2>{assets[l.asset]->width,assets[l.asset]->height};
  const size_t pixels=size_t(extent[0])*extent[1];
  for(const Effect& e:l.effects) {
   size_t work=0;
   if(e.type=="blurprecise")
    work=2*pixels*(e.blurKernel==3?3:e.blurKernel==7?4:7);
   if(e.type=="localcontrast")
    work=2*pixels+30*size_t(liveshell_local_contrast::quarter(extent[0]))*liveshell_local_contrast::quarter(extent[1]);
   if(e.quarterBlur)
    work=(e.mask>=0?3:2)*pixels+(4+e.quarterBlur->kernels[0]+e.quarterBlur->kernels[1])*
        size_t(liveshell_quarter_blur::quarter(extent[0]))*liveshell_quarter_blur::quarter(extent[1]);
   if(e.type=="waterflow"&&e.waterflow.strength!=0)work=7*pixels;
   if(e.type=="waterripple"&&(e.waterripple.strength!=0||e.waterripple.specular))work=(e.mask>=0?4:3)*pixels;
   if(work>limit-used){error="scaled blur sampled tap budget exceeded";return false;}
   used+=work;
  }
 }
 return true;
}

inline liveshell_particle2d::MotionBudget root_motion_budget(const Scene& scene,const Layer& layer,bool history) {
 const bool spaced=scene.spacedTurbulence&&layer.particleChildren.empty()&&
     (scene.timedSpacedTurbulence||!layer.particleControls||!layer.particleControls->timed());
 return liveshell_particle2d::motion_budget(*layer.emitter,scene.expandedParticleMotion,history,spaced);
}

inline bool particle_admission(const Scene& scene,std::size_t& expanded_capacity,bool& has_emitters,std::string& error) {
 using namespace liveshell_particle2d;
 auto fail=[&](const char* why){error=why;return false;};
 const auto& layers=scene.layers;
 if(layers.size()>scene.layerLimit())return fail("source particle layer limit exceeded");
 // Static admission is independent of current births/visibility, so a later
 // accepted frame cannot exceed the same ordinary-layer/candidate capacity.
 size_t emitterCount=0,particleCandidates=0,legacyCandidates=0,ordinaryLayers=0,motionTicks=0,ropePoints=0,followReplay=0;
 size_t legacyMotionTicks=0;
 size_t largeVortexTicks=0;
 const auto motionLimit=scene.expandedParticleSceneBudgets?max_scene_motion_ticks:
     scene.expandedParticleMotion?max_cached_motion_ticks:max_turbulence_ticks;
 const auto replayLimit=scene.expandedParticleSceneBudgets?max_scene_replay_ticks:max_turbulence_ticks;
 const auto chargeMotion=[&](const Emitter& emitter,bool worldAnchors,MotionBudget budget,
                            std::optional<std::size_t> totalReservation=std::nullopt){
  const auto ticks=motion_tick_bound(emitter,worldAnchors,budget,totalReservation);
  if(emitter.largeVortex)largeVortexTicks+=ticks;
  else motionTicks+=ticks;
  if(budget!=MotionBudget::Expanded)legacyMotionTicks+=ticks;
  return ticks;
 };
 size_t independentReplayPools=0;
 bool hasExpandedAnalyticalSprites=false;
 bool hasExpandedAnalyticalTrails=false;
 size_t largeAudioReserve=0;
 const auto particleLimit=std::min(scene.particleCapacity,liveshell_particle2d::max_prepared_particles);
 const auto emitterLimit=std::min(scene.particleEmitterCapacity,liveshell_particle2d::max_root_emitters);
 for(const Layer& l:layers){
  if(l.nextFrameAsset!=-1||l.nextFrameWeight!=0||l.atlasBorder||l.particleSheet||l.particleSprite||l.particleRibbon||
     l.particleRibbonRepeat||l.particleOverbright!=1||l.particleCaptureStart||l.particleSoftness)
   return fail("Prepared sprite sampling is invalid on a source layer");
  if(!l.emitter){
   if(l.particleWarmupUs||l.particleAtlas||l.particleRefraction||l.particleChildrenOnly||l.particleWorldSpace||l.particleAudio||l.particleProjection||
      l.particleRateCeiling!=1||
      !l.particleChildren.empty())return fail("Particle playback controls require an emitter");
   ++ordinaryLayers;continue;
  }
  if(++emitterCount>emitterLimit)return fail("particle emitter limit exceeded");
  const auto& e=*l.emitter;
  if(l.particleProjection&&(!l.particleProjection->valid()||!e.extendedBudget||e.perspective||e.trail||e.rope||
     e.legacyAppearance||e.circleSequence||l.particleChildrenOnly||
     (l.node>=0&&(size_t(l.node)>=scene.nodes.size()||scene.nodes[l.node].parent>=0))||
     std::any_of(l.particleChildren.begin(),l.particleChildren.end(),[](const auto& child){return bool(child.emitter.spriteTilt);})))
   return fail("Particle object projection requires a root orthographic sprite without tilted children");
  if(l.particleAudio&&(!l.particleAudio->valid()||!e.period_us||e.burst||e.trail||e.rope||
     e.legacyAppearance||l.particleRefraction||l.particleChildrenOnly||!l.particleChildren.empty()))
   return fail("Particle audio requires an independent continuous sprite emitter");
  const bool expandedAnalyticalTrail=supports_expanded_analytical_trails(e);
  if(expandedAnalyticalTrail&&(l.particleWorldSpace||l.particleRefraction||
      l.particleChildrenOnly||!l.particleChildren.empty()))
   return fail("Large analytical particle trails require an independent local emitter");
  hasExpandedAnalyticalTrails|=expandedAnalyticalTrail;
  if(e.spriteTilt&&(l.particleChildrenOnly||(!scene.composedParticleTilt&&
     (l.particleRefraction||l.particleWorldSpace||!l.particleChildren.empty()))))
   return fail("Composed particle tilt requires schema 174 and a drawable orthographic sprite");
  if(e.largeVortex&&(l.particleRefraction||!l.particleChildren.empty()||l.particleChildrenOnly||
     (l.particleControls&&l.particleControls->timed())))
   return fail("Large particle vortex requires an independent emitter with fixed timing");
  if(l.particleControls){
   const double rate=l.particleControls->rate.value_or(1.);
   const double lifetime=l.particleControls->lifetime.value_or(1.);
   if(!(rate>=0&&rate<=l.particleRateCeiling&&lifetime>=0&&lifetime<=1))
    return fail("Live particle timing exceeds the reserved range");
  }
  if(e.rate_hz||l.particleRateCeiling!=1){
   const bool analytical=!e.trail&&!uses_integrated_motion(e)&&!e.turbulentVelocity;
   const bool localTrail=e.trail&&
       (!e.vortex||e.vortex->target.space==ControlSpace::Local)&&
       std::all_of(e.controlForces.begin(),e.controlForces.end(),
           [](const auto& force){return force.target.space==ControlSpace::Local;});
   const bool independent=e.period_us&&!e.rope&&!e.legacyAppearance&&!l.particleRefraction&&
      !l.particleChildrenOnly&&l.particleChildren.empty();
   if(e.rate_hz&&(!independent||!e.trail))
    return fail("Exact particle rates require independent sprite trails");
   if(l.particleRateCeiling!=1&&(l.particleRateCeiling!=2||!l.particleControls||!l.particleControls->rate||
      !independent||l.particleWorldSpace||(e.controlOrigin&&e.controlOrigin->space!=ControlSpace::Local)||
      (!analytical&&!(scene.wideTrailRate&&localTrail))))
    return fail("Wider live particle rate requires an independent analytical sprite or schema 169 local trail");
  }
  const char* reason=nullptr;
  const bool worldAnchors=usesParticleFollowHistory(l);
  const auto budget=root_motion_budget(scene,l,needs_motion_history(*l.emitter,worldAnchors));
  if(!liveshell_particle2d::valid(*l.emitter,reason,worldAnchors,budget)){error=reason?reason:"invalid particle emitter";return false;}
  if(l.particleWarmupUs>60000000||l.font!=-1||!l.text.empty()||l.fontSizePx!=128||l.textPadding!=0||
     l.textHorizontal!=liveshell_text::Horizontal::Center||l.textVertical!=liveshell_text::Vertical::Center||
     !l.frames.empty()||l.animationRate!=1||l.puppet!=-1||!l.puppetAnimations.empty()||!l.effects.empty()||
     l.width!=1||l.height!=1||(l.blend!="source-over"&&l.blend!="lighter"))
   return fail("unsupported particle emitter layer controls");
  if(e.legacyAppearance&&(l.blend!="lighter"||l.particleAtlas||l.particleRefraction||
     l.particleWorldSpace||l.particleChildrenOnly||!l.particleChildren.empty()))
   return fail("Legacy particle material requires an independent additive sprite");
  if((e.frontFaceOnly||e.alphaGain!=1)&&(l.particleRefraction||l.particleChildrenOnly))
   return fail("Stock particle raster controls require a non-refractive sprite");
  if(e.perspective&&(l.particleWorldSpace||l.particleChildrenOnly||l.particleRefraction))
   return fail("Perspective particles require an independent sprite emitter");
  if(e.perspective&&!l.particleChildren.empty()&&!scene.projectedStaticParticleChildren)
   return fail("Projected Static particle children require schema 139");
  if(l.particleWorldSpace){
   using liveshell_particle2d::ControlSpace;
   if((e.rope&&e.rope->trailSeconds==0)||(e.controlOrigin&&e.controlOrigin->space!=ControlSpace::Local)||
      (e.vortex&&e.vortex->target.space!=ControlSpace::Local)||
      std::any_of(e.controlForces.begin(),e.controlForces.end(),
          [](const auto& force){return force.target.space!=ControlSpace::Local;}))
    return fail("Worldspace particle requires independent geometry and local emission and forces");
  }
  if(liveshell_particle2d::needs_pool_playback(e))++independentReplayPools;
  if(l.particleChildrenOnly&&(l.particleChildren.empty()||l.particleAtlas||l.particleRefraction||e.trail||e.rope))
   return fail("Invalid child-only particle group");
  if(liveshell_particle2d::uses_dense_emission(e)&&(l.particleRefraction||!l.particleChildren.empty()))
   return fail("Dense sprite emission requires a non-refractive emitter without children");
  if((e.trail||e.rope)&&std::any_of(l.particleChildren.begin(),l.particleChildren.end(),[](const auto& child){
      return child.mode==ChildMode::Spawn||child.mode==ChildMode::Death;
     }))return fail("Particle trail or rope children must be Static or Event Follow");
  if(e.rope&&(l.particleAtlas||l.particleRefraction))return fail("Particle rope requires a static color texture");
  ropePoints+=liveshell_particle2d::rope_point_bound(e);
  if(ropePoints>liveshell_particle2d::max_rope_points)return fail("Particle rope point budget exceeded");
  if(l.particleRefraction&&(l.particleAtlas||!e.extendedBudget||!l.particleRefraction->valid()))
   return fail("Invalid particle refraction controls");
  if(e.overbright!=1&&!e.extendedBudget)return fail("Particle Overbright requires extended emitter support");
  const size_t parentBound=liveshell_particle2d::concurrent_bound(e);
  const bool expandedAnalyticalSprite=parentBound>max_dense_particles&&supports_expanded_analytical_sprites(e);
  hasExpandedAnalyticalSprites|=expandedAnalyticalSprite;
  if(expandedAnalyticalSprite&&l.particleAudio)largeAudioReserve+=parentBound;
  chargeMotion(e,worldAnchors,budget);
  size_t bound=parentBound;
  if(l.particleChildren.size()>liveshell_particle2d::max_child_emitters||
     (!l.particleChildren.empty()&&!e.extendedBudget))return fail("invalid particle child count");
  for(const auto& child:l.particleChildren){
   const auto& leaf=child.emitter;
   if(leaf.spriteTilt&&!scene.composedParticleTilt)return fail("Child particle tilt requires schema 174");
   if(leaf.legacyAppearance)return fail("Legacy particle material cannot be used by a child emitter");
   const bool stationary=child.mode==liveshell_particle2d::ChildMode::Static;
   if(bool(leaf.perspective)!=bool(e.perspective)||(leaf.perspective&&!stationary))
    return fail("Perspective particles require projected Static children of a projected root");
   if(leaf.perspective){
    const auto& rootDepth=*e.perspective;
    const auto& childDepth=*leaf.perspective;
    if(childDepth.origin!=rootDepth.origin||childDepth.scale!=rootDepth.scale||
       childDepth.fov!=rootDepth.fov||childDepth.near!=rootDepth.near||childDepth.far!=rootDepth.far)
     return fail("Projected Static particle child must inherit the root depth transform and camera");
   }
   if(leaf.circleSequence)return fail("Particle circle sequence requires a root emitter");
   if(leaf.rope)return fail("Particle rope requires a root emitter");
   if(liveshell_particle2d::uses_dense_emission(leaf))return fail("Dense sprite emission requires a root emitter");
   const bool follow=child.mode==liveshell_particle2d::ChildMode::Follow;
   const bool recurring=follow&&leaf.period_us;
   const bool expandedFollow=scene.expandedParticleFollow&&follow;
   const bool followTurbulence=expandedFollow&&leaf.turbulence.has_value();
   const bool independentSpawn=uses_independent_spawn_lifetime(e,child);
   const bool death=child.mode==ChildMode::Death;
   const auto eventParents=death?spawn_parent_bound(e,death_parent_window(e,child)):
       independentSpawn?spawn_parent_bound(e,spawn_parent_window(child)):parentBound;
   if(independentSpawn&&(!scene.independentSpawnLifetime||usesParticleTiming(l)||needs_pool_playback(e)||
      eventParents>max_analytical_particles))
    return fail("Independent Event Spawn lifetime requires schema 175 and a bounded analytical parent schedule");
   if(death&&(!scene.deathParticleEvents||usesParticleTiming(l)||needs_pool_playback(e)||
      uses_integrated_motion(e)||eventParents>max_analytical_particles))
    return fail("Event Death requires schema 178 and a bounded analytical parent schedule and motion");
   const bool allowsWorldSpace=follow||death||(child.mode==ChildMode::Spawn&&scene.worldSpaceSpawn);
   if(child.asset<0||leaf.start_us||leaf.rate_hz||child.warmupUs>60000000||(child.worldSpace&&!allowsWorldSpace)||
      (!stationary&&((!recurring&&(!leaf.burst||leaf.period_us))||(!expandedFollow&&child.warmupUs)||
          (leaf.turbulence&&!followTurbulence)||leaf.vortex||!leaf.controlForces.empty()||
          (leaf.controlOrigin&&leaf.controlOrigin->space!=liveshell_particle2d::ControlSpace::Local)||
          (!recurring&&!independentSpawn&&!death&&leaf.delay_us+leaf.lifetime_max_us>e.lifetime_min_us+child.warmupUs)))||
      !(std::abs(child.offset[0])<=1e6&&std::abs(child.offset[1])<=1e6&&std::abs(child.angle)<=360)||
      !(child.scale[0]>0&&child.scale[0]<=64&&child.scale[1]>0&&child.scale[1]<=64))
    return fail("invalid particle child");
   const auto leafBudget=motion_budget(leaf,scene.expandedParticleMotion&&stationary,false);
   if(!liveshell_particle2d::valid(leaf,reason,false,leafBudget)){error=reason?reason:"invalid particle child emitter";return false;}
   if(stationary&&liveshell_particle2d::needs_pool_playback(leaf))++independentReplayPools;
   const auto leafBound=follow?liveshell_particle2d::follow_particle_bound(e,leaf,child.warmupUs):liveshell_particle2d::concurrent_bound(leaf);
   bound+=stationary?leafBound:eventParents*leafBound;
   if(followTurbulence){
    if(chargeMotion(leaf,false,leafBudget,parentBound*leafBound)>liveshell_particle2d::max_turbulence_ticks)
     return fail("Particle Event Follow turbulence step budget exceeded");
   }else chargeMotion(leaf,false,leafBudget);
   if(recurring&&liveshell_particle2d::needs_pool_playback(leaf)){
    followReplay+=parentBound*liveshell_particle2d::follow_attempt_bound(e,leaf,child.warmupUs)*(*leaf.poolLimit+1);
    if(followReplay>liveshell_particle2d::max_follow_replay_work)return fail("Particle Event Follow replay budget exceeded");
   }
  }
  if(independentReplayPools>liveshell_particle2d::max_independent_replay_pools)
   return fail("Particle independent replay pool budget exceeded");
  if(motionTicks>motionLimit||legacyMotionTicks>replayLimit)return fail("Particle turbulence step budget exceeded");
  if(largeVortexTicks&&motionTicks+largeVortexTicks>max_large_vortex_ticks)
   return fail("Large particle vortex scene step budget exceeded");
  if(bound>particleLimit-particleCandidates)return fail("particle candidate budget exceeded");
  particleCandidates+=bound;
  if(!e.extendedBudget)legacyCandidates+=bound;
 }
 if(particleCandidates-largeAudioReserve>previous_large_scene_particles&&!hasExpandedAnalyticalTrails)
  return fail("Particle candidate budget above 4096 requires a large analytical trail emitter or eligible audio sprites");
 if(particleCandidates>liveshell_particle2d::previous_prepared_particles&&
     !hasExpandedAnalyticalSprites&&!hasExpandedAnalyticalTrails)
  return fail("Expanded particle candidate budget requires a large analytical sprite or trail emitter");
 if(legacyCandidates>liveshell_particle2d::legacy_max_particles)return fail("particle candidate budget exceeded");
 if(ordinaryLayers+legacyCandidates>scene.layerLimit())return fail("expanded particle layer budget exceeded");
 expanded_capacity=ordinaryLayers+particleCandidates;has_emitters=emitterCount!=0;
 error.clear();return true;
}

inline bool validCameraZoom(double zoom) {return zoom>=.01&&zoom<=100;}

// Validation/evaluation never changes input pixels. Publish only a complete
// candidate, preserving the previous result on every validation failure.
inline bool prepare(PreparedScene& result,const Scene& scene,const std::vector<const Canvas*>& assets,int outputWidth,int outputHeight,double seconds,std::string& error,PrepareTarget target=PrepareTarget::Software,const Canvas* excludedOutput=nullptr,ParticlePlayback* playback=nullptr,const liveshell_scene_artwork::Indices& mediaIndices=liveshell_scene_artwork::no_indices) {
 auto fail=[&](const char* why){error=why;return false;};error.clear();
 if(target!=PrepareTarget::Software&&target!=PrepareTarget::Gpu)return fail("invalid scene preparation target");
 if(outputWidth<1||outputWidth>2048||outputHeight<1||outputHeight>2048||!detail::finite(scene.width)||!detail::finite(scene.height)||scene.width<1e-6||scene.height<1e-6||!detail::finite(scene.clearcolor))return fail("invalid scene/output dimensions or color");
 if(!std::isfinite(seconds))return fail("nonfinite animation time");
 if(!detail::finite(scene.cameraX)||!detail::finite(scene.cameraY)||!detail::finite(scene.cameraAngle)||
    !validCameraZoom(scene.cameraZoom))return fail("invalid orthographic camera");
 if(scene.cameraShake&&!liveshell_camera_shake::valid(*scene.cameraShake))return fail("invalid camera shake");
 const auto shake=scene.cameraShake?liveshell_camera_shake::offset(*scene.cameraShake,seconds):std::array<double,2>{};
 liveshell_parallax::Point parallax{};
 if(scene.parallax){
  if(!liveshell_parallax::valid(*scene.parallax)||
     !(std::abs(scene.parallaxPointer[0])<=.5&&std::abs(scene.parallaxPointer[1])<=.5))return fail("invalid camera parallax");
  const double strength=scene.parallax->amount*scene.parallax->influence;
  parallax={scene.parallaxPointer[0]*scene.width*strength,scene.parallaxPointer[1]*scene.height*strength};
 }
 const double cameraRadians=std::remainder(scene.cameraAngle,360.0)*detail::pi/180,cameraC=std::cos(cameraRadians),cameraS=std::sin(cameraRadians);
 const double centerX=scene.width*.5,centerY=scene.height*.5;
 const auto projectPose=[&](auto& pose,const std::optional<liveshell_parallax::Point>& depth){
  const double dx=pose.x-scene.cameraX-shake[0],dy=pose.y-scene.cameraY-shake[1];
  pose.x=dx*cameraC+dy*cameraS;pose.y=-dx*cameraS+dy*cameraC;pose.angle-=scene.cameraAngle;
  if(depth){
   pose.x+=parallax[0]*(*depth)[0];
   pose.y+=parallax[1]*(*depth)[1];
  }
  if(scene.cameraZoom!=1){
   pose.x=centerX+(pose.x-centerX)*scene.cameraZoom;
   pose.y=centerY+(pose.y-centerY)*scene.cameraZoom;
   pose.scaleX*=scene.cameraZoom;
   pose.scaleY*=scene.cameraZoom;
  }
 };
 if(scene.nodes.size()>512||scene.layers.size()>scene.layerLimit()||assets.size()>1024||scene.puppets.size()>128||scene.fonts.size()>16)return fail("layer/asset/font limit exceeded");
 size_t expandedCapacity=0;bool hasEmitters=false;
 if(!particle_admission(scene,expandedCapacity,hasEmitters,error))return false;
 if(hasEmitters&&(seconds<0||seconds>1e9))return fail("particle scene time outside supported range");
 const std::uint64_t particleTimeUs=hasEmitters?static_cast<std::uint64_t>(seconds*1000000.0):0;
 // Resolve in parent order even when the manifest lists children first. Each
 // walk is bounded by the node count, so cycles cannot recurse or hang.
 std::vector<Node> worlds(scene.nodes.size());
 std::vector<bool> resolved(scene.nodes.size(),false);
 for(size_t i=0;i<scene.nodes.size();i++) {
  const Node& n=scene.nodes[i];
  if(n.parent < -1||n.parent>=int(scene.nodes.size())||!detail::validTransform(n))return fail("invalid node transform/parent");
  if(n.parallaxDepth&&(!scene.parallax||!liveshell_parallax::validDepth(*n.parallaxDepth)))return fail("invalid parallax depth");
 }
 for(size_t i=0;i<scene.nodes.size();i++) {
  std::vector<int> chain;int at=int(i);
  while(at>=0&&!resolved[at]) {
   if(chain.size()>=scene.nodes.size())return fail("node cycle/depth exceeded");
   chain.push_back(at);at=scene.nodes[at].parent;
  }
  for(auto it=chain.rbegin();it!=chain.rend();++it) {
   const Node& n=scene.nodes[*it];
   worlds[*it]=n.parent<0?n:detail::compose(worlds[n.parent],n);
   if(!detail::validTransform(worlds[*it]))return fail("invalid world node transform");
   resolved[*it]=true;
  }
 }
 PreparedScene candidate;
 if(!validDrawOrder(scene.drawOrder,scene.layers.size()))return fail("invalid scene draw order");
 if(scene.drawOrder.empty())candidate.layers=scene.layers;
 else {
  candidate.layers.reserve(scene.layers.size());
  for(const auto index:scene.drawOrder)candidate.layers.push_back(scene.layers[index]);
 }
 candidate.geometry.resize(candidate.layers.size());
 auto& layers=candidate.layers;auto& geometry=candidate.geometry;
 const auto playbackSlot=[&](size_t i){return scene.drawOrder.empty()?i:scene.drawOrder[i];};
 auto& scratchBytes=candidate.scratchBytes;auto& meshMaskNeeded=candidate.meshMaskNeeded;
 size_t posedVertices=0,posedTriangles=0,meshPixelWork=0,textPixelWork=0,textRasterPixels=0;
 const auto prepareMesh=[&](liveshell_mesh2d::Mesh& mesh,const Layer& layer){
  if(mesh.vertices.size()>16384||mesh.indices.size()%3!=0||mesh.indices.size()/3>32768)
   return fail("invalid posed geometry budget or triangles");
  posedVertices+=mesh.vertices.size();posedTriangles+=mesh.indices.size()/3;
  if(posedVertices>65536||posedTriangles>131072)return fail("posed geometry budget exceeded");
  const double radians=std::remainder(layer.angle,360.0)*detail::pi/180,c=std::cos(radians),s=std::sin(radians);
  for(auto& vertex:mesh.vertices){
   const double x=vertex.x*layer.scaleX,y=vertex.y*layer.scaleY;
   vertex.x=(layer.x+x*c-y*s)*outputWidth/scene.width;
   vertex.y=(scene.height-layer.y-x*s-y*c)*outputHeight/scene.height;
   if(!detail::finite(vertex.x)||!detail::finite(vertex.y))return fail("invalid posed world vertex");
   if(!detail::finite(vertex.u)||!detail::finite(vertex.v))return fail("invalid posed vertex UV");
  }
  for(const auto index:mesh.indices)if(index>=mesh.vertices.size())return fail("invalid posed vertex index");
  // Bound clipped triangle traversal before changing the software output.
  if(target==PrepareTarget::Software)for(size_t i=0;i<mesh.indices.size();i+=3){
   const auto& a=mesh.vertices[mesh.indices[i]];const auto& b=mesh.vertices[mesh.indices[i+1]];const auto& c0=mesh.vertices[mesh.indices[i+2]];
   const long double area=(static_cast<long double>(b.x)-a.x)*(static_cast<long double>(c0.y)-a.y)-(static_cast<long double>(b.y)-a.y)*(static_cast<long double>(c0.x)-a.x);
   if(std::abs(area)<=1e-12L)continue;
   const double left=std::min({a.x,b.x,c0.x}),right=std::max({a.x,b.x,c0.x}),top=std::min({a.y,b.y,c0.y}),bottom=std::max({a.y,b.y,c0.y});
   if(right<.5||bottom<.5||left>outputWidth-.5||top>outputHeight-.5)continue;
   const int x0=int(std::ceil(std::max(0.0,left-.5))),x1=int(std::floor(std::min(outputWidth-1.0,right-.5)));
   const int y0=int(std::ceil(std::max(0.0,top-.5))),y1=int(std::floor(std::min(outputHeight-1.0,bottom-.5)));
   if(x1>=x0&&y1>=y0)meshPixelWork+=size_t(x1-x0+1)*size_t(y1-y0+1);
   if(meshPixelWork>(2u<<20))return fail("mesh pixel work budget exceeded");
  }
  return true;
 };
 auto validAsset=[&](int index) {return index>=0&&size_t(index)<assets.size()&&assets[index]&&assets[index]!=excludedOutput&&detail::valid(*assets[index]);};
 for(const auto& font:scene.fonts){
  if(!validAsset(font.asset))return fail("invalid font atlas asset");
  liveshell_mesh2d::Mesh unused;const char* reason=nullptr;
  liveshell_text::Options options;options.boxWidth=options.boxHeight=1;options.fontSizePx=1;
  if(!liveshell_text::layout(font.view(),options,nullptr,0,unused,reason,scene.unicodeText)){error=reason?reason:"invalid font metadata";return false;}
 }
 auto effectTexture=[&](int& asset,const std::vector<Frame>& frames,double rate) {
  if(asset < -1||!std::isfinite(rate)||rate<0||frames.size()>4096)return fail("invalid effect texture parameters");
  if(frames.empty())return asset<0||validAsset(asset)||fail("invalid effect texture asset");
  double total=0;
  for(const Frame& frame:frames){
   if(!validAsset(frame.asset)||!std::isfinite(frame.duration)||frame.duration<=0||frame.duration>1e9)return fail("invalid effect texture frame");
   const double previous=total;total+=frame.duration;
   if(!std::isfinite(total)||total>1e9||total<=previous)return fail("effect texture duration limit exceeded");
  }
  const double position=detail::animationPosition(seconds,rate,total);
  double end=0;asset=frames.back().asset;
  for(const Frame& frame:frames){end+=frame.duration;if(position<end){asset=frame.asset;break;}}
  return true;
 };
 const auto validAtlas=[&](const liveshell_particle2d::Atlas& atlas,int asset){
  if(atlas.frames.size()<2||atlas.frames.size()>liveshell_particle2d::max_atlas_frames||
     atlas.frames.front()!=asset||!validAsset(asset))return fail("Invalid particle atlas frames");
  const auto& first=*assets[asset];
  if(atlas.sheet){
   const auto& sheet=*atlas.sheet;
   if(atlas.border||sheet.origins.size()!=atlas.frames.size()||
      !std::all_of(atlas.frames.begin(),atlas.frames.end(),[&](int frame){return frame==asset;})||
      !liveshell_particle2d::validSheetExtent(sheet.extent)||
      !std::all_of(sheet.origins.begin(),sheet.origins.end(),liveshell_particle2d::validSheetOrigin))
    return fail("Invalid particle sheet windows");
  }
  if(atlas.border&&(first.width<3||first.height<3))return fail("Padded particle atlas frame is too small");
  for(int frame:atlas.frames)if(!validAsset(frame)||assets[frame]->width!=first.width||
     assets[frame]->height!=first.height)return fail("Invalid particle atlas frame asset or extent");
  return true;
 };
 for(Layer& l:layers){
  using namespace liveshell_scene_artwork;
  if(l.mediaArtwork!=Provider::None){
   if(!isProvider(l.mediaArtwork)||!validAsset(l.asset)||l.font>=0||l.puppet>=0||l.emitter||l.vertexSkew||!l.frames.empty())
    return fail("Media artwork requires an ordinary static raster layer");
   const int replacement=assetIndex(mediaIndices,l.mediaArtwork);
   if(replacement>=0)l.asset=replacement;
   l.mediaArtwork=Provider::None;
  }
  for(auto& effect:l.effects){
   if(effect.mediaArtwork==Provider::None)continue;
   if(!isProvider(effect.mediaArtwork)||effect.type!="textureblend"||!validAsset(effect.flow)||l.puppet>=0||l.emitter)
    return fail("Media artwork effect requires a saved Texture Blend raster");
   const int replacement=assetIndex(mediaIndices,effect.mediaArtwork);
   if(replacement>=0){effect.flow=replacement;effect.flowUvScale={1,1};}
   effect.mediaArtwork=Provider::None;
  }
  if(l.particleRefraction&&l.particleRefraction->normalAsset>=0&&!validAsset(l.particleRefraction->normalAsset))
   return fail("Invalid particle refraction asset");
  for(const auto& child:l.particleChildren){
   if(!validAsset(child.asset))return fail("invalid particle child asset");
   if(child.atlas&&!validAtlas(*child.atlas,child.asset))return false;
  }
  if(l.node < -1||l.node>=int(worlds.size()))return fail("invalid layer node");
  if(l.fullscreenComposition&&(!compositionLayer(l)||l.captureWhenHidden||l.width!=scene.width||
      l.height!=scene.height||(l.node>=0&&scene.nodes[l.node].parent>=0)))
   return fail("Fullscreen composition requires a scene-sized root capture");
  if(l.viewportCapture&&(!validViewportCapture(l)||l.width!=scene.width||l.height!=scene.height||
     (l.node>=0&&scene.nodes[l.node].parent>=0)))
   return fail("Viewport capture requires a scene-sized root composition");
  if(l.rasterText)return fail("text raster requires a prepared layer");
  if(l.font < -1||l.font>=int(scene.fonts.size()))return fail("invalid layer font");
  const bool textLayer=l.font>=0;
  if(textLayer){
   if(l.asset!=scene.fonts[l.font].asset||l.puppet!=-1||!l.puppetAnimations.empty()||!l.frames.empty()||
      (!l.effects.empty()&&(l.blend!="source-over"||l.vertexSkew)))
    return fail("text requires its atlas, no puppet or frames, and source-over for effects");
  }else if(!l.text.empty()||l.textMaxWidth||l.textMaxRows||l.textEllipsis||l.textAnchor)return fail("text requires a font");
  if(!std::isfinite(l.animationRate)||l.animationRate<0||l.frames.size()>4096)return fail("invalid animation rate/frame count");
  if(l.textureFrame < -1||l.textureFrame>=int(l.frames.size()))return fail("invalid selected texture frame");
  if(l.effects.size()>liveshell_source_shader::maxLayerEffects)return fail("effect limit exceeded");
  if(l.copyBackground&&!validCopyBackgroundLayer(l))return fail("Copy Background requires a supported raster or text effect layer");
  if((l.shaderCapture>=0||l.captureWhenHidden||l.captureEffectOutput)&&!validShaderCaptureLayer(l))return fail("Invalid shader capture layer");
  const bool hasActiveEffects=std::any_of(l.effects.begin(),l.effects.end(),effectVisible);
  if(compositionLayer(l)){
   if(!validCompositionLayer(l))return fail("Composition source requires a planar layer without source frames");
  }else if(solidLayer(l)){
   if(!validSolidLayer(l))return fail("Solid source requires an ordinary planar quad with a bounded integral extent");
   if(hasActiveEffects){
    const auto [width,height]=solidExtent(l);
    scratchBytes=std::max(scratchBytes,4*size_t(width)*height);
   }
  }else if(l.frames.empty()) {
   if(!validAsset(l.asset))return fail("invalid or aliased layer asset");
   if(l.particleAtlas&&!validAtlas(*l.particleAtlas,l.asset))return false;
   if(hasActiveEffects&&!textLayer)scratchBytes=std::max(scratchBytes,assets[l.asset]->pixels.size());
  }else {
   double total=0;
   for(const Frame& frame:l.frames) {
    if(!validAsset(frame.asset)||!std::isfinite(frame.duration)||frame.duration<=0||frame.duration>1e9)return fail("invalid animation frame");
    const double previous=total;total+=frame.duration;
    if(!std::isfinite(total)||total>1e9||total<=previous)return fail("animation duration limit exceeded");
    if(hasActiveEffects)scratchBytes=std::max(scratchBytes,assets[frame.asset]->pixels.size());
   }
   if(l.textureFrame>=0)l.asset=l.frames[l.textureFrame].asset;
   else {
    const double position=detail::animationPosition(seconds,l.animationRate,total);
    double end=0;l.asset=l.frames.back().asset;
    for(const Frame& frame:l.frames){end+=frame.duration;if(position<end){l.asset=frame.asset;break;}}
   }
  }
  if(!detail::finite(l.x)||!detail::finite(l.y)||!detail::finite(l.width)||!detail::finite(l.height)||!detail::finite(l.scaleX)||!detail::finite(l.scaleY)||!detail::finite(l.angle)||!detail::finite(l.alpha)||!detail::finite(l.color)||l.width<1e-6||l.height<1e-6)return fail("invalid layer transform/color");
  if(!validLayerColorBlend(l))return fail("invalid layer color blend mode");
  if(l.planarMesh||(l.vertexSkew&&!validVertexSkew(l)))return fail("invalid source vertex skew layer");
  if(l.blend!="source-over"&&l.blend!="copy"&&l.blend!="lighter"&&l.blend!="multiply"&&l.blend!="screen"&&l.blend!="source-in"&&l.blend!="destination-in"&&l.blend!="destination-out")return fail("unsupported layer blend");
  for(Effect& e:l.effects){
   if(e.type!="spin"&&e.type!="pulse"&&e.type!="opacity"&&e.type!="waterwaves"&&e.type!="waterflow"&&e.type!="waterripple"&&e.type!="shake"&&e.type!="blurprecise3"&&e.type!="blurprecise"&&e.type!="blur"&&e.type!="localcontrast"&&e.type!="foliagesway"&&e.type!="shine"&&e.type!="godrays"&&e.type!="gradientcolor"&&e.type!="tint"&&e.type!="textureblend"&&e.type!="sourceshader"&&e.type!="shadergraph")return fail("unsupported named effect");
   if(!valid_filter_options(e))return fail("Unsupported named filter parameters");
   if(e.shaderProgram>=0){
    if(l.emitter||(l.puppet>=0&&e.type!="sourceshader"))return fail("Invalid source shader layer geometry");
    continue;
   }
   if(e.type=="textureblend"){
    if(l.emitter||!validAsset(e.flow))return fail("Texture Blend requires a raster layer and color texture");
    continue;
   }
   if(e.type=="tint"){
    if(l.emitter||(e.mask>=0&&!validAsset(e.mask)))return fail("Tint requires a raster layer and valid mask");
    continue;
   }
   if(e.quarterBlur){
    if(l.puppet>=0||l.emitter||(e.mask>=0&&!validAsset(e.mask)))
     return fail("Blur requires a planar quad and valid mask");
    continue;
   }
   if(e.type=="waterflow"){
    if(l.puppet!=-1||l.emitter||!validAsset(e.flow)||!validAsset(e.timeOffset))
     return fail("Water Flow requires a planar quad and two valid data textures");
    continue;
   }
   if(e.type=="waterripple"){
    if(l.emitter||!validAsset(e.flow)||(e.mask>=0&&!validAsset(e.mask)))
     return fail("Water Ripple requires a valid image source and normal and mask textures");
    continue;
   }
   if(e.type=="foliagesway"){
    if(!validAsset(e.foliageNoise)||(e.mask>=0&&!validAsset(e.mask)))return fail("invalid foliage noise or mask texture");
    continue;
   }
   if(e.gradientColor&&e.gradientMask>=0&&!validAsset(e.gradientMask))return fail("invalid gradient color mask");
   if(e.shine&&(l.puppet!=-1||l.emitter||
      (e.shineNoise>=0&&!validAsset(e.shineNoise))||(e.shineMask>=0&&!validAsset(e.shineMask))))
    return fail("Shine and God Rays require ordinary image layers and valid data textures");
   if(!detail::finite(e.speed)||!detail::finite(e.phase)||!detail::finite(e.amount)||!detail::finite(e.power)||!detail::finite(e.center)||!detail::finite(e.ratio)||!detail::finite(e.masksize)||!detail::finite(e.feather)||!detail::finite(e.axis)||!detail::finite(e.bounds)||!detail::finite(e.tintlow)||!detail::finite(e.tinthigh)||e.ratio<=1e-9||e.feather<0||e.masksize<0||e.bounds[1]<=e.bounds[0]||e.amount<0||e.power<0||e.power>16)return fail("invalid effect parameters");
   if(!detail::finite(e.alpha))return fail("invalid opacity parameters");
   if(e.type!="opacity"&&e.type!="waterwaves"&&e.type!="shake"&&(e.mask!=-1||!e.maskFrames.empty()||e.maskAnimationRate!=1))return fail("texture masks unsupported for this effect");
   if(e.type!="waterwaves"&&e.type!="shake"&&(e.timeOffset!=-1||!e.timeOffsetFrames.empty()||e.timeOffsetAnimationRate!=1))return fail("phase maps unsupported for this effect");
   if(e.type!="waterwaves"&&e.timeOffsetUvScale!=std::array<double,2>{1,1})return fail("separate phase coordinates unsupported for this effect");
   if(e.type!="shake"&&(e.flow!=-1||!e.flowFrames.empty()||e.flowAnimationRate!=1||e.flowUvScale!=std::array<double,2>{1,1}||e.maskUvScale!=std::array<double,2>{1,1}))return fail("flow maps unsupported for this effect");
   if(!detail::finite(e.timeOffsetUvScale)||e.timeOffsetUvScale[0]<=0||e.timeOffsetUvScale[1]<=0)return fail("invalid phase-map coordinates");
   if(!detail::finite(e.flowUvScale)||e.flowUvScale[0]<=0||e.flowUvScale[1]<=0||!detail::finite(e.maskUvScale)||e.maskUvScale[0]<=0||e.maskUvScale[1]<=0)return fail("invalid flow or displaced-mask coordinates");
   if(e.type=="waterwaves"&&!liveshell_waterwaves::prepare(e.water))return fail("invalid waterwaves parameters or perspective");
   if(e.type=="shake"&&!liveshell_shake::prepare(e.shake))return fail("invalid shake parameters");
   if(!effectTexture(e.mask,e.maskFrames,e.maskAnimationRate)||!effectTexture(e.timeOffset,e.timeOffsetFrames,e.timeOffsetAnimationRate)||!effectTexture(e.flow,e.flowFrames,e.flowAnimationRate))return false;
  }
  l.effects.erase(std::remove_if(l.effects.begin(),l.effects.end(),
      [target](const Effect& effect){return !effectVisible(effect)||
          (target==PrepareTarget::Software&&effect.shaderProgram>=0);}),l.effects.end());
  if(l.effects.empty()&&l.shaderCapture<0&&!l.vertexSkew)l.copyBackground=false;
  Node local;local.x=l.x;local.y=l.y;local.scaleX=l.scaleX;local.scaleY=l.scaleY;local.angle=l.angle;local.visible=l.visible;
  if(l.viewportCapture&&l.effects.empty()&&l.shaderCapture<0)local.visible=false;
  Node world=l.node<0?local:detail::compose(worlds[l.node],local);
  if(l.particleProjection){
   world.scaleX*=std::cos(l.particleProjection->angleY);
   world.scaleY*=std::cos(l.particleProjection->angleX);
  }
  const liveshell_particle_pose::Pose authoredPose{world.x,world.y,world.scaleX,world.scaleY,world.angle};
  if(l.fullscreenComposition||l.viewportCapture){
   world.x=scene.width*.5;world.y=scene.height*.5;
   if(l.fullscreenComposition) world.scaleX=world.scaleY=1;
   if(l.viewportCapture&&(world.scaleX<=0||world.scaleY<=0))return fail("Viewport capture requires positive draw scale");
   world.angle=0;
   world.planarProjection=true;
   l.fullscreenComposition=false;
  }else if(l.textAnchor){
   const double outputScaleX=outputWidth/scene.width,outputScaleY=outputHeight/scene.height;
   const double coverScale=std::max(outputScaleX,outputScaleY);
   const double anchorX=(*l.textAnchor)[0]*scene.width,anchorY=(*l.textAnchor)[1]*scene.height;
   world.x=anchorX+(world.x-anchorX)*coverScale/outputScaleX;
   world.y=anchorY+(world.y-anchorY)*coverScale/outputScaleY;
  }else projectPose(world,world.parallaxDepth);
  if(!detail::validTransform(world)||!detail::finite(l.width*world.scaleX)||!detail::finite(l.height*world.scaleY))return fail("invalid world layer transform");
  if(l.particleQuadBasis)return fail("Particle quad basis requires a prepared layer");
  const bool childTrail=std::any_of(l.particleChildren.begin(),l.particleChildren.end(),
      [](const auto& child){return child.emitter.trail.has_value();});
  if(l.emitter&&(l.emitter->trail||childTrail)){
   if((l.node>=0&&scene.nodes[l.node].parent>=0)||world.scaleX<0||world.scaleY<0||
      (world.scaleX!=world.scaleY&&(!world.scaleX||!world.scaleY)))
    return fail("Particle trail requires a root with positive planar scale or uniform zero scale");
   if(l.emitter->trail&&l.particleRefraction&&world.scaleX!=world.scaleY)
    return fail("Refractive particle trail requires uniform scale");
  }
  if(l.emitter&&l.emitter->rope){
   if((l.node>=0&&scene.nodes[l.node].parent>=0)||!world.scaleX||!world.scaleY)
    return fail("Particle rope requires a root with nonzero planar scale");
   if(!scene.signedParticleRopeScale&&(world.scaleX<0||world.scaleY<0))
    return fail("Signed particle rope scale requires schema 83");
  }
  if(playback&&usesParticlePoseHistory(l)){
   if(playback->size()!=layers.size())playback->resize(layers.size());
   auto& poses=(*playback)[playbackSlot(size_t(&l-layers.data()))][0].poses;
   if(!poses)poses=std::make_unique<liveshell_particle_pose::Trace>();
   poses->record(particleTimeUs,authoredPose);
  }
  l.x=world.x;l.y=world.y;l.scaleX=world.scaleX;l.scaleY=world.scaleY;l.angle=world.angle;l.visible=world.visible;
  if(l.emitter&&l.emitter->perspective&&l.node>=0){
   const int parent=scene.nodes[l.node].parent;
   if(parent>=0&&!worlds[parent].planarProjection)l.visible=false;
  }
  // Keep the source visibility so a capture can recover on a later frame.
  if((compositionLayer(l)||solidLayer(l)||(textLayer&&l.copyBackground))&&
      l.shaderCapture<0&&!world.planarProjection)l.visible=false;
  if(l.captureWhenHidden&&!world.planarProjection)return fail("Projected shader capture requires a planar transform");
  const bool projected=compositionLayer(l)||l.copyBackground||std::any_of(l.effects.begin(),l.effects.end(),
      [](const Effect& effect){return effect.shineCopyBackground;});
  if(projected&&!liveshell_shine::valid(layerProjection(l,scene.width,scene.height)))
   return fail("invalid scene projection for a backdrop capture");
  if(compositionLayer(l)&&!l.effects.empty()){
   const auto extent=compositionExtent(l,outputWidth,outputHeight,scene.width,scene.height);
   scratchBytes=std::max(scratchBytes,4*size_t(extent[0])*extent[1]);
  }
  if(l.puppet < -1||l.puppet>=int(scene.puppets.size()))return fail("invalid puppet model");
  if(l.vertexSkew){
   if(l.visible&&l.alpha>0&&l.scaleX&&l.scaleY){
    const auto [top,bottom,left,right]=*l.vertexSkew;
    auto& mesh=geometry[static_cast<size_t>(&l-layers.data())];
    mesh.vertices={{l.width*(top-.5),l.height*(left+.5),0,0},
                   {l.width*(top+.5),l.height*(right+.5),1,0},
                   {l.width*(bottom-.5),l.height*(left-.5),0,1},
                   {l.width*(bottom+.5),l.height*(right-.5),1,1}};
    mesh.indices.assign(planarQuadIndices.begin(),planarQuadIndices.end());
    if(!prepareMesh(mesh,l))return false;
    l.planarMesh=true;
   }
   l.vertexSkew.reset();
   if(!l.planarMesh&&l.effects.empty()&&l.shaderCapture<0)l.copyBackground=false;
  }
  if(l.puppet>=0||textLayer){
   auto& mesh=geometry[static_cast<size_t>(&l-layers.data())];
   if(textLayer){
    liveshell_text::Options options;options.boxWidth=l.width;options.boxHeight=l.height;options.padding=l.textPadding;options.fontSizePx=l.fontSizePx;options.horizontal=l.textHorizontal;options.vertical=l.textVertical;
    options.maxWidth=l.textMaxWidth;options.maxRows=l.textMaxRows;options.ellipsis=l.textEllipsis;
    const char* reason=nullptr;
    if(!liveshell_text::layout(scene.fonts[l.font].view(),options,l.text.data(),l.text.size(),mesh,reason,scene.unicodeText)){error=reason?reason:"invalid text layout";return false;}
    // The prepared puppet marker means resolved indexed geometry on the wire.
    // No font, string, model or script reference crosses to the GPU helper.
    l.rasterText=!l.effects.empty();
    if(!l.rasterText)l.puppet=0;
    l.font=-1;l.text.clear();l.fontSizePx=128;l.textPadding=0;
    l.textHorizontal=liveshell_text::Horizontal::Center;l.textVertical=liveshell_text::Vertical::Center;
    l.textMaxWidth=0;l.textMaxRows=0;l.textEllipsis=false;l.textAnchor.reset();
    if(l.rasterText){
     normalizeTextMesh(mesh,l.width,l.height);
     if(!validRasterText(l,mesh))return fail("invalid text raster layer");
     posedVertices+=mesh.vertices.size();posedTriangles+=mesh.indices.size()/3;
     if(posedVertices>65536||posedTriangles>131072)return fail("posed geometry budget exceeded");
     if(l.visible&&l.alpha>0&&std::abs(l.scaleX)>=1e-12&&std::abs(l.scaleY)>=1e-12){
      const auto extent=textRasterExtent(l,outputWidth,outputHeight,scene.width,scene.height);
      const size_t pixels=size_t(extent[0])*extent[1];
      if(pixels>(8u<<20)-textRasterPixels||!textGlyphWork(mesh,extent[0],extent[1],textPixelWork))
       return fail("text raster frame work budget exceeded");
      textRasterPixels+=pixels;
      scratchBytes=std::max(scratchBytes,4*pixels);
     }
     continue;
    }
   }else{
    const auto& model=scene.puppets[l.puppet];
    if(model.vertices.size()>65536-posedVertices||model.indices.size()/3>131072-posedTriangles)return fail("posed geometry budget exceeded");
    if(!liveshell_puppet2d::pose(model,l.puppetAnimations,seconds,mesh,error))return false;
   }
   if(!prepareMesh(mesh,l))return false;
   if(l.blend=="source-in"||l.blend=="destination-in")meshMaskNeeded=true;
  }else if(!l.puppetAnimations.empty())return fail("puppet playback without a model");
 }
 if(hasEmitters){
  std::vector<Layer> expanded;
  std::vector<liveshell_mesh2d::Mesh> expandedGeometry;
  const size_t capacity=expandedCapacity;
  expanded.reserve(capacity);expandedGeometry.reserve(capacity);
  std::vector<liveshell_particle2d::Particle> particles(
      std::min(scene.particleCapacity,liveshell_particle2d::max_analytical_particles));
  std::vector<liveshell_particle2d::Particle> childParticles;
  for(size_t sourceIndex=0;sourceIndex<layers.size();++sourceIndex){
   Layer& source=layers[sourceIndex];
   if(!source.emitter){
    expanded.push_back(std::move(layers[sourceIndex]));
    expandedGeometry.push_back(std::move(geometry[sourceIndex]));
    continue;
   }
   // These schedules can reconstruct their live particles on demand.
   // The pose history, when needed, is already updated above.
   if(!source.visible&&liveshell_particle2d::supports_expanded_analytical_sprites(*source.emitter)&&
      liveshell_particle2d::concurrent_bound(*source.emitter)>liveshell_particle2d::max_dense_particles)continue;
   if(liveshell_particle2d::supports_expanded_analytical_trails(*source.emitter)){
    const auto reservation=liveshell_particle2d::concurrent_bound(*source.emitter);
    if(reservation>particles.size())particles.resize(reservation);
   }
   size_t count=0;const char* reason=nullptr;
   // Active time is capped at 1e15 Âµs above. Warm-up starts when the emitter
   // activates and advances only its simulation, never the scene/script clock.
   const auto warmup=source.particleWarmupUs;
   const auto time=particleClock(source,particleTimeUs);
   const bool timed=usesParticleTiming(source);
   const auto playbackFor=[&](const liveshell_particle2d::Emitter& emitter,size_t index,bool needsState)
       ->ParticlePlaybackEntry* {
    if(!playback||(!needsState&&!liveshell_particle2d::needs_pool_playback(emitter)))return nullptr;
    if(playback->size()!=layers.size())playback->resize(layers.size());
    // Scene scripts can reorder the prepared layers between frames.
    return &(*playback)[playbackSlot(sourceIndex)][index];
   };
   using liveshell_particle_pose::Pose;
   const Pose currentPose{source.x,source.y,source.scaleX,source.scaleY,source.angle};
   const bool rootWorldSpace=source.particleWorldSpace;
   const auto* poses=playback&&usesParticlePoseHistory(source)
       ?(*playback)[playbackSlot(sourceIndex)][0].poses.get():nullptr;
   const auto depth=source.node<0?std::nullopt:worlds[source.node].parallaxDepth;
   const auto start=source.emitter->start_us;
   const auto poseAtEvent=[&](std::uint64_t eventTime){
    if(!poses)return currentPose;
    const auto time=eventTime>start+warmup?eventTime-warmup:start;
    auto pose=poses->at(time);
    projectPose(pose,depth);
    return pose;
   };
   const double radians=std::remainder(source.angle,360.0)*detail::pi/180;
   const double c=std::cos(radians),s=std::sin(radians);
   const auto controlFor=[&](const auto& layer,double cosine,double sine,std::uint64_t start,std::uint64_t prewarm){
    const auto inverse=[](double scale){return std::abs(scale)>1e-12?1/scale:0;};
    Pose center{centerX,centerY};
    projectPose(center,std::nullopt);
    return liveshell_particle2d::ControlContext{&scene.particlePointer,{scene.width,scene.height},
        {layer.x,layer.y},{inverse(layer.scaleX),inverse(layer.scaleY)},
        {center.x,center.y},cosine,sine,cameraC,cameraS,start,prewarm,scene.cameraZoom};
   };
   const auto control=controlFor(source,c,s,source.emitter->start_us,warmup);
   std::vector<liveshell_particle2d::detail::MotionHistory> motion;
   const bool worldAnchors=usesParticleFollowHistory(source);
   const bool keepHistory=liveshell_particle2d::needs_motion_history(*source.emitter,worldAnchors);
   const auto rootBudget=root_motion_budget(scene,source,keepHistory);
   const bool cacheMotion=!keepHistory&&liveshell_particle2d::uses_integrated_motion(*source.emitter);
   auto* rootPlayback=playbackFor(*source.emitter,0,cacheMotion||timed);
   liveshell_particle2d::TimingPlayback temporaryTiming;
   auto* timing=timed?&temporaryTiming:nullptr;
   if(timed){
    if(rootPlayback){
     if(!rootPlayback->timing)rootPlayback->timing=std::make_unique<liveshell_particle2d::TimingPlayback>();
     timing=rootPlayback->timing.get();
    }
    if(!advanceParticleTiming(source,*timing,time,scene.particleAudioSpectrum,reason)){error=reason;return false;}
   }
   if(!liveshell_particle2d::evaluate(*source.emitter,time,particles.data(),particles.size(),count,reason,
       rootPlayback?&rootPlayback->pool:nullptr,&control,keepHistory?&motion:nullptr,worldAnchors,
       rootPlayback&&cacheMotion?&rootPlayback->motion:nullptr,rootBudget,timing)){
    error=reason?reason:"particle evaluation failed";return false;
   }
   auto atlas=std::move(source.particleAtlas);
   auto children=std::move(source.particleChildren);
   auto parent=std::move(*source.emitter);
   // Static projected children share the root camera, but evaluate their own depth.
   const double focal=parent.perspective?scene.height*.5/std::tan(parent.perspective->fov*detail::pi/360):0;
   const bool childrenOnly=source.particleChildrenOnly;
   const bool liveLifetime=source.particleControls&&source.particleControls->lifetime.has_value();
   const double rootSize=source.particleControls?source.particleControls->size.value_or(1.):1.;
   if(source.particleControls&&source.particleControls->colorn)
    for(size_t channel=0;channel<source.color.size();++channel)
     source.color[channel]*=(*source.particleControls->colorn)[channel];
   source.particleControls.reset();
   source.particleAudio.reset();
   source.particleRateCeiling=1;
   source.particleAtlas.reset();source.emitter.reset();source.particleWarmupUs=0;source.particleChildren.clear();
   source.particleChildrenOnly=false;source.particleWorldSpace=false;
   source.particleSprite=parent.extendedBudget;
   const auto firstParticle=expanded.size();
   const auto projection=std::exchange(source.particleProjection,std::nullopt);
   const double projectDepthX=projection?scene.cameraZoom*projection->depthScale*std::sin(projection->angleY):0.;
   const double projectDepthY=projection?-scene.cameraZoom*projection->depthScale*std::sin(projection->angleX):0.;
   const double projectScaleX=projection?std::cos(projection->angleY):1.;
   const double projectScaleY=projection?std::cos(projection->angleX):1.;
   const auto append=[&](const Layer& base,const liveshell_particle2d::Emitter& emitter,
                         const liveshell_particle2d::Particle& particle,const liveshell_particle2d::Atlas* atlas,
                         double cosine,double sine,double sizeScale,const Pose* birthPose=nullptr,
                         const ParticleQuadBasis* affine=nullptr,bool projectRoot=false){
    const bool projected=projectRoot&&projection.has_value();
    const double maxSize=std::max(particle.size[0],particle.size[1]);
    if(sizeScale<=0||((emitter.oscillateSize||emitter.sizeChange||sizeScale!=1)&&
                     std::min(particle.size[0],particle.size[1])*sizeScale<1e-6))return true;
    if(maxSize*sizeScale>4096)sizeScale=4096/maxSize;
    if(expanded.size()==capacity)return fail("expanded particle layer capacity exceeded");
    Layer sprite=base;
    if(birthPose){
     sprite.x=birthPose->x;sprite.y=birthPose->y;sprite.scaleX=birthPose->scaleX;
     sprite.scaleY=birthPose->scaleY;sprite.angle=birthPose->angle;
    }
    if(emitter.frontFaceOnly&&!emitter.spriteTilt&&!projected){
     const double winding=affine?affine->determinant():sprite.scaleX*sprite.scaleY;
     if(winding<=0)return true;
    }
    sprite.particleCaptureStart=sprite.particleRefraction&&expanded.size()==firstParticle;
    sprite.particleOverbright=emitter.overbright;
    if(emitter.legacyAppearance)sprite.particleSoftness=particle.softness;
    if(atlas){
     const auto sample=liveshell_particle2d::atlasSample(*atlas,emitter,particle);
     sprite.asset=atlas->frames[sample.first];
     sprite.atlasBorder=atlas->border;
     if(atlas->sheet){
      const auto& sheet=*atlas->sheet;
      sprite.particleSprite=true;
      sprite.particleSheet=ParticleSheetSample{sheet.origins[sample.first],
          sheet.origins[sample.weight>0?sample.next:sample.first],sheet.extent,sheet.repeat};
     }
     if(sample.weight>0&&(sprite.asset!=atlas->frames[sample.next]||
         (sprite.particleSheet&&sprite.particleSheet->first!=sprite.particleSheet->next))){
      sprite.nextFrameAsset=atlas->frames[sample.next];sprite.nextFrameWeight=sample.weight;
     }
    }
    const auto transform=[&](double x,double y){
     return std::array<double,2>{x*affine->right[0]+y*affine->up[0],x*affine->right[1]+y*affine->up[1]};
    };
    const auto [x,y]=affine?transform(particle.position[0],particle.position[1]):
        std::array<double,2>{particle.position[0]*sprite.scaleX,particle.position[1]*sprite.scaleY};
    if(affine){sprite.x+=x;sprite.y+=y;}
    else{sprite.x=sprite.x+x*cosine-y*sine;sprite.y=sprite.y+x*sine+y*cosine;}
    double lensScale=1,depthSlope=0;
    if(emitter.perspective){
     constexpr double eyeDepth=1000;
     const double distance=eyeDepth-particle.depth;
     if(!(distance>=emitter.perspective->near&&distance<=emitter.perspective->far))return true;
     lensScale=focal/distance;
     depthSlope=particle.depthVelocity/distance;
    }
    sprite.width=particle.size[0]*sizeScale;sprite.height=particle.size[1]*sizeScale;
    double affineAngle=particle.rotationDegrees*detail::pi/180;
    if(emitter.trail){
     const auto& trail=*emitter.trail;
     double vx=particle.velocity[0],vy=particle.velocity[1];
     const double trailSpeed=emitter.perspective?std::hypot(vx,vy,particle.depthVelocity):std::hypot(vx,vy);
     if(depthSlope!=0&&std::abs(sprite.scaleX)>1e-12&&std::abs(sprite.scaleY)>1e-12){
      const double u=(sprite.x-scene.width*.5)*depthSlope,v=(sprite.y-scene.height*.5)*depthSlope;
      vx+=(u*cosine+v*sine)/sprite.scaleX;
      vy+=(-u*sine+v*cosine)/sprite.scaleY;
     }
     const double speed=std::hypot(vx,vy);
     if(!detail::finite(speed)||!detail::finite(trailSpeed))return fail("invalid particle trail velocity");
     sprite.height*=std::clamp(trailSpeed*trail.length,trail.minLength,trail.maxLength);
     if(sprite.height<1e-6)return true;
     // At rest, use local up for a visible minimum-length trail.
     if(affine)affineAngle=speed>0?std::atan2(-vx,vy):0;
     else if(sprite.scaleX!=sprite.scaleY){
      const double dx=speed>0?vx/speed:0,dy=speed>0?vy/speed:1;
      // The emitter scale acts on both local trail axes before the scene rotation.
      const double rx=sprite.width*dy*sprite.scaleX,ry=-sprite.width*dx*sprite.scaleY;
      const double ux=sprite.height*dx*sprite.scaleX,uy=sprite.height*dy*sprite.scaleY;
      sprite.particleQuadBasis=ParticleQuadBasis{{(rx*cosine-ry*sine)*lensScale,(rx*sine+ry*cosine)*lensScale},
          {(ux*cosine-uy*sine)*lensScale,(ux*sine+uy*cosine)*lensScale}};
      if(!sprite.particleQuadBasis->valid())return fail("invalid expanded particle quad basis");
     }else if(speed>0)sprite.angle+=std::atan2(-vx,vy)*180/detail::pi;
    }else if(emitter.spriteTilt||projected){
     // Apply the sprite's Z, X and Y rotation before projecting the object.
     // A rotated sprite's tangent can have depth even in an orthographic scene.
     const double tx=particle.tiltDegrees[0]*detail::pi/180,ty=particle.tiltDegrees[1]*detail::pi/180;
     const double cx=std::cos(tx),cy=std::cos(ty),sx=std::sin(tx),sy=std::sin(ty);
     if((!projected&&std::abs(cx*cy)<1e-12)||sprite.scaleX==0||sprite.scaleY==0)return true;
     const double xy=sx*sy,cz=std::cos(affineAngle),sz=std::sin(affineAngle);
     const auto tangent=[&](double px,double py,double pz,double size){
      if(affine)return transform(px*size,py*size);
      if(projected){
       px=(px*sprite.scaleX+pz*projectDepthX)*size;
       py=(py*sprite.scaleY+pz*projectDepthY)*size;
      }else{
       px*=size*sprite.scaleX;py*=size*sprite.scaleY;
      }
      return std::array<double,2>{px*cosine-py*sine,px*sine+py*cosine};
     };
     sprite.particleQuadBasis=ParticleQuadBasis{tangent(cz*cy+sz*xy,sz*cx,-cz*sy+sz*sx*cy,sprite.width),
        tangent(-sz*cy+cz*xy,cz*cx,sz*sy+cz*sx*cy,sprite.height)};
     if(projected){
      // Keep nominal scale for normal-map tangents. The quad already carries
      // the X/Y projection, including the contribution from local depth.
      sprite.scaleX/=projectScaleX;sprite.scaleY/=projectScaleY;
      const double area=std::abs(sprite.scaleX*sprite.scaleY*sprite.width*sprite.height);
      if(std::abs(sprite.particleQuadBasis->determinant())<=area*1e-12)return true;
     }
     if(!sprite.particleQuadBasis->valid())return fail("invalid projected particle tilt basis");
     if(emitter.frontFaceOnly&&sprite.particleQuadBasis->determinant()<0)return true;
    }else if(particle.rotationDegrees!=0)sprite.angle+=particle.rotationDegrees;
    if(affine&&!emitter.spriteTilt){
     const double cr=std::cos(affineAngle),sr=std::sin(affineAngle);
     sprite.particleQuadBasis=ParticleQuadBasis{transform(sprite.width*cr,sprite.width*sr),
         transform(-sprite.height*sr,sprite.height*cr)};
     if(!sprite.particleQuadBasis->valid())return fail("invalid affine particle child basis");
    }
    if(emitter.perspective){
     sprite.x=scene.width*.5+(sprite.x-scene.width*.5)*lensScale;
     sprite.y=scene.height*.5+(sprite.y-scene.height*.5)*lensScale;
     sprite.scaleX*=lensScale;sprite.scaleY*=lensScale;
    }
    sprite.alpha=base.alpha*particle.alpha*emitter.alphaGain;
    for(size_t k=0;k<3;++k)sprite.color[k]=base.color[k]*particle.color[k];
    if(!detail::finite(x)||!detail::finite(y)||!detail::finite(sprite.x)||!detail::finite(sprite.y)||
       !detail::finite(sprite.width)||!detail::finite(sprite.height)||sprite.width<1e-6||sprite.height<1e-6||
       !detail::finite(sprite.width*sprite.scaleX)||!detail::finite(sprite.height*sprite.scaleY)||
       !detail::finite(sprite.angle)||!detail::finite(sprite.alpha)||!detail::finite(sprite.color))
     return fail("invalid expanded particle transform/color");
    expanded.push_back(std::move(sprite));expandedGeometry.emplace_back();
    return true;
   };
   if(parent.rope&&count&&rootSize>0){
    using liveshell_particle_rope::Point;
    const auto& rope=*parent.rope;
    liveshell_mesh2d::Mesh mesh;
    std::vector<Point> points;
    const double offset=rope.scroll?std::fmod(double(time-parent.start_us)/1000000.,1.):0.;
    const auto point=[rootSize](const liveshell_particle2d::Particle& sample,double alpha,double width){
     const double largest=std::max(sample.size[0],sample.size[1]);
     const double sizeScale=largest*rootSize>4096?4096/largest:rootSize;
     return Point{sample.position[0],sample.position[1],2*sample.size[0]*width*sizeScale,
         {sample.color[0],sample.color[1],sample.color[2],sample.alpha*alpha}};
    };
    if(rope.trailSeconds>0){
     const auto lengthUs=std::max<std::uint64_t>(1,std::llround(rope.trailSeconds*1000000));
     points.reserve(rope.segments+1);
     for(size_t i=0;i<count;++i){
      const auto& head=particles[i];
      const auto age=std::min(head.age_us,lengthUs);
      if(!age)continue;
      points.clear();
      for(unsigned step=0;step<=rope.segments;++step){
       const auto behind=age*(rope.segments-step)/rope.segments;
       auto sample=head;
       if(behind){
        const auto sampleAge=head.age_us-behind;
        sample=motion.empty()?liveshell_particle2d::detail::particle(parent,head.birth_index,head.birth_us,
            sampleAge,head.lifetime_us,&control):liveshell_particle2d::detail::trailSample(parent,head,sampleAge,motion[i]);
       }
       // Fade along the entire authored window, including a growing trail's tip.
       const double fade=std::clamp(std::sin(detail::pi*double(behind)/lengthUs),0.,1.);
       points.push_back(point(sample,rope.fadeAlpha?fade:1.,rope.fadeSize?fade:1.));
      }
      const size_t firstVertex=mesh.vertices.size();
      if(!liveshell_particle_rope::append(points,{rope.subdivision,rope.uvScale*age/lengthUs,offset,false},mesh,reason))
       return fail(reason);
      if(poses){
       const auto pose=poseAtEvent(head.birth_us);
       const double angle=std::remainder(pose.angle,360.)*detail::pi/180;
       const double cosine=std::cos(angle),sine=std::sin(angle);
       for(size_t vertexIndex=firstVertex;vertexIndex<mesh.vertices.size();++vertexIndex){
        auto& vertex=mesh.vertices[vertexIndex];
        const double x=vertex.x*pose.scaleX,y=vertex.y*pose.scaleY;
        vertex.x=pose.x+x*cosine-y*sine;vertex.y=pose.y+x*sine+y*cosine;
       }
      }
     }
    }else{
     points.reserve(count);
     for(size_t i=0;i<count;++i)points.push_back(point(particles[i],1.,1.));
     const bool smooth=rope.smooth&&!rope.scroll&&!liveLifetime&&parent.lifetime_min_us==parent.lifetime_max_us;
     if(!liveshell_particle_rope::append(points,{rope.subdivision,rope.uvScale,offset,smooth},mesh,reason))return fail(reason);
    }
    if(!mesh.indices.empty()){
     if(expanded.size()==capacity)return fail("expanded particle rope layer capacity exceeded");
     Layer ribbon=source;
     ribbon.particleSprite=false;
     ribbon.particleRibbon=true;
     ribbon.particleRibbonRepeat=rope.repeat;
     ribbon.particleOverbright=parent.overbright;
     const Layer identity;
     if(!prepareMesh(mesh,poses?identity:ribbon))return false;
     expanded.push_back(std::move(ribbon));expandedGeometry.push_back(std::move(mesh));
    }
   }else if(!parent.rope&&!childrenOnly)for(size_t i=0;i<count;++i){
    if(!rootWorldSpace||!poses){
     if(!append(source,parent,particles[i],atlas?&*atlas:nullptr,c,s,rootSize,nullptr,nullptr,true))return false;
     continue;
    }
    const auto pose=poseAtEvent(particles[i].birth_us);
    const double angle=std::remainder(pose.angle,360.)*detail::pi/180;
    if(!append(source,parent,particles[i],atlas?&*atlas:nullptr,std::cos(angle),std::sin(angle),rootSize,&pose,nullptr,true))return false;
   }
   for(size_t childIndex=0;childIndex<children.size();++childIndex){
    using liveshell_particle2d::ChildMode;
    const auto& child=children[childIndex];
    const bool death=child.mode==ChildMode::Death;
    const bool worldEvent=(child.mode==ChildMode::Spawn||death)&&child.worldSpace;
    const bool useEventPose=poses&&(rootWorldSpace||worldEvent)&&child.mode!=ChildMode::Static;
    const bool independentSpawn=liveshell_particle2d::uses_independent_spawn_lifetime(parent,child);
    if(time<parent.start_us||(child.mode!=ChildMode::Static&&!independentSpawn&&!death&&!count))continue;
    auto leaf=child.emitter;
    const bool cacheChildMotion=child.mode==ChildMode::Static&&liveshell_particle2d::uses_integrated_motion(leaf);
    const auto childBudget=liveshell_particle2d::motion_budget(leaf,scene.expandedParticleMotion&&cacheChildMotion,false);
    childParticles.resize(liveshell_particle2d::concurrent_bound(leaf));
    Layer childLayer=source;
    childLayer.particleRefraction.reset();
    childLayer.asset=child.asset;
    childLayer.blend=child.additive?"lighter":"source-over";
    const auto drawChildren=[&](const Pose& pose,const std::array<double,2>& anchor,std::uint64_t index,std::uint64_t age,
                                ParticlePlaybackEntry* childPlayback,const liveshell_particle2d::Particle* follow){
     const double parentRadians=std::remainder(pose.angle,360.0)*detail::pi/180;
     const double parentC=useEventPose?std::cos(parentRadians):c,parentS=useEventPose?std::sin(parentRadians):s;
     childLayer.angle=pose.angle+child.angle;
     const double childRadians=std::remainder(childLayer.angle,360.0)*detail::pi/180;
     const double childC=std::cos(childRadians),childS=std::sin(childRadians);
     childLayer.scaleX=pose.scaleX*child.scale[0];childLayer.scaleY=pose.scaleY*child.scale[1];
     std::optional<ParticleQuadBasis> affine;
     if(std::remainder(child.angle,360.0)!=0&&pose.scaleX!=pose.scaleY){
      if(child.mode!=ChildMode::Follow)
       return fail("rotated particle child requires uniform parent scale");
      if(std::abs(pose.scaleX)<1e-12||std::abs(pose.scaleY)<1e-12)return true;
      const double radians=child.angle*detail::pi/180;
      const double ax=std::cos(radians),ay=std::sin(radians);
      auto parentVector=[&](double x,double y){
       x*=pose.scaleX;y*=pose.scaleY;
       return std::array<double,2>{x*parentC-y*parentS,x*parentS+y*parentC};
      };
      affine=ParticleQuadBasis{parentVector(ax*child.scale[0],ay*child.scale[0]),
          parentVector(-ay*child.scale[1],ax*child.scale[1])};
     }
     const auto moveChild=[&](const std::array<double,2>& position){
      const double x=(position[0]+child.offset[0])*pose.scaleX,y=(position[1]+child.offset[1])*pose.scaleY;
      childLayer.x=pose.x+x*parentC-y*parentS;childLayer.y=pose.y+x*parentS+y*parentC;
     };
     moveChild(anchor);
     leaf.seed=liveshell_particle2d::detail::mix(parent.seed^
         liveshell_particle2d::detail::mix(child.emitter.seed+UINT64_C(0x9e3779b97f4a7c15)*index));
     size_t childCount=0;
     const auto childControl=controlFor(childLayer,childC,childS,parent.start_us,warmup+child.warmupUs);
     if(!liveshell_particle2d::evaluate(leaf,age,childParticles.data(),childParticles.size(),childCount,reason,
         childPlayback?&childPlayback->pool:nullptr,&childControl,nullptr,false,
         childPlayback&&cacheChildMotion?&childPlayback->motion:nullptr,childBudget)){
      error=reason?reason:"particle child evaluation failed";return false;
     }
     const auto* atlas=child.atlas?&*child.atlas:nullptr;
     auto anchoredBirth=std::numeric_limits<std::uint64_t>::max();
     for(size_t j=0;j<childCount;++j){
      const auto& particle=childParticles[j];
      const auto birthAge=particle.birth_us>child.warmupUs?particle.birth_us-child.warmupUs:0;
      if(child.worldSpace&&follow&&birthAge!=anchoredBirth){
       if(!motion.empty())
        moveChild(motion[follow-particles.data()].positionAt(birthAge,follow->lifetime_us));
       else
        moveChild(liveshell_particle2d::detail::particle(parent,follow->birth_index,follow->birth_us,
            birthAge,follow->lifetime_us,&control).position);
       anchoredBirth=birthAge;
      }
      if(!append(childLayer,leaf,particle,atlas,childC,childS,1.,nullptr,affine?&*affine:nullptr))return false;
     }
     return true;
    };
    if(child.mode==ChildMode::Static){
     if(!drawChildren(currentPose,{},0,time-parent.start_us+child.warmupUs,
         playbackFor(leaf,childIndex+1,cacheChildMotion),nullptr))return false;
     continue;
    }
    const auto eventAnchor=[&](const Pose& pose,std::uint64_t birthIndex,std::uint64_t birthTime,std::uint32_t life){
     const auto age=death?life:0;
     if(worldEvent&&useEventPose&&parent.controlOrigin&&
        parent.controlOrigin->space!=liveshell_particle2d::ControlSpace::Local){
      const double angle=std::remainder(pose.angle,360.0)*detail::pi/180;
      const auto birthControl=controlFor(pose,std::cos(angle),std::sin(angle),start,warmup);
      return liveshell_particle2d::detail::particle(parent,birthIndex,birthTime,age,life,&birthControl).position;
     }
     return liveshell_particle2d::detail::particle(parent,birthIndex,birthTime,age,life,&control).position;
    };
    if(independentSpawn||death){
     // Reconstruct the parent births whose triggered children can still exist.
     // For death events, the birth window shifts by the minimum lifespan and
     // widens by the lifespan spread before the exact trigger time is checked.
     const auto begin=parent.start_us+parent.delay_us;
     const auto latestOffset=death?parent.lifetime_min_us:0;
     if(time<begin+latestOffset)continue;
     liveshell_particle2d::detail::Births births;
     const auto window=liveshell_particle2d::spawn_parent_window(child);
     const auto remaining=liveshell_particle2d::detail::recent_births(parent,time-begin-latestOffset,births,
         death?liveshell_particle2d::death_parent_window(parent,child):window);
     const auto birthTimeOf=[&](const auto& birth){
      return begin+liveshell_particle2d::detail::emission_slot(parent,birth.index)*parent.period_us;
     };
     if(death&&parent.lifetime_min_us!=parent.lifetime_max_us){
      // Variable lifespan can reverse the order of death relative to birth.
      std::sort(births.begin(),births.begin()+remaining,[&](const auto& a,const auto& b){
       const auto first=birthTimeOf(a)+a.lifetime,last=birthTimeOf(b)+b.lifetime;
       return first!=last?first<last:a.index<b.index;
      });
     }
     for(size_t i=0;i<remaining;++i){
      const auto& birth=births[i];
      const auto birthTime=birthTimeOf(birth);
      const auto triggerTime=birthTime+(death?birth.lifetime:0);
      if(triggerTime>time)continue;
      const auto age=time-triggerTime;
      if(age<leaf.delay_us||age>=window)continue;
      const auto pose=useEventPose?poseAtEvent(rootWorldSpace?birthTime:triggerTime):currentPose;
      const auto anchor=eventAnchor(pose,birth.index,birthTime,birth.lifetime);
      if(!drawChildren(pose,anchor,birth.index,age,nullptr,nullptr))return false;
     }
     continue;
    }
    for(size_t i=0;i<count;++i){
     const auto& p=particles[i];
     const auto age=p.age_us+child.warmupUs;
     if(!leaf.period_us&&age>=leaf.delay_us+leaf.lifetime_max_us)continue;
     const auto pose=useEventPose?poseAtEvent(p.birth_us):currentPose;
     const auto anchor=child.mode==ChildMode::Follow?p.position:eventAnchor(pose,p.birth_index,p.birth_us,p.lifetime_us);
     if(!drawChildren(pose,anchor,p.birth_index,age,nullptr,&p))return false;
    }
   }
  }
  layers.swap(expanded);geometry.swap(expandedGeometry);
 }
 if(!scaled_blur_work(layers,assets,error,outputWidth,outputHeight,scene.width,scene.height))return false;
 // Reducing huge finite inputs keeps products safe without rejecting ordinary
 // uptime. Precision at timestamps over a billion seconds is not guaranteed.
 candidate.effectTime=std::clamp(seconds,-1e9,1e9);
 candidate.outputWidth=outputWidth;candidate.outputHeight=outputHeight;
 candidate.authoredWidth=scene.width;candidate.authoredHeight=scene.height;candidate.clearcolor=scene.clearcolor;
 std::swap(result,candidate);return true;
}

// Validation completes before writing output. Neither input assets nor Canvas
// drawing state are changed. Scratch allocations are bounded, never per pixel.
inline bool render(Canvas& out,const Scene& scene,const std::vector<const Canvas*>& assets,double seconds,std::string& error,ParticlePlayback* playback=nullptr,const liveshell_scene_artwork::Indices& mediaIndices=liveshell_scene_artwork::no_indices) {
 error.clear();
 if(!detail::valid(out)){error="invalid scene/output dimensions or color";return false;}
 PreparedScene prepared;
 if(!prepare(prepared,scene,assets,out.width,out.height,seconds,error,PrepareTarget::Software,&out,playback,mediaIndices))return false;
 const auto& layers=prepared.layers;const auto& geometry=prepared.geometry;
 const auto scratchBytes=prepared.scratchBytes;const auto meshMaskNeeded=prepared.meshMaskNeeded;
 const double time=prepared.effectTime;
 std::vector<uint8_t> scratch0(scratchBytes),scratch1(scratchBytes);
 std::vector<uint8_t> reduced0,reduced1,capture,refractedScene,solidPixels;
 Canvas textRaster(0,0);
 const Layer sourceOver;
 std::vector<uint8_t> meshMask(meshMaskNeeded?out.pixels.size():0);
 for(size_t at=0;at<out.pixels.size();at+=4)for(int k=0;k<4;k++)out.pixels[at+k]=liveshell_canvas::byte(detail::clamp(scene.clearcolor[k])*255);
 for(const Layer& l:layers){
  if(l.particleCaptureStart)refractedScene=out.pixels;
  const bool whole=l.blend=="source-in"||l.blend=="destination-in";
  // Scripted scales may pass through zero. Collapse only this draw and allow
  // other layers to render; avoid unstable inverse transforms near zero.
  if(!l.visible||(l.alpha<=0&&skipZeroLayerAlpha(l))||std::abs(l.scaleX)<1e-12||std::abs(l.scaleY)<1e-12)continue;
  liveshell_shine::ImageView image;
  const bool composition=compositionLayer(l);
  const bool solid=solidLayer(l);
  const bool copy=drawsCopyBackground(l);
  const bool copiesBackdrop=std::any_of(l.effects.begin(),l.effects.end(),
      [](const Effect& effect){return effect.shineCopyBackground;});
  const auto projection=composition||copy||copiesBackdrop?captureProjection(l,scene.width,scene.height):
                                                 liveshell_shine::BackdropTransform{};
  if(l.rasterText){
   const auto extent=textRasterExtent(l,out.width,out.height,scene.width,scene.height);
   if((textRaster.width!=extent[0]||textRaster.height!=extent[1])&&!textRaster.resize(extent[0],extent[1])){
    error="Cannot allocate text raster";return false;
   }
   if(!rasterTextPixels(textRaster,*assets[l.asset],geometry[static_cast<size_t>(&l-layers.data())],error))return false;
   image=liveshell_shine::view(textRaster);
  }
  if(composition||copy){
   const auto* source=composition?nullptr:l.rasterText?&textRaster:assets[l.asset];
   const auto extent=source?std::array<int,2>{source->width,source->height}:
       compositionExtent(l,out.width,out.height,scene.width,scene.height);
   const int width=extent[0],height=extent[1];
   capture.resize(4*size_t(width)*height);
   if(width==out.width&&height==out.height&&identityProjection(projection))
    std::memcpy(capture.data(),out.pixels.data(),capture.size());
   else for(int y=0;y<height;++y)for(int x=0;x<width;++x){
    const double u=(x+.5)/width,v=(y+.5)/height;
    const auto rgba=detail::sample(out.pixels.data(),out.width,out.height,
        projection.u[0]*u+projection.u[1]*v+projection.u[2],
        projection.v[0]*u+projection.v[1]*v+projection.v[2]);
    const auto at=(size_t(y)*width+x)*4;
    for(int c=0;c<4;++c)capture[at+c]=liveshell_canvas::byte(rgba[c]*255);
   }
   if(source)for(size_t at=0;at<capture.size();at+=4){
    const auto* rgba=source->pixels.data()+at;
    detail::composite(capture.data()+at,{rgba[0]/255.,rgba[1]/255.,rgba[2]/255.,rgba[3]/255.},sourceOver);
   }
   image={capture.data(),width,height};
  }else if(solid){
   const auto [width,height]=solidExtent(l);
   const std::array<uint8_t,4> pixel{
    liveshell_canvas::byte(detail::clamp(l.color[0])*255),
    liveshell_canvas::byte(detail::clamp(l.color[1])*255),
    liveshell_canvas::byte(detail::clamp(l.color[2])*255),
    liveshell_canvas::byte(detail::clamp(l.alpha)*255)};
   solidPixels.resize(4*size_t(width)*height);
   for(size_t at=0;at<solidPixels.size();at+=pixel.size())
    std::memcpy(solidPixels.data()+at,pixel.data(),pixel.size());
   image={solidPixels.data(),width,height};
  }else if(!l.rasterText)image=liveshell_shine::view(*assets[l.asset]);
  const size_t imageBytes=4*size_t(image.width)*image.height;
  const uint8_t* data=image.pixels;
  for(const Effect& e:l.effects){
   uint8_t* dst=data==scratch0.data()?scratch1.data():scratch0.data();
   if(e.shine){
    const int hw=liveshell_shine::half(image.width),hh=liveshell_shine::half(image.height);
    const size_t bytes=4*size_t(hw)*hh;
    if(reduced0.size()<bytes){reduced0.resize(bytes);reduced1.resize(bytes);}
    const auto map=[&](int index){
     return index<0?liveshell_shine::ImageView{}:liveshell_shine::view(*assets[index]);
    };
    const auto backdrop=e.shineCopyBackground?liveshell_shine::view(out):liveshell_shine::ImageView{};
    const char* reason=nullptr;
    if(!liveshell_shine::apply({data,image.width,image.height},dst,reduced0.data(),reduced1.data(),hw,hh,
        *e.shine,time,map(e.shineNoise),map(e.shineMask),backdrop,projection,reason)){error=reason;return false;}
    data=dst;
   }else if(e.type=="localcontrast"||e.quarterBlur){
    const auto bytes=imageBytes;
    const auto scratch=4*size_t(liveshell_quarter_blur::quarter(image.width))*liveshell_quarter_blur::quarter(image.height);
    if(reduced0.size()<scratch){reduced0.resize(scratch);reduced1.resize(scratch);}
    const char* reason=nullptr;
    const bool applied=e.quarterBlur?
        liveshell_quarter_blur::apply(data,bytes,dst,reduced0.data(),reduced1.data(),scratch,image.width,image.height,
            *e.quarterBlur,e.mask>=0?assets[e.mask]:nullptr,e.maskUvScale,reason):
        liveshell_local_contrast::apply(data,bytes,dst,bytes,reduced0.data(),reduced1.data(),scratch,
            image.width,image.height,{e.amount,e.blurScale},reason);
    if(!applied){error=reason;return false;}
    data=dst;
   }else if(e.type=="blurprecise"){
    uint8_t* final=dst==scratch0.data()?scratch1.data():scratch0.data();const char* reason=nullptr;
    const auto bytes=imageBytes;
    // Scale is measured in actual stored/proxy source texels, with no unit conversion.
    if(!liveshell_precise_blur::two_pass(data,bytes,dst,bytes,final,bytes,image.width,image.height,static_cast<liveshell_precise_blur::Kernel>(e.blurKernel),e.blurScale[0],e.blurScale[1],reason,e.preserveBlurAlpha)){error=reason?reason:"Precise blur pass failed";return false;}
    data=final;
   }else if(e.type=="blurprecise3"){
    uint8_t* final=dst==scratch0.data()?scratch1.data():scratch0.data();const char* reason=nullptr;
    const auto bytes=imageBytes;
    if(!liveshell_blur3::two_pass(data,bytes,dst,bytes,final,bytes,image.width,image.height,reason)){error=reason?reason:"Blur pass failed";return false;}
    data=final;
   }else{
    detail::effect(e,data,dst,image.width,image.height,l.width/l.height,time,e.mask>=0?assets[e.mask]:nullptr,e.timeOffset>=0?assets[e.timeOffset]:nullptr,e.flow>=0?assets[e.flow]:nullptr,e.foliageNoise>=0?assets[e.foliageNoise]:nullptr,e.gradientMask>=0?assets[e.gradientMask]:nullptr);data=dst;
   }
  }
  const double angle=std::remainder(l.angle,360.0)*detail::pi/180.0,c=std::cos(angle),s=std::sin(angle);
  const auto* normal=l.particleRefraction&&l.particleRefraction->normalAsset>=0?
    assets[l.particleRefraction->normalAsset]:nullptr;
  const double refract=normal?l.particleRefraction->amount*detail::clamp(l.alpha):0;
  const auto refractTangents=refract!=0&&l.particleQuadBasis?projectedRefractionTangents(l,c,s):std::array<double,4>{};
  if(l.puppet>=0||l.particleRibbon||l.planarMesh){
   const auto& mesh=geometry[static_cast<size_t>(&l-layers.data())];
   if(whole)std::fill(meshMask.begin(),meshMask.end(),0);
   if(!liveshell_mesh2d::rasterize(out.width,out.height,mesh,[&](int x,int y,double u,double v,const std::array<double,4>& color){
    auto source=liveshell_canvas::sample_straight_rgba(data,image.width,image.height,u,v,false,l.particleRibbonRepeat);
    for(size_t channel=0;channel<4;++channel)source[channel]*=color[channel];
    const size_t at=(size_t(y)*out.width+x)*4;
    if(whole){for(size_t k=0;k<4;k++)meshMask[at+k]=liveshell_canvas::byte(detail::clamp(source[k])*255);}
    else detail::composite(out.pixels.data()+at,source,l);
   },error))return false;
   if(whole)for(size_t at=0;at<out.pixels.size();at+=4)detail::composite(out.pixels.data()+at,{meshMask[at]/255.0,meshMask[at+1]/255.0,meshMask[at+2]/255.0,meshMask[at+3]/255.0},l);
   continue;
  }
  // Clip ordinary layers to their rotated quad's pixel bounds. Small image
  // parts should not cost a full-screen traversal on the software backend.
  const double halfW=std::abs(l.width*l.scaleX)*.5,halfH=std::abs(l.height*l.scaleY)*.5;
  const auto& basis=l.particleQuadBasis;
  const double ex=basis?(std::abs(basis->right[0])+std::abs(basis->up[0]))*.5:
    std::abs(c)*halfW+std::abs(s)*halfH;
  const double ey=basis?(std::abs(basis->right[1])+std::abs(basis->up[1]))*.5:
    std::abs(s)*halfW+std::abs(c)*halfH;
  const double determinant=basis?basis->determinant():1;
  const int left=whole?0:int(std::clamp(std::floor((l.x-ex)*out.width/scene.width),0.0,double(out.width)));
  const int right=whole?out.width:int(std::clamp(std::ceil((l.x+ex)*out.width/scene.width),0.0,double(out.width)));
  const int top=whole?0:int(std::clamp(std::floor((scene.height-l.y-ey)*out.height/scene.height),0.0,double(out.height)));
  const int bottom=whole?out.height:int(std::clamp(std::ceil((scene.height-l.y+ey)*out.height/scene.height),0.0,double(out.height)));
  for(int y=top;y<bottom;y++)for(int x=left;x<right;x++){
   // Authored coordinates are Cartesian (bottom-left); Canvas pixels are top-left.
   const double dx=(x+.5)*scene.width/out.width-l.x,dy=scene.height-(y+.5)*scene.height/out.height-l.y;
   const double u=basis?(dx*basis->up[1]-dy*basis->up[0])/determinant+.5:
     (dx*c+dy*s)/(l.width*l.scaleX)+.5;
   const double v=basis?.5-(dy*basis->right[0]-dx*basis->right[1])/determinant:
     .5-(-dx*s+dy*c)/(l.height*l.scaleY);
   const bool inside=u>=0&&u<1&&v>=0&&v<1;
   if(!inside&&!whole)continue;
   const double sampleU=l.atlasBorder?atlasCoordinate(u,image.width):u;
   const double sampleV=l.atlasBorder?atlasCoordinate(v,image.height):v;
   const auto sampleSprite=[&](const uint8_t* pixels,int width,int height,bool next){
    if(!l.particleSheet)return detail::sample(pixels,width,height,sampleU,sampleV);
    const auto& sheet=*l.particleSheet;
    const auto& origin=next?sheet.next:sheet.first;
    return detail::sample(pixels,width,height,origin[0]+u*sheet.extent[0],
        origin[1]+v*sheet.extent[1],sheet.repeat);
   };
   auto pixel=inside?sampleSprite(data,image.width,image.height,false):std::array<double,4>{};
   if(l.nextFrameAsset>=0){
    const auto& next=*assets[l.nextFrameAsset];
    const auto rgba=sampleSprite(next.pixels.data(),next.width,next.height,true);
    for(size_t k=0;k<4;++k)pixel[k]+=(rgba[k]-pixel[k])*l.nextFrameWeight;
   }
   if(l.particleSoftness){
    const double b=*l.particleSoftness;
    pixel.fill(liveshell_particle2d::smoothstep(.4-.4*b,.5+.4*b,pixel[0]));
   }
   if(l.particleRefraction){
    double ox=0,oy=0;
    if(normal&&refract!=0){
     const auto rgba=detail::sample(normal->pixels.data(),normal->width,normal->height,u,v);
     // RGBA normal maps store signed X in A and use R as the displacement mask.
     const double nx=2*rgba[3]-1,ny=2*rgba[1]-1;
     if(basis){
      ox=(refractTangents[0]*nx+refractTangents[1]*ny)*rgba[0]*refract;
      oy=(refractTangents[2]*nx+refractTangents[3]*ny)*rgba[0]*refract;
     }else{
      ox=(c*nx+s*ny)*(l.scaleX<0?-1:1)*rgba[0]*refract;
      oy=(-s*nx+c*ny)*(l.scaleY<0?-1:1)*rgba[0]*refract;
     }
    }
    const auto scenePixel=detail::sample(refractedScene.data(),out.width,out.height,
        (x+.5)/out.width+ox,(y+.5)/out.height+oy);
    for(size_t k=0;k<3;++k)pixel[k]*=scenePixel[k];
   }
   detail::composite(out.pixels.data()+(size_t(y)*out.width+x)*4,pixel,solid?sourceOver:l);
  }
 }
 return true;
}
} // namespace liveshell_layers
