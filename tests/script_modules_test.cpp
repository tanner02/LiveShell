#include "../src/liveshell_script_modules.hpp"
#include <cassert>
#include <cstdio>
#include <string>

static std::string exception(JSContext* context) {
    JSValue value = JS_GetException(context);
    const char* text = JS_ToCString(context, value);
    std::string result = text ? text : "exception";
    JS_FreeCString(context, text);
    JS_FreeValue(context, value);
    return result;
}

static int integer(JSContext* context, JSValueConst object, const char* key) {
    JSValue value = JS_GetPropertyStr(context, object, key);
    int result = 0;
    assert(JS_ToInt32(context, &result, value) == 0);
    JS_FreeValue(context, value);
    return result;
}

static void rejects(liveshell_scripts::ModuleStore& store, JSContext* context, const char* name) {
    JSValue value = store.evaluate(name);
    assert(JS_IsException(value));
    assert(!exception(context).empty());
}

int main() {
    JSRuntime* runtime = JS_NewRuntime();
    assert(runtime);
    JS_SetMemoryLimit(runtime, 32 * 1024 * 1024);
    JSContext* context = JS_NewContext(runtime);
    assert(context);
    int opaqueSentinel = 17;
    JS_SetContextOpaque(context, &opaqueSentinel);
    {
        liveshell_scripts::ModuleStore store(context);
        store.attach();
        assert(JS_GetContextOpaque(context) == &opaqueSentinel);
        std::string error;
        auto add = [&](const std::string& name, const std::string& source) {
            assert(store.add(name, source, error));
            assert(error.empty());
        };
        add("WEMath", "export const answer = 40; let visits=0; export function visit(){return ++visits;}");
        add("folder/state.js", "export let count=0; export function inc(){return ++count;}");
        add("folder/space name.js", "export const delta=2;");
        add("folder/é.js", "export const unicode=1;");
        add("folder/main.js", R"(
            import {answer, visit} from 'WEMath';
            import {delta} from './space name.js';
            import {unicode} from './é.js';
            import {inc} from './child/../state.js';
            globalThis.shared=(globalThis.shared||0)+1;
            export const result=answer+delta;
            export const count=inc();
            export const rootVisit=visit();
            export const globalCount=globalThis.shared;
            export {inc};
            export default unicode;
        )");
        JSValue first = store.evaluate("folder/./main.js", 7);
        if (JS_IsException(first)) { std::fprintf(stderr, "%s\n", exception(context).c_str()); return 1; }
        assert(integer(context, first, "result") == 42);
        assert(integer(context, first, "count") == 1);
        assert(integer(context, first, "rootVisit") == 1);
        assert(integer(context, first, "default") == 1);
        JSValue repeated = store.evaluate("folder/main.js", 7);
        assert(!JS_IsException(repeated));
        assert(integer(context, repeated, "globalCount") == 1);
        JSValue inc = JS_GetPropertyStr(context, repeated, "inc");
        JSValue increment = JS_Call(context, inc, JS_UNDEFINED, 0, nullptr);
        int count = 0;
        assert(JS_ToInt32(context, &count, increment) == 0 && count == 2);
        JS_FreeValue(context, increment);
        JS_FreeValue(context, inc);
        JSValue dependency = store.evaluate("folder/state.js", 7);
        assert(!JS_IsException(dependency));
        assert(integer(context, dependency, "count") == 2);
        JSValue other = store.evaluate("folder/main.js", 8);
        assert(!JS_IsException(other));
        assert(integer(context, other, "count") == 1);
        assert(integer(context, other, "rootVisit") == 1);
        assert(integer(context, other, "globalCount") == 2);
        JS_FreeValue(context, other);
        JS_FreeValue(context, dependency);
        JS_FreeValue(context, repeated);
        JS_FreeValue(context, first);

        add("nested/up.js", "import {answer} from '../WEMath'; export const value=answer;");
        JSValue up = store.evaluate("nested/up.js");
        assert(!JS_IsException(up) && integer(context, up, "value") == 40);
        JS_FreeValue(context, up);
        add("bad.js", "export const =;");
        add("missing.js", "import './absent.js';");
        add("nested/no-fallback.js", "import './WEMath';");
        add("traversal.js", "import '../WEMath';");
        add("url.js", "import 'https://example.invalid/module.js';");
        add("absolute.js", "import '/WEMath';");
        add("private.js", "import '@8/WEMath';");
        add("std.js", "import 'std';");
        add("os.js", "import 'os';");
        add("throw.js", "throw Error('module boom');");
        add("await.js", "await new Promise(()=>{}); export const done=true;");
        add("await-ok.js", "await Promise.resolve(); export const result=9;");
        add("job-limit.js", "await (async()=>{for(let i=0;i<256;i++) await 0;})();");
        for (const char* name : {"bad.js", "missing.js", "traversal.js", "url.js", "absolute.js",
                                 "private.js", "std.js", "os.js", "throw.js", "await.js", "job-limit.js", "absent.js", "nested/no-fallback.js",
                                 "../WEMath", "@1/WEMath"}) rejects(store, context, name);
        JSValue awaited = store.evaluate("await-ok.js");
        assert(!JS_IsException(awaited) && integer(context, awaited, "result") == 9);
        JS_FreeValue(context, awaited);
        add("sandbox.js", "export const absent=typeof std==='undefined' && typeof os==='undefined' && typeof require==='undefined';");
        JSValue sandbox = store.evaluate("sandbox.js");
        assert(!JS_IsException(sandbox) && integer(context, sandbox, "absent") == 1);
        JS_FreeValue(context, sandbox);
        assert(!store.add("folder/x/../state.js", "", error) && !error.empty());
        for (const std::string& path : {"", "/x", "../x", "x/../../x", "a:b", "a\\b", "@1/x", "./@1/x", "x\ny", "x\x7f"})
            assert(!store.add(path, "", error));
        assert(!store.add(std::string("x\0y", 3), "", error));
        assert(!store.add("huge", std::string(256 * 1024 + 1, ' '), error));
        assert(!store.add("bad-utf8-\xc0\xaf", "", error));

        // Destruction after context teardown must not call any QuickJS API.
        JS_FreeContext(context);
    }
    JS_FreeRuntime(runtime);

    runtime = JS_NewRuntime();
    context = JS_NewContext(runtime);
    {
        liveshell_scripts::ModuleStore store(context);
        std::string error;
        for (int i = 0; i < 131; ++i) assert(store.add("m" + std::to_string(i), "", error));
        assert(!store.add("overflow", "", error));
    }
    {
        liveshell_scripts::ModuleStore store(context);
        std::string error;
        const std::string source(256 * 1024, ' ');
        for (int i = 0; i < 8; ++i) assert(store.add("m" + std::to_string(i), source, error));
        assert(store.add("framework",std::string(16 * 1024,' '),error));
        assert(!store.add("overflow", " ", error));
    }
    JS_FreeContext(context);
    JS_FreeRuntime(runtime);
    std::puts("Script module registry checks passed.");
}
