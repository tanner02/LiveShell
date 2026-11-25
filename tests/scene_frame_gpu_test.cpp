// Full scene-data/script -> actual GPU -> readback and loopback Worker oracles.
#include "../tools/gpu/scene_frame_renderer.hpp"
#include "../src/liveshell_frame_worker.hpp"
#include <cassert>
#include <chrono>
#include <cstring>
#include <thread>

using namespace liveshell_layers;
using namespace liveshell_frame;
namespace {
uint64_t checked=0,excluded=0;
void check(bool ok,const std::string& why){if(!ok){std::fprintf(stderr,"scene_frame_test FAIL: %s\n",why.c_str());std::abort();}}
bool edge(const PreparedScene& p,int x,int y){
 for(const auto& l:p.layers){
  if(!l.visible||std::abs(l.scaleX)<1e-12||std::abs(l.scaleY)<1e-12)continue;
  const double a=std::remainder(l.angle,360.)*liveshell_layers::detail::pi/180,c=std::cos(a),s=std::sin(a);
  const double dx=(x+.5)*p.authoredWidth/p.outputWidth-l.x,dy=p.authoredHeight-(y+.5)*p.authoredHeight/p.outputHeight-l.y;
  const double u=(dx*c+dy*s)/(l.width*l.scaleX)+.5,v=.5-(-dx*s+dy*c)/(l.height*l.scaleY);
  const double du=.125*p.authoredWidth/p.outputWidth/std::abs(l.width*l.scaleX),dv=.125*p.authoredHeight/p.outputHeight/std::abs(l.height*l.scaleY);
  if((v>=-dv&&v<=1+dv&&(std::abs(u)<du||std::abs(u-1)<du))||
     (u>=-du&&u<=1+du&&(std::abs(v)<dv||std::abs(v-1)<dv)))return true;
 }
 return false;
}
void oracle(const uint8_t* gpu,liveshell_content::Engine& engine,const Request& r,double& lastX){
 std::string error;PreparedScene p;check(engine.prepareScene(p,r.width,r.height,r.active_us/1000000.,error),error);
 check(p.layers.size()==4,"authored fixture layer count");
 if(r.sequence>1)check(std::abs(p.layers[1].x-lastX)>.001,"scripted origin changes at each requested time");
 lastX=p.layers[1].x;
 Scene scene;scene.width=p.authoredWidth;scene.height=p.authoredHeight;scene.clearcolor=p.clearcolor;scene.layers=p.layers;
 for(auto& l:scene.layers)l.node=-1; // Already world/camera evaluated; prevent applying hierarchy twice.
 Canvas cpu(r.width,r.height);check(render(cpu,scene,engine.sceneAssets(),r.active_us/1000000.,error),error);
 uint64_t localExcluded=0;
 for(int y=0;y<r.height;++y)for(int x=0;x<r.width;++x){
  if(edge(p,x,y)){++localExcluded;continue;}
  const size_t at=(size_t(y)*r.width+x)*4;
  for(int k=0;k<4;++k)if(std::abs(int(cpu.pixels[at+k])-int(gpu[at+k]))>2){
   std::fprintf(stderr,"scene frame mismatch seq=%u time=%llu x=%d y=%d channel=%d CPU=%u GPU=%u\n",r.sequence,(unsigned long long)r.active_us,x,y,k,cpu.pixels[at+k],gpu[at+k]);std::abort();
  }
  ++checked;
 }
 check(localExcluded<uint64_t(r.width+r.height)*4,"edge exclusion remains bounded");excluded+=localExcluded;
 // The top strip has no moving parts: original FHD texture pixels survive
 // directly, proving that loadSceneData did not substitute a 320px CPU proxy.
 if(r.width==1920)for(int x=0;x<1920;++x)for(int k=0;k<4;++k)
  check(gpu[x*4+k]==engine.sceneAssets()[0]->pixels[x*4+k],"native texture's top row is retained exactly");
 std::printf("scene_frame_test seq=%u dimensions=%ux%u active_us=%llu edge_pixels_excluded=%llu\n",r.sequence,r.width,r.height,(unsigned long long)r.active_us,(unsigned long long)localExcluded);
}
void rejection(const char* path,bool unsupported=false){
 if(unsupported){
  liveshell_content::Engine loaded;PreparedScene p;std::string error;
  check(loaded.loadSceneData(path,error),"unsupported GPU fixture remains a valid imported scene");
  check(loaded.prepareScene(p,1920,1080,0,error),error);
  check(!liveshell_gpu_scene::QuadRenderer::supported(p,loaded.sceneAssets().size(),error),"unsupported graph reaches GPU preflight");
 }
 check(setenv("LIVESHELL_GPU_SCENE_FILE",path,1)==0,"set invalid bundle path");SceneFrameRenderer failed;
 check(!failed.render({1,1920,1080,0}),"bad scene rejects");check(!failed.pixels(),"failure drops owned pixels");
 check(failed.cleanup()&&failed.cleanup(),"failed consumer cleanup is idempotent");
 check(!failed.render({2,1920,1080,500000}),"closed consumer cannot render");check(eglGetCurrentContext()==EGL_NO_CONTEXT,"failure leaves no GL context");
}
}
int main(int argc,char**argv){
 check(argc==4||argc==5,"usage: scene_frame_gpu_test good.lsw unsupported.lsw missing.lsw [worker]");
 const bool network=argc==5;check(!network||std::strcmp(argv[4],"worker")==0,"worker mode");
 liveshell_content::Engine reference;std::string error;check(reference.loadSceneData(argv[1],error),error);
 const auto& assets=reference.sceneAssets();check(assets.size()==3,"three original scene assets");
 check(assets[0]->width==1920&&assets[0]->height==1080&&assets[0]->pixels.size()==8294400,"native FHD retained");
 check(assets[1]->width==512&&assets[2]->width==512,"detail sprites retained above proxy limit");
 double lastX=0;
 const Request requests[]={{1,1920,1080,0},{2,1920,1080,500000},{3,1920,1080,1000000},{4,640,360,1500000}};
 if(network){
  Worker worker;check(worker.start(),"Worker start");
  for(const auto&r:requests){
   const auto deadline=monotonic_us()+8000000;
   while(!worker.submit(r.width,r.height,r.active_us)){check(monotonic_us()<deadline,"bounded Worker submit");std::this_thread::yield();}
   FrameView view;
   while(!worker.acquire(view)){
    check(worker.status()!=Status::Failed&&worker.status()!=Status::Unavailable,"Worker transport available");
    check(monotonic_us()<deadline,"bounded Worker response");std::this_thread::sleep_for(std::chrono::milliseconds(1));
   }
   check(view.sequence==r.sequence&&view.width==r.width&&view.height==r.height&&view.bytes==uint32_t(r.width)*r.height*4,"Worker frame metadata");
   check(view.generation==worker.generation(),"Worker lease generation");oracle(view.pixels,reference,r,lastX);worker.release(view);
  }
  check(worker.requests_sent()==4&&worker.frames_received()==4,"one request per demanded frame");worker.stop();check(worker.status()==Status::Stopped,"Worker stopped");
 }else{
  check(setenv("LIVESHELL_GPU_SCENE_FILE",argv[1],1)==0,"set authored bundle path");SceneFrameRenderer renderer;
  for(const auto&r:requests){check(renderer.render(r),"GPU wrapper render");check(renderer.pixels()!=nullptr,"GPU pixels published");oracle(renderer.pixels(),reference,r,lastX);}
  check(renderer.cleanup()&&renderer.cleanup(),"wrapper cleanup idempotent");check(!renderer.pixels(),"cleanup clears pixels");
  check(!renderer.render({5,320,180,2000000}),"closed wrapper refuses frames");check(eglGetCurrentContext()==EGL_NO_CONTEXT,"cleanup unbinds context");
  rejection(argv[2],true);rejection(argv[3]);
  unsetenv("LIVESHELL_GPU_SCENE_FILE");SceneFrameRenderer missingEnv;check(!missingEnv.render({1,320,180,0}),"unset scene env rejects");check(missingEnv.cleanup(),"unset scene env cleanup");
 }
 std::printf("scene_frame_gpu result=PASS mode=%s checked_pixels=%llu edge_pixels_excluded=%llu native_asset_bytes=10391552\n",network?"loopback-worker":"direct-wrapper",(unsigned long long)checked,(unsigned long long)excluded);
}
