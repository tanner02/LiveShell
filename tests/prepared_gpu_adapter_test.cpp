// Prepared-source GPU adapter checks; managed API and transport are deterministic mocks.
#include <algorithm>
#include <utility>
#include <vector>
#include <cstdlib>
#include "../src/liveshell_prepared_protocol.hpp"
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
    bool start() { ++starts; return true; }
    bool submit(Header header, std::vector<std::uint8_t>&& bytes) {
        ++attempts; header.sequence = 1;
        if (!valid_request(header) || header.bytes != bytes.size() ||
            bytes.capacity() > max_body_bytes) return false;
        last = header; last_submit_us=mock_now_us(); submitted = std::move(bytes); ++sent; return true;
    }
    void cancel() { ++cancels; ++gen; ready = false; }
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
    void feed(std::uint64_t source, int invalid = 0,
              std::uint16_t width = 1920, std::uint16_t height = 1080) {
        const std::uint32_t frame_bytes = std::uint32_t(width) * height * 4;
        pixels.resize(frame_bytes);
        for (std::size_t i=0; i<pixels.size(); ++i) pixels[i]=pattern(i);
        next = {pixels.data(),frame_bytes,width,height,1,gen,0,source};
        next.active_us=last.active_us; next.submitted_us=last_submit_us;
        if (invalid==1) --next.bytes;
        if (invalid==2) next.width=1280;
        if (invalid==3) --next.generation;
        if (invalid==4) next.pixels=nullptr;
        ready=true; state=Status::Ready; ++received;
    }
    void reset_mock() {
        if (leased) std::abort();
        ready=false; state=Status::Idle; sent=received=0;
        cancels=acquires=releases=attempts=0; submitted.clear();
    }
    static std::uint8_t pattern(std::size_t i) { return std::uint8_t(i*37+11); }
    Header last{}; FrameView next{};
    std::vector<std::uint8_t> pixels, submitted;
    Status state=Status::Idle;
    std::uint64_t gen=1,sent=0,received=0,last_submit_us=0;
    int starts=0,cancels=0,acquires=0,releases=0,attempts=0;
    bool ready=false,leased=false;
};
}
// Reuse managed mocks and CPU adapter setup, without its legacy GPU caller.
#define main cpu_adapter_main
#define invoke cpu_mock_invoke
#include "realtime_adapter_test.cpp"
#undef invoke
#undef main
namespace mock {
constexpr int kGpuFrameWidth=1920,kGpuFrameHeight=1080;
constexpr std::size_t kGpuFrameBytes=std::size_t(kGpuFrameWidth)*kGpuFrameHeight*4;
bool g_scene_pending_gpu=false,g_scene_front_gpu=false,g_scene_was_gpu=false;
int g_scene_pending_gpu_width=0;
Obj last_upload_texture=nullptr, last_upload_pixels=nullptr;
int gpu_texture_constructions=0;
bool invoke(Obj method, Obj instance, void** args, const char* reason) {
    if (!cpu_mock_invoke(method, instance, args, reason)) return false;
    if (method == upload) {
        last_upload_texture = instance;
        last_upload_pixels = static_cast<Obj>(args[1]);
    }
    if (instance && instance->klass == texture && method->name == ".ctor")
        ++gpu_texture_constructions;
    return true;
}
#include "../src/liveshell_gpu_frames.hpp"
}
namespace liveshell_prepared { std::uint64_t mock_now_us(){return std::uint64_t(mock::clock_ms)*1000;} }
namespace prepared_gpu_test {
using namespace mock;
void reset() {
    const bool started=g_gpu_frame_started;
    gpu_frame_select_source(0); gpu_frame_setup_cleanup();
    check(g_gpu_frame_started==started,"cleanup preserves process worker lifetime");
    mock::reset(); g_gpu_frame_failed=false;
    g_scene_pending_gpu=g_scene_front_gpu=g_scene_was_gpu=false;
    g_scene_pending_gpu_width=0;
    last_upload_texture=last_upload_pixels=nullptr;
    gpu_texture_constructions=0;
    g_scene_pending_us=g_scene_presented_us=0;
    g_gpu_frame_worker.reset_mock();
    check(scene_setup(),"CPU managed cache setup");
}
liveshell_prepared::Header header(std::uint64_t source) {
    liveshell_prepared::Header h; h.sequence=1; h.source=source;
    h.width=1920; h.height=1080; h.assets=3; h.bytes=80; h.active_us=1000; return h;
}
bool job(std::uint64_t source,long now=1000) {
    auto h=header(source); std::vector<std::uint8_t> body(80,0x17);
    const auto sent=g_gpu_frame_worker.sent;
    const bool usable=gpu_frame_tick(source,request(4),now,&h,&body);
    check(g_gpu_frame_worker.sent>sent ? body.empty() : body.size()==80,
          "ownership moves only when prepared work is accepted"); return usable;
}
void initialize() {
    reset(); check(!job(11),"new source waits for completed GPU image");
    check(g_gpu_scene_surface.ready && handles==12 && g_gpu_scene_surface.pin_count==5,
          "bounded CPU plus GPU managed caches");
}
void copy_poll_and_pair() {
    initialize(); const auto cpu=g_scene_pixels->pixels;
    const int before=uploads,pubs=publications;
    g_gpu_frame_worker.feed(11);
    check(gpu_frame_tick(11,request(4),1001),"poll without prepared work accepts completion");
    check(g_gpu_frame_worker.sent==1 && g_gpu_frame_worker.releases==1 &&
          !g_gpu_frame_worker.leased,"poll copies and releases exactly once without resubmit");
    bool all=true;
    for(std::size_t i=0;i<kGpuFrameBytes;++i)
        if(g_gpu_scene_surface.pixels->pixels[i]!=liveshell_prepared::Worker::pattern(i)) {all=false;break;}
    check(all && g_gpu_frame_worker.pixels[0]==0xcc,"full RGBA copied before native lease release");
    check(g_scene_pixels->pixels==cpu && uploads==before+1 && publications==pubs,
          "GPU upload preserves CPU bytes and defers Image publication");
    const int first=g_scene_pending;
    check(g_scene_pending_gpu && g_scene_pending_gpu_width == kGpuFrameWidth && first==1-g_gpu_scene_surface.front &&
          last_upload_texture==g_gpu_scene_surface.textures[first] && last_upload_pixels==g_gpu_scene_surface.pixels,
          "FHD upload selects paired FHD back texture and staging array");
    // Model the caller consuming a pending Image, retaining its matching texture index.
    g_gpu_scene_surface.front=first; g_scene_front_gpu=true;
    g_scene_pending=-1; g_scene_pending_gpu=false;
    g_gpu_frame_worker.feed(11);
    check(gpu_frame_tick(11,request(4),1002) && g_scene_pending==1-first,
          "next completion uses opposite texture after caller publication");
    const int alloc=allocations,starts=g_gpu_frame_worker.starts;
    check(gpu_frame_tick(11,request(4),1003) && allocations==alloc &&
          g_gpu_frame_worker.starts==starts,"poll reuses managed and worker caches");
}
liveshell_prepared::Header web_header(std::uint64_t source, std::uint16_t width = liveshell_scene::width) {
    auto h = header(source);
    h.width = width;
    h.height = std::uint16_t(width * 9 / 16);
    h.assets = 0;
    h.bytes = liveshell_prepared::web_body_bytes;
    return h;
}
void feed_web(std::uint64_t source, int invalid = 0) {
    g_gpu_frame_worker.feed(source, invalid, liveshell_scene::width, liveshell_scene::height);
}
void submit_web(std::uint64_t source, long now = 1000, std::uint16_t width = liveshell_scene::width) {
    constexpr std::uint64_t epoch = 7;
    auto h = web_header(source, width);
    std::vector<std::uint8_t> body(h.bytes);
    liveshell_prepared::encode_web_body(body.data(), epoch);
    const auto sent = g_gpu_frame_worker.sent;
    check(!gpu_frame_tick(source, request(4), now, &h, &body, width) &&
          body.empty() && g_gpu_frame_worker.sent == sent + 1,
          "Web request moves a body and waits for completion");
    const auto& submitted = g_gpu_frame_worker.submitted;
    std::uint64_t decoded_epoch = 0;
    check(liveshell_prepared::decode_web_body(g_gpu_frame_worker.last, submitted.data(),
                                             submitted.size(), decoded_epoch) && decoded_epoch == epoch,
          "Web submission preserves the prepared header and body");
}
void compact_web_reuses_scene_cache() {
    reset();
    const int existing_allocations = allocations, existing_pins = pins, existing_handles = handles;
    const int existing_uploads = uploads, existing_publications = publications;
    const Obj scene_pixels = g_scene_pixels;
    const Obj scene_textures[2] = {g_scene_textures[0], g_scene_textures[1]};
    const int back = 1 - g_scene_front;
    submit_web(12);

    feed_web(12);
    check(gpu_frame_tick(12, request(4), 1001, nullptr, nullptr, liveshell_scene::width),
          "compact poll without prepared work accepts completion");
    check(g_scene_pending_gpu && g_scene_pending_gpu_width == liveshell_scene::width && g_scene_pending == back &&
          last_upload_texture == scene_textures[back] && last_upload_pixels == scene_pixels &&
          uploads == existing_uploads + 1 && publications == existing_publications,
          "compact frame stages through the existing scene back texture and defers publication");
    check(scene_pixels->pixels.size() == std::size_t(liveshell_scene::width) * liveshell_scene::height * 4,
          "compact frame uses the 320x180 RGBA staging array");
    for (std::size_t i = 0; i < scene_pixels->pixels.size(); ++i)
        check(scene_pixels->pixels[i] == liveshell_prepared::Worker::pattern(i),
              "every compact RGBA byte survives native lease release");
    check(g_gpu_frame_worker.releases == 1 && !g_gpu_frame_worker.leased &&
          g_gpu_frame_worker.pixels[0] == 0xcc && g_gpu_frame_worker.sent == 1,
          "compact polling releases its native lease once and submits no new work");

    g_scene_front = back;
    g_scene_front_gpu = true;
    g_scene_pending = -1;
    g_scene_pending_gpu = false;
    g_scene_pending_gpu_width = 0;
    feed_web(12);
    check(gpu_frame_tick(12, request(4), 1002, nullptr, nullptr, liveshell_scene::width) &&
          g_scene_pending == 1 - back && last_upload_texture == scene_textures[1 - back] &&
          uploads == existing_uploads + 2,
          "next compact completion uploads to the opposite scene texture");
    check(allocations == existing_allocations && pins == existing_pins && handles == existing_handles &&
          gpu_texture_constructions == 0 && !g_gpu_scene_surface.ready && !g_gpu_scene_surface.pixels &&
          !g_gpu_scene_surface.textures[0] && !g_gpu_scene_surface.textures[1] && !g_gpu_web_surface.ready,
          "compact frames reuse the scene cache without constructing textures or allocating an FHD cache");

    const auto compact_generation = g_gpu_frame_worker.gen;
    const int starts = g_gpu_frame_worker.starts;
    check(!job(11, 1003) && g_gpu_frame_worker.gen == compact_generation + 1 &&
          g_gpu_frame_worker.starts == starts && !g_scene_pending_gpu && !g_scene_front_gpu,
          "switching from compact web to FHD scene invalidates compact frames and reuses the worker");
    const int switch_uploads = uploads;
    feed_web(11, 3);
    check(!gpu_frame_tick(11, request(4), 1004) && uploads == switch_uploads && !g_gpu_frame_failed,
          "stale compact completion cannot upload into the new FHD cache");
    g_gpu_frame_worker.feed(11);
    check(gpu_frame_tick(11, request(4), 1005) && g_scene_pending_gpu && g_scene_pending_gpu_width == kGpuFrameWidth &&
          last_upload_texture == g_gpu_scene_surface.textures[g_scene_pending] && last_upload_pixels == g_gpu_scene_surface.pixels,
          "current FHD completion can upload after the compact web source was replaced");
}
void expanded_web_uses_own_cache() {
    reset();
    constexpr std::uint16_t width = 640, height = 360;
    const auto cpu_pixels = g_scene_pixels->pixels;
    const int cpu_handles = handles;
    const int original_publications = publications;
    submit_web(12, 1000, width);

    auto& surface = g_gpu_web_surface;
    check(surface.ready && surface.pin_count == 5 && handles == cpu_handles + 5 &&
          gpu_texture_constructions == 2 && !g_gpu_scene_surface.ready,
          "expanded Web allocates only its own pinned texture pair and staging buffer");
    check(surface.pixels->pixels.size() == std::size_t(width) * height * 4,
          "expanded Web staging buffer has the requested RGBA dimensions");
    const int initial_uploads = uploads;
    g_gpu_frame_worker.feed(12, 0, width, height);
    check(gpu_frame_tick(12, request(4), 1001, nullptr, nullptr, width),
          "expanded Web completion can be picked up on a refresh without new work");
    const int back = 1 - surface.front;
    check(g_scene_pending_gpu && g_scene_pending_gpu_width == width && g_scene_pending == back &&
          last_upload_texture == surface.textures[back] && last_upload_pixels == surface.pixels &&
          uploads == initial_uploads + 1 && publications == original_publications &&
          g_scene_pixels->pixels == cpu_pixels,
          "expanded Web stages the frame through the matching texture without touching CPU pixels");
    for (std::size_t i = 0; i < surface.pixels->pixels.size(); ++i)
        check(surface.pixels->pixels[i] == liveshell_prepared::Worker::pattern(i),
              "expanded Web copies every byte before releasing the worker lease");
    check(g_gpu_frame_worker.releases == 1 && !g_gpu_frame_worker.leased &&
          g_gpu_frame_worker.pixels[0] == 0xcc && g_gpu_frame_worker.sent == 1,
          "expanded poll releases its lease once without a new submission");

    gpu_frame_setup_cleanup();
    check(handles == cpu_handles && !surface.ready && !surface.pixels && !g_gpu_scene_surface.ready,
          "GPU cleanup releases the expanded Web cache and preserves the CPU cache");
}
void compact_web_rejects_invalid_frames() {
    for (const int invalid : {1, 2, 4}) {
        reset();
        submit_web(12);
        const int previous_uploads = uploads;
        feed_web(12, invalid);
        check(!gpu_frame_tick(12, request(4), 1001, nullptr, nullptr, liveshell_scene::width) &&
              g_gpu_frame_failed && !g_scene_failed && !g_scene_pending_gpu && uploads == previous_uploads &&
              g_gpu_frame_worker.releases == 1 && !g_gpu_frame_worker.leased,
              "invalid compact completion releases its lease and leaves the existing scene cache usable");
    }
}
void source_cancel_age() {
    initialize(); g_gpu_frame_worker.feed(11);
    check(gpu_frame_tick(11,request(4),1001),"fresh pending usable");
    check(gpu_frame_tick(11,request(4),1251),"250ms boundary usable");
    check(!gpu_frame_tick(11,request(4),1252),"251ms image falls back to CPU");
    check(!gpu_frame_tick(11,request(4),1000),"clock before receive cannot make image fresh");
    g_scene_front_gpu=true;
    const auto gen=g_gpu_frame_worker.gen;
    check(!gpu_frame_tick(22,request(4),1253) && g_gpu_frame_worker.gen==gen+1 &&
          !g_scene_pending_gpu && g_scene_pending==-1 && !g_scene_front_gpu,
          "source change cancels generation and discards queued identity");
    g_gpu_frame_worker.feed(11); const int uploads_before=uploads;
    check(!gpu_frame_tick(22,request(4),1254) && !g_gpu_frame_failed &&
          uploads==uploads_before && !g_gpu_frame_worker.leased,"wrong source lease discarded without permanent failure");
    g_gpu_frame_worker.feed(22,3);
    check(!gpu_frame_tick(22,request(4),1255) && !g_gpu_frame_failed,
          "old generation lease discarded without permanent failure");
    g_gpu_frame_worker.feed(22);
    g_gpu_frame_worker.next.submitted_us=1256000;
    check(gpu_frame_tick(22,request(4),1256),"current source recovers after stale leases");
    gpu_frame_cancel();
    check(!gpu_frame_tick(22,request(4),1257),"visibility cancellation invalidates cached freshness");
    const auto sent=g_gpu_frame_worker.sent;
    check(!gpu_frame_tick(0,request(4),1258) && !g_scene_pending_gpu &&
          !g_scene_front_gpu && g_gpu_frame_worker.sent==sent,"zero source clears selection and submits nothing");
    reset(); const int alloc=allocations,starts=g_gpu_frame_worker.starts;
    check(!gpu_frame_tick(0,0,1000) && allocations==alloc &&
          g_gpu_frame_worker.starts==starts,"zero-source cold poll allocates nothing");
}
void request_validation() {
    reset(); auto h=header(11); std::vector<std::uint8_t> body(80,7);
    const auto original=body; h.source=22;
    check(!gpu_frame_tick(11,0,1000,&h,&body) && body==original &&
          !g_gpu_scene_surface.ready && !g_gpu_frame_worker.attempts,"wrong request identity rejected before setup or move");
    h=header(11); h.bytes=81;
    check(!gpu_frame_tick(11,0,1000,&h,&body) && body==original,"body size mismatch preserves caller body");
    h=header(11); h.width=320; h.height=180;
    check(!gpu_frame_tick(11,0,1000,&h,&body) && body==original,"FHD adapter rejects a compact request extent");
    h=web_header(11); h.width=640; h.height=360;
    std::vector<std::uint8_t> web_body(h.bytes);
    liveshell_prepared::encode_web_body(web_body.data(), 7);
    const auto original_web_body=web_body;
    check(!gpu_frame_tick(11,0,1000,&h,&web_body,liveshell_scene::width) && web_body==original_web_body &&
          g_gpu_frame_worker.attempts==0,"compact adapter rejects a different protocol-supported extent");
    h=header(11);
    check(!gpu_frame_tick(11,0,1000,&h,nullptr) && !g_gpu_scene_surface.ready,
          "header alone cannot create work");
    check(!gpu_frame_tick(11,0,1000,nullptr,&body) && body==original,
          "body alone cannot create work");
    body.reserve(liveshell_prepared::max_body_bytes+1u);
    check(!gpu_frame_tick(11,0,1000,&h,&body) && body==original &&
          g_gpu_frame_worker.attempts==1 && g_gpu_frame_worker.sent==0,
          "worker capacity rejection preserves ownership and no usable image");
    g_gpu_frame_worker.feed(11);
    check(gpu_frame_tick(11,0,1001,&h,&body) && body==original &&
          g_gpu_frame_worker.sent==0,"capacity refusal preserves fresh completed image usability");
}
void failures_and_recovery() {
    for(auto state:{liveshell_frame::Status::Unavailable,liveshell_frame::Status::Stopped,
                    liveshell_frame::Status::Failed}) {
        initialize(); g_gpu_frame_worker.feed(11);
        check(gpu_frame_tick(11,0,1001),"status test has fresh GPU image");
        g_gpu_frame_worker.state=state;
        check(!gpu_frame_tick(11,0,1002) && !g_scene_failed,"worker unavailable/failed/stopped returns CPU fallback");
        g_gpu_frame_worker.state=liveshell_frame::Status::Idle;
        check(!job(22,1003),"new source waits after worker status failure");
        g_gpu_frame_worker.feed(22);
        check(gpu_frame_tick(22,0,1004),"new source recovers after worker failure");
    }
    for(int invalid:{1,2,4}) {
        initialize(); g_gpu_frame_worker.feed(11,invalid);
        check(!gpu_frame_tick(11,0,1001) && g_gpu_frame_failed && !g_scene_failed &&
              g_gpu_frame_worker.releases==1,"malformed current layout releases once and falls back");
    }
    initialize(); g_gpu_frame_worker.feed(11); fail_upload=true;
    check(!gpu_frame_tick(11,0,1001) && g_gpu_frame_failed && !g_scene_failed &&
          !g_gpu_frame_worker.leased,"upload failure releases lease and preserves CPU eligibility");
    fail_upload=false;
    for(int n=1;n<=5;++n) {
        reset(); fail_pin=pins+n; const int cpu_handles=handles;
        check(!job(11) && g_gpu_frame_failed && !g_scene_failed &&
              handles==cpu_handles && !g_gpu_scene_surface.ready && !g_gpu_scene_surface.pixels,
              "each GPU pin setup failure cleans partial GPU cache only");
    }
}
void delayed_and_warming() {
    initialize();g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.submitted_us=750000;
    check(gpu_frame_tick(11,0,3000),"2250ms enqueue-age boundary accepted");
    initialize();g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.submitted_us=749999;
    check(!gpu_frame_tick(11,0,3000)&&!g_scene_pending_gpu,"2250ms plus one microsecond enqueue age rejected");
    initialize();g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.submitted_us=1000999;
    check(gpu_frame_tick(11,0,1000),"floor-to-ms clock permits 999us enqueue fraction");
    initialize();g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.submitted_us=1001000;
    check(!gpu_frame_tick(11,0,1000)&&!g_scene_pending_gpu,"future enqueue by whole millisecond rejected");
    initialize();g_scene_pending=-1;g_scene_pending_gpu=false;g_scene_presented_us=50000;
    const int before=uploads;
    g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.active_us=60000;
    g_gpu_frame_worker.next.submitted_us=800000;
    check(!gpu_frame_tick(11,0,3051)&&uploads==before&&!g_gpu_frame_failed&&
          g_gpu_frame_worker.releases==1,"recent arrival with old enqueue timestamp is discarded");
    g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.active_us=40000;
    g_gpu_frame_worker.next.submitted_us=3050000;
    auto h=header(11);std::vector<std::uint8_t> body(80,7);const auto sent=g_gpu_frame_worker.sent;
    check(gpu_frame_tick(11,0,3052,&h,&body)&&uploads==before&&!g_scene_pending_gpu&&
          body.empty()&&g_gpu_frame_worker.sent==sent+1,
          "fast stale response starts bounded hold and submits new work without uploading rewind");
    check(gpu_frame_tick(11,0,3150),"warm handoff permits bounded polling hold");
    g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.active_us=50000;
    g_gpu_frame_worker.next.submitted_us=3150000;
    check(gpu_frame_tick(11,0,3151)&&g_scene_pending_gpu&&g_scene_pending_us==50000,
          "catch-up frame at last presented time can enter GPU publication");

    initialize();g_scene_pending=-1;g_scene_pending_gpu=false;g_scene_presented_us=50000;
    g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.active_us=40000;
    g_gpu_frame_worker.next.submitted_us=1000000;
    check(gpu_frame_tick(11,0,1001),"second warming scenario starts hold");
    check(!gpu_frame_tick(11,0,1152),"warming expires after bounded 150ms");
    g_gpu_frame_worker.feed(11);g_gpu_frame_worker.next.active_us=40000;
    g_gpu_frame_worker.next.submitted_us=1152000;
    check(!gpu_frame_tick(11,0,1153),"failed handoff cooldown prevents immediate repeated stall");
    gpu_frame_cancel();
    check(!gpu_frame_tick(11,0,1154),"cancellation cannot retain warming image usability");
}
}
int main() {
    using namespace prepared_gpu_test;
    compact_web_reuses_scene_cache(); expanded_web_uses_own_cache(); compact_web_rejects_invalid_frames(); copy_poll_and_pair();
    source_cancel_age(); request_validation(); failures_and_recovery(); delayed_and_warming();
    gpu_frame_select_source(0); gpu_frame_setup_cleanup(); scene_setup_cleanup();
    check(handles==0,"final cleanup releases every managed handle");
    std::puts("prepared GPU adapter tests passed");
}
