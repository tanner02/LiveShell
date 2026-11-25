// Included inside the owning namespace after scene_method.
#pragma once
namespace gpu_probe {
class Pins {
    uint32_t handles_[24] {};
    unsigned count_ = 0;
public:
    Pins() = default;
    Pins(const Pins&) = delete;
    Pins& operator=(const Pins&) = delete;
    Pins(Pins&&) = delete;
    Pins& operator=(Pins&&) = delete;
    ~Pins() noexcept {
        while (count_ != 0) mono_gchandle_free(handles_[--count_]);
    }
    bool pin(Obj obj) {
        if (obj == nullptr || count_ == 24 || mono_gchandle_new == nullptr || mono_gchandle_free == nullptr) return false;
        const uint32_t handle = mono_gchandle_new(obj, 1);
        if (handle == 0) return false;
        handles_[count_++] = handle;
        return true;
    }
};

// Reject substring-only matches, including the by-reference overloads.
inline bool exact_params(Obj method, const char* first, const char* second = nullptr) {
    if (method == nullptr || mono_method_signature == nullptr ||
        mono_signature_get_params == nullptr || mono_type_get_name == nullptr) return false;
    Obj sig = mono_method_signature(method);
    if (sig == nullptr) return false;
    void* it = nullptr;
    Obj type = mono_signature_get_params(sig, &it);
    if (first == nullptr) return type == nullptr;
    if (type == nullptr || strcmp(type_name_of(type), first) != 0) return false;
    type = mono_signature_get_params(sig, &it);
    if (second == nullptr) return type == nullptr;
    return type != nullptr && strcmp(type_name_of(type), second) == 0 &&
        mono_signature_get_params(sig, &it) == nullptr;
}

inline Obj enum_value(Pins& pins, Obj core, const char* enum_name, const char* literal) {
    if (core == nullptr || enum_name == nullptr || literal == nullptr || g_domain == nullptr ||
        mono_get_corlib == nullptr || mono_class_from_name == nullptr ||
        mono_class_get_type == nullptr || mono_type_get_object == nullptr ||
        mono_string_new == nullptr || mono_runtime_invoke == nullptr ||
        mono_class_get_methods == nullptr || mono_method_get_name == nullptr ||
        mono_method_signature == nullptr || mono_signature_get_params == nullptr ||
        mono_type_get_name == nullptr) return nullptr;
    Obj corlib = mono_get_corlib();
    if (corlib == nullptr) return nullptr;
    Obj enum_class = mono_class_from_name(core, "Sce.PlayStation.Core.Graphics", enum_name);
    Obj system_enum = mono_class_from_name(corlib, "System", "Enum");
    if (enum_class == nullptr || system_enum == nullptr) return nullptr;
    Obj parse = scene_method(system_enum, "Parse", 2, 0, "System.Type");
    if (!exact_params(parse, "System.Type", "System.String")) return nullptr;
    void* type = mono_class_get_type(enum_class);
    if (type == nullptr) return nullptr;
    Obj reflected_type = mono_type_get_object(g_domain, type);
    if (!pins.pin(reflected_type)) return nullptr;
    Obj text = mono_string_new(g_domain, literal);
    if (!pins.pin(text)) return nullptr;
    void* args[2] = {reflected_type, text};
    Obj boxed = nullptr;
    if (!invoke(parse, nullptr, args, "gpu probe Enum.Parse", &boxed) || !pins.pin(boxed)) return nullptr;
    return boxed;
}

// Caller-owned Pins must outlive State and its managed snapshots.
class State {
    Pins& pins_;
    Obj context_ = nullptr;
    Obj values_[4] {};
    Obj setters_[4] {};
    bool captured_ = false;
    bool armed_ = false;
    bool restored_ = false;
public:
    explicit State(Pins& pins) : pins_(pins) {}
    State(const State&) = delete;
    State& operator=(const State&) = delete;
    State(State&&) = delete;
    State& operator=(State&&) = delete;
    ~State() noexcept { if (armed_) (void)restore(); }
    bool capture(Obj ctx, Obj klass) {
        if (captured_ || ctx == nullptr || klass == nullptr ||
            mono_class_get_method_from_name == nullptr || mono_class_get_methods == nullptr ||
            mono_method_get_name == nullptr || mono_method_signature == nullptr ||
            mono_signature_get_params == nullptr || mono_type_get_name == nullptr ||
            mono_object_unbox == nullptr || mono_runtime_invoke == nullptr) return false;
        captured_ = true;
        if (!pins_.pin(ctx)) return false;
        context_ = ctx;
        static const char* getters[4] = {"GetFrameBuffer", "GetViewport", "GetScissor", "GetClearColor"};
        static const char* setters[4] = {"SetFrameBuffer", "SetViewport", "SetScissor", "SetClearColor"};
        static const char* types[4] = {"Sce.PlayStation.Core.Graphics.FrameBuffer",
            "Sce.PlayStation.Core.Imaging.ImageRect", "Sce.PlayStation.Core.Imaging.ImageRect",
            "Sce.PlayStation.Core.Vector4"};
        Obj methods[4] {};
        for (unsigned i = 0; i != 4; ++i) {
            methods[i] = mono_class_get_method_from_name(klass, getters[i], 0);
            setters_[i] = scene_method(klass, setters[i], 1, 0, types[i]);
            if (!exact_params(methods[i], nullptr) || !exact_params(setters_[i], types[i])) return false;
        }
        for (unsigned i = 0; i != 4; ++i) {
            if (!invoke(methods[i], context_, nullptr, getters[i], &values_[i]) ||
                !pins_.pin(values_[i])) return false;
        }
        armed_ = true;
        return true;
    }
    bool restore() {
        if (!armed_) return restored_;
        armed_ = false;
        bool ok = true;
        static const char* names[4] = {"gpu probe restore framebuffer", "gpu probe restore viewport",
            "gpu probe restore scissor", "gpu probe restore clear color"};
        for (unsigned i = 0; i != 4; ++i) {
            // Use Mono's normal value-argument ABI; assume no struct layout.
            void* value = i == 0 ? values_[i] : mono_object_unbox(values_[i]);
            bool step = false;
            if (value != nullptr) {
                void* args[1] = {value};
                step = invoke(setters_[i], context_, args, names[i]);
            }
            if (!step) { wp_log("%s failed", names[i]); ok = false; }
        }
        restored_ = ok;
        return ok;
    }
};
} // namespace gpu_probe
