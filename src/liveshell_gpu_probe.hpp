// Owned offscreen graphics diagnostic, included in the ShellUI namespace.
// GPL-3.0. No host graphics context or screen attachment is created or disposed.
#pragma once
#include "liveshell_gpu_scope.hpp"

namespace managed_gpu_probe {
static Obj texture=nullptr, framebuffer=nullptr, image=nullptr, box=nullptr;
static uint32_t resource_pins[4]{};
static unsigned resource_pin_count=0;
static bool attempted=false;

// One bounded cache retains resources while the UI can consume their commands.
// This diagnostic's owner is the existing UI process; teardown reclaims them.
static bool keep(Obj object) {
 if(!object || resource_pin_count>=4)return false;
 const uint32_t handle=mono_gchandle_new(object,1);
 if(!handle)return false;
 resource_pins[resource_pin_count++]=handle;return true;
}
static void opacity(float value) {
 if(box && g_scene_widget_class)property_set(g_scene_widget_class,box,"Opacity",&value);
}
static void tick() {
 if(attempted || g_scene_published<10 || !g_scene_root_widget)return;
 attempted=true;
 wp_log("managed GPU probe: begin owned64x64 offscreen target");
 Obj core=g_scene_diagnostic_core, pui=g_scene_diagnostic_pui;
 if(!core || !pui || !mono_object_unbox){wp_log("managed GPU probe: missing framework APIs");return;}
 Obj context_class=mono_class_from_name(core,"Sce.PlayStation.Core.Graphics","GraphicsContext");
 Obj texture_class=mono_class_from_name(core,"Sce.PlayStation.Core.Graphics","Texture2D");
 Obj framebuffer_class=mono_class_from_name(core,"Sce.PlayStation.Core.Graphics","FrameBuffer");
 Obj system_class=mono_class_from_name(pui,"Sce.PlayStation.PUI","UISystem");
 Obj asset_class=mono_class_from_name(pui,"Sce.PlayStation.PUI","ImageAsset");
 Obj box_class=mono_class_from_name(pui,"Sce.PlayStation.PUI.UI3","ImageBox");
 if(!context_class || !texture_class || !framebuffer_class || !system_class || !asset_class || !box_class){wp_log("managed GPU probe: missing graphics class");return;}
 gpu_probe::Pins temporary;
 Obj context=property_get(system_class,nullptr,"GraphicsContext");
 if(!context || !temporary.pin(context)){wp_log("managed GPU probe: existing graphics context unavailable");return;}
 gpu_probe::State previous(temporary);
 if(!previous.capture(context,context_class)){wp_log("managed GPU probe: cannot capture host state");return;}
 const bool cleared=[&]() {
  Obj renderable=gpu_probe::enum_value(temporary,core,"PixelBufferOption","Renderable");
  Obj color_mask=gpu_probe::enum_value(temporary,core,"ClearMask","Color");
  if(!renderable || !color_mask){wp_log("managed GPU probe: named graphics flags unavailable");return false;}
  int width=64,height=64,format=1,level=0; // Rgba is verified by the working adapter.
  bool mipmap=false;
  texture=mono_object_new(g_domain,texture_class);
  if(!keep(texture)){wp_log("managed GPU probe: texture pin failed");return false;}
  void* texture_args[]={&width,&height,&mipmap,&format,mono_object_unbox(renderable)};
  if(!invoke(scene_method(texture_class,".ctor",5,4,"PixelBufferOption"),texture,texture_args,"GPU owned renderable texture"))return false;
  framebuffer=mono_object_new(g_domain,framebuffer_class);
  if(!keep(framebuffer) || !invoke(mono_class_get_method_from_name(framebuffer_class,".ctor",0),framebuffer,nullptr,"GPU owned FrameBuffer"))return false;
  void* target_args[]={texture,&level};
  if(!invoke(scene_method(framebuffer_class,"SetColorTarget",2,0,"Texture2D"),framebuffer,target_args,"GPU attach owned target"))return false;
  Obj status=property_get(framebuffer_class,framebuffer,"Status");
  void* status_value=status?mono_object_unbox(status):nullptr;
  if(!status_value || !*static_cast<uint8_t*>(status_value)){wp_log("managed GPU probe: owned framebuffer not complete");return false;}
  wp_log("managed GPU probe: owned framebuffer complete");
  void* frame_args[]={framebuffer};
  if(!invoke(mono_class_get_method_from_name(context_class,"SetFrameBuffer",1),context,frame_args,"GPU bind owned target"))return false;
  Obj bound=nullptr;
  if(!invoke(mono_class_get_method_from_name(context_class,"GetFrameBuffer",0),context,nullptr,"GPU verify owned target",&bound) || bound!=framebuffer){
   wp_log("managed GPU probe: bound target differs from owned framebuffer");return false;
  }
  wp_log("managed GPU probe: owned framebuffer binding verified");
  int zero=0;
  void* rectangle_args[]={&zero,&zero,&width,&height};
  if(!invoke(mono_class_get_method_from_name(context_class,"SetViewport",4),context,rectangle_args,"GPU owned viewport") ||
     !invoke(mono_class_get_method_from_name(context_class,"SetScissor",4),context,rectangle_args,"GPU owned scissor"))return false;
  float red=.08f,green=.75f,blue=1.0f,alpha=1.0f;
  void* clear_color_args[]={&red,&green,&blue,&alpha};
  if(!invoke(scene_method(context_class,"SetClearColor",4,0,"System.Single"),context,clear_color_args,"GPU owned clear color"))return false;
  void* clear_args[]={mono_object_unbox(color_mask)};
  return invoke(scene_method(context_class,"Clear",1,0,"ClearMask"),context,clear_args,"GPU clear owned target");
 }();
 if(!previous.restore()) {
  wp_log("managed GPU probe: host state restoration failed");
  g_scene_failed=true;g_scene_failure="gpu-probe-state-restore";return;
 }
 if(!cleared){wp_log("managed GPU probe: clear test failed; host state restored");return;}
 wp_log("managed GPU probe: clear submitted and host state restored");
 image=mono_object_new(g_domain,asset_class);
 if(!keep(image))return;
 void* image_args[]={texture};
 if(!invoke(scene_method(asset_class,".ctor",1,0,"Texture"),image,image_args,"GPU owned ImageAsset"))return;
 Obj candidate_box=mono_object_new(g_domain,box_class);
 if(!keep(candidate_box) || !invoke(mono_class_get_method_from_name(box_class,".ctor",0),candidate_box,nullptr,"GPU probe ImageBox"))return;
 float x=1810.0f,y=940.0f,size=72.0f,hidden=0.0f;
 if(!property_set(box_class,candidate_box,"Image",image) || !property_set(g_scene_widget_class,candidate_box,"Opacity",&hidden) ||
    !property_set(g_scene_widget_class,candidate_box,"X",&x) || !property_set(g_scene_widget_class,candidate_box,"Y",&y) ||
    !property_set(g_scene_widget_class,candidate_box,"Width",&size) || !property_set(g_scene_widget_class,candidate_box,"Height",&size))return;
 void* child_args[]={candidate_box};
 if(!invoke(find_method_up(g_scene_widget_class,"AppendChild",1),g_scene_root_widget,child_args,"GPU probe attach ImageBox"))return;
 box=candidate_box;
 raise_dim();
 wp_log("managed GPU probe: cyan target attached at1810,940 size72");
}
} // namespace managed_gpu_probe
