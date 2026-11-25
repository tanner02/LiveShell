// Procedural wallpaper UI adapter. Included in the ShellUI namespace. GPL-3.0.
#ifdef LIVESHELL_GPU_PACING_TRACE
liveshell_pacing::Trace g_gpu_pacing_trace;
uint64_t gpu_pacing_clock() { return liveshell_frame::monotonic_us(); }
uint64_t g_scene_pending_gpu_sequence = 0, g_scene_pending_gpu_generation = 0;
#endif
Obj g_scene_box = nullptr, g_scene_root_widget = nullptr, g_scene_widget_class = nullptr;
Obj g_scene_pixels = nullptr, g_scene_set_pixels = nullptr;
Obj g_scene_textures[2] {}, g_scene_assets[2] {};
bool g_scene_texture_ready[2] {};
uint32_t g_scene_pins[8] {};
int g_scene_pin_count = 0, g_scene_front = 0, g_scene_pending = -1;
bool g_scene_failed = false;
long g_scene_next_frame = 0, g_scene_last_tick = 0;
double g_scene_time = 0.0;
float g_scene_opacity = 0.0f;
uint64_t g_scene_published = 0;
uint64_t g_scene_pending_us = 0, g_scene_presented_us = 0;
long g_scene_report_at = -1;
int g_scene_report_request = -1;
const char* g_scene_report_state = "";
const char* g_scene_failure = "none";
bool g_content_valid=false;
bool g_content_awaiting_frame=false;
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
constexpr int kGpuFrameWidth = 1920, kGpuFrameHeight = 1080;
constexpr size_t kGpuFrameBytes = size_t(kGpuFrameWidth) * kGpuFrameHeight * 4;
bool g_scene_pending_gpu = false, g_scene_front_gpu = false, g_scene_was_gpu = false;
int g_scene_pending_gpu_width = 0, g_scene_front_gpu_width = 0;
extern liveshell_prepared::Worker g_gpu_frame_worker;
void gpu_frame_setup_cleanup();
void gpu_frame_select_source(uint64_t);
void gpu_frame_cancel();
#endif
#ifdef LIVESHELL_CONTENT_RUNTIME
liveshell_content::Engine g_content_engine;
uint32_t g_content_applied=UINT32_MAX;
std::string g_content_error;
std::string g_content_diagnostics;
bool g_content_web_paused = false;
std::optional<liveshell_web_audio::Spectrum> g_content_pending_web_spectrum;
std::unique_ptr<liveshell_audio_pcm::Analyzer> g_content_web_pcm;
std::optional<liveshell_web_audio::Spectrum> g_content_web_pcm_spectrum;
std::optional<std::array<double,2>> g_content_web_pointer, g_content_delivered_web_pointer;

// The audio provider submits on the owning thread, just as frame rendering does.
bool content_set_web_audio_spectrum(const liveshell_web_audio::Spectrum& spectrum){
	if(!g_content_valid||g_content_engine.type()!="web"||!liveshell_web_audio::valid(spectrum))return false;
	g_content_web_pcm.reset();
	g_content_web_pcm_spectrum.reset();
	g_content_pending_web_spectrum=spectrum;
	return true;
}
bool content_set_scene_audio_spectrum(const liveshell_web_audio::Spectrum& spectrum){
	return g_content_valid&&g_content_engine.setSceneAudioSpectrum(spectrum);
}
bool content_push_audio_pcm(const float* samples,std::size_t frames,unsigned sampleRate,unsigned channels){
	if(!g_content_valid)return false;
	if(g_content_engine.type()=="scene")return g_content_engine.pushAudioPcm(samples,frames,sampleRate,channels);
	if(g_content_engine.type()!="web")return false;
	if(g_content_web_pcm)return g_content_web_pcm->push(samples,frames,sampleRate,channels);
	auto source=std::unique_ptr<liveshell_audio_pcm::Analyzer>(new(std::nothrow) liveshell_audio_pcm::Analyzer);
	if(!source||!source->push(samples,frames,sampleRate,channels))return false;
	g_content_pending_web_spectrum.reset();
	g_content_web_pcm=std::move(source);
	return true;
}
void content_stop_audio_pcm(){
	if(g_content_web_pcm)g_content_web_pcm->reset();
	g_content_engine.stopAudioPcm();
}
// The input provider submits its latest normalized position on the owning thread.
bool content_set_web_pointer(double x,double y){
	if(!g_content_valid||g_content_engine.type()!="web"||
	   !(x>=0&&x<=1&&y>=0&&y<=1))return false;
	g_content_web_pointer=std::array<double,2>{x,y};
	return true;
}
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
uint64_t g_content_source_id = 0;
uint64_t g_content_web_epoch = 0;
uint64_t g_content_web_resume = 0;
bool g_content_web_compact_gpu = false;

void content_advance_web_epoch() {
	if (++g_content_web_epoch == 0) ++g_content_web_epoch;
}

