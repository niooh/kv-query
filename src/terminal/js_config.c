/*
 * QuickJS bridge: evaluates config.js at runtime and extracts separator / KV_DATA.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quickjs.h"
#include "js_config.h"

#define DEFAULT_SEPARATOR " | "

/* Upper bound for the JS heap in bytes. Configs are small; this only guards
 * against runaway allocation in a malformed script. */
#define JS_MEMORY_LIMIT ((size_t)256 << 20)

static char *dup_bytes(const char *s, size_t n)
{
    char *p = (char *)malloc(n + 1);
    if (!p)
        return NULL;
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static int push_pair(ConfigData *cfg, char *k, char *v)
{
    if (cfg->count == cfg->cap) {
        size_t cap = cfg->cap ? cfg->cap * 2 : 32;
        KVPair *next = (KVPair *)realloc(cfg->entries, cap * sizeof(KVPair));
        if (!next)
            return -1;
        cfg->entries = next;
        cfg->cap = cap;
    }
    cfg->entries[cfg->count].k = k;
    cfg->entries[cfg->count].v = v;
    cfg->count++;
    return 0;
}

static void set_error(char *errbuf, size_t errbuf_size, const char *msg)
{
    if (errbuf_size == 0)
        return;
    snprintf(errbuf, errbuf_size, "%s", msg);
    errbuf[errbuf_size - 1] = '\0';
}

/* Write the exception message plus its stack trace when available.
 * Takes ownership of exc and frees it. */
static void format_exception(JSContext *ctx, JSValue exc, char *errbuf,
                             size_t errbuf_size, const char *fallback)
{
    const char *msg = JS_ToCString(ctx, exc);
    const char *stack = NULL;
    JSValue stack_val = JS_UNDEFINED;

    if (JS_IsObject(exc)) {
        stack_val = JS_GetPropertyStr(ctx, exc, "stack");
        if (JS_IsException(stack_val)) {
            JS_FreeValue(ctx, stack_val);
            stack_val = JS_UNDEFINED;
        } else if (JS_IsString(stack_val)) {
            stack = JS_ToCString(ctx, stack_val);
        }
    }
    if (errbuf_size > 0) {
        if (msg && stack && stack[0]) {
            size_t stack_len = strlen(stack);
            while (stack_len > 0 &&
                   (stack[stack_len - 1] == '\n' || stack[stack_len - 1] == '\r'))
                stack_len--;
            snprintf(errbuf, errbuf_size, "%s\n%.*s", msg, (int)stack_len, stack);
        } else if (msg) {
            snprintf(errbuf, errbuf_size, "%s", msg);
        } else if (stack) {
            snprintf(errbuf, errbuf_size, "%s", stack);
        } else {
            snprintf(errbuf, errbuf_size, "%s", fallback);
        }
        errbuf[errbuf_size - 1] = '\0';
    }
    if (msg)
        JS_FreeCString(ctx, msg);
    if (stack)
        JS_FreeCString(ctx, stack);
    JS_FreeValue(ctx, stack_val);
    JS_FreeValue(ctx, exc);
}

/* Return a newly allocated UTF-8 copy of a JS string value. */
static char *js_string_dup(JSContext *ctx, JSValueConst val)
{
    size_t len = 0;
    const char *s = JS_ToCStringLen(ctx, &len, val);
    char *copy;
    if (!s)
        return NULL;
    copy = dup_bytes(s, len);
    JS_FreeCString(ctx, s);
    return copy;
}

static int read_separator(JSContext *ctx, JSValueConst global, ConfigData *out,
                          char *errbuf, size_t errbuf_size)
{
    JSValue sep;
    size_t sep_len = 0;
    const char *s;
    char *custom;

    sep = JS_GetPropertyStr(ctx, global, "separator");
    if (JS_IsException(sep)) {
        format_exception(ctx, JS_GetException(ctx), errbuf, errbuf_size,
                         "invalid separator");
        return -1;
    }
    if (JS_IsUndefined(sep)) {
        JS_FreeValue(ctx, sep);
        return 0;
    }
    if (!JS_IsString(sep)) {
        set_error(errbuf, errbuf_size,
                  "separator must be a non-empty string");
        JS_FreeValue(ctx, sep);
        return -1;
    }
    s = JS_ToCStringLen(ctx, &sep_len, sep);
    if (!s || sep_len == 0) {
        if (s)
            JS_FreeCString(ctx, s);
        set_error(errbuf, errbuf_size,
                  "separator must be a non-empty string");
        JS_FreeValue(ctx, sep);
        return -1;
    }
    custom = dup_bytes(s, sep_len);
    JS_FreeCString(ctx, s);
    JS_FreeValue(ctx, sep);
    if (!custom) {
        set_error(errbuf, errbuf_size, "out of memory");
        return -1;
    }
    free(out->separator);
    out->separator = custom;
    return 0;
}

int js_config_eval(const char *source, size_t len, const char *filename,
                   ConfigData *out, char *errbuf, size_t errbuf_size)
{
    JSRuntime *rt;
    JSContext *ctx;
    JSValue ret, global, data, length_val;
    int32_t count, i;
    int status = -1;

    memset(out, 0, sizeof(*out));
    if (errbuf_size > 0)
        errbuf[0] = '\0';

    out->separator = dup_bytes(DEFAULT_SEPARATOR, strlen(DEFAULT_SEPARATOR));
    if (!out->separator) {
        set_error(errbuf, errbuf_size, "out of memory");
        return -1;
    }

    rt = JS_NewRuntime();
    if (!rt) {
        set_error(errbuf, errbuf_size, "cannot create JS runtime");
        goto cleanup;
    }
    JS_SetMemoryLimit(rt, JS_MEMORY_LIMIT);
    ctx = JS_NewContext(rt);
    if (!ctx) {
        JS_FreeRuntime(rt);
        set_error(errbuf, errbuf_size, "cannot create JS context");
        goto cleanup;
    }

    ret = JS_Eval(ctx, source, len, filename, JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(ret)) {
        format_exception(ctx, JS_GetException(ctx), errbuf, errbuf_size,
                         "config evaluation failed");
        goto cleanup_ctx;
    }
    JS_FreeValue(ctx, ret);

    global = JS_GetGlobalObject(ctx);
    if (read_separator(ctx, global, out, errbuf, errbuf_size) != 0) {
        JS_FreeValue(ctx, global);
        goto cleanup_ctx;
    }

    data = JS_GetPropertyStr(ctx, global, "KV_DATA");
    JS_FreeValue(ctx, global);
    if (JS_IsException(data)) {
        format_exception(ctx, JS_GetException(ctx), errbuf, errbuf_size,
                         "cannot read KV_DATA");
        goto cleanup_ctx;
    }
    if (!JS_IsArray(data)) {
        set_error(errbuf, errbuf_size,
                  "config must define KV_DATA as a flat [key1, value1, ...] array");
        JS_FreeValue(ctx, data);
        goto cleanup_ctx;
    }

    length_val = JS_GetPropertyStr(ctx, data, "length");
    if (JS_IsException(length_val) ||
        JS_ToInt32(ctx, &count, length_val) != 0) {
        if (JS_IsException(length_val)) {
            format_exception(ctx, JS_GetException(ctx), errbuf, errbuf_size,
                             "invalid KV_DATA.length");
        } else {
            set_error(errbuf, errbuf_size, "invalid KV_DATA.length");
        }
        JS_FreeValue(ctx, length_val);
        JS_FreeValue(ctx, data);
        goto cleanup_ctx;
    }
    JS_FreeValue(ctx, length_val);

    if (count < 0 || (count & 1) != 0) {
        set_error(errbuf, errbuf_size,
                  "KV_DATA.length must be even (alternating keys and values)");
        JS_FreeValue(ctx, data);
        goto cleanup_ctx;
    }

    for (i = 0; i < count; i += 2) {
        JSValue kv = JS_GetPropertyUint32(ctx, data, (uint32_t)i);
        JSValue vv = JS_GetPropertyUint32(ctx, data, (uint32_t)(i + 1));
        char *k = NULL, *v = NULL;

        if (JS_IsException(kv) || JS_IsException(vv)) {
            format_exception(ctx, JS_GetException(ctx), errbuf, errbuf_size,
                             "cannot read KV_DATA element");
            JS_FreeValue(ctx, kv);
            JS_FreeValue(ctx, vv);
            JS_FreeValue(ctx, data);
            goto cleanup_ctx;
        }
        if (!JS_IsString(kv) || !JS_IsString(vv)) {
            set_error(errbuf, errbuf_size,
                      "KV_DATA elements must be strings (flat key/value list)");
            JS_FreeValue(ctx, kv);
            JS_FreeValue(ctx, vv);
            JS_FreeValue(ctx, data);
            goto cleanup_ctx;
        }
        k = js_string_dup(ctx, kv);
        v = js_string_dup(ctx, vv);
        JS_FreeValue(ctx, kv);
        JS_FreeValue(ctx, vv);
        if (!k || !v || push_pair(out, k, v) != 0) {
            free(k);
            free(v);
            set_error(errbuf, errbuf_size, "out of memory");
            JS_FreeValue(ctx, data);
            goto cleanup_ctx;
        }
    }
    JS_FreeValue(ctx, data);

    status = 0;

cleanup_ctx:
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);

cleanup:
    if (status != 0)
        js_config_free(out);
    return status;
}

void js_config_free(ConfigData *cfg)
{
    size_t i;
    for (i = 0; i < cfg->count; i++) {
        free(cfg->entries[i].k);
        free(cfg->entries[i].v);
    }
    free(cfg->entries);
    free(cfg->separator);
    memset(cfg, 0, sizeof(*cfg));
}
