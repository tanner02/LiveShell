#include "../src/liveshell_prepared_scene.hpp"
#include "../src/liveshell_scene.hpp"
#include "../src/liveshell_content_request.hpp"
#include "../src/liveshell_audio_pcm.hpp"
#include <pthread.h>
#include <atomic>
#include <memory>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
namespace liveshell_content {
int expected_state=0;
inline constexpr int defaultWebFrameRate=30;
class Engine {
public:
 int loads=0,selected_loads=0,clears=0,evaluations=0,renders=0,prepares=0,state=0;
 bool fail_load=false,fail_evaluate=false,fail_prepare=false,web_requires_gpu=false,particle_sprites=false;
 int web_gpu_width=320;
 unsigned playback_changes=0;
 std::optional<liveshell_web_audio::Spectrum> audio,scene_audio;
 unsigned audio_deliveries=0;
 std::optional<std::array<double,2>> web_pointer;
 unsigned pointer_deliveries=0;
 bool paused=false;
 std::string kind="scene",path,diag;
 bool load(const std::string& p,std::string& e) {++loads;path=p;state=0;scene_audio.reset();web_pointer.reset();if(fail_load){e="mock load";return false;}return true;}
 bool loadSelected(const std::string& p,std::string& e) {++selected_loads;return load(p,e);}
 void clear(){++clears;state=0;}
 const std::string& type()const{return kind;}
 int webGpuWidth()const{return web_gpu_width;}
 bool webRequiresGPU()const{return web_requires_gpu;}
 bool setWebPlayback(bool next,int fps,std::string&){if(fps!=30)return false;paused=next;++playback_changes;return true;}
 bool setWebAudioSpectrum(const liveshell_web_audio::Spectrum& next){audio=next;++audio_deliveries;return true;}
 bool setWebPointer(double x,double y){web_pointer=std::array<double,2>{x,y};++pointer_deliveries;return true;}
 bool setSceneAudioSpectrum(const liveshell_web_audio::Spectrum& next){
  if(kind!="scene"||!liveshell_web_audio::valid(next))return false;
  scene_audio=next;return true;
 }
 bool pushAudioPcm(const float*,std::size_t,unsigned,unsigned){return false;}
 void stopAudioPcm() noexcept {}
 const std::string& diagnostics()const{return diag;}
 size_t sceneAssetCount()const{return 1;}
 bool evaluateScene(double,std::string& e){++evaluations;if(fail_evaluate){e="mock evaluate";return false;}expected_state=++state;return true;}
 bool prepareCurrentScene(liveshell_layers::PreparedScene& p,int w,int h,double t,std::string& e){
  ++prepares;if(fail_prepare){e="mock prepare";return false;}
  p={};p.outputWidth=w;p.outputHeight=h;p.authoredWidth=w;p.authoredHeight=h;p.effectTime=t;
  p.audioSpectrum=scene_audio;
  liveshell_layers::Layer l;l.x=state;l.width=8;l.height=8;l.particleSprite=particle_sprites;
  p.layers.push_back(l);
  if(particle_sprites){l.x+=16;p.layers.push_back(l);}
  p.geometry.resize(p.layers.size());return true;
 }
 bool renderCurrentScene(uint8_t* p,double,std::string&){++renders;std::memset(p,state,liveshell_scene_bytes());return true;}
 static size_t liveshell_scene_bytes(){return size_t(liveshell_scene::width)*liveshell_scene::height*4;}
 bool render(uint8_t* p,double t,std::string& e){return evaluateScene(t,e)&&renderCurrentScene(p,t,e);}
};
}
namespace liveshell_frame {
enum class Status { Idle, Connecting, Receiving, Ready, Unavailable, Failed, Stopped };
}
namespace liveshell_prepared {
using Status = liveshell_frame::Status;
std::uint64_t mock_now_us();
struct FrameView {
    const std::uint8_t* pixels = nullptr;
    std::uint32_t bytes = 0;
    std::uint16_t width = 0, height = 0;
    std::uint32_t sequence = 0;
    std::uint64_t generation = 0;
    int slot = -1;
    std::uint64_t source = 0;
    std::uint64_t active_us=0,submitted_us=0;
};
class Worker {
public:
    bool start(bool = false) { ++starts; return true; }
    bool compact_scene_available() const { return compact_available; }
    bool submit(Header header, std::vector<std::uint8_t>&& bytes) {
        ++attempts; header.sequence = 1;
        if (!valid_request(header) || header.bytes != bytes.size() ||
            bytes.capacity() > max_body_bytes) return false;
        if (bytes.size() >= 4 && std::memcmp(bytes.data(), "LSWB", 4) == 0) {
            if (!decode_web_body(header,bytes.data(),bytes.size(),web_epoch,web_playback,web_audio,&web_pointer)) std::abort();
        } else {
            liveshell_layers::PreparedScene decoded;
            std::string error;
            if(!decode_scene(bytes.data(),bytes.size(),header.assets,decoded,error) || decoded.layers.size()!=expected_layers ||
               decoded.layers[0].x!=liveshell_content::expected_state) std::abort();
            resolved_x=decoded.layers[0].x;
            scene_audio=decoded.audioSpectrum;
        }
        decoded_source=header.source;
        last = header; last_submit_us=mock_now_us(); submitted = std::move(bytes); ++sent; return true;
    }
    void cancel() { ++cancels; ++gen; ready = false; rejects = 0; }
    bool acquire(FrameView& view) {
        if (!ready) return false;
        if (leased) std::abort();
        ready = false; leased = true; ++acquires; view = next; return true;
    }
    void release(FrameView& view) {
        if (!leased || view.slot != 0) std::abort();
        leased = false; ++releases;
        std::fill(pixels.begin(), pixels.end(), 0xcc); view = FrameView{};
    }
    Status status() const { return state; }
    std::uint64_t generation() const { return gen; }
    std::uint64_t requests_sent() const { return sent; }
    std::uint64_t frames_received() const { return received; }
    unsigned rejected_frames(std::uint64_t generation) const { return generation == gen ? rejects : 0; }
    void feed(std::uint64_t source, int invalid = 0) {
        const auto bytes = std::uint32_t(last.width)*last.height*4;
        pixels.resize(bytes);
        for (std::size_t i=0; i<pixels.size(); ++i) pixels[i]=pattern(i);
        next = {pixels.data(),bytes,last.width,last.height,1,gen,0,source};
        next.active_us=last.active_us; next.submitted_us=last_submit_us;
        if (invalid==1) --next.bytes;
        if (invalid==2) next.width=1280;
        if (invalid==3) --next.generation;
        if (invalid==4) next.pixels=nullptr;
        ready=true; state=Status::Ready; ++received; rejects=0;
    }
    void reset_mock() {
        if (leased) std::abort();
        ready=false; state=Status::Idle; sent=received=0; rejects=0;
        compact_available=false; expected_layers=1;
        cancels=acquires=releases=attempts=0; submitted.clear();
    }
    static std::uint8_t pattern(std::size_t i) { return std::uint8_t(i*37+11); }
    double resolved_x=0; std::uint64_t decoded_source=0,web_epoch=0; Header last{}; FrameView next{};
    WebPlayback web_playback;
    std::optional<liveshell_web_audio::Spectrum> web_audio,scene_audio;
    std::optional<WebPointer> web_pointer;
    std::vector<std::uint8_t> pixels, submitted;
    Status state=Status::Idle;
    std::uint64_t gen=1,sent=0,received=0,last_submit_us=0;
    int starts=0,cancels=0,acquires=0,releases=0,attempts=0;
    unsigned rejects=0;
    bool compact_available=false;
    std::size_t expected_layers=1;
    bool ready=false,leased=false;
};
}