int content_gpu_width() {
	if (g_content_engine.type() != "web") return kGpuFrameWidth;
	return g_content_web_compact_gpu ? liveshell_scene::width : g_content_engine.webGpuWidth();
}
#endif
bool content_load_request(){
	char request[128],name[81]{};
	pthread_mutex_lock(&g_content_lock);
	snprintf(request,sizeof(request),"%s",g_content_value);
	g_content_applied=g_content_generation.load(std::memory_order_relaxed);
	pthread_mutex_unlock(&g_content_lock);
	// Keep the previous selection hidden through non-due refreshes until a
	// complete image from this load has actually been assigned to the widget.
	g_content_awaiting_frame = true;
	g_content_web_paused = false;
	g_content_pending_web_spectrum.reset();
	g_content_web_pcm.reset();
	g_content_web_pcm_spectrum.reset();
	g_content_web_pointer.reset();
	g_content_delivered_web_pointer.reset();
	g_scene_pending = -1;
	g_scene_pending_us = g_scene_presented_us = 0;
	g_scene_opacity = 0.0f;
	if (g_scene_box) property_set(g_scene_widget_class, g_scene_box, "Opacity", &g_scene_opacity);
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
	g_scene_pending_gpu = false;
	gpu_frame_cancel();
	g_content_web_compact_gpu = false;
	g_content_web_resume = 0;
	content_advance_web_epoch();
	liveshell_content_request::Request selected;
	if (!liveshell_content_request::parse(request, strlen(request), selected, g_content_error) || selected.name.empty()) {
		g_content_source_id = 0; gpu_frame_select_source(0);
		if (g_content_error.empty()) g_content_error = "missing imported wallpaper";
		return false;
	}
	snprintf(name, sizeof(name), "%s", selected.name.c_str());
	g_content_source_id = selected.source;
	gpu_frame_select_source(selected.source);
#endif
	if(sscanf(request,"%80s",name)!=1){g_content_error="missing imported wallpaper";return false;}
	const size_t len=strlen(name);
	if(len<5||len>80||strcmp(name+len-4,".lsw")!=0){g_content_error="invalid imported name";return false;}
	for(size_t i=0;i<len-4;++i)if(!((name[i]>='A'&&name[i]<='Z')||(name[i]>='a'&&name[i]<='z')||(name[i]>='0'&&name[i]<='9')||name[i]=='_'||name[i]=='-')){g_content_error="invalid imported name";return false;}
	g_content_error.clear();
	g_content_diagnostics.clear();
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
	if (selected.source)
		return g_content_engine.loadSelected(std::string("/system_ex/vsh_asset/wallpaper/.content/.gpu/") + liveshell_scene_source::snapshot_filename(selected.source), g_content_error);
#endif
	return g_content_engine.load(std::string("/system_ex/vsh_asset/wallpaper/.content/")+name,g_content_error);
}
void content_update_web_playback(bool paused){
	if(!g_content_valid||g_content_engine.type()!="web"||paused==g_content_web_paused)return;
	if(!g_content_engine.setWebPlayback(paused,liveshell_content::defaultWebFrameRate,g_content_error)){
		g_content_valid=false;
		g_scene_failure=g_content_error.c_str();
		wp_log("imported wallpaper playback: %s",g_content_error.c_str());
		return;
	}
	g_content_web_paused=paused;
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
	// Demand is canceled while hidden. The first resumed request informs the
	// resident GPU VM before it receives more active animation time.
	if(!paused&&g_content_web_resume!=UINT64_MAX)++g_content_web_resume;
#endif
}
void content_update_diagnostics(){
	const auto& diagnostics=g_content_engine.diagnostics();
	if(diagnostics!=g_content_diagnostics){g_content_diagnostics=diagnostics;if(!diagnostics.empty())wp_log("imported wallpaper compatibility: %s",diagnostics.c_str());}
}
#endif

// Reports describe successful Image assignments, not proof of physical display scanout.
// Send on transitions and every two seconds so lost UDP messages heal themselves.
void scene_report(const char* state, int request, long now) {
	if (strcmp(state, g_scene_report_state) == 0 && request == g_scene_report_request &&
	    g_scene_report_at >= 0 && now - g_scene_report_at < 2000) return;
	{
#ifdef LIVESHELL_GPU_PACING_TRACE
	liveshell_pacing::Scope report_scope(g_gpu_pacing_trace, liveshell_pacing::Kind::Report, gpu_pacing_clock);
#endif
	char status[224];
	snprintf(status, sizeof(status), "state=%s mode=%d enabled=%d frames=%llu reason=%s",
	         state, request & 15, (request & 16) != 0 && (request & 15) != 0 ? 1 : 0,
	         static_cast<unsigned long long>(g_scene_published), g_scene_failure);
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
	if ((request & 15) == 5) {
		const auto length = strlen(status);
		snprintf(status + length, sizeof(status) - length, " backend=%s sid=%llu source=%dx%d tx=%llu rx=%llu",
		         g_scene_front_gpu ? "gpu" : "cpu", static_cast<unsigned long long>(g_content_source_id),
		         g_scene_front_gpu ? g_scene_front_gpu_width : liveshell_scene::width,
		         g_scene_front_gpu ? g_scene_front_gpu_width * 9 / 16 : liveshell_scene::height,
		         static_cast<unsigned long long>(g_gpu_frame_worker.requests_sent()),
		         static_cast<unsigned long long>(g_gpu_frame_worker.frames_received()));
		if (g_content_web_compact_gpu) {
			const auto used = strlen(status);
			snprintf(status + used, sizeof(status) - used, " webfallback=1");
		}
	}
#endif
	to_payload('R', status, strlen(status));
	}
	g_scene_report_state = state;
	g_scene_report_request = request;
	g_scene_report_at = now;
}

bool scene_setup_fail(const char* reason) {
	g_scene_failure = reason;
	return false;
}

bool scene_pin(Obj obj) {
	if (obj == nullptr || g_scene_pin_count >= 8) return false;
	const uint32_t h = mono_gchandle_new(obj, 1);
	if (h == 0) return false;
	g_scene_pins[g_scene_pin_count++] = h;
	return true;
}

Obj scene_method(Obj klass, const char* name, int count, int index, const char* type) {
	for (void* it = nullptr;;) {
		Obj m = mono_class_get_methods(klass, &it);
		if (m == nullptr) return nullptr;
		if (strcmp(mono_method_get_name(m), name) != 0) continue;
		Obj sig = mono_method_signature(m);
		void* p = nullptr;
		int n = 0;
		bool match = false;
		while (Obj t = mono_signature_get_params(sig, &p)) {
			const char* tn = type_name_of(t);
			if (n == index && tn != nullptr && strstr(tn, type) != nullptr) match = true;
			++n;
		}
		if (n == count && match) return m;
	}
}

