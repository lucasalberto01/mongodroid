#include "native-modules.h"
#include "runtime/apps.h"
#include "runtime/terminal.h"
#include "network/http.h"
#include "system/platform.h"
#include <string.h>

/* Built-in modules are resolved by name. The loader never opens a file. */
static const JSCFunctionListEntry http_native_exports[] = {
    JS_CFUNC_DEF("start", 5, js_fetch_start),
    JS_CFUNC_DEF("decode", 1, js_fetch_text),
};

static int http_native_init(JSContext *ctx, JSModuleDef *module) {
    return JS_SetModuleExportList(ctx, module, http_native_exports,
                                  sizeof(http_native_exports) / sizeof(*http_native_exports));
}

static JSModuleDef *load_http_native(JSContext *ctx, const char *name) {
    JSModuleDef *module = JS_NewCModule(ctx, name, http_native_init);
    if (!module || JS_AddModuleExportList(ctx, module, http_native_exports,
                                        sizeof(http_native_exports) / sizeof(*http_native_exports)) < 0)
        return NULL;
    return module;
}

static JSModuleDef *compile_builtin(JSContext *ctx, const char *name, const char *source, size_t length) {
    JSValue compiled = JS_Eval(ctx, source, length, name,
                               JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(compiled)) return NULL;
    JSModuleDef *module = JS_VALUE_GET_PTR(compiled);
    JS_FreeValue(ctx, compiled); /* QuickJS retains the module in its registry. */
    return module;
}

static JSModuleDef *load_http_module(JSContext *ctx, const char *name) {
    static const char script[] = {
#include "fetch_js.inc"
    };
    return compile_builtin(ctx, name, script, sizeof(script) - 1);
}

static JSModuleDef *load_ui_module(JSContext *ctx, const char *name) {
    static const char script[] = {
#include "app_components_js.inc"
    };
    return compile_builtin(ctx, name, script, sizeof(script) - 1);
}

static const struct {
    const char *name;
    const char *importer;
    JSModuleDef *(*load)(JSContext *, const char *);
} native_modules[] = {
    {"hello:http", NULL, load_http_module},
    {"hello:ui", NULL, load_ui_module},
    {"hello:process", NULL, load_app_process_module},
    {"hello:terminal", NULL, load_terminal_module},
    {"hello:internal/http", "hello:http", load_http_native},
};

static char *normalize_native_module(JSContext *ctx, const char *importer, const char *name, void *opaque) {
    for (size_t i = 0; i < sizeof(native_modules) / sizeof(*native_modules); i++) {
        if (!strcmp(native_modules[i].name, name) &&
            (!native_modules[i].importer || !strcmp(native_modules[i].importer, importer)))
            return js_strdup(ctx, name);
    }
    JS_ThrowReferenceError(ctx, "Module '%s' is not available", name);
    return NULL;
}

static JSModuleDef *load_native_module(JSContext *ctx, const char *name, void *opaque) {
    for (size_t i = 0; i < sizeof(native_modules) / sizeof(*native_modules); i++)
        if (!strcmp(native_modules[i].name, name)) return native_modules[i].load(ctx, name);
    JS_ThrowReferenceError(ctx, "Module '%s' is not available", name);
    return NULL;
}

int register_native_modules(JSContext *ctx) {
    JS_SetModuleLoaderFunc(JS_GetRuntime(ctx), normalize_native_module, load_native_module, NULL);
    /* Compatibility globals refer to the same exports, not a second implementation. */
    static const char bootstrap[] =
        "import { fetch, Headers } from 'hello:http';"
        "globalThis.fetch = fetch; globalThis.Headers = Headers;";
    JSValue result = JS_Eval(ctx, bootstrap, sizeof(bootstrap) - 1, "<native modules>", JS_EVAL_TYPE_MODULE);
    int ok = !JS_IsException(result);
    if (ok && JS_PromiseState(ctx, result) == JS_PROMISE_REJECTED) {
        JS_Throw(ctx, JS_PromiseResult(ctx, result));
        ok = 0;
    }
    JS_FreeValue(ctx, result);
    return ok;
}

void native_modules_pump(JSContext *ctx) {
    http_pump(ctx);
    JSContext *job_ctx;
    for (int i = 0; i < 32 && JS_IsJobPending(JS_GetRuntime(ctx)); i++) {
        if (JS_ExecutePendingJob(JS_GetRuntime(ctx), &job_ctx) < 0) {
            log_js_error(job_ctx);
            break;
        }
    }
}

void native_modules_close(JSContext *ctx) {
    fetch_abandon(ctx);
}
