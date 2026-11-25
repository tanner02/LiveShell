// In-memory ES modules only. Context/runtime lifetime remains with the caller.
#pragma once

extern "C" {
#include "quickjs.h"
}
#include <cstring>
#include <map>
#include <new>
#include <string>
#include <vector>

namespace liveshell_scripts {

class ModuleStore {
public:
    enum class Mode { Scene, Web };
    explicit ModuleStore(JSContext* context, Mode mode = Mode::Scene) : context_(context), mode_(mode) {}
    ModuleStore(const ModuleStore&) = delete;
    ModuleStore& operator=(const ModuleStore&) = delete;
    // No JSValues are retained. The caller may destroy its context first.
    ~ModuleStore() = default;

    bool add(const std::string& name, const std::string& source, std::string& error) {
        error.clear();
        std::string canonical;
        if (!canonicalize(name, canonical) ||
            (mode_ == Mode::Web && (canonical != name || name.size() > 1024))) {
            error = "Invalid virtual module path: " + name;
            return false;
        }
        if (sources_.count(canonical)) {
            error = "Duplicate virtual module: " + canonical;
            return false;
        }
        // 128 user sources plus the three fixed math modules. Framework source
        // has a small separate allowance; callers still cap user text at 2MiB.
        if (sources_.size() >= 131 || source.size() > 256 * 1024 ||
            source.size() > 2 * 1024 * 1024 + 16 * 1024 - sourceBytes_) {
            error = "Virtual module source budget exceeded";
            return false;
        }
        sources_.emplace(canonical, source);
        sourceBytes_ += source.size();
        return true;
    }

    void attach() {
        JS_SetModuleLoaderFunc(JS_GetRuntime(context_), normalize, load, this);
    }

    // Returns an owned namespace value, or an exception for the caller's usual
    // JS_GetException handler. Instance scopes isolate module state, not globals.
    JSValue evaluate(const std::string& name, unsigned instance = 0) {
        std::string canonical;
        if (!canonicalize(name, canonical))
            return JS_ThrowTypeError(context_, "Invalid virtual module path");
        auto source = sources_.find(canonical);
        if (source == sources_.end())
            return JS_ThrowReferenceError(context_, "Unknown virtual module: %s", canonical.c_str());
        const std::string scoped = "@" + std::to_string(instance) + "/" + canonical;
        auto existing = evaluated_.find(scoped);
        if (existing != evaluated_.end())
            return JS_GetModuleNamespace(context_, existing->second);

        // Loader pointers are provisional until successful evaluation. Failed
        // resolution can free unresolved modules inside QuickJS.
        compiling_.clear();
        JSValue compiled = JS_Eval(context_, source->second.c_str(), source->second.size(),
                                   scoped.c_str(), JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
        if (JS_IsException(compiled)) { compiling_.clear(); return compiled; }
        auto* module = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(compiled));
        if (!setImportMeta(module, canonical)) {
            JS_FreeValue(context_, compiled);
            compiling_.clear();
            return JS_EXCEPTION;
        }
        JSValue promise = JS_EvalFunction(context_, compiled); // Consumes compiled.
        if (JS_IsException(promise)) { compiling_.clear(); return promise; }
        unsigned jobs = 0;
        while (JS_PromiseState(context_, promise) == JS_PROMISE_PENDING && jobs < 128) {
            JSContext* jobContext = nullptr;
            int status = JS_ExecutePendingJob(JS_GetRuntime(context_), &jobContext);
            if (status < 0) {
                JSValue exception = JS_GetException(jobContext ? jobContext : context_);
                JS_FreeValue(context_, promise);
                compiling_.clear();
                return JS_Throw(context_, exception);
            }
            if (status == 0) break;
            ++jobs;
        }
        const auto state = JS_PromiseState(context_, promise);
        if (state == JS_PROMISE_REJECTED) {
            JSValue reason = JS_PromiseResult(context_, promise);
            JS_FreeValue(context_, promise);
            compiling_.clear();
            return JS_Throw(context_, reason);
        }
        JS_FreeValue(context_, promise);
        if (state != JS_PROMISE_FULFILLED) {
            compiling_.clear();
            return JS_ThrowTypeError(context_, "Virtual module evaluation remains pending (128 job limit)");
        }
        // A successful root also establishes all of its dependencies. QuickJS
        // owns their module definitions until the context is freed.
        evaluated_.insert(compiling_.begin(), compiling_.end());
        evaluated_[scoped] = module;
        compiling_.clear();
        return JS_GetModuleNamespace(context_, module);
    }

private:
    JSContext* context_;
    Mode mode_;
    std::map<std::string, std::string> sources_;
    size_t sourceBytes_ = 0;
    std::map<std::string, JSModuleDef*> evaluated_, compiling_;