// Failed setup never attaches a widget. Successful resources form a bounded cache,
// reused across mode/enable changes and reclaimed with the owning ShellUI process.
void scene_setup_cleanup() {
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
	gpu_frame_setup_cleanup();
	g_scene_pending_gpu = g_scene_front_gpu = false;
#ifdef LIVESHELL_GPU_PACING_TRACE
	g_scene_pending_gpu_sequence = g_scene_pending_gpu_generation = 0;
#endif
#endif
	for (int i = 0; i < 2; ++i) {
		if (g_scene_textures[i] != nullptr && g_scene_texture_ready[i]) {
			Obj dispose = find_method_up(mono_object_get_class(g_scene_textures[i]), "Dispose", 0);
			if (dispose != nullptr) invoke(dispose, g_scene_textures[i], nullptr, "scene texture Dispose");
		}
		g_scene_textures[i] = g_scene_assets[i] = nullptr;
		g_scene_texture_ready[i] = false;
	}
	while (g_scene_pin_count > 0) mono_gchandle_free(g_scene_pins[--g_scene_pin_count]);
	g_scene_box = g_scene_pixels = g_scene_root_widget = nullptr;
}

#ifdef LIVESHELL_GL_DIAGNOSTIC
// Mono metadata belongs to the loaded images and remains valid for this process.
static Obj g_scene_diagnostic_core = nullptr, g_scene_diagnostic_pui = nullptr;
void scene_describe_graphics_api_tick() {
	if (g_scene_diagnostic_core == nullptr || g_scene_diagnostic_pui == nullptr ||
	    mono_class_from_name == nullptr || mono_class_get_methods == nullptr ||
	    mono_method_signature == nullptr || mono_method_get_name == nullptr ||
	    mono_signature_get_params == nullptr) return;
	struct Candidate { bool core; const char* space; const char* name; unsigned limit; bool fields; bool query_only; const char* ctor_parameter_owner; };
	static const Candidate candidates[] = {
		{true, "Sce.PlayStation.Core.Graphics", "ShaderProgram", 64, false, false, nullptr},
		{true, "Sce.PlayStation.Core.Graphics", "FrameBuffer", 64, false, false, nullptr},
		{true, "Sce.PlayStation.Core.Graphics", "GraphicsContext", 128, false, false, nullptr},
		{true, "Sce.PlayStation.Core.Graphics", "VertexBuffer", 64, false, false, nullptr},
		{true, "Sce.PlayStation.Core.Graphics", "Texture2D", 64, false, false, nullptr},
		{true, "Sce.PlayStation.Core.Graphics", "Texture", 128, false, true, nullptr},
		{true, "Sce.PlayStation.Core.Graphics", "PixelBuffer", 128, false, true, nullptr},
		// These context names are queries only; absence is an expected result.
		{false, "Sce.PlayStation.PUI", "WebContext", 128, false, true, nullptr},
		// Resolve this label from WebContext's one-argument constructor metadata.
		{false, "Sce.PlayStation.PUI", "WebContextInitParam", 64, false, true, "WebContext"},
		{false, "Sce.PlayStation.PUI", "WebContextInitParam", 64, true, true, "WebContext"},
		{false, "Sce.PlayStation.PUI.Web", "WebViewInitParam", 64, false, true, nullptr},
		{false, "Sce.PlayStation.PUI.Web", "WebViewInitParam", 64, true, true, nullptr},
		{false, "Sce.PlayStation.PUI", "WebContextConfiguration", 192, false, true, nullptr},
		{false, "Sce.PlayStation.PUI", "WebContextOptions", 64, false, true, nullptr},
		{true, "Sce.PlayStation.Core.Graphics", "ColorMask", 32, true, false, nullptr},
		{true, "Sce.PlayStation.Core.Graphics", "ClearMask", 32, true, false, nullptr},
		{true, "Sce.PlayStation.Core.Graphics", "PixelBufferOption", 32, true, false, nullptr},
		{true, "Sce.PlayStation.Core.Graphics", "ShaderProgramOption", 32, true, false, nullptr},
		{false, "Sce.PlayStation.PUI.Web", "WebViewDrawMode", 32, true, false, nullptr},
		{false, "Sce.PlayStation.PUI", "Application", 256, false, false, nullptr},
		{false, "Sce.PlayStation.PUI", "UISystem", 192, false, false, nullptr},
		{false, "Sce.PlayStation.HighLevel.UI", "UISystem", 192, false, false, nullptr},
		{false, "Sce.PlayStation.PUI.UI2", "UISystem", 192, false, false, nullptr},
		{false, "Sce.PlayStation.PUI.UI3", "UISystem", 192, false, false, nullptr},
		{false, "Sce.PlayStation.PUI.UI3", "Widget", 64, false, false, nullptr},
		{false, "Sce.PlayStation.PUI", "WebView", 16, false, false, nullptr},
		{false, "Sce.PlayStation.PUI", "BrowserView", 16, false, false, nullptr},
		{false, "Sce.PlayStation.PUI.UI2", "WebView", 16, false, false, nullptr},
		{false, "Sce.PlayStation.PUI.UI2", "BrowserView", 16, false, false, nullptr},
		{false, "Sce.PlayStation.PUI.UI3", "WebView", 384, false, false, nullptr},
		{false, "Sce.PlayStation.PUI.UI3", "BrowserView", 16, false, false, nullptr},
	};
	static unsigned candidate = 0, member_count = 0;
	static Obj klass = nullptr;
	static void* members = nullptr;
	static Obj web_classes[24] {}; // Class metadata only; never managed object values.
	static unsigned web_count = 0, web_index = 0, web_row = 2;
	static int web_rows = -1;
	static bool web_scan_done = false, web_done = false;
	static std::string web_name;
	// Bound both metadata work and emitted records to four steps per UI tick.
	for (unsigned step = 0; step < 4; ++step) {
		if (candidate == sizeof(candidates) / sizeof(candidates[0])) {
			if (web_done) break;
			if (mono_image_get_table_rows == nullptr || mono_class_get == nullptr ||
			    mono_class_get_name == nullptr || mono_class_get_type == nullptr || mono_type_get_name == nullptr) {
				wp_log("scene graphics API web discovery query-only unavailable metadata-api");
				web_done = true;
				continue;
			}
			if (web_rows < 0) {
				web_rows = mono_image_get_table_rows(g_scene_diagnostic_pui, 2);
				if (web_rows < 0) web_rows = 0;
				continue;
			}
			if (!web_scan_done) {
				const unsigned last = web_rows > 16384 ? 16384u : static_cast<unsigned>(web_rows);
				if (web_row > last || web_count == 24) {
					wp_log("scene graphics API web discovery query-only %s rows-scanned=%u total-rows=%d matches=%u row-limit=16384 match-limit=24",
					       web_row > last && web_rows <= 16384 ? "complete" : "capped", web_row - 2, web_rows, web_count);
					web_scan_done = true;
					continue;
				}
				Obj found = mono_class_get(g_scene_diagnostic_pui, 0x02000000u | web_row++);
				const char* name = found ? mono_class_get_name(found) : nullptr;
				if (name == nullptr || strchr(name, '<') != nullptr || strchr(name, '>') != nullptr ||
				    !(strstr(name, "WebContext") != nullptr || strcmp(name, "WebViewManager") == 0 || strcmp(name, "WebViewFactory") == 0)) continue;
				const char* full_name = type_name_of(mono_class_get_type(found));
				if (strcmp(full_name, "?") == 0 || strchr(full_name, '<') != nullptr || strchr(full_name, '>') != nullptr) continue;
				web_classes[web_count++] = found;
				wp_log("scene graphics API class %.1200s available=1 query-only source=PUI.typedef", full_name);
				continue;
			}
			if (web_index == web_count) {
				wp_log("scene graphics API web method inventory complete query-only classes=%u method-limit=128", web_count);
				web_done = true;
				continue;
			}
			if (klass == nullptr) {
				klass = web_classes[web_index];
				web_name = type_name_of(mono_class_get_type(klass));
				continue;
			}
			Obj method = member_count < 128 ? mono_class_get_methods(klass, &members) : nullptr;
			if (method == nullptr || member_count == 128) {
				wp_log("scene graphics API %.1200s methods %s count=%u limit=128 query-only", web_name.c_str(),
				       member_count == 128 ? "capped" : "complete", member_count);
				klass = nullptr;
				members = nullptr;
				member_count = 0;
				++web_index;
				continue;
			}
			++member_count;
			Obj signature = mono_method_signature(method);
			if (signature == nullptr) continue;
			const char* method_name = mono_method_get_name(method);
			std::string text = web_name + "." + (method_name ? method_name : "?") + "(";
			void* params = nullptr;
			unsigned count = 0;
			while (Obj type = mono_signature_get_params(signature, &params)) {
				if (count) text += ",";
				if (count++ == 8) { text += "..."; break; }
				text += type_name_of(type);
			}
			text += ") -> ";
			text += mono_signature_get_return_type ? type_name_of(mono_signature_get_return_type(signature)) : "?";
			wp_log("scene graphics API %.1200s", text.c_str());
			continue;
		}
		const Candidate& entry = candidates[candidate];
		if (klass == nullptr) {
			Obj image = entry.core ? g_scene_diagnostic_core : g_scene_diagnostic_pui;
			if (entry.ctor_parameter_owner != nullptr) {
				// Metadata only: never construct the owner or inspect parameter values.
				if (mono_class_from_mono_type != nullptr && mono_class_get_method_from_name != nullptr &&
				    mono_method_signature != nullptr && mono_signature_get_params != nullptr) {
					Obj owner = mono_class_from_name(image, entry.space, entry.ctor_parameter_owner);
					Obj ctor = owner ? mono_class_get_method_from_name(owner, ".ctor", 1) : nullptr;
					Obj signature = ctor ? mono_method_signature(ctor) : nullptr;
					void* params = nullptr;
					Obj type = signature ? mono_signature_get_params(signature, &params) : nullptr;
					klass = type ? mono_class_from_mono_type(type) : nullptr;
				}
			} else {
				klass = mono_class_from_name(image, entry.space, entry.name);
			}
			const bool fields_available = !entry.fields || (mono_class_get_fields != nullptr && mono_field_get_name != nullptr);
			wp_log("scene graphics API class %s.%s available=%d%s%s%s", entry.space, entry.name, klass != nullptr,
			       entry.query_only ? " query-only" : "", fields_available ? "" : " field-name-api=unavailable",
			       entry.ctor_parameter_owner ? " source=WebContext.ctor/1:param0" : "");
			if (klass == nullptr || !fields_available) { klass = nullptr; ++candidate; }
			continue;
		}
		if (member_count == entry.limit) {
			wp_log("scene graphics API %s.%s bounded at %u %s", entry.space, entry.name, entry.limit, entry.fields ? "fields" : "methods");
			klass = nullptr;
			members = nullptr;
			member_count = 0;
			++candidate;
			continue;
		}
		Obj member = entry.fields ? mono_class_get_fields(klass, &members) : mono_class_get_methods(klass, &members);
		if (member == nullptr) {
			klass = nullptr;
			members = nullptr;
			member_count = 0;
			++candidate;
			continue;
		}
		++member_count;
		if (entry.fields) {
			const char* field_name = mono_field_get_name(member);
			std::string text = std::string(entry.space) + "." + entry.name + "." + (field_name ? field_name : "?");
			wp_log("scene graphics API field %.1200s", text.c_str());
			continue;
		}
		Obj method = member;
		Obj signature = mono_method_signature(method);
		if (signature == nullptr) continue;
		const char* method_name = mono_method_get_name(method);
		std::string text = std::string(entry.space) + "." + entry.name + "." + (method_name ? method_name : "?") + "(";
		void* params = nullptr;
		unsigned count = 0;
		while (Obj type = mono_signature_get_params(signature, &params)) {
			if (count) text += ",";
			if (count++ == 8) { text += "..."; break; }
			text += type_name_of(type);
		}
		text += ") -> ";
		text += mono_signature_get_return_type ? type_name_of(mono_signature_get_return_type(signature)) : "?";
		wp_log("scene graphics API %.1200s", text.c_str());
	}
}
#endif

