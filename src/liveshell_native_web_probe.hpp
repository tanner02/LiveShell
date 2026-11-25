// GPL-3.0. Owned WebView constructor diagnostic; included inside ShellUI.
#pragma once
// Opt in explicitly; metadata capture must also supply g_scene_diagnostic_pui.
#if defined(LIVESHELL_NATIVE_WEB_CONSTRUCTOR_DIAGNOSTIC) && !defined(LIVESHELL_GL_DIAGNOSTIC)
#error "Native WebView diagnostic requires LIVESHELL_GL_DIAGNOSTIC"
#endif

namespace native_web_probe {
#ifdef LIVESHELL_NATIVE_WEB_CONSTRUCTOR_DIAGNOSTIC
// Deliberately avoid invoke/property_get: their exception formatting can expose
// arbitrary managed text. This diagnostic records only fixed statuses/Booleans.
inline bool call(Obj method, Obj object, Obj* result = nullptr) {
    if (result) *result = nullptr;
    if (!method || !object) return false;
    Obj exception = nullptr;
    Obj value = mono_runtime_invoke(method, object, nullptr, &exception);
    if (exception) return false;
    if (result) *result = value;
    return true;
}

class OwnedView {
    Obj view_, dispose_;
    bool constructed_ = false;
public:
    OwnedView(Obj view, Obj dispose) : view_(view), dispose_(dispose) {}
    OwnedView(const OwnedView&) = delete;
    OwnedView& operator=(const OwnedView&) = delete;
    void constructed() { constructed_ = true; }
    ~OwnedView() noexcept {
        if (constructed_)
            wp_log("native web probe owned WebView Dispose=%s",
                   call(dispose_, view_) ? "succeeded" : "failed");
    }
};

inline bool boolean(gpu_probe::Pins& pins, Obj boolean_class, Obj method,
                    Obj object, const char* fixed_name) {
    Obj boxed = nullptr;
    const char* value = "unknown";
    if (call(method, object, &boxed) && pins.pin(boxed) &&
        mono_object_get_class(boxed) == boolean_class) {
        void* raw = mono_object_unbox(boxed);
        if (raw) value = *static_cast<uint8_t*>(raw) ? "true" : "false";
    }
    wp_log("native web probe %s=%s", fixed_name, value);
    return strcmp(value, "unknown") != 0;
}

inline void tick() {
    static bool attempted = false;
    if (attempted || g_scene_published < 40 || !g_scene_root_widget ||
        !g_scene_diagnostic_pui) return;
    attempted = true;
    if (!g_domain || !mono_class_from_name || !mono_class_get_method_from_name ||
        !mono_class_get_parent || !mono_runtime_invoke || !mono_object_new ||
        !mono_object_get_class || !mono_object_unbox || !mono_get_corlib ||
        !mono_gchandle_new || !mono_gchandle_free) {
        wp_log("native web probe status=incomplete required-api=unavailable");
        return;
    }
    Obj klass = mono_class_from_name(g_scene_diagnostic_pui,
                                    "Sce.PlayStation.PUI.UI3", "WebView");
    Obj context_class = mono_class_from_name(g_scene_diagnostic_pui,
                                            "Sce.PlayStation.PUI", "WebContext");
    Obj corlib = mono_get_corlib();
    Obj bool_class = corlib ? mono_class_from_name(corlib, "System", "Boolean") : nullptr;
    Obj ctor = klass ? mono_class_get_method_from_name(klass, ".ctor", 0) : nullptr;
    Obj valid = klass ? find_method_up(klass, "IsValid", 0) : nullptr;
    Obj dispose = klass ? find_method_up(klass, "Dispose", 0) : nullptr;
    if (!klass || !bool_class || !ctor || !valid || !dispose) {
        wp_log("native web probe status=incomplete required-metadata=unavailable");
        return;
    }
    Obj context_get = find_method_up(klass, "get_Context", 0);
    static const char* getters[] = {"get_WebSecurityEnabled", "get_WebGLEnabled",
        "get_JavaScriptEnabled", "get_AcceleratedCompositingEnabled"};
    static const char* labels[] = {"WebContext.WebSecurityEnabled", "WebContext.WebGLEnabled",
        "WebContext.JavaScriptEnabled", "WebContext.AcceleratedCompositingEnabled"};
    Obj methods[4] {};
    for (unsigned i = 0; i != 4; ++i)
        methods[i] = context_class ? find_method_up(context_class, getters[i], 0) : nullptr;

    gpu_probe::Pins pins; // Outlives OwnedView, including its Dispose call.
    Obj view = mono_object_new(g_domain, klass);
    if (!pins.pin(view)) {
        wp_log("native web probe status=incomplete owned-WebView=allocation-or-pin-failed");
        return;
    }
    OwnedView owned(view, dispose);
    if (!call(ctor, view)) {
        wp_log("native web probe status=incomplete constructor=failed cleanup=not-armed");
        return; // Failed construction has no successfully owned instance to Dispose.
    }
    owned.constructed();
    wp_log("native web probe type=Sce.PlayStation.PUI.UI3.WebView constructor=succeeded");
    bool complete = boolean(pins, bool_class, valid, view, "WebView.IsValid");
    Obj context = nullptr;
    const bool context_ok = call(context_get, view, &context) && pins.pin(context);
    wp_log("native web probe WebView.Context=%s", context_ok ? "present" : "unknown-or-null");
    if (!context_ok) { context = nullptr; complete = false; }
    for (unsigned i = 0; i != 4; ++i) {
        const bool known = boolean(pins, bool_class, methods[i], context, labels[i]);
        complete = known && complete;
    }
    wp_log("native web probe snapshot=%s", complete ? "complete" : "incomplete");
    // Context is borrowed: never Dispose it, initialize it, or change its flags.
}
#else
inline void tick() {}
#endif
} // namespace native_web_probe
