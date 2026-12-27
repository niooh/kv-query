#ifndef KV_JS_CONFIG_H
#define KV_JS_CONFIG_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    char *k;
    char *v;
} KVPair;

typedef struct {
    char *separator;
    KVPair *entries;
    size_t count;
    size_t cap;
} ConfigData;

/* Evaluate a JavaScript config with QuickJS and extract separator / KV_DATA.
 * Returns 0 on success, -1 on failure with a diagnostic in errbuf. */
int js_config_eval(const char *source, size_t len, const char *filename,
                   ConfigData *out, char *errbuf, size_t errbuf_size);

void js_config_free(ConfigData *cfg);

#endif