#if defined(LIVESHELL_GPU_CLEAR_PROBE) || defined(LIVESHELL_NATIVE_WEB_CONSTRUCTOR_DIAGNOSTIC)
#include "liveshell_gpu_scope.hpp"
#endif
#ifdef LIVESHELL_GPU_CLEAR_PROBE
#include "liveshell_gpu_probe.hpp"
#endif
#ifdef LIVESHELL_NATIVE_WEB_CONSTRUCTOR_DIAGNOSTIC
#include "liveshell_native_web_probe.hpp"
#endif

bool scene_setup() {
	if (mono_array_new == nullptr || mono_get_byte_class == nullptr || mono_array_addr_with_size == nullptr ||
	    mono_gchandle_free == nullptr || mono_class_get_methods == nullptr || mono_method_get_name == nullptr ||
	    mono_method_signature == nullptr || mono_signature_get_params == nullptr || mono_object_get_class == nullptr) return scene_setup_fail("mono-api");
	Obj core = open_image("/system_ex/common_ex/lib/Sce.PlayStation.Core.dll");
	Obj pui = open_image("/system_ex/common_ex/lib/Sce.PlayStation.PUI.dll");
	if (core == nullptr || pui == nullptr) return scene_setup_fail("graphics-assembly");
#ifdef LIVESHELL_GL_DIAGNOSTIC
	g_scene_diagnostic_core = core;
	g_scene_diagnostic_pui = pui;
#endif
	Obj tk = mono_class_from_name(core, "Sce.PlayStation.Core.Graphics", "Texture2D");
	Obj ak = mono_class_from_name(pui, "Sce.PlayStation.PUI", "ImageAsset");
	Obj bk = mono_class_from_name(pui, "Sce.PlayStation.PUI.UI3", "ImageBox");
	Obj sk = mono_class_from_name(pui, "Sce.PlayStation.PUI.UI3", "Scene");
	g_scene_widget_class = mono_class_from_name(pui, "Sce.PlayStation.PUI.UI3", "Widget");
	if (tk == nullptr || ak == nullptr || bk == nullptr || sk == nullptr || g_scene_widget_class == nullptr) return scene_setup_fail("graphics-class");
	g_scene_root_widget = property_get(sk, g_plugin, "RootWidget");
	if (!scene_pin(g_scene_root_widget)) return scene_setup_fail("root-pin");
	Obj tc = mono_class_get_method_from_name(tk, ".ctor", 4);
	Obj ac = scene_method(ak, ".ctor", 1, 0, "Texture");
	Obj bc = mono_class_get_method_from_name(bk, ".ctor", 0);
	g_scene_set_pixels = scene_method(tk, "SetPixels", 2, 1, "System.Array");
	if (tc == nullptr || ac == nullptr || bc == nullptr || g_scene_set_pixels == nullptr) return scene_setup_fail("graphics-method");
	g_scene_pixels = mono_array_new(g_domain, mono_get_byte_class(), liveshell_scene::width * liveshell_scene::height * 4);
	if (!scene_pin(g_scene_pixels)) return scene_setup_fail("pixels-pin");
	int w = liveshell_scene::width, h = liveshell_scene::height, format = 1, level = 0;
	bool mipmap = false;
	void* ta[4] = {&w, &h, &mipmap, &format};
	auto* pixels = static_cast<uint8_t*>(mono_array_addr_with_size(g_scene_pixels, 1, 0));
	if (pixels == nullptr) return scene_setup_fail("pixels-address");
	liveshell_scene::render(pixels, 0, 0.0);
	for (int i = 0; i < 2; ++i) {
		g_scene_textures[i] = mono_object_new(g_domain, tk);
		if (!scene_pin(g_scene_textures[i])) return scene_setup_fail("texture-pin");
		if (!invoke(tc, g_scene_textures[i], ta, "scene Texture2D")) return scene_setup_fail("texture-ctor");
		g_scene_texture_ready[i] = true;
		void* pa[2] = {&level, g_scene_pixels};
		if (!invoke(g_scene_set_pixels, g_scene_textures[i], pa, "scene initial pixels")) return scene_setup_fail("initial-upload");
		g_scene_assets[i] = mono_object_new(g_domain, ak);
		void* aa[1] = {g_scene_textures[i]};
		if (!scene_pin(g_scene_assets[i])) return scene_setup_fail("asset-pin");
		if (!invoke(ac, g_scene_assets[i], aa, "scene ImageAsset")) return scene_setup_fail("asset-ctor");
	}
	g_scene_box = mono_object_new(g_domain, bk);
	if (!scene_pin(g_scene_box)) return scene_setup_fail("box-pin");
	if (!invoke(bc, g_scene_box, nullptr, "scene ImageBox")) return scene_setup_fail("box-ctor");
	float zero = 0.0f, width = 1920.0f, height = 1080.0f;
	if (!property_set(bk, g_scene_box, "Image", g_scene_assets[0]) ||
	    !property_set(g_scene_widget_class, g_scene_box, "Opacity", &zero) ||
	    !property_set(g_scene_widget_class, g_scene_box, "X", &zero) ||
	    !property_set(g_scene_widget_class, g_scene_box, "Y", &zero) ||
	    !property_set(g_scene_widget_class, g_scene_box, "Width", &width) ||
	    !property_set(g_scene_widget_class, g_scene_box, "Height", &height)) return scene_setup_fail("widget-properties");
	void* child[1] = {g_scene_box};
	if (!invoke(find_method_up(g_scene_widget_class, "AppendChild", 1), g_scene_root_widget, child, "scene AppendChild")) return scene_setup_fail("append-child");
	raise_dim();
	wp_log("real-time scenes: ready, %dx%d, max 30 fps", w, h);
	return true;
}