    static bool validText(const std::string& name) {
        // Validate UTF-8 and reject ASCII/C1 controls, colon and backslash.
        for (size_t i = 0; i < name.size();) {
            unsigned char c = static_cast<unsigned char>(name[i++]);
            if (c < 0x80) {
                if (c < 32 || c == 127 || c == ':' || c == '\\') return false;
                continue;
            }
            unsigned value, count, minimum;
            if (c >= 0xc2 && c <= 0xdf) { value = c & 31; count = 1; minimum = 0x80; }
            else if (c >= 0xe0 && c <= 0xef) { value = c & 15; count = 2; minimum = 0x800; }
            else if (c >= 0xf0 && c <= 0xf4) { value = c & 7; count = 3; minimum = 0x10000; }
            else return false;
            if (count > name.size() - i) return false;
            while (count--) {
                unsigned char next = static_cast<unsigned char>(name[i++]);
                if ((next & 0xc0) != 0x80) return false;
                value = (value << 6) | (next & 63);
            }
            if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff) ||
                (value >= 0x80 && value <= 0x9f)) return false;
        }
        return true;
    }

    static bool canonicalize(const std::string& path, std::string& result) {
        result.clear();
        if (path.empty() || path[0] == '/' || path[0] == '@' || !validText(path)) return false;
        std::vector<std::string> parts;
        size_t start = 0;
        while (start <= path.size()) {
            size_t end = path.find('/', start);
            if (end == std::string::npos) end = path.size();
            std::string part = path.substr(start, end - start);
            if (part == "..") {
                if (parts.empty()) return false;
                parts.pop_back();
            } else if (!part.empty() && part != ".") {
                parts.push_back(part);
            }
            if (end == path.size()) break;
            start = end + 1;
        }
        for (const auto& part : parts) {
            if (!result.empty()) result += '/';
            result += part;
        }
        return !result.empty() && result[0] != '@';
    }

    static bool splitScoped(const std::string& name, std::string& prefix, std::string& path) {
        if (name.size() < 4 || name[0] != '@') return false;
        const size_t slash = name.find('/');
        if (slash == std::string::npos || slash == 1) return false;
        for (size_t i = 1; i < slash; ++i) if (name[i] < '0' || name[i] > '9') return false;
        prefix = name.substr(0, slash + 1);
        path = name.substr(slash + 1);
        std::string canonical;
        return canonicalize(path, canonical) && canonical == path;
    }

    static int hexDigit(unsigned char digit) {
        if (digit >= '0' && digit <= '9') return digit - '0';
        if (digit >= 'a' && digit <= 'f') return digit - 'a' + 10;
        if (digit >= 'A' && digit <= 'F') return digit - 'A' + 10;
        return -1;
    }

    static bool decodeWebModulePath(std::string& path) {
        std::string resolved;
        for (std::size_t i = 0; i < path.size(); ++i) {
            if (path[i] == '?' || path[i] == '#') return false;
            if (path[i] != '%') {
                resolved += path[i];
                continue;
            }
            if (i + 2 >= path.size()) return false;
            const int high = hexDigit(path[i + 1]), low = hexDigit(path[i + 2]);
            if (high < 0 || low < 0) return false;
            const char byte = char(high * 16 + low);
            if (byte == '/') return false;
            resolved += byte;
            i += 2;
        }
        path.swap(resolved);
        return validText(path);
    }

    bool setImportMeta(JSModuleDef* module, const std::string& path) {
        if (mode_ != Mode::Web) return true;
        constexpr char hex[] = "0123456789ABCDEF";
        std::string url = "file:///wallpaper/";
        for (const unsigned char c : path) {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '/' || c == '.' || c == '-' || c == '_' || c == '~') {
                url += char(c);
            } else {
                url += '%';
                url += hex[c >> 4];
                url += hex[c & 15];
            }
        }
        JSValue meta = JS_GetImportMeta(context_, module);
        if (JS_IsException(meta)) return false;
        const bool okay = JS_SetPropertyStr(context_, meta, "url", JS_NewStringLen(context_, url.data(), url.size())) >= 0;
        JS_FreeValue(context_, meta);
        return okay;
    }

    static char* normalize(JSContext* context, const char* base, const char* requested, void* opaque) {
        try {
            const auto& self = *static_cast<const ModuleStore*>(opaque);
            std::string prefix, basePath, canonical, path(requested);
            const bool relative = path == "." || path == ".." ||
                                  path.compare(0, 2, "./") == 0 || path.compare(0, 3, "../") == 0;
            const bool web = self.mode_ == Mode::Web;
            if (!splitScoped(base, prefix, basePath) || path.empty() || path[0] == '@' ||
                path[0] == '/' || !validText(path) || (web &&
                (!relative || path.size() > 4096 || !decodeWebModulePath(path)))) {
                JS_ThrowTypeError(context, "Invalid virtual module import: %s", requested);
                return nullptr;
            }
            if (relative) {
                const size_t slash = basePath.rfind('/');
                if (slash != std::string::npos) path = basePath.substr(0, slash + 1) + path;
            }
            if (!canonicalize(path, canonical) || (web && canonical.size() > 1024)) {
                JS_ThrowTypeError(context, "Virtual module import escapes root or is invalid: %s", requested);
                return nullptr;
            }
            std::string scoped = prefix + canonical;
            char* allocated = static_cast<char*>(js_malloc(context, scoped.size() + 1));
            if (allocated) std::memcpy(allocated, scoped.c_str(), scoped.size() + 1);
            return allocated;
        } catch (const std::bad_alloc&) { JS_ThrowOutOfMemory(context); return nullptr; }
    }

    static JSModuleDef* load(JSContext* context, const char* name, void* opaque) {
        try {
            auto& self = *static_cast<ModuleStore*>(opaque);
            std::string prefix, path;
            if (!splitScoped(name, prefix, path)) {
                JS_ThrowTypeError(context, "Invalid scoped virtual module");
                return nullptr;
            }
            auto source = self.sources_.find(path);
            if (source == self.sources_.end()) {
                JS_ThrowReferenceError(context, "Unknown virtual module: %s", path.c_str());
                return nullptr;
            }
            JSValue compiled = JS_Eval(context, source->second.c_str(), source->second.size(), name,
                                       JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
            if (JS_IsException(compiled)) return nullptr;
            auto* module = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(compiled));
            if (!self.setImportMeta(module, path)) {
                JS_FreeValue(context, compiled);
                return nullptr;
            }
            // As in the QuickJS loader idiom: the context's loaded-module list
            // retains this definition after releasing the temporary JSValue.
            JS_FreeValue(context, compiled);
            self.compiling_[name] = module;
            return module;
        } catch (const std::bad_alloc&) { JS_ThrowOutOfMemory(context); return nullptr; }
    }
};

} // namespace liveshell_scripts
