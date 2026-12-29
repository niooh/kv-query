/*
 * kv_query - portable runtime-configured key-value query CLI.
 *
 * Runtime files live next to the executable:
 * - config.js      JavaScript config evaluated by QuickJS at runtime
 * - index.cache    binary cache of entries and the inverted index
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <wchar.h>

#ifndef _WIN32
#include <unistd.h>
#endif

#ifdef _WIN32
#include <windows.h>
#endif

#ifdef __APPLE__
#include <limits.h>
#include <mach-o/dyld.h>
#endif

#include "js_config.h"

/* Build scripts inject package.json's version via -DKV_QUERY_VERSION when
 * Node is available; 0.0.0 marks a build without version injection. */
#ifndef KV_QUERY_VERSION
#define KV_QUERY_VERSION "0.0.0"
#endif

#define CACHE_MAGIC "KVQIDX01"
#define CACHE_VERSION 1u
#define PATH_CAP 4096

#define COLOR_BLUE "\x1b[34m"
#define COLOR_RESET "\x1b[0m"
#define echo(...) do { printf(__VA_ARGS__); putchar('\n'); } while (0)

typedef struct {
    char *k;
    char *v;
} Entry;

typedef struct {
    char *kw;
    uint32_t *ids;
    size_t n;
    size_t cap;
} Keyword;

typedef struct {
    Entry *entries;
    size_t entry_count;
    size_t entry_cap;
    Keyword *kws;
    size_t kw_count;
    size_t kw_cap;
    char *separator;
    uint64_t config_hash;
} Index;

typedef struct {
    uint32_t *data;
    size_t n;
    size_t cap;
} IdVec;

typedef struct {
    const char *flag;
    int strict;
    int and_mode;
    const char *desc;
} ModeDef;

static const ModeDef MODES[] = {
    {"-s",  1, 0, "Strict match (OR)"},
    {"-sa", 1, 1, "Strict match (AND)"},
    {"-c",  0, 0, "Contains match (OR)"},
    {"-ca", 0, 1, "Contains match (AND)"},
};
#define MODE_COUNT (sizeof(MODES) / sizeof(MODES[0]))

/* portable paths and file I/O */

static void enable_ansi(void)
{
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode))
        SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
#endif
}

static int exe_dir(char *out, size_t cap)
{
#ifdef _WIN32
    wchar_t wpath[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, wpath, MAX_PATH);
    int len;
    char *slash;
    if (n == 0 || n >= MAX_PATH)
        return -1;
    len = WideCharToMultiByte(CP_UTF8, 0, wpath, (int)n, out, (int)cap,
                              NULL, NULL);
    if (len <= 0 || (size_t)len >= cap)
        return -1;
    out[len] = '\0';
    slash = strrchr(out, '\\');
    if (slash)
        *slash = '\0';
    return 0;
#elif defined(__APPLE__)
    char raw[PATH_MAX];
    char resolved[PATH_MAX];
    uint32_t size = (uint32_t)sizeof(raw);
    char *slash;
    if (_NSGetExecutablePath(raw, &size) != 0)
        return -1;
    if (!realpath(raw, resolved))
        return -1;
    if (strlen(resolved) >= cap)
        return -1;
    strcpy(out, resolved);
    slash = strrchr(out, '/');
    if (slash)
        *slash = '\0';
    return 0;
#else
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    char *slash;
    if (n <= 0)
        return -1;
    out[n] = '\0';
    slash = strrchr(out, '/');
    if (slash)
        *slash = '\0';
    return 0;
#endif
}

#ifdef _WIN32
static wchar_t *utf8_to_wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0)
        return NULL;
    w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (!w)
        return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

static FILE *portable_fopen(const char *path, const char *mode)
{
    wchar_t *wp = utf8_to_wide(path);
    wchar_t *wm = utf8_to_wide(mode);
    FILE *f = NULL;
    if (wp && wm)
        f = _wfopen(wp, wm);
    free(wp);
    free(wm);
    return f;
}