#ifdef LIVESHELL_GPU_FRAME_BRIDGE
#include "liveshell_gpu_frames.hpp"
#endif

void realtime_tick() {
	const long now = now_ms();
#ifdef LIVESHELL_GL_DIAGNOSTIC
	scene_describe_graphics_api_tick();
#endif
	const double dt = g_scene_last_tick == 0 ? 0.0 : std::fmin(0.1, std::fmax(0.0, (now - g_scene_last_tick) / 1000.0));
	g_scene_last_tick = now;
	const int request = g_scene_request.load(std::memory_order_acquire);
	const int mode = request & 15;
	const bool enabled = (request & 16) != 0 && mode != 0;
	bool content_mode = mode == 4;
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
	content_mode = content_mode || mode == 5;
#endif
#ifdef LIVESHELL_GPU_PACING_TRACE
	liveshell_pacing::Scope tick_scope(g_gpu_pacing_trace, liveshell_pacing::Kind::Tick, gpu_pacing_clock);
#endif
	if (g_scene_failed) {
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
		gpu_frame_cancel();
#endif
		scene_report("failed", request, now); return;
	}

	const bool playing_video = video_active();
	const bool paused_window = enabled && !g_hidden && !playing_video && window_open();
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
	const bool gpu_mode = mode == 5;
	if (!gpu_mode || !enabled || g_hidden || paused_window || playing_video) gpu_frame_cancel();
	if (!gpu_mode && g_scene_was_gpu) g_scene_failure = "none";
	g_scene_was_gpu = gpu_mode;
#endif
#ifdef LIVESHELL_CONTENT_RUNTIME
	if(!content_mode&&g_content_applied!=UINT32_MAX){
		g_content_engine.clear();g_content_valid=false;g_content_awaiting_frame=false;g_content_applied=UINT32_MAX;g_scene_failure="none";
		g_content_pending_web_spectrum.reset();
		g_content_web_pcm.reset();
		g_content_web_pcm_spectrum.reset();
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
		g_content_source_id=0;gpu_frame_select_source(0);
#endif
	}
	if(content_mode&&enabled&&g_content_applied!=g_content_generation.load(std::memory_order_acquire)){
		g_content_valid=content_load_request();
		g_scene_failure=g_content_valid?"none":g_content_error.c_str();
		if(g_content_valid)g_scene_time=0.0;
		else wp_log("imported wallpaper: %s",g_content_error.c_str());
	}
	if(content_mode)content_update_web_playback(!enabled||g_hidden||paused_window||playing_video||g_opacity<=0.001f);
#endif
	if (g_scene_box == nullptr) {
		if (!enabled) { scene_report("disabled", request, now); return; }
		if (g_hidden) { scene_report("paused-hidden", request, now); return; }
		scene_report("initializing", request, now);
		if (!scene_setup()) {
			scene_setup_cleanup();
			g_scene_failed = true;
			scene_report("failed", request, now);
			wp_log("real-time scenes: graphics setup unavailable; video mode remains usable");
			return;
		}
		scene_report("ready", request, now);
	}
	const float frame_target = enabled && !playing_video && (!content_mode||g_content_valid) ? (g_opacity < 0.0f ? 0.0f : g_opacity) : 0.0f;
	float target = content_mode && g_content_awaiting_frame ? 0.0f : frame_target;
	const float step = static_cast<float>(dt * 4.0);
	g_scene_opacity += std::fmax(-step, std::fmin(step, target - g_scene_opacity));
	property_set(g_scene_widget_class, g_scene_box, "Opacity", &g_scene_opacity);
#ifdef LIVESHELL_GPU_CLEAR_PROBE
	managed_gpu_probe::opacity(g_scene_opacity);
#endif
	// Show the uploaded texture at the next UI refresh, even if no new frame is due.
	if (g_scene_pending >= 0) {
		Obj bk = mono_object_get_class(g_scene_box);
		Obj next_asset = g_scene_assets[g_scene_pending];
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
		const bool own_gpu_surface = g_scene_pending_gpu && g_scene_pending_gpu_width != liveshell_scene::width;
		if (own_gpu_surface) next_asset = gpu_frame_surface(g_scene_pending_gpu_width).assets[g_scene_pending];
#endif
#ifdef LIVESHELL_GPU_PACING_TRACE
		const uint64_t publish_sequence = g_scene_pending_gpu_sequence;
		const uint64_t publish_generation = g_scene_pending_gpu_generation;
		const bool trace_publish = g_scene_pending_gpu && g_gpu_pacing_trace.is_recording();
		const uint64_t publish_start = trace_publish ? gpu_pacing_clock() : 0;
		const bool published = property_set(bk, g_scene_box, "Image", next_asset);
		if (trace_publish) {
			const uint64_t publish_stop = gpu_pacing_clock();
			g_gpu_pacing_trace.record(liveshell_pacing::Kind::Publish, publish_start,
			                           publish_stop >= publish_start ? publish_stop - publish_start : 0,
			                           publish_sequence, publish_generation, published ? 1u : 0u);
		}
		g_scene_pending_gpu_sequence = g_scene_pending_gpu_generation = 0;
		if (!published) {
#else
		if (!property_set(bk, g_scene_box, "Image", next_asset)) {
#endif
			float zero = 0.0f;
			property_set(g_scene_widget_class, g_scene_box, "Opacity", &zero);
			g_scene_failed = true;
			g_scene_failure = "publication";
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
			gpu_frame_cancel();
#endif
			scene_report("failed", request, now);
			wp_log("real-time scenes: texture publication failed; renderer hidden");
			return;
		}
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
		g_scene_front_gpu = g_scene_pending_gpu;
		g_scene_front_gpu_width = g_scene_pending_gpu_width;
		if (own_gpu_surface) gpu_frame_surface(g_scene_pending_gpu_width).front = g_scene_pending;
		else g_scene_front = g_scene_pending;
		g_scene_pending_gpu = false;
		g_scene_pending_gpu_width = 0;
#else
		g_scene_front = g_scene_pending;
#endif
		g_scene_pending = -1;
		g_scene_presented_us = g_scene_pending_us;
		if (content_mode) g_content_awaiting_frame = false;
		if (g_scene_published != UINT64_MAX) ++g_scene_published;
	}
	const char* state = !enabled ? "disabled" : content_mode&&!g_content_valid ? "failed-content" : playing_video ? "paused-video" :
	                    g_hidden || frame_target <= 0.001f ? "paused-hidden" : paused_window ? "paused-window" : "rendering";
	scene_report(state, request, now);
	if (!enabled || g_hidden || frame_target <= 0.001f || paused_window) {
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
		gpu_frame_cancel();
#endif
		return;
	}
	g_scene_time += dt * ((request >> 8) / 100.0);
	const bool frame_due = now >= g_scene_next_frame;
	// Keep the cadence across 60 Hz refreshes instead of slipping to every third refresh.
	if (frame_due) {
		g_scene_next_frame += 34;
		if (g_scene_next_frame <= now) g_scene_next_frame = now + 34;
	}
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
	int gpu_width = content_gpu_width();
	if (gpu_mode) {
		if (content_mode && g_content_source_id && g_content_engine.type() == "web" &&
		    gpu_width != liveshell_scene::width &&
		    g_gpu_frame_worker.rejected_frames(g_gpu_frame_worker.generation()) >= 2) {
			// Keep the same selected source and clock. Start a new native web
			// epoch and discard leases prepared for the expanded texture.
			gpu_frame_cancel();
			content_advance_web_epoch();
			g_content_web_compact_gpu = true;
			wp_log("web GPU playback switched from %dx%d to 320x180 after repeated renderer rejections",
			       gpu_width, gpu_width * 9 / 16);
			gpu_width = liveshell_scene::width;
		}
		if (!frame_due) {
			gpu_frame_tick(g_content_source_id, request, now, nullptr, nullptr, gpu_width);
			return;
		}
	}
#endif
	if (!frame_due) return;
	auto* pixels = static_cast<uint8_t*>(mono_array_addr_with_size(g_scene_pixels, 1, 0));
	if (pixels == nullptr) {
		float zero = 0.0f;
		property_set(g_scene_widget_class, g_scene_box, "Opacity", &zero);
		g_scene_failed = true;
		g_scene_failure = "pixels-address";
		scene_report("failed", request, now);
		return;
	}
#ifdef LIVESHELL_CONTENT_RUNTIME
	if(content_mode){
		if(g_content_web_pcm)if(auto ready=g_content_web_pcm->take())g_content_web_pcm_spectrum=*ready;
		const auto spectrum = g_content_web_pcm_spectrum ? g_content_web_pcm_spectrum :
			std::exchange(g_content_pending_web_spectrum, std::nullopt);
		const auto render_content = [&]{
			if(spectrum&&!g_content_engine.setWebAudioSpectrum(*spectrum)){
				g_content_error="Cannot deliver Web audio spectrum";
				return false;
			}
			const bool move=g_content_web_pointer&&g_content_web_pointer!=g_content_delivered_web_pointer;
			if(move&&!g_content_engine.setWebPointer((*g_content_web_pointer)[0],(*g_content_web_pointer)[1])){
				g_content_error="Cannot deliver Web pointer";
				return false;
			}
			const bool okay=g_content_engine.render(pixels,g_scene_time,g_content_error);
			if(okay&&move)g_content_delivered_web_pointer=g_content_web_pointer;
			return okay;
		};
		bool rendered = false;
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
		if (gpu_mode && g_content_engine.type() == "scene") {
			// One VM tick, then either consumer can use this exact state/time.
			if (g_content_engine.evaluateScene(g_scene_time, g_content_error)) {
				liveshell_layers::PreparedScene prepared;
				std::vector<uint8_t> body;
				liveshell_prepared::Header next;
				const bool prepared_ok = g_content_source_id && g_scene_time >= 0 && g_scene_time <= 1e9 &&
					g_content_engine.prepareCurrentScene(prepared, kGpuFrameWidth, kGpuFrameHeight, g_scene_time, g_content_error) &&
					liveshell_prepared::encode_scene(prepared, g_content_engine.sceneAssetCount(), body, g_content_error,
						g_gpu_frame_worker.compact_scene_available());
				if (prepared_ok) {
					next = {1, g_content_source_id, kGpuFrameWidth, kGpuFrameHeight,
						static_cast<uint16_t>(g_content_engine.sceneAssetCount()), 0,
						static_cast<uint32_t>(body.size()), static_cast<uint64_t>(g_scene_time * 1000000.0)};
				}
				const bool using_gpu = prepared_ok && gpu_frame_tick(g_content_source_id, request, now, &next, &body);
				if (!prepared_ok) gpu_frame_cancel();
				if (using_gpu) {
					g_scene_failure = "none"; content_update_diagnostics(); return;
				}
				rendered = g_content_engine.renderCurrentScene(pixels, g_scene_time, g_content_error);
			}
		} else if (gpu_mode && g_content_engine.type() == "web" && g_content_source_id &&
				g_scene_time >= 0 && g_scene_time <= 1e9) {
			std::vector<uint8_t> body;
			const liveshell_prepared::WebPlayback playback{g_content_web_resume,liveshell_content::defaultWebFrameRate};
			const bool encoded = liveshell_prepared::encode_web_body(body,g_content_web_epoch,playback,spectrum,g_content_web_pointer);
			const auto width = static_cast<uint16_t>(gpu_width);
			const auto height = static_cast<uint16_t>(width * 9 / 16);
			const liveshell_prepared::Header next{1,g_content_source_id,width,height,
				0,0,static_cast<uint32_t>(body.size()),static_cast<uint64_t>(g_scene_time*1000000.)};
			if (encoded && gpu_frame_tick(g_content_source_id,request,now,&next,&body,width)) {
				g_scene_failure = "none";
				return;
			}
			if (g_content_engine.webRequiresGPU()) {
				const bool rejected = g_gpu_frame_worker.rejected_frames(g_gpu_frame_worker.generation()) >= 2;
				if (!g_gpu_frame_failed) g_scene_failure = rejected ? "webgl2-gpu-rejected" : "waiting-webgl2-gpu-frame";
				scene_report(rejected ? "failed-content" : "waiting-gpu",request,now);
				return;
			}
			rendered = render_content();
		} else {
			if (gpu_mode) gpu_frame_tick(0, request, now);
			if (!gpu_mode && g_content_engine.webRequiresGPU()) {
				g_content_awaiting_frame = true;
				g_scene_failure = "webgl2-requires-selected-gpu";
				scene_report("waiting-gpu",request,now);
				return;
			}
			rendered = render_content();
		}
#else
		rendered = render_content();
#endif
		if(!rendered){
			g_content_valid=false;g_scene_failure=g_content_error.c_str();
			float zero=0.0f;property_set(g_scene_widget_class,g_scene_box,"Opacity",&zero);g_scene_opacity=0.0f;
			scene_report("failed-content",request,now);wp_log("imported wallpaper frame: %s",g_content_error.c_str());return;
		}
		g_scene_failure = "none"; content_update_diagnostics();
	}else
#endif
	liveshell_scene::render(pixels, mode, g_scene_time);
	const int back = 1 - g_scene_front;
	int level = 0;
	void* args[2] = {&level, g_scene_pixels};
#ifdef LIVESHELL_GL_DIAGNOSTIC
	static unsigned graphics_samples = 0;
	const bool inspect_context = graphics_samples < 3 && g_scene_published >= uint64_t(graphics_samples) * 60;
	auto log_context = [&](const char* stage) {
		const EGLContext context = eglGetCurrentContext();
		wp_log("scene graphics context %s frame=%llu display=%p context=%p draw=%p", stage,
		       static_cast<unsigned long long>(g_scene_published), eglGetCurrentDisplay(), context, eglGetCurrentSurface(EGL_DRAW));
		if (context != EGL_NO_CONTEXT) {
			const GLubyte* version = glGetString(GL_VERSION);
			const GLubyte* renderer = glGetString(GL_RENDERER);
			wp_log("scene graphics version=%.256s renderer=%.256s", version ? reinterpret_cast<const char*>(version) : "unavailable",
			       renderer ? reinterpret_cast<const char*>(renderer) : "unavailable");
		}
	};
	if (inspect_context) log_context("before texture upload");
#endif
	if (!invoke(g_scene_set_pixels, g_scene_textures[back], args, "scene SetPixels")) {
		float zero = 0.0f;
		property_set(g_scene_widget_class, g_scene_box, "Opacity", &zero);
		g_scene_failed = true;
		g_scene_failure = "upload";
		scene_report("failed", request, now);
		wp_log("real-time scenes: upload failed; renderer paused");
		return;
	}
#ifdef LIVESHELL_GL_DIAGNOSTIC
	if (inspect_context) { log_context("after texture upload"); ++graphics_samples; }
#endif
	g_scene_pending = back;
	g_scene_pending_us = content_mode && g_scene_time >= 0 && g_scene_time <= 1e9 ? static_cast<uint64_t>(g_scene_time * 1000000.0) : 0;
#ifdef LIVESHELL_GPU_FRAME_BRIDGE
	g_scene_pending_gpu = false;
	g_scene_pending_gpu_width = 0;
#ifdef LIVESHELL_GPU_PACING_TRACE
	g_scene_pending_gpu_sequence = g_scene_pending_gpu_generation = 0;
#endif
#endif
#ifdef LIVESHELL_GPU_CLEAR_PROBE
	managed_gpu_probe::tick();
#endif
#ifdef LIVESHELL_NATIVE_WEB_CONSTRUCTOR_DIAGNOSTIC
	native_web_probe::tick();
#endif
}