/* Host lifecycle checks for the actual procedural UI adapter. GPL-3.0. */
#include "../src/liveshell_scene.hpp"
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace mock {
struct Node {
	std::string name;
	Node* klass = nullptr;
	std::vector<Node*> methods, params;
	std::vector<uint8_t> pixels;
};
using Obj = Node*;
std::vector<std::unique_ptr<Node>> nodes;
Obj make(const char* name) {
	nodes.emplace_back(new Node);
	nodes.back()->name = name;
	return nodes.back().get();
}
Obj texture, asset, box, scene, widget, root, upload, append, dispose, image;
Obj g_plugin = nullptr, g_domain = nullptr;
std::atomic<int> g_scene_request {0};
float g_opacity = 1.0f;
long clock_ms = 1000;
int allocations = 0, pins = 0, handles = 0, uploads = 0, appends = 0, publications = 0;
int fail_pin = 0;
bool video = false, window = false, fail_append = false, fail_image = false, fail_upload = false;
bool g_hidden = false;
bool fail_gpu_upload=false;
float shown_opacity = 0.0f;
std::vector<std::string> telemetry;
void observe_image();
std::uint64_t observed_source=0,observed_time=0;
bool to_payload(char kind, const char* text, size_t length) {
	if (kind != 'R' || length >= 224) { std::fputs("invalid telemetry packet\n", stderr); std::exit(1); }
	telemetry.emplace_back(text, length);
	return true;
}
long now_ms() { return clock_ms; }
bool video_active() { return video; }
bool window_open() { return window; }
void raise_dim() {}
void wp_log(const char*, ...) {}
Obj open_image(const char*) { return root; }
Obj mono_class_from_name(Obj, const char*, const char* name) {
	for (Obj c : {texture, asset, box, scene, widget}) if (c->name == name) return c;
	return nullptr;
}
auto mono_class_get_methods = +[](Obj c, void** iter) -> Obj {
	const auto i = reinterpret_cast<uintptr_t>(*iter);
	if (i >= c->methods.size()) return nullptr;
	*iter = reinterpret_cast<void*>(i + 1);
	return c->methods[i];
};
auto mono_method_get_name = +[](Obj m) { return m->name.c_str(); };
auto mono_method_signature = +[](Obj m) { return m; };
auto mono_signature_get_params = +[](Obj m, void** iter) -> Obj {
	const auto i = reinterpret_cast<uintptr_t>(*iter);
	if (i >= m->params.size()) return nullptr;
	*iter = reinterpret_cast<void*>(i + 1);
	return m->params[i];
};
const char* type_name_of(Obj t) { return t->name.c_str(); }
Obj mono_class_get_method_from_name(Obj c, const char* name, int count) {
	for (Obj m : c->methods) if (m->name == name && static_cast<int>(m->params.size()) == count) return m;
	return nullptr;
}
Obj find_method_up(Obj c, const char* name, int count) { return mono_class_get_method_from_name(c, name, count); }
auto mono_object_get_class = +[](Obj o) { return o->klass; };
Obj mono_object_new(Obj, Obj c) { ++allocations; Obj o = make("object"); o->klass = c; return o; }
auto mono_array_new = +[](Obj, Obj, uintptr_t size) { ++allocations; Obj a = make("array"); a->pixels.resize(size); return a; };
auto mono_get_byte_class = +[]() { return widget; };
auto mono_array_addr_with_size = +[](Obj a, int, uintptr_t i) -> void* { return a->pixels.data() + i; };
uint32_t mono_gchandle_new(Obj, int) {
	++pins;
	if (fail_pin == pins) return 0;
	++handles;
	return static_cast<uint32_t>(pins);
}
auto mono_gchandle_free = +[](uint32_t) { --handles; };
Obj property_get(Obj, Obj, const char*) { return root; }
bool property_set(Obj, Obj, const char* name, void* value) {
	if (fail_image && std::strcmp(name, "Image") == 0) return false;
	if (std::strcmp(name, "Image") == 0) { image = static_cast<Obj>(value); ++publications; observe_image(); }
	if (std::strcmp(name, "Opacity") == 0) shown_opacity = *static_cast<float*>(value);
	return true;
}
bool invoke(Obj m, Obj, void**, const char* reason) {
	if (!m) return false;
	if(fail_gpu_upload && std::strcmp(reason,"GPU frame pixels")==0)return false;
	if (m == upload) { if (fail_upload) return false; ++uploads; }
	if (m == append) { if (fail_append) return false; ++appends; }
	return true;
}
pthread_mutex_t g_content_lock=PTHREAD_MUTEX_INITIALIZER;
char g_content_value[128]="Cat.lsw 1 11";
std::atomic<uint32_t> g_content_generation{1};
#define LIVESHELL_CONTENT_RUNTIME
#define LIVESHELL_GPU_FRAME_BRIDGE
#include "../src/liveshell_realtime.hpp"

void method(Obj c, const char* name, std::initializer_list<const char*> params) {
	Obj m = make(name);
	for (const char* p : params) m->params.push_back(make(p));
	c->methods.push_back(m);
}
void reset() {
	if (g_scene_pin_count) scene_setup_cleanup();
	nodes.clear();
	texture = make("Texture2D"); asset = make("ImageAsset"); box = make("ImageBox");
	scene = make("Scene"); widget = make("Widget"); root = make("root");
	method(texture, ".ctor", {"int", "int", "bool", "format"});
	method(texture, "SetPixels", {"int", "System.Array"}); upload = texture->methods.back();
	method(texture, "Dispose", {}); dispose = texture->methods.back();
	method(asset, ".ctor", {"Texture"}); method(box, ".ctor", {});
	method(widget, "AppendChild", {"Widget"}); append = widget->methods.back();
	g_plugin = root; g_domain = root; image = nullptr;
	g_scene_box = g_scene_pixels = g_scene_root_widget = g_scene_widget_class = nullptr;
	g_scene_set_pixels = nullptr;
	for (int i = 0; i < 2; ++i) g_scene_textures[i] = g_scene_assets[i] = nullptr;
	g_scene_pin_count = 0; g_scene_front = 0; g_scene_pending = -1; g_scene_failed = false;
	g_scene_next_frame = 0; g_scene_last_tick = 0; g_scene_time = 0; g_scene_opacity = 0;
	g_scene_published = 0; g_scene_report_at = -1; g_scene_report_request = -1;
	g_scene_report_state = ""; g_scene_failure = "none";
	telemetry.clear();
	clock_ms = 1000; allocations = pins = handles = uploads = appends = publications = fail_pin = 0;
	video = window = fail_append = fail_image = fail_upload = g_hidden = false; g_opacity = 1.0f; g_scene_request = 0;
}
void check(bool ok, const char* message) {
	if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
void tick(int advance = 0) { clock_ms += advance; realtime_tick(); }
int request(int mode) { return 16 | mode | (100 << 8); }
} // namespace mock


namespace liveshell_prepared { std::uint64_t mock_now_us(){return std::uint64_t(mock::clock_ms)*1000;} }
namespace prepared_realtime_test {
using namespace mock;
void reset(){
 gpu_frame_select_source(0);scene_setup_cleanup();mock::reset();
 g_gpu_frame_worker.reset_mock();g_gpu_frame_failed=false;
 fail_gpu_upload=false;
 observed_source=observed_time=0;
 g_scene_pending_gpu=g_scene_front_gpu=g_scene_was_gpu=false;
 g_scene_pending_gpu_width=g_scene_front_gpu_width=0;
 g_content_engine=liveshell_content::Engine{};g_content_valid=false;g_content_applied=UINT32_MAX;
 g_content_generation=1;std::snprintf(g_content_value,sizeof(g_content_value),"Cat.lsw 1 11");
}
void select(const char* text){std::snprintf(g_content_value,sizeof(g_content_value),"%s",text);++g_content_generation;}
void begin(int mode=5){reset();g_scene_request=request(mode);tick();check(!g_scene_failed&&g_content_valid,"imported content initialized");}
void due(){tick(34);}
void continuity(){
 begin(4);check(g_content_engine.loads==1&&g_content_engine.evaluations==1,"CPU scene evaluates once");
 check(g_content_engine.path=="/system_ex/vsh_asset/wallpaper/.content/.gpu/source-000000000000000b.lsw","immutable source path loaded");
 g_scene_request=request(5);due();
 check(g_content_engine.loads==1&&g_content_engine.evaluations==2&&g_content_engine.state==2&&
       g_content_engine.renders==2,"GPU unavailable falls back without double tick or VM reset");
 check(g_gpu_frame_worker.resolved_x==2&&g_gpu_frame_worker.decoded_source==11,"real encoded snapshot captures authoritative state/source");
 g_gpu_frame_worker.feed(11);tick(1);
 check(g_scene_pending_gpu&&g_content_engine.evaluations==2,"non-due GPU completion does not evaluate VM");
 tick(1);check(g_scene_front_gpu&&image==g_gpu_scene_surface.assets[g_gpu_scene_surface.front],"next UI refresh publishes paired GPU asset");
 const int renders=g_content_engine.renders;due();
 check(g_content_engine.evaluations==3&&g_content_engine.renders==renders&&g_gpu_frame_worker.resolved_x==3,
       "fresh GPU path evaluates once and avoids CPU raster");
 g_scene_request=request(4);due();
 check(g_content_engine.loads==1&&g_content_engine.state==4&&g_content_engine.renders==renders+1&&
       !g_scene_pending_gpu,"GPU to CPU preserves state and queues CPU flag");
 tick(1);check(!g_scene_front_gpu&&image==g_scene_assets[g_scene_front],"CPU fallback publishes CPU texture");
}
void compact_scene_encoding(){
 begin();
 g_content_engine.particle_sprites=true;
 auto& worker=g_gpu_frame_worker;
 worker.expected_layers=2;
 const auto compact=[&]{return liveshell_prepared::is_compact_scene_body(worker.submitted.data(),worker.submitted.size());};
 due();check(!compact(),"particle snapshots start with legacy encoding");
 const auto legacyBytes=worker.submitted.size();
 worker.compact_available=true;
 due();check(compact()&&worker.submitted.size()<legacyBytes,"acknowledged helper gets compact particles");
 worker.compact_available=false;
 due();check(!compact()&&worker.submitted.size()==legacyBytes,"loss of capability restores legacy particles");
}
void fallback(){
 for(auto status:{liveshell_frame::Status::Unavailable,liveshell_frame::Status::Failed,liveshell_frame::Status::Stopped}){
  begin();g_gpu_frame_worker.state=status;due();
  check(g_content_engine.evaluations==2&&g_content_engine.renders==2&&g_content_valid&&!g_scene_failed,
        "helper unavailable/disconnect preserves one evaluation and CPU content");
  check(!g_scene_pending_gpu,"helper failure leaves CPU publication flag");
 }
 for(int invalid:{1,2,4}){
  begin();g_gpu_frame_worker.feed(11,invalid);due();
  check(g_gpu_frame_failed&&g_content_valid&&!g_scene_failed&&g_content_engine.evaluations==2&&
        g_content_engine.renders==2&&!g_scene_pending_gpu,"malformed GPU frame falls back to same evaluated CPU state");
 }
 begin();g_content_engine.fail_prepare=true;due();
 check(g_content_valid&&g_content_engine.evaluations==2&&g_content_engine.renders==2,"preparation refusal uses same-state CPU fallback");
 begin();g_gpu_frame_worker.feed(11);fail_gpu_upload=true;due();
 check(g_gpu_frame_failed&&!g_scene_failed&&g_content_valid&&!g_scene_pending_gpu&&
       g_content_engine.evaluations==2&&g_content_engine.renders==2,"GPU-only upload failure still uploads CPU fallback");
 begin();g_gpu_frame_worker.feed(11);tick(1);tick(1);
 check(g_scene_front_gpu,"age fallback starts with GPU front");tick(251);
 check(g_content_engine.evaluations==2&&g_content_engine.renders==2&&!g_scene_pending_gpu,
       "expired GPU image queues current CPU state");
}
void selections(){
 for(bool gpu_pending:{false,true}){
  begin();if(gpu_pending){g_gpu_frame_worker.feed(11);tick(1);check(g_scene_pending_gpu,"old GPU pending queued");}
  const int pubs=publications;select("Lucy.lsw 2 22");tick(1);
  if(shown_opacity!=0)std::fprintf(stderr,"selection opacity=%g pending=%d publications=%d before=%d source=%llu\n",double(shown_opacity),g_scene_pending,publications,pubs,(unsigned long long)g_content_source_id);
  check(g_content_engine.loads==2&&g_content_source_id==22&&g_scene_pending==-1&&
        !g_scene_front_gpu&&!g_scene_pending_gpu&&publications==pubs&&shown_opacity==0,
        "selection discards old queued CPU/GPU image and hides until new frame");
  due();check(g_content_engine.state==1&&g_gpu_frame_worker.decoded_source==22,"new source snapshot uses fresh authority");
  check(shown_opacity==0&&g_content_awaiting_frame,"rendered replacement stays hidden until actual publication");
  tick(1);check(!g_content_awaiting_frame,"actual new Image publication opens visibility gate");
  tick(1);check(shown_opacity>0,"new published content resumes opacity fade");
 }
 begin();select("Legacy.lsw 2 0");due();
 check(g_content_source_id==0&&g_content_engine.path=="/system_ex/vsh_asset/wallpaper/.content/Legacy.lsw"&&
       g_gpu_frame_worker.sent==1&&g_content_engine.state==1,"source zero uses legacy CPU path without GPU job");
 begin();g_content_engine.kind="web";select("Matrix.lsw 2 22");due();
 check(g_content_engine.renders==2&&g_gpu_frame_worker.sent==2&&g_gpu_frame_worker.decoded_source==22&&
       g_gpu_frame_worker.web_epoch&&!g_scene_pending_gpu,"Web source switch queues compact work and preserves CPU startup fallback");
 reset();g_content_engine.kind="web";g_scene_request=request(5);tick();due();
 check(g_gpu_frame_worker.sent==2&&g_content_engine.renders==2&&!g_gpu_scene_surface.ready&&!g_gpu_web_surface.ready,
       "Web startup queues compact jobs without allocating FHD textures");
 g_gpu_frame_worker.feed(11);tick(1);tick(1);
 check(g_scene_front_gpu&&g_scene_front_gpu_width==liveshell_scene::width&&image==g_scene_assets[g_scene_front],
       "Compact GPU frame publishes through the existing scene texture");
 const auto previous_epoch=g_gpu_frame_worker.web_epoch;
 select("Matrix.lsw 2 11");due();
 check(g_gpu_frame_worker.web_epoch!=previous_epoch&&g_gpu_frame_worker.decoded_source==11,
       "Reloading the same web source advances the native runtime epoch");
 reset();select("Legacy.lsw 2 0");g_scene_request=request(5);tick();due();
 check(g_gpu_frame_worker.sent==0&&g_content_engine.evaluations==2&&g_content_engine.renders==2,
       "legacy source-zero startup evaluates once per frame without GPU requests");
 for(bool malformed:{false,true}){
  begin();const int pubs=publications;
  if(!malformed)g_content_engine.fail_load=true;
  select(malformed?"invalid":"Missing.lsw 2 22");tick(1);
  check(!g_content_valid&&!g_scene_failed&&g_scene_pending==-1&&publications==pubs&&shown_opacity==0,
        "failed or malformed selection discards pending old CPU and hides image immediately");
  g_content_engine.fail_load=false;select("Cat.lsw 3 33");due();tick(1);tick(1);
  check(g_content_valid&&!g_scene_failed&&!g_content_awaiting_frame&&shown_opacity>0,
        "valid replacement recovers failed selection through actual publication");
 }
}
void expanded_web_presentation() {
 reset();
 g_content_engine.kind = "web";
 g_content_engine.web_gpu_width = 640;
 g_scene_request = request(5);
 tick();
 check(g_gpu_frame_worker.last.width == 640 && g_gpu_frame_worker.last.height == 360 &&
       g_gpu_frame_worker.web_epoch && g_gpu_web_surface.ready && !g_gpu_scene_surface.ready &&
       g_content_engine.renders == 1 && !g_scene_pending_gpu,
       "expanded Web requests 640x360 from the helper and starts with CPU fallback");
 tick(1);
 const int cpu_front = g_scene_front;
 check(image == g_scene_assets[cpu_front], "expanded Web uses the CPU asset while awaiting the helper");

 g_gpu_frame_worker.feed(11);
 tick(1);
 const int gpu_back = g_scene_pending;
 check(g_scene_pending_gpu && g_scene_pending_gpu_width == 640 &&
       gpu_back == 1 - g_gpu_web_surface.front && image == g_scene_assets[cpu_front],
       "an expanded response between due frames queues its own back texture");
 tick(1);
 check(g_scene_front_gpu && g_scene_front_gpu_width == 640 && g_gpu_web_surface.front == gpu_back &&
       image == g_gpu_web_surface.assets[gpu_back] && g_scene_front == cpu_front &&
       g_content_engine.renders == 1,
       "expanded Web publishes its matching asset and preserves the CPU front");

 g_gpu_frame_worker.feed(11, 1);
 due();
 check(g_gpu_frame_failed && !g_scene_failed && g_content_valid && !g_scene_pending_gpu &&
       g_scene_pending_gpu_width == 0 && g_content_engine.renders == 2 &&
       g_scene_pending == 1 - cpu_front,
       "malformed expanded Web completion queues a fresh CPU fallback");
 tick(1);
 check(!g_scene_front_gpu && g_scene_front_gpu_width == 0 && image == g_scene_assets[g_scene_front],
       "CPU fallback replaces the expanded Web image with its paired asset");

 g_content_engine.web_gpu_width = 320;
 select("Matrix.lsw 2 22");
 due();
 check(g_gpu_frame_worker.last.width == liveshell_scene::width &&
       g_gpu_frame_worker.last.height == liveshell_scene::height &&
       g_gpu_frame_worker.decoded_source == 22 && !g_gpu_frame_failed,
       "switching to a compact Web source submits its own extent after expanded GPU failure");
 g_gpu_frame_worker.feed(22);
 tick(1);
 tick(1);
 check(g_scene_front_gpu && g_scene_front_gpu_width == liveshell_scene::width &&
       image == g_scene_assets[g_scene_front] && g_gpu_web_surface.front == gpu_back,
       "compact Web publishes its paired CPU-cache texture after the expanded transition");
}
void webgl_waits_for_gpu() {
 reset();
 g_content_engine.kind="web";
 g_content_engine.web_requires_gpu=true;
 g_scene_request=request(4);
 tick();
 check(g_content_valid&&g_content_engine.selected_loads==1&&g_content_engine.renders==0&&
       g_content_awaiting_frame&&g_gpu_frame_worker.sent==0,"GPU-only Web waits in software mode");
 g_scene_request=request(5);
 due();
 check(g_content_valid&&g_content_engine.renders==0&&g_gpu_frame_worker.sent==1&&
       g_content_awaiting_frame,"GPU-only Web submits while excluding CPU fallback");
 g_gpu_frame_worker.feed(11);
 tick(1);tick(1);
 check(g_scene_front_gpu&&!g_content_awaiting_frame&&g_content_engine.renders==0,
       "GPU-only Web becomes visible after selected frame publication");
}
void expanded_web_rejections_keep_compact_gpu(int width) {
 reset();
 g_content_engine.kind="web";
 g_content_engine.web_gpu_width=width;
 g_scene_request=request(5);
 tick();
 const auto source=g_gpu_frame_worker.decoded_source;
 const auto epoch=g_gpu_frame_worker.web_epoch;
 const auto generation=g_gpu_frame_worker.generation();
 check(g_gpu_frame_worker.last.width==width && g_gpu_frame_worker.last.height==width*9/16,
       "expanded Web begins at the selected size");
 check(width==1920 ? g_gpu_scene_surface.ready && !g_gpu_web_surface.ready :
       g_gpu_web_surface.ready && !g_gpu_scene_surface.ready,
       "full HD Web uses the scene surface and 640x360 Web uses its dedicated surface");
 g_gpu_frame_worker.feed(source);
 tick(1);tick(1);
 const auto& expanded_surface=gpu_frame_surface(width);
 check(g_scene_front_gpu && g_scene_front_gpu_width==width && image==expanded_surface.assets[expanded_surface.front],
       "expanded Web publishes through its matching surface");

 g_gpu_frame_worker.state=liveshell_frame::Status::Unavailable;
 due();
 check(g_gpu_frame_worker.last.width==width,"transport loss alone keeps the selected width");
 g_gpu_frame_worker.rejects=1;
 due();
 check(g_gpu_frame_worker.last.width==width&&g_gpu_frame_worker.web_epoch==epoch,
       "one explicit rejection permits a high-resolution retry");
 const auto requested_time=g_gpu_frame_worker.last.active_us;
 g_gpu_frame_worker.rejects=2;
 due();
 check(g_gpu_frame_worker.last.width==320&&g_gpu_frame_worker.last.height==180&&
       g_gpu_frame_worker.decoded_source==source&&g_gpu_frame_worker.web_epoch!=epoch&&
       g_gpu_frame_worker.generation()!=generation&&g_gpu_frame_worker.last.active_us>requested_time&&
       g_content_engine.loads==1,
       "repeated renderer rejections switch the same source to a compact GPU epoch without rewinding");
 const auto compact_epoch=g_gpu_frame_worker.web_epoch;
 g_gpu_frame_worker.feed(source);
 tick(1);tick(1);
 check(g_scene_front_gpu&&g_scene_front_gpu_width==320&&image==g_scene_assets[g_scene_front],
       "the compact GPU response publishes using the compact texture");
 g_hidden=true;due();g_hidden=false;due();
 check(g_gpu_frame_worker.last.width==320&&g_gpu_frame_worker.web_epoch==compact_epoch,
       "pause and resume retain the compact GPU selection");
 select("Matrix.lsw 2 11");due();
 check(g_gpu_frame_worker.last.width==width&&g_gpu_frame_worker.web_epoch!=compact_epoch,
       "reselecting the wallpaper tries the requested resolution again");
}
void gates(){
 for(int gate=0;gate<4;++gate){
  begin();const int eval=g_content_engine.evaluations;const auto sent=g_gpu_frame_worker.sent;
  if(gate==0)g_hidden=true;
  if(gate==1)window=true;
  if(gate==2)g_scene_request=0;
  if(gate==3)video=true;
  due();due();check(g_content_engine.evaluations==eval&&g_gpu_frame_worker.sent==sent,
                   "hidden/window/off/video gates stop VM evaluations and GPU submissions");
 }
}
void web_lifecycle(){
 reset();g_content_engine.kind="web";g_scene_request=request(5);tick();due();
 check(g_gpu_frame_worker.web_playback.resume==0&&g_content_engine.playback_changes==0,"startup web playback");
 const auto sent=g_gpu_frame_worker.sent;
 const auto epoch=g_gpu_frame_worker.web_epoch;
 const auto active=g_scene_time;
 const auto renders=g_content_engine.renders;
 g_hidden=true;due();due();
 check(g_content_engine.paused&&g_content_engine.playback_changes==1&&g_scene_time==active&&
       g_content_engine.renders==renders&&g_gpu_frame_worker.sent==sent,"hidden Web pauses once and stops active work");
 g_hidden=false;due();due();
 check(!g_content_engine.paused&&g_content_engine.playback_changes==2&&
       g_gpu_frame_worker.web_epoch==epoch&&g_gpu_frame_worker.web_playback.resume==1&&
       g_gpu_frame_worker.web_playback.fps==30,"Web resume reaches existing GPU epoch once");
 window=true;due();window=false;due();
 check(g_content_engine.playback_changes==4&&g_gpu_frame_worker.web_playback.resume==2,"window pause resumes same source");
 select("Matrix.lsw 2 22");due();
 check(g_gpu_frame_worker.web_epoch!=epoch&&g_gpu_frame_worker.web_playback.resume==0,"new selection starts a new Web lifecycle");
}
void web_audio_delivery(){
 reset();g_content_engine.kind="web";g_scene_request=request(5);tick();due();
 check(!g_gpu_frame_worker.web_audio&&g_content_engine.audio_deliveries==0,"provider-free frames carry no spectrum");
 liveshell_web_audio::Spectrum first{},latest{};
 first[9]=.5f;latest[75]=.875f;
 g_hidden=true;due();
 const auto sent=g_gpu_frame_worker.sent;
 check(content_set_web_audio_spectrum(first)&&content_set_web_audio_spectrum(latest),"queue latest spectrum");
 first[0]=2;
 check(!content_set_web_audio_spectrum(first),"reject invalid spectrum and preserve pending sample");
 due();check(g_gpu_frame_worker.sent==sent&&g_content_engine.audio_deliveries==0,"hidden Web dispatches no spectrum");
 g_hidden=false;due();
 check(g_gpu_frame_worker.web_audio==latest&&g_content_engine.audio==latest&&g_content_engine.audio_deliveries==1,
       "resume sends the latest spectrum to the selected worker and CPU fallback");
 due();check(!g_gpu_frame_worker.web_audio&&g_content_engine.audio_deliveries==1,"spectrum is consumed once");
 check(content_set_web_audio_spectrum(latest),"queue sample before switching sources");
 select("Matrix.lsw 2 22");due();
 check(!g_gpu_frame_worker.web_audio&&g_content_engine.audio_deliveries==1,"source selection discards prior audio");
}
void web_pointer_delivery(){
 reset();g_content_engine.kind="web";g_scene_request=request(5);tick();due();
 check(!g_gpu_frame_worker.web_pointer&&!g_content_engine.web_pointer,"Web starts without a pointer sample");
 const liveshell_prepared::WebPointer first{0.25,0.5},latest{0.75,1};
 check(content_set_web_pointer(first[0],first[1])&&content_set_web_pointer(latest[0],latest[1]),
       "Web accepts pointer samples before the next frame");
 check(!content_set_web_pointer(-0.25,latest[1]),"Web rejects an out-of-range pointer sample");
 due();
 check(g_gpu_frame_worker.web_pointer==latest&&g_content_engine.web_pointer==latest&&
       g_content_engine.pointer_deliveries==1,"Web delivers the latest valid sample to GPU and CPU");
 const auto sent=g_gpu_frame_worker.sent;
 const auto renders=g_content_engine.renders;
 check(content_set_web_pointer(latest[0],latest[1]),"Web accepts a repeated pointer sample");
 due();
 check(g_gpu_frame_worker.sent>sent&&g_gpu_frame_worker.web_pointer==latest&&
       g_content_engine.renders>renders&&g_content_engine.pointer_deliveries==1,
       "Web retains the pointer across GPU requests and deduplicates CPU delivery");
 const auto epoch=g_gpu_frame_worker.web_epoch;
 select("Matrix.lsw 2 22");due();
 check(g_gpu_frame_worker.web_epoch!=epoch&&!g_gpu_frame_worker.web_pointer&&!g_content_engine.web_pointer&&
       g_content_engine.pointer_deliveries==1,"A new Web runtime starts without the previous pointer sample");
}
void scene_audio_delivery(){
 begin();due();
 check(!g_gpu_frame_worker.scene_audio,"provider-free scene frame carries no spectrum");
 liveshell_web_audio::Spectrum latest{};
 latest[9]=.5f;latest[75]=.875f;
 check(content_set_scene_audio_spectrum(latest),"set scene spectrum");
 auto invalid=latest;invalid[9]=2;
 check(!content_set_scene_audio_spectrum(invalid),"reject invalid scene spectrum");
 due();check(g_gpu_frame_worker.scene_audio==latest,"deliver both channels to the Scene GPU worker");
 due();check(g_gpu_frame_worker.scene_audio==latest,"retain the latest spectrum across Scene frames");
 select("Matrix.lsw 2 22");due();
 check(!g_gpu_frame_worker.scene_audio,"Scene selection discards the previous spectrum");
}
void delayed_handoff(){
 begin();tick(1);due();tick(1);due();tick(1);
 const auto old_presented=g_scene_presented_us;
 const int old_renders=g_content_engine.renders,old_evaluations=g_content_engine.evaluations;
 g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.active_us=old_presented-1;
 g_gpu_frame_worker.next.submitted_us=std::uint64_t(clock_ms-200)*1000;
 due();check(g_content_engine.evaluations==old_evaluations+1&&g_content_engine.renders==old_renders+1&&
             !g_scene_pending_gpu&&!g_gpu_frame_failed,"delayed old-enqueue response does not interrupt CPU progression");
 tick(1);check(g_scene_presented_us>old_presented,"CPU publication continues after delayed response");
 const auto held_time=g_scene_presented_us;const int held_pubs=publications;
 const int held_renders=g_content_engine.renders,held_evaluations=g_content_engine.evaluations;
 g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.active_us=held_time-1;
 g_gpu_frame_worker.next.submitted_us=std::uint64_t(clock_ms)*1000;
 due();check(g_content_engine.evaluations==held_evaluations+1&&g_content_engine.renders==held_renders&&
             publications==held_pubs&&g_scene_presented_us==held_time&&g_scene_pending==-1,
             "recent stale response holds CPU image while VM evaluates exactly once");
 due();check(g_content_engine.evaluations==held_evaluations+2&&g_content_engine.renders==held_renders&&
             g_gpu_frame_worker.resolved_x==g_content_engine.state,"warming continues authoritative snapshot requests without double tick");
 g_gpu_frame_worker.feed(11);tick(1);
 check(g_scene_pending_gpu&&g_scene_pending_us>=held_time,"catch-up GPU queues no earlier than last CPU presentation");
 tick(1);check(g_scene_front_gpu&&g_scene_presented_us>=held_time,"catch-up GPU publication never rewinds CPU time");

 begin();tick(1);due();tick(1);
 const int before=g_content_engine.renders;
 g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.active_us=g_scene_presented_us-1;
 g_gpu_frame_worker.next.submitted_us=std::uint64_t(clock_ms)*1000;due();
 check(g_content_engine.renders==before,"expiry scenario starts warming hold");
 tick(151);check(g_content_engine.renders==before+1&&!g_scene_pending_gpu,
                 "expired handoff resumes same-state CPU rendering");
 tick(1);const auto resumed=g_scene_presented_us;
 g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.active_us=resumed-1;
 g_gpu_frame_worker.next.submitted_us=std::uint64_t(clock_ms)*1000;due();
 check(g_content_engine.renders==before+2&&!g_scene_pending_gpu,"cooldown prevents successive warming CPU stalls");
}
void slow_peer_does_not_rasterize_on_ui_thread() {
 begin();
 const auto submitted = g_gpu_frame_worker.last_submit_us;
 const auto active = g_gpu_frame_worker.last.active_us;
 tick(1);
 const int renders = g_content_engine.renders;
 const int evaluates = g_content_engine.evaluations;
 g_gpu_frame_worker.state = liveshell_frame::Status::Receiving;
 due();
 tick(650);
 check(g_content_engine.renders == renders && g_content_engine.evaluations == evaluates + 2,
       "slow connected helper keeps current image while scripts and submissions continue");
 g_gpu_frame_worker.feed(11);
 g_gpu_frame_worker.next.submitted_us = submitted;
 g_gpu_frame_worker.next.active_us = active;
 tick(1);
 check(g_scene_pending_gpu && g_scene_pending_us == active,
       "current response delayed beyond quick handoff still publishes monotonically");
 tick(1);
 check(g_scene_front_gpu, "slow successful response uses GPU texture");

 g_gpu_frame_worker.state = liveshell_frame::Status::Receiving;
 tick(350);
 check(g_content_engine.renders == renders && g_scene_front_gpu, "GPU image is held through a second in-flight request");
 g_gpu_frame_worker.state = liveshell_frame::Status::Unavailable;
 due();
 check(g_content_engine.renders == renders + 1 && !g_scene_pending_gpu,
       "transport failure resumes CPU fallback");
}
}
namespace mock {
void observe_image(){
 if(g_scene_pending<0)return; // Initial scene cache assignment has no frame identity.
 if(g_content_source_id==observed_source)
  check(g_scene_pending_us>=observed_time,"successful Image assignments have monotonic source-local timestamps");
 observed_source=g_content_source_id;observed_time=g_scene_pending_us;
}
}
int main(){using namespace prepared_realtime_test;continuity();compact_scene_encoding();fallback();gates();web_lifecycle();web_audio_delivery();web_pointer_delivery();scene_audio_delivery();selections();expanded_web_presentation();webgl_waits_for_gpu();expanded_web_rejections_keep_compact_gpu(640);expanded_web_rejections_keep_compact_gpu(1920);delayed_handoff();slow_peer_does_not_rasterize_on_ui_thread();
 gpu_frame_select_source(0);scene_setup_cleanup();check(handles==0,"all managed handles cleaned");
 std::puts("prepared realtime adapter tests passed");}

