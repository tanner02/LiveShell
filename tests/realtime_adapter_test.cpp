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
float shown_opacity = 0.0f;
std::vector<std::string> telemetry;
bool to_payload(char kind, const char* text, size_t length) {
	if (kind != 'R' || length >= 160) { std::fputs("invalid telemetry packet\n", stderr); std::exit(1); }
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
	if (std::strcmp(name, "Image") == 0) { image = static_cast<Obj>(value); ++publications; }
	if (std::strcmp(name, "Opacity") == 0) shown_opacity = *static_cast<float*>(value);
	return true;
}
bool invoke(Obj m, Obj, void**, const char*) {
	if (!m) return false;
	if (m == upload) { if (fail_upload) return false; ++uploads; }
	if (m == append) { if (fail_append) return false; ++appends; }
	return true;
}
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

int main() {
	using namespace mock;
	reset(); tick(); check(allocations == 0 && handles == 0, "disabled skips setup");
	check(telemetry.back() == "state=disabled mode=0 enabled=0 frames=0 reason=none", "initial disabled telemetry");
	tick(1999); check(telemetry.size() == 1, "unchanged telemetry rate limited");
	tick(1); check(telemetry.size() == 2, "periodic telemetry every two seconds");
	g_scene_request = request(1); tick(16);
	check(telemetry[2].find("state=initializing") == 0 && telemetry[3].find("state=ready") == 0, "setup transitions reported");
	check(!g_scene_failed && appends == 1 && handles == 7 && allocations == 6, "bounded successful setup");
	check(g_scene_pending >= 0, "frame upload pending");
	check(g_scene_published == 0, "upload alone does not count as publication");
	const int first_uploads = uploads, first_publications = publications;
	const int pending = g_scene_pending;
	tick(1);
	check(uploads == first_uploads && publications == first_publications + 1 && image == g_scene_assets[pending], "next refresh publishes without new render");
	check(g_scene_published == 1, "successful publication increments frame count");
	int interval_uploads = uploads;
	for (int i = 0; i < 999; ++i) tick(1);
	check(uploads - interval_uploads <= 30 && uploads - interval_uploads >= 28, "upload rate bounded at 30 fps");
	const int stable_allocations = allocations;
	for (int i = 0; i < 20; ++i) {
		g_scene_request = request(i % 3 + 1); tick(40);
		g_scene_request = 0; tick(40);
	}
	check(allocations == stable_allocations && appends == 1 && handles == 7, "selection toggles reuse resources");
	int before = uploads; double time = g_scene_time;
	tick(100); check(uploads == before && g_scene_time == time, "disabled pauses generation");
	g_scene_request = request(2); g_opacity = 0.0f; tick(100);
	check(uploads == before && g_scene_time == time, "hidden pauses generation");
	check(telemetry.back().find("state=paused-hidden mode=2 enabled=1 frames=") == 0, "hidden telemetry");
	g_opacity = 1.0f; window = true; tick(100);
	check(uploads == before && g_scene_time == time, "open window pauses generation");
	check(telemetry.back().find("state=paused-window") == 0, "window telemetry");
	window = false; video = true; tick(100);
	check(uploads == before && g_scene_time == time, "video pauses generation");
	check(telemetry.back().find("state=paused-video") == 0, "video telemetry");
	video = false; tick(100); check(uploads == before + 1, "visible renderer resumes");
	const uint64_t resumed_frames = g_scene_published;
	for (int i = 0; i < 125; ++i) tick(17);
	check(g_scene_published > resumed_frames && telemetry.back().find("state=rendering") == 0, "rendering telemetry advances");
	check(telemetry.back().find("frames=0 ") == std::string::npos, "periodic telemetry includes published count");
	{
		reset(); g_scene_request = request(1); g_hidden = true; tick();
		check(allocations == 0 && uploads == 0 && g_scene_time == 0, "hidden startup defers frame setup");
		check(telemetry.back().find("state=paused-hidden") == 0, "hidden startup telemetry");
		g_hidden = false; tick(100);
		check(g_scene_pending >= 0, "visible startup prepares pending frame");
		const int hidden_allocations = allocations, hidden_uploads = uploads, hidden_publications = publications;
		const int hidden_pending = g_scene_pending;
		const double hidden_time = g_scene_time;
		g_scene_opacity = 1.0f; g_opacity = 1.0f; g_hidden = true;
		for (int i = 0; i < 8; ++i) tick(40);
		check(uploads == hidden_uploads && g_scene_time == hidden_time, "actual hidden state pauses uploads and animation despite positive opacity");
		check(publications == hidden_publications + 1 && image == g_scene_assets[hidden_pending] && g_scene_pending == -1,
		      "hidden state preserves already-pending publication");
		check(shown_opacity == 1.0f && telemetry.back().find("state=paused-hidden") == 0, "hidden pause is independent of opacity");
		g_opacity = 0.0f; tick(100);
		check(shown_opacity > 0.0f && shown_opacity < 1.0f, "hidden transition preserves opacity fade");
		for (int i = 0; i < 8; ++i) tick(40);
		check(uploads == hidden_uploads && g_scene_time == hidden_time, "hidden fade never renders or advances animation");
		g_hidden = false; g_opacity = 1.0f; tick(40);
		check(uploads == hidden_uploads + 1 && std::abs(g_scene_time - hidden_time - 0.04) < 1e-9,
		      "Home visibility resumes with current tick delta and no hidden-time catchup");
		check(allocations == hidden_allocations && handles == 7 && appends == 1, "hidden ticks and resume reuse frame resources");
	}
	for (int failure = 1; failure <= 7; ++failure) {
		reset(); fail_pin = failure; g_scene_request = request(1); tick();
		check(g_scene_failed && handles == 0 && appends == 0 && g_scene_box == nullptr, "pin failure cleans up and stays unattached");
		check(telemetry.back().find("state=failed mode=1 enabled=1 frames=0 reason=") == 0 && telemetry.back().find("reason=none") == std::string::npos, "setup failure reports reason");
		const int failed_allocations = allocations; tick(100);
		check(allocations == failed_allocations, "failed setup does not retry every frame");
	}
	reset(); fail_append = true; g_scene_request = request(1); tick();
	check(g_scene_failed && handles == 0 && appends == 0, "attachment failure cleans up");
	check(telemetry.back().find("reason=append-child") != std::string::npos, "attachment failure reason");
	reset(); g_scene_request = request(1); tick(16);
	const int at60 = uploads;
	for (int i = 0; i < 600; ++i) tick(i % 3 == 0 ? 16 : 17);
	check(uploads - at60 >= 285 && uploads - at60 <= 300, "60 Hz shell keeps approximately 29 fps instead of slipping to 20");
	fail_image = true; tick(40); tick(1);
	check(g_scene_failed && shown_opacity == 0.0f, "publication failure hides the failed renderer");
	check(telemetry.back().find("reason=publication") != std::string::npos, "publication failure telemetry");
	g_scene_request = 0; tick(100);
	check(shown_opacity == 0.0f, "failed renderer stays hidden on disable");
	const size_t failed_reports = telemetry.size();
	tick(2000); check(telemetry.size() == failed_reports + 1, "failed state periodically retransmitted");
	reset(); g_scene_request = request(1); tick(16); tick(1);
	fail_upload = true; tick(40);
	check(g_scene_failed && telemetry.back().find("reason=upload") != std::string::npos, "runtime upload failure telemetry");
	reset();
	const auto saved_array_api = mono_array_addr_with_size;
	mono_array_addr_with_size = nullptr; g_scene_request = request(1); tick();
	check(g_scene_failed && telemetry.back().find("reason=mono-api") != std::string::npos, "missing optional graphics API diagnostic");
	mono_array_addr_with_size = saved_array_api;
	reset();
	std::puts("All procedural adapter lifecycle checks passed.");
	return 0;
}