static int portable_rename(const char *from, const char *to)
{
    wchar_t *wf = utf8_to_wide(from);
    wchar_t *wt = utf8_to_wide(to);
    int r = -1;
    if (wf && wt)
        r = MoveFileExW(wf, wt,
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
                ? 0 : -1;
    free(wf);
    free(wt);
    return r;
}

static void portable_remove(const char *path)
{
    wchar_t *wp = utf8_to_wide(path);
    if (wp)
        _wremove(wp);
    free(wp);
}
#else
static FILE *portable_fopen(const char *path, const char *mode)
{
    return fopen(path, mode);
}

static int portable_rename(const char *from, const char *to)
{
    return rename(from, to);
}

static void portable_remove(const char *path)
{
    remove(path);
}
#endif

static int join_path(char *out, size_t cap, const char *dir, const char *name)
{
    int n = snprintf(out, cap, "%s/%s", dir, name);
    return (n > 0 && (size_t)n < cap) ? 0 : -1;
}

static uint64_t fnv1a64(const char *buf, size_t len)
{
    uint64_t h = 14695981039346656037ULL;
    size_t i;
    for (i = 0; i < len; i++) {
        h ^= (unsigned char)buf[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static int read_all_bytes(const char *path, char **out, size_t *out_len,
                          uint64_t *out_hash)
{
    FILE *f = portable_fopen(path, "rb");
    size_t cap = 4096;
    size_t len = 0;
    char *buf;

    if (!f)
        return -1;
    buf = (char *)malloc(cap);
    if (!buf) {
        fclose(f);
        return -1;
    }
    for (;;) {
        size_t got;
        if (len == cap) {
            char *next;
            if (cap > (1u << 28)) {
                free(buf);
                fclose(f);
                return -1;
            }
            cap *= 2;
            next = (char *)realloc(buf, cap);
            if (!next) {
                free(buf);
                fclose(f);
                return -1;
            }
            buf = next;
        }
        got = fread(buf + len, 1, cap - len, f);
        len += got;
        if (got == 0) {
            if (ferror(f)) {
                free(buf);
                fclose(f);
                return -1;
            }
            break;
        }
    }
    fclose(f);
    buf[len] = '\0';
    *out = buf;
    *out_len = len;
    if (out_hash)
        *out_hash = fnv1a64(buf, len);
    return 0;
}

/* little-endian binary cache */

static void put_u32(char *p, uint32_t v)
{
    p[0] = (char)(v & 0xff);
    p[1] = (char)((v >> 8) & 0xff);
    p[2] = (char)((v >> 16) & 0xff);
    p[3] = (char)((v >> 24) & 0xff);
}

static void put_u64(char *p, uint64_t v)
{
    int i;
    for (i = 0; i < 8; i++)
        p[i] = (char)((v >> (8 * i)) & 0xff);
}

static uint32_t get_u32(const char *p)
{
    return (uint32_t)(unsigned char)p[0] |
           ((uint32_t)(unsigned char)p[1] << 8) |
           ((uint32_t)(unsigned char)p[2] << 16) |
           ((uint32_t)(unsigned char)p[3] << 24);
}

static uint64_t get_u64(const char *p)
{
    uint64_t v = 0;
    int i;
    for (i = 0; i < 8; i++)
        v |= (uint64_t)(unsigned char)p[i] << (8 * i);
    return v;
}

/* Append raw bytes to a dynamically growing buffer. */
static int buf_append(char **buf, size_t *len, size_t *cap,
                      const void *data, size_t n)
{
    if (*len + n > *cap) {
        size_t next_cap = *cap ? *cap * 2 : 4096;
        char *next;
        while (next_cap < *len + n)
            next_cap *= 2;
        next = (char *)realloc(*buf, next_cap);
        if (!next)
            return -1;
        *buf = next;
        *cap = next_cap;
    }
    memcpy(*buf + *len, data, n);
    *len += n;
    return 0;
}

static int index_save_cache(const char *cache_path, const char *tmp_path,
                            const Index *idx)
{
    char hdr[20];
    char field[4];
    char *buf = NULL;
    size_t len = 0, cap = 0;
    size_t i, j;
    FILE *f;
    int ok = 0;

    memcpy(hdr, CACHE_MAGIC, 8);
    put_u32(hdr + 8, CACHE_VERSION);
    put_u64(hdr + 12, idx->config_hash);
    if (buf_append(&buf, &len, &cap, hdr, sizeof(hdr)) != 0)
        return -1;

    put_u32(field, (uint32_t)strlen(idx->separator));
    if (buf_append(&buf, &len, &cap, field, 4) != 0 ||
        buf_append(&buf, &len, &cap, idx->separator,
                   strlen(idx->separator)) != 0)
        goto done;

    put_u32(field, (uint32_t)idx->entry_count);
    if (buf_append(&buf, &len, &cap, field, 4) != 0)
        goto done;

    for (i = 0; i < idx->entry_count; i++) {
        const Entry *e = &idx->entries[i];
        put_u32(field, (uint32_t)strlen(e->k));
        if (buf_append(&buf, &len, &cap, field, 4) != 0 ||
            buf_append(&buf, &len, &cap, e->k, strlen(e->k)) != 0)
            goto done;
        put_u32(field, (uint32_t)strlen(e->v));
        if (buf_append(&buf, &len, &cap, field, 4) != 0 ||
            buf_append(&buf, &len, &cap, e->v, strlen(e->v)) != 0)
            goto done;
    }

    put_u32(field, (uint32_t)idx->kw_count);
    if (buf_append(&buf, &len, &cap, field, 4) != 0)
        goto done;

    for (i = 0; i < idx->kw_count; i++) {
        const Keyword *kw = &idx->kws[i];
        put_u32(field, (uint32_t)strlen(kw->kw));
        if (buf_append(&buf, &len, &cap, field, 4) != 0 ||
            buf_append(&buf, &len, &cap, kw->kw, strlen(kw->kw)) != 0)
            goto done;
        put_u32(field, (uint32_t)kw->n);
        if (buf_append(&buf, &len, &cap, field, 4) != 0)
            goto done;
        for (j = 0; j < kw->n; j++) {
            put_u32(field, kw->ids[j]);
            if (buf_append(&buf, &len, &cap, field, 4) != 0)
                goto done;
        }
    }

    f = portable_fopen(tmp_path, "wb");
    if (!f)
        goto done;
    ok = (fwrite(buf, 1, len, f) == len);
    if (fclose(f) != 0)
        ok = 0;
    if (ok && portable_rename(tmp_path, cache_path) != 0)
        ok = 0;
    if (!ok)
        portable_remove(tmp_path);

done:
    free(buf);
    return ok ? 0 : -1;
}

static void index_free(Index *idx);

static int index_load_cache(const char *cache_path, uint64_t hash, Index *idx)
{
    char *buf = NULL;
    size_t len = 0, pos = 0;
    uint32_t sep_len, entry_count, kw_count;
    size_t i, j;
    int ok = 0;

    if (read_all_bytes(cache_path, &buf, &len, NULL) != 0)
        return 0;
    if (len < 20 || memcmp(buf, CACHE_MAGIC, 8) != 0 ||
        get_u32(buf + 8) != CACHE_VERSION || get_u64(buf + 12) != hash)
        goto done;
    pos = 20;

    if (pos + 4 > len)
        goto done;
    sep_len = get_u32(buf + pos);
    pos += 4;
    /* Reject absurd sizes before allocating. */
    if (sep_len == 0 || sep_len > 1024 || pos + sep_len > len)
        goto done;
    idx->separator = (char *)malloc(sep_len + 1);
    if (!idx->separator)
        goto done;
    memcpy(idx->separator, buf + pos, sep_len);
    idx->separator[sep_len] = '\0';
    pos += sep_len;

    if (pos + 4 > len)
        goto done;
    entry_count = get_u32(buf + pos);
    pos += 4;
    if (entry_count > len / 8)
        goto done;
    idx->entries = (Entry *)calloc(entry_count ? entry_count : 1, sizeof(Entry));
    if (!idx->entries)
        goto done;
    idx->entry_count = entry_count;
    idx->entry_cap = entry_count;

    for (i = 0; i < entry_count; i++) {
        uint32_t klen, vlen;
        if (pos + 4 > len)
            goto done;
        klen = get_u32(buf + pos);
        pos += 4;
        if (klen > len - pos)
            goto done;
        idx->entries[i].k = (char *)malloc(klen + 1);
        if (!idx->entries[i].k)
            goto done;
        memcpy(idx->entries[i].k, buf + pos, klen);
        idx->entries[i].k[klen] = '\0';
        pos += klen;

        if (pos + 4 > len)
            goto done;
        vlen = get_u32(buf + pos);
        pos += 4;
        if (vlen > len - pos)
            goto done;
        idx->entries[i].v = (char *)malloc(vlen + 1);
        if (!idx->entries[i].v)
            goto done;
        memcpy(idx->entries[i].v, buf + pos, vlen);
        idx->entries[i].v[vlen] = '\0';
        pos += vlen;
    }

    if (pos + 4 > len)
        goto done;
    kw_count = get_u32(buf + pos);
    pos += 4;
    if (kw_count > len / 8)
        goto done;
    idx->kws = (Keyword *)calloc(kw_count ? kw_count : 1, sizeof(Keyword));
    if (!idx->kws)
        goto done;
    idx->kw_count = kw_count;
    idx->kw_cap = kw_count;

    for (i = 0; i < kw_count; i++) {
        uint32_t kwlen, id_count;
        Keyword *kw = &idx->kws[i];
        if (pos + 4 > len)
            goto done;
        kwlen = get_u32(buf + pos);
        pos += 4;
        if (kwlen == 0 || kwlen > len - pos)
            goto done;
        kw->kw = (char *)malloc(kwlen + 1);
        if (!kw->kw)
            goto done;
        memcpy(kw->kw, buf + pos, kwlen);
        kw->kw[kwlen] = '\0';
        pos += kwlen;

        if (pos + 4 > len)
            goto done;
        id_count = get_u32(buf + pos);
        pos += 4;
        if (id_count > entry_count ||
            (size_t)id_count > (len - pos) / 4)
            goto done;
        kw->n = id_count;
        kw->cap = id_count;
        kw->ids = (uint32_t *)malloc((id_count ? id_count : 1) * sizeof(uint32_t));
        if (!kw->ids)
            goto done;
        for (j = 0; j < id_count; j++) {
            uint32_t id = get_u32(buf + pos);
            pos += 4;
            if (id >= entry_count)
                goto done;
            kw->ids[j] = id;
        }
    }

    ok = (pos == len);

done:
    free(buf);
    if (!ok)
        index_free(idx);
    return ok;
}

/* index construction */
static void index_free(Index *idx)
{
    size_t i;
    for (i = 0; i < idx->entry_count; i++) {
        free(idx->entries[i].k);
        free(idx->entries[i].v);
    }
    for (i = 0; i < idx->kw_count; i++) {
        free(idx->kws[i].kw);
        free(idx->kws[i].ids);
    }
    free(idx->entries);
    free(idx->kws);
    free(idx->separator);
    memset(idx, 0, sizeof(*idx));
}

static char *str_dup(const char *s)
{
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (p)
        memcpy(p, s, n + 1);
    return p;
}

static int cmp_str_ptr(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static size_t find_kw(const Index *idx, const char *kw)
{
    size_t lo = 0, hi = idx->kw_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = strcmp(idx->kws[mid].kw, kw);
        if (c < 0)
            lo = mid + 1;
        else if (c > 0)
            hi = mid;
        else
            return mid;
    }
    return idx->kw_count;
}

static int kw_push_id(Keyword *kw, uint32_t id)
{
    if (kw->n == kw->cap) {
        size_t cap = kw->cap ? kw->cap * 2 : 4;
        uint32_t *next = (uint32_t *)realloc(kw->ids, cap * sizeof(uint32_t));
        if (!next)
            return -1;
        kw->ids = next;
        kw->cap = cap;
    }
    kw->ids[kw->n++] = id;
    return 0;
}

/* Split key by separator, calling cb for each non-empty tag. */
static void for_each_tag(const char *key, const char *sep,
                         void (*cb)(const char *tag, size_t len, void *ctx),
                         void *ctx)
{
    size_t sep_len = strlen(sep);
    const char *p = key;
    while (*p) {
        const char *hit = strstr(p, sep);
        size_t tag_len = hit ? (size_t)(hit - p) : strlen(p);
        if (tag_len > 0)
            cb(p, tag_len, ctx);
        if (!hit)
            break;
        p = hit + sep_len;
    }
}

typedef struct {
    char **items;
    size_t n;
    size_t cap;
} StrVec;

static void strvec_push(StrVec *v, const char *s, size_t len)
{
    if (v->n == v->cap) {
        size_t cap = v->cap ? v->cap * 2 : 32;
        char **next = (char **)realloc(v->items, cap * sizeof(char *));
        if (!next)
            return;
        v->items = next;
        v->cap = cap;
    }
    v->items[v->n] = (char *)malloc(len + 1);
    if (!v->items[v->n])
        return;
    memcpy(v->items[v->n], s, len);
    v->items[v->n][len] = '\0';
    v->n++;
}

static void collect_tag_cb(const char *tag, size_t len, void *ctx)
{
    strvec_push((StrVec *)ctx, tag, len);
}

typedef struct {
    const Index *idx;
    uint32_t entry_id;
} FillCtx;

static void fill_tag_cb(const char *tag, size_t len, void *ctx)
{
    FillCtx *fc = (FillCtx *)ctx;
    char stack_kw[256];
    char *kw = stack_kw;
    size_t pos;

    if (len >= sizeof(stack_kw)) {
        kw = (char *)malloc(len + 1);
        if (!kw)
            return;
    }
    memcpy(kw, tag, len);
    kw[len] = '\0';
    pos = find_kw(fc->idx, kw);
    if (pos < fc->idx->kw_count)
        kw_push_id((Keyword *)&fc->idx->kws[pos], fc->entry_id);
    if (kw != stack_kw)
        free(kw);
}

static int index_build(Index *idx, const ConfigData *cfg, uint64_t hash)
{
    StrVec tags = {NULL, 0, 0};
    size_t i;

    memset(idx, 0, sizeof(*idx));
    idx->separator = str_dup(cfg->separator);
    idx->config_hash = hash;
    if (!idx->separator)
        return -1;

    idx->entry_count = cfg->count;
    idx->entry_cap = cfg->count;
    idx->entries = (Entry *)calloc(cfg->count ? cfg->count : 1, sizeof(Entry));
    if (!idx->entries)
        return -1;
    for (i = 0; i < cfg->count; i++) {
        idx->entries[i].k = str_dup(cfg->entries[i].k);
        idx->entries[i].v = str_dup(cfg->entries[i].v);
        if (!idx->entries[i].k || !idx->entries[i].v)
            return -1;
        for_each_tag(idx->entries[i].k, idx->separator, collect_tag_cb, &tags);
    }

    if (tags.n > 0)
        qsort(tags.items, tags.n, sizeof(char *), cmp_str_ptr);

    idx->kw_count = 0;
    idx->kw_cap = tags.n;
    idx->kws = (Keyword *)calloc(tags.n ? tags.n : 1, sizeof(Keyword));
    if (!idx->kws)
        return -1;
    for (i = 0; i < tags.n; i++) {
        if (idx->kw_count > 0 &&
            strcmp(idx->kws[idx->kw_count - 1].kw, tags.items[i]) == 0) {
            free(tags.items[i]);
            continue;
        }
        idx->kws[idx->kw_count].kw = tags.items[i];
        idx->kw_count++;
    }
    free(tags.items);

    for (i = 0; i < idx->entry_count; i++) {
        FillCtx fc = {idx, (uint32_t)i};
        for_each_tag(idx->entries[i].k, idx->separator, fill_tag_cb, &fc);
    }
    /* Entries are visited in ascending order, so every id list is sorted. */
    return 0;
}

/* query engine */

static int vec_push(IdVec *v, uint32_t id)
{
    if (v->n == v->cap) {
        size_t cap = v->cap ? v->cap * 2 : 8;
        uint32_t *next = (uint32_t *)realloc(v->data, cap * sizeof(uint32_t));
        if (!next)
            return -1;
        v->data = next;
        v->cap = cap;
    }
    v->data[v->n++] = id;
    return 0;
}

static int vec_union(IdVec *a, const uint32_t *b, size_t bn)
{
    size_t i = 0, j = 0;
    IdVec out = {NULL, 0, 0};

    while (i < a->n && j < bn) {
        if (a->data[i] < b[j]) {
            if (vec_push(&out, a->data[i++]) != 0)
                goto fail;
        } else if (a->data[i] > b[j]) {
            if (vec_push(&out, b[j++]) != 0)
                goto fail;
        } else {
            if (vec_push(&out, a->data[i++]) != 0)
                goto fail;
            j++;
        }
    }
    while (i < a->n) {
        if (vec_push(&out, a->data[i++]) != 0)
            goto fail;
    }
    while (j < bn) {
        if (vec_push(&out, b[j++]) != 0)
            goto fail;
    }
    free(a->data);
    *a = out;
    return 0;

fail:
    free(out.data);
    return -1;
}

static int vec_intersect(IdVec *a, const uint32_t *b, size_t bn)
{
    size_t i = 0, j = 0;
    IdVec out = {NULL, 0, 0};

    while (i < a->n && j < bn) {
        if (a->data[i] < b[j])
            i++;
        else if (a->data[i] > b[j])
            j++;
        else {
            if (vec_push(&out, a->data[i++]) != 0)
                goto fail;
            j++;
        }
    }
    free(a->data);
    *a = out;
    return 0;

fail:
    free(out.data);
    return -1;
}

static int term_ids(const Index *idx, const char *term, int strict, IdVec *out)
{
    size_t i;
    memset(out, 0, sizeof(*out));

    if (strict) {
        size_t pos = find_kw(idx, term);
        if (pos < idx->kw_count) {
            out->data = (uint32_t *)malloc(idx->kws[pos].n * sizeof(uint32_t));
            if (!out->data)
                return -1;
            memcpy(out->data, idx->kws[pos].ids,
                   idx->kws[pos].n * sizeof(uint32_t));
            out->n = idx->kws[pos].n;
            out->cap = out->n;
        }
        return 0;
    }

    for (i = 0; i < idx->kw_count; i++) {
        if (strstr(idx->kws[i].kw, term) != NULL) {
            if (vec_union(out, idx->kws[i].ids, idx->kws[i].n) != 0) {
                free(out->data);
                memset(out, 0, sizeof(*out));
                return -1;
            }
        }
    }
    return 0;
}

static int run_query(const Index *idx, const ModeDef *m, char **terms,
                     int term_count, IdVec *out)
{
    int i;
    memset(out, 0, sizeof(*out));
    for (i = 0; i < term_count; i++) {
        IdVec group;
        if (term_ids(idx, terms[i], m->strict, &group) != 0)
            return -1;
        if (i == 0) {
            *out = group;
        } else {
            int err = m->and_mode
                ? vec_intersect(out, group.data, group.n)
                : vec_union(out, group.data, group.n);
            free(group.data);
            if (err != 0)
                return -1;
        }
    }
    return 0;
}

/* output */

static void format_entry(const Entry *e, char *out, size_t cap)
{
    snprintf(out, cap, "%s%s%s  %s", COLOR_BLUE, e->k, COLOR_RESET, e->v);
}

static void print_results(const Index *idx, const IdVec *ids)
{
    size_t i;
    char line[8192];
    if (ids->n == 0) {
        echo("  No matches.");
        return;
    }
    for (i = 0; i < ids->n; i++) {
        format_entry(&idx->entries[ids->data[i]], line, sizeof(line));
        echo("  %s", line);
    }
}

static int select_result(const Index *idx, const IdVec *ids, size_t *chosen)
{
    size_t i;
    char line[8192];
    char input[128];
    long choice;

    for (i = 0; i < ids->n; i++) {
        format_entry(&idx->entries[ids->data[i]], line, sizeof(line));
        fprintf(stderr, "  %zu %s\n", i + 1, line);
    }
    fprintf(stderr, "\nSelect (1-%zu): ", ids->n);
    fflush(stderr);
    if (!fgets(input, sizeof(input), stdin))
        return -1;
    choice = strtol(input, NULL, 10);
    if (choice < 1 || (uint64_t)choice > ids->n) {
        fprintf(stderr, "Invalid selection.\n");
        return -1;
    }
    *chosen = (size_t)(choice - 1);
    return 0;
}

static void osc52_copy(const char *text)
{
    static const char b64[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *p = (const unsigned char *)text;
    size_t len = strlen(text);
    size_t i;

    fputs("\x1b]52;c;", stdout);
    for (i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16;
        if (i + 1 < len)
            v |= (uint32_t)p[i + 1] << 8;
        if (i + 2 < len)
            v |= (uint32_t)p[i + 2];
        putchar(b64[(v >> 18) & 63]);
        putchar(b64[(v >> 12) & 63]);
        putchar(i + 1 < len ? b64[(v >> 6) & 63] : '=');
        putchar(i + 2 < len ? b64[v & 63] : '=');
    }
    fputs("\x07", stdout);
    fflush(stdout);
}

static void handle_copy_results(const Index *idx, const IdVec *ids)
{
    size_t chosen = 0;
    char line[8192];

    if (ids->n == 0) {
        echo("  No matches.");
        return;
    }
    if (ids->n == 1) {
        format_entry(&idx->entries[ids->data[0]], line, sizeof(line));
        echo("  %s", line);
    } else if (select_result(idx, ids, &chosen) != 0) {
        exit(1);
    }
    osc52_copy(idx->entries[ids->data[chosen]].v);
    fprintf(stderr, "Copied.\n");
}

static const ModeDef *parse_mode(const char *flag)
{
    size_t i;
    for (i = 0; i < MODE_COUNT; i++) {
        if (strcmp(MODES[i].flag, flag) == 0)
            return &MODES[i];
    }
    fprintf(stderr, "Unknown mode: %s\n", flag);
    return NULL;
}

static void print_mode_usage(void)
{
    size_t i;
    fprintf(stderr, "Usage: kv_query c <mode> [terms]\n<mode>:\n");
    for (i = 0; i < MODE_COUNT; i++)
        fprintf(stderr, "  %s  %s\n", MODES[i].flag, MODES[i].desc);
}

static void print_option(const char *opt, const char *desc)
{
    int pad = 16 - (int)strlen(opt);

    if (pad < 1) pad = 1;

    printf("  %s%s%s%*s%s\n", COLOR_BLUE, opt, COLOR_RESET, pad, "", desc);
}

static void print_help(void)
{
    size_t i;
    char opt[64];

    echo("Usage: kv_query %s<command>%s [options] [terms]", COLOR_BLUE,
         COLOR_RESET);
    putchar('\n');

    echo("Commands:");
    print_option("ls", "List all entries");
    for (i = 0; i < MODE_COUNT; i++) {
        snprintf(opt, sizeof opt, "%s ...", MODES[i].flag);
        print_option(opt, MODES[i].desc);
    }
    print_option("c <mode> ...", "Query + copy via OSC 52");
    print_option("-h", "Show help");
    putchar('\n');

    echo("Runtime options:");
    print_option("--no-cache", "Ignore index.cache for this run");
    print_option("--version", "Show version");
    putchar('\n');

    echo("Config and cache are read from the executable's own directory.");
}

int main(int argc, char **argv)
{
    char dir[PATH_CAP], config_path[PATH_CAP], cache_path[PATH_CAP],
         tmp_path[PATH_CAP];
    char *config_src = NULL;
    size_t config_len = 0;
    uint64_t config_hash = 0;
    Index idx;
    int use_cache = 1, loaded = 0;
    int argi = 1;

    enable_ansi();

    /* Help and version work even before config is loaded. */
    for (argi = 1; argi < argc; argi++) {
        if (strcmp(argv[argi], "-h") == 0 ||
            strcmp(argv[argi], "help") == 0) {
            print_help();
            return 0;
        }
        if (strcmp(argv[argi], "--version") == 0) {
            echo("kv_query " KV_QUERY_VERSION);
            return 0;
        }
    }

    if (exe_dir(dir, sizeof(dir)) != 0) {
        fprintf(stderr, "cannot resolve executable directory\n");
        return 1;
    }
    if (join_path(config_path, sizeof(config_path), dir, "config.js") != 0 ||
        join_path(cache_path, sizeof(cache_path), dir, "index.cache") != 0 ||
        join_path(tmp_path, sizeof(tmp_path), dir, "index.cache.tmp") != 0) {
        fprintf(stderr, "path too long\n");
        return 1;
    }

    argi = 1;
    while (argi < argc && strncmp(argv[argi], "--", 2) == 0) {
        if (strcmp(argv[argi], "--no-cache") == 0)
            use_cache = 0;
        else {
            fprintf(stderr, "Unknown option: %s\n", argv[argi]);
            return 1;
        }
        argi++;
    }

    if (read_all_bytes(config_path, &config_src, &config_len,
                       &config_hash) != 0) {
        fprintf(stderr, "cannot read config: %s\n", config_path);
        return 1;
    }

    memset(&idx, 0, sizeof(idx));
    if (use_cache)
        loaded = index_load_cache(cache_path, config_hash, &idx);

    if (!loaded) {
        ConfigData cfg;
        char err[1024];

        if (js_config_eval(config_src, config_len, config_path,
                           &cfg, err, sizeof(err)) != 0) {
            fprintf(stderr, "config error: %s\n", err);
            free(config_src);
            return 1;
        }
        if (index_build(&idx, &cfg, config_hash) != 0) {
            fprintf(stderr, "out of memory while building index\n");
            js_config_free(&cfg);
            index_free(&idx);
            free(config_src);
            return 1;
        }
        js_config_free(&cfg);
        if (use_cache && index_save_cache(cache_path, tmp_path, &idx) != 0)
            fprintf(stderr, "warning: cannot write cache: %s\n", cache_path);
    }
    free(config_src);

    if (argi >= argc) {
        print_help();
        index_free(&idx);
        return 0;
    }

    if (strcmp(argv[argi], "ls") == 0) {
        IdVec all = {NULL, 0, 0};
        size_t i;
        all.data = (uint32_t *)malloc((idx.entry_count ? idx.entry_count : 1)
                                      * sizeof(uint32_t));
        if (!all.data) {
            index_free(&idx);
            return 1;
        }
        for (i = 0; i < idx.entry_count; i++)
            all.data[i] = (uint32_t)i;
        all.n = idx.entry_count;
        print_results(&idx, &all);
        free(all.data);
    } else if (strcmp(argv[argi], "c") == 0) {
        const ModeDef *m;
        IdVec ids;
        if (argi + 1 >= argc) {
            print_mode_usage();
            index_free(&idx);
            return 1;
        }
        m = parse_mode(argv[argi + 1]);
        if (!m) {
            index_free(&idx);
            return 1;
        }
        if (run_query(&idx, m, argv + argi + 2, argc - argi - 2, &ids) != 0) {
            fprintf(stderr, "out of memory\n");
            index_free(&idx);
            return 1;
        }
        handle_copy_results(&idx, &ids);
        free(ids.data);
    } else {
        const ModeDef *m = parse_mode(argv[argi]);
        IdVec ids;
        if (!m) {
            index_free(&idx);
            return 1;
        }
        if (run_query(&idx, m, argv + argi + 1, argc - argi - 1, &ids) != 0) {
            fprintf(stderr, "out of memory\n");
            index_free(&idx);
            return 1;
        }
        print_results(&idx, &ids);
        free(ids.data);
    }

    index_free(&idx);
    return 0;
}
