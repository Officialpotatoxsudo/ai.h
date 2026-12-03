/*
 * ai.h - a single-header AI runtime for C. OpenAI-compatible.
 *
 *   #define AI_IMPLEMENTATION      // in exactly one .c file
 *   #include "ai.h"
 *
 *   ai_ask("Explain pointers.");     // cached prompt -> text
 *   ai_calc("2*(3+4)");              // local, no network
 *   ai_do("multiply 128 by 4");      // model picks a registered C tool
 *   ai_run("add 2 and 3, triple it");// multi-step tool loop -> text
 *   ai_ask_stream("Tell me a story", on_delta, ud);  // token callback
 *   ai_conv_new(NULL);               // conversation with history
 *
 * Config:       set AI_API_KEY (or use a local server like Ollama), then ai_ask()
 * Full control: ai_config cfg; ai_config_default(&cfg); ...; ai_open(&cfg)
 *
 * No third-party headers. HTTPS uses the system `curl` binary; link with -lm.
 * Define AI_USE_LIBCURL before the implementation to use libcurl directly.
 * Responses are cached in .ai-cache/. MIT licensed.
 */
#ifndef AI_H
#define AI_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AI_VERSION "0.2.0"

/*
 * Defaults (override at compile time via -DAI_DEFAULT_*="..." or at runtime
 * via AI_BASE_URL / AI_API_KEY / OPENAI_API_KEY / AI_MODEL).
 * AI_DEFAULT_API_KEY defaults to empty; local endpoints need no key.
 */
#ifndef AI_DEFAULT_BASE_URL
#define AI_DEFAULT_BASE_URL "https://api.groq.com/openai/v1"
#endif
#ifndef AI_DEFAULT_API_KEY
#define AI_DEFAULT_API_KEY ""
#endif
#ifndef AI_DEFAULT_MODEL
#define AI_DEFAULT_MODEL "qwen/qwen3.8-27b"
#endif
#ifndef AI_GEMINI_BASE_URL
#define AI_GEMINI_BASE_URL "https://generativelanguage.googleapis.com/v1beta/openai"
#endif
#ifndef AI_GEMINI_MODEL
#define AI_GEMINI_MODEL "gemini-2.5-flash"
#endif

typedef enum {
    AI_OK = 0,
    AI_ERR = -1,
    AI_ERR_CONFIG = -2,
    AI_ERR_NET = -3,
    AI_ERR_HTTP = -4,
    AI_ERR_PARSE = -5,
    AI_ERR_API = -6,
    AI_ERR_TOOL = -7,
    AI_ERR_NOMEM = -8,
    AI_ERR_AUTH = -9,
    AI_ERR_RATE = -10,
    AI_ERR_TIMEOUT = -11,
    AI_ERR_CANCEL = -12
} ai_status;

typedef struct ai ai_t;

typedef struct {
    const char *base_url;   /* NULL: AI_BASE_URL, else AI_DEFAULT_BASE_URL */
    const char *api_key;    /* NULL: AI_API_KEY / OPENAI_API_KEY, else default */
    const char *model;      /* NULL: AI_MODEL, else AI_DEFAULT_MODEL */
    const char *system;     /* NULL: built-in prompt */
    double temperature;     /* 0 */
    int max_tokens;         /* 4096 */
    int timeout_ms;         /* 30000 */
    int retries;            /* 2 retries on 429/5xx/network */
    int cache;              /* 1 on, 0 off */
    const char *cache_dir;  /* NULL: AI_CACHE_DIR, else .ai-cache */
    int cache_ttl;          /* seconds before a disk entry expires; 0 = never */
    int json_mode;          /* ask the API for a JSON object */
} ai_config;

void ai_config_default(ai_config *c);

/* Lifecycle. A handle is not thread-safe; use one per thread. */
ai_t *ai_open(const ai_config *c);   /* NULL config = environment */
void ai_close(ai_t *h);
ai_t *ai_default(void);              /* lazy global handle, math tools loaded */
void ai_shutdown(void);

/* Prompt -> text. Cached unless fresh. Returned string is ai_free()d. */
char *ai_ask(const char *prompt);
char *ai_ask_fresh(const char *prompt);
char *ai_ask_h(ai_t *h, const char *prompt, int fresh);
char *ai_askf(const char *fmt, ...);
char *ai_askf_h(ai_t *h, const char *fmt, ...);
int ai_say(const char *prompt);
int ai_sayf(const char *fmt, ...);

typedef struct { const char *role; const char *content; } ai_msg;
char *ai_chat(ai_t *h, const ai_msg *msgs, size_t n);

/*
 * Streaming. The callback receives each text delta as it arrives; return 0 to
 * keep going, nonzero to stop. The full text is returned (and cached) too.
 * Set cb to NULL to just collect without callbacks.
 */
typedef int (*ai_stream_cb)(const char *delta, void *userdata);
char *ai_ask_stream(const char *prompt, ai_stream_cb cb, void *ud);
char *ai_ask_stream_h(ai_t *h, const char *prompt, ai_stream_cb cb, void *ud);
char *ai_chat_stream(ai_t *h, const ai_msg *msgs, size_t n, ai_stream_cb cb, void *ud);

/* Local math: 2*(3+4), sqrt(144), -2^2, 7%4. Never touches the network. */
double ai_calc(const char *expr, int *ok);
char *ai_calc_str(const char *expr);
double ai_number(const char *prompt, double fallback);
double ai_number_h(ai_t *h, const char *prompt, double fallback);
int ai_bool(const char *prompt, int fallback);
int ai_bool_h(ai_t *h, const char *prompt, int fallback);

/* Growable string handed to tools. */
typedef struct { char *data; size_t len, cap; } ai_buf;
int ai_buf_puts(ai_buf *b, const char *s);
int ai_buf_printf(ai_buf *b, const char *fmt, ...);
void ai_buf_free(ai_buf *b);

/* Tool arguments, read-only. */
typedef struct ai_args ai_args;
double ai_arg_num(ai_args *a, const char *key, double def);
long ai_arg_int(ai_args *a, const char *key, long def);
const char *ai_arg_str(ai_args *a, const char *key, const char *def);
int ai_arg_bool(ai_args *a, const char *key, int def);

/* Return AI_OK. Write the tool result into out with ai_buf_printf. */
typedef int (*ai_tool_fn)(ai_args *args, ai_buf *out, void *userdata);

/* AI_TOOL_CACHE marks a pure tool whose result may be cached. */
#define AI_TOOL_CACHE 1u

typedef struct {
    const char *name;
    const char *description;
    const char *params;   /* "a:number,b:number" (string/number/integer/boolean) */
    ai_tool_fn fn;
    void *userdata;
    unsigned flags;       /* AI_TOOL_CACHE, or 0 */
} ai_tool;

/* Descriptor strings must stay alive while the handle is open. */
void ai_set_tools(ai_t *h, const ai_tool *tools, size_t n);
void ai_add_tools(ai_t *h, const ai_tool *tools, size_t n);
void ai_use_math(ai_t *h);          /* add built-in add/sub/mul/div/pow/sqrt/percent */
void ai_use_files(ai_t *h);         /* add relative write/edit/read/list file tools */

/* One tool call: prompt -> model picks tool -> returns its raw output. */
char *ai_do(const char *instruction);
char *ai_do_h(ai_t *h, const char *instruction);
char *ai_call(ai_t *h, const char *name, const char *args_json); /* no network */

/* Multi-step: run tools, feed results back, return the model's final answer. */
char *ai_run(const char *instruction);
char *ai_run_h(ai_t *h, const char *instruction, int max_steps); /* 0 = 8 */

/* Conversation with automatic history. */
typedef struct ai_conv ai_conv;
ai_conv *ai_conv_new(ai_t *h);          /* NULL handle = default */
void ai_conv_free(ai_conv *c);
int ai_conv_add(ai_conv *c, const char *role, const char *content);
char *ai_conv_send(ai_conv *c, const char *text);
char *ai_conv_send_stream(ai_conv *c, const char *text, ai_stream_cb cb, void *ud);
void ai_conv_reset(ai_conv *c);
size_t ai_conv_len(const ai_conv *c);

/* Runtime configuration. String setters return 0 on success. */
int ai_set_model(ai_t *h, const char *model);
int ai_set_system(ai_t *h, const char *system);
int ai_set_base_url(ai_t *h, const char *base_url);
int ai_set_key(ai_t *h, const char *api_key);
void ai_set_temperature(ai_t *h, double temperature);
void ai_set_max_tokens(ai_t *h, int max_tokens);
void ai_set_timeout(ai_t *h, int timeout_ms);
void ai_set_cache(ai_t *h, int on);
void ai_set_json_mode(ai_t *h, int on);
void ai_use_groq(ai_t *h);
void ai_use_openai(ai_t *h);
void ai_use_ollama(ai_t *h);
void ai_use_openrouter(ai_t *h);
void ai_use_gemini(ai_t *h);

/* JSON: parse once, read nested values. Children are borrowed. */
typedef struct ai_json ai_json;
typedef enum {
    AI_JSON_NULL = 0, AI_JSON_BOOL, AI_JSON_NUM, AI_JSON_STR, AI_JSON_ARR, AI_JSON_OBJ
} ai_json_type;

ai_json *ai_json_parse(const char *text);
void ai_json_free(ai_json *j);
ai_json *ai_json_get(const ai_json *j, const char *key);    /* borrowed */
ai_json *ai_json_at(const ai_json *j, size_t index);        /* borrowed */
const char *ai_json_str(const ai_json *j, const char *fallback);
double ai_json_num(const ai_json *j, double fallback);
int ai_json_bool(const ai_json *j, int fallback);
size_t ai_json_len(const ai_json *j);
int ai_json_typeof(const ai_json *j);
ai_json *ai_ask_json(ai_t *h, const char *prompt);          /* ask + parse */

char *ai_raw(ai_t *h, const char *request_json); /* escape hatch, raw body back */

const char *ai_strerror(ai_status s);
const char *ai_last_error(ai_t *h);
ai_status ai_last_status(ai_t *h);

typedef struct {
    unsigned long requests, cache_hits, cache_misses;
    unsigned long prompt_tokens, completion_tokens;
} ai_stats;
ai_stats ai_get_stats(ai_t *h);

void ai_cache_clear(ai_t *h);
void ai_free(void *p);

#ifdef __cplusplus
}
#endif
#endif /* AI_H */

/* ===================== implementation ===================== */
#ifdef AI_IMPLEMENTATION
#ifndef AI_IMPLEMENTED
#define AI_IMPLEMENTED

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <errno.h>
#include <time.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <direct.h>
#include <io.h>
#include <fcntl.h>
#include <process.h>
#include <sys/stat.h>
#define AI_POPEN _popen
#define AI_PCLOSE _pclose
static int ai_mkdir(const char *p) { return _mkdir(p); }
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#define AI_POPEN popen
#define AI_PCLOSE pclose
static int ai_mkdir(const char *p) { return mkdir(p, 0700); }
#endif

/* MSVC before VS2015 has no C99 snprintf/va_copy. */
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#ifndef va_copy
#define va_copy(d, s) ((d) = (s))
#endif
#endif

#if defined(_MSC_VER) && _MSC_VER < 1900
#define AI_VSNPRINTF_COUNT(fmt, ap) _vscprintf((fmt), (ap))
#else
#define AI_VSNPRINTF_COUNT(fmt, ap) vsnprintf(NULL, 0, (fmt), (ap))
#endif

/*
 * Transport: by default the header shells out to the system `curl` binary,
 * so no libcurl headers or -lcurl are needed. Define AI_USE_LIBCURL to link
 * libcurl directly instead (faster, no child process).
 */
#if defined(AI_USE_LIBCURL)
#include <curl/curl.h>
#endif

#define AI_MEM_MAX 64
#define AI_ERRBUF 512

typedef struct ai_centry { char *key, *val; struct ai_centry *next; } ai_centry;

struct ai {
    ai_config cfg;
    char *base_url, *api_key, *model, *system, *cache_dir;
    ai_tool *tools;
    size_t ntools;
    ai_centry *mem;
    size_t nmem;
    ai_stats stats;
    ai_status status;
    char err[AI_ERRBUF];
#ifdef AI_USE_LIBCURL
    CURL *curl;
#endif
};

static char *xstrdup(const char *s) {
    size_t n;
    char *p;
    if (!s) return NULL;
    n = strlen(s) + 1;
    p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static int ai_buf_add(ai_buf *b, const void *p, size_t n) {
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 64;
        char *d;
        while (cap < b->len + n + 1) cap *= 2;
        d = (char *)realloc(b->data, cap);
        if (!d) return -1;
        b->data = d;
        b->cap = cap;
    }
    if (n) memcpy(b->data + b->len, p, n);
    b->len += n;
    b->data[b->len] = 0;
    return 0;
}

int ai_buf_puts(ai_buf *b, const char *s) {
    return ai_buf_add(b, s, s ? strlen(s) : 0);
}

static int ai_buf_putc(ai_buf *b, char c) {
    return ai_buf_add(b, &c, 1);
}

static char *xvfmt(const char *fmt, va_list ap) {
    va_list ap2;
    int n;
    char *tmp;
    va_copy(ap2, ap);
    n = AI_VSNPRINTF_COUNT(fmt, ap);
    if (n < 0) { va_end(ap2); return NULL; }
    tmp = (char *)malloc((size_t)n + 1);
    if (!tmp) { va_end(ap2); return NULL; }
    vsnprintf(tmp, (size_t)n + 1, fmt, ap2);
    tmp[n] = 0;
    va_end(ap2);
    return tmp;
}

int ai_buf_printf(ai_buf *b, const char *fmt, ...) {
    va_list ap;
    char *tmp;
    int rc;
    va_start(ap, fmt);
    tmp = xvfmt(fmt, ap);
    va_end(ap);
    if (!tmp) return -1;
    rc = ai_buf_puts(b, tmp);
    free(tmp);
    return rc;
}

void ai_buf_free(ai_buf *b) {
    if (!b) return;
    free(b->data);
    b->data = NULL;
    b->len = b->cap = 0;
}

void ai_free(void *p) { free(p); }

static const char *gemini_env_key(void) {
    const char *k = getenv("GEMINI_API_KEY");
    if (!k || !*k) k = getenv("GOOGLE_API_KEY");
    return (k && *k) ? k : NULL;
}

#define AI_DEF_SYS "Answer directly with the actual result or text. Never write code or programs in chat unless the user explicitly asks for code."

void ai_config_default(ai_config *c) {
    const char *gk;
    if (!c) return;
    memset(c, 0, sizeof *c);
    c->base_url = getenv("AI_BASE_URL");
    c->api_key = getenv("AI_API_KEY");
    if (!c->api_key || !*c->api_key) c->api_key = getenv("OPENAI_API_KEY");
    c->model = getenv("AI_MODEL");
    gk = gemini_env_key();
    if (!c->api_key || !*c->api_key) {
        if (c->base_url && strstr(c->base_url, "googleapis.com") && gk) {
            c->api_key = gk;
        } else if (AI_DEFAULT_API_KEY[0]) {
            c->api_key = AI_DEFAULT_API_KEY;
        } else if (gk) {
            c->api_key = gk;
            if (!c->base_url) c->base_url = AI_GEMINI_BASE_URL;
            if (!c->model) c->model = AI_GEMINI_MODEL;
        } else {
            c->api_key = AI_DEFAULT_API_KEY;
        }
    }
    if (!c->base_url) c->base_url = AI_DEFAULT_BASE_URL;
    if (!c->model) c->model = AI_DEFAULT_MODEL;
    c->system = AI_DEF_SYS;
    c->temperature = 0.0;
    c->max_tokens = 4096;
    c->timeout_ms = 30000;
    c->retries = 2;
    c->cache = 1;
    c->cache_dir = getenv("AI_CACHE_DIR");
    if (!c->cache_dir) c->cache_dir = ".ai-cache";
    c->cache_ttl = 0;
    c->json_mode = 0;
}

static void set_err(ai_t *h, ai_status s, const char *fmt, ...) {
    va_list ap;
    h->status = s;
    va_start(ap, fmt);
    vsnprintf(h->err, sizeof h->err, fmt, ap);
    va_end(ap);
    h->err[sizeof h->err - 1] = 0;
}

static void clear_err(ai_t *h) {
    h->status = AI_OK;
    h->err[0] = 0;
}

ai_t *ai_open(const ai_config *c) {
    ai_config def;
    ai_t *h;
    size_t n;

    ai_config_default(&def);
    if (!c) c = &def;
    h = (ai_t *)calloc(1, sizeof *h);
    if (!h) return NULL;

    h->base_url = xstrdup(c->base_url ? c->base_url : def.base_url);
    h->api_key = xstrdup(c->api_key ? c->api_key : (def.api_key ? def.api_key : ""));
    h->model = xstrdup(c->model ? c->model : def.model);
    h->system = xstrdup(c->system ? c->system : def.system);
    h->cache_dir = xstrdup(c->cache_dir ? c->cache_dir : def.cache_dir);
    if (!h->base_url || !h->api_key || !h->model || !h->system || !h->cache_dir) {
        ai_close(h);
        return NULL;
    }
    n = strlen(h->base_url);
    while (n > 0 && h->base_url[n - 1] == '/') h->base_url[--n] = 0;

    h->cfg = *c;
    h->cfg.base_url = h->base_url;
    h->cfg.api_key = h->api_key;
    h->cfg.model = h->model;
    h->cfg.system = h->system;
    h->cfg.cache_dir = h->cache_dir;
    if (h->cfg.max_tokens <= 0) h->cfg.max_tokens = def.max_tokens;
    if (h->cfg.timeout_ms <= 0) h->cfg.timeout_ms = def.timeout_ms;
    if (h->cfg.temperature < 0) h->cfg.temperature = 0;
    if (h->cfg.cache_ttl < 0) h->cfg.cache_ttl = 0;
    if (h->cfg.retries < 0) h->cfg.retries = 0;
    h->status = AI_OK;
#if defined(AI_USE_LIBCURL)
    curl_global_init(CURL_GLOBAL_DEFAULT);
    h->curl = curl_easy_init();
#endif
    return h;
}

static void mem_clear(ai_t *h) {
    ai_centry *e = h->mem;
    while (e) {
        ai_centry *n = e->next;
        free(e->key);
        free(e->val);
        free(e);
        e = n;
    }
    h->mem = NULL;
    h->nmem = 0;
}

void ai_close(ai_t *h) {
    if (!h) return;
    mem_clear(h);
    free(h->tools);
    free(h->base_url);
    free(h->api_key);
    free(h->model);
    free(h->system);
    free(h->cache_dir);
#ifdef AI_USE_LIBCURL
    if (h->curl) curl_easy_cleanup(h->curl);
#endif
    free(h);
}

/* ---------- tiny JSON (parse responses, write requests) ---------- */

typedef ai_json_type jtype;
#define JNULL AI_JSON_NULL
#define JBOOL AI_JSON_BOOL
#define JNUM AI_JSON_NUM
#define JSTR AI_JSON_STR
#define JARR AI_JSON_ARR
#define JOBJ AI_JSON_OBJ

struct ai_json {
    jtype t;
    int b;
    double num;
    char *str;        /* JSTR */
    struct ai_json **v;         /* JARR / JOBJ values */
    char **k;         /* JOBJ keys */
    size_t n;
};
typedef struct ai_json jval;

static int jq_n(ai_buf *b, const char *s, size_t n) {
    size_t i;
    ai_buf_puts(b, "\"");
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        switch (c) {
        case '"':  ai_buf_puts(b, "\\\""); break;
        case '\\': ai_buf_puts(b, "\\\\"); break;
        case '\n': ai_buf_puts(b, "\\n"); break;
        case '\r': ai_buf_puts(b, "\\r"); break;
        case '\t': ai_buf_puts(b, "\\t"); break;
        case '\b': ai_buf_puts(b, "\\b"); break;
        case '\f': ai_buf_puts(b, "\\f"); break;
        default:
            if (c < 0x20) ai_buf_printf(b, "\\u%04x", c);
            else ai_buf_putc(b, (char)c);
        }
    }
    return ai_buf_puts(b, "\"");
}

static int jq(ai_buf *b, const char *s) { return jq_n(b, s ? s : "", s ? strlen(s) : 0); }

static void jdump(ai_buf *b, const jval *v) {
    size_t i;
    if (!v || v->t == JNULL) { ai_buf_puts(b, "null"); return; }
    switch (v->t) {
    case JBOOL: ai_buf_puts(b, v->b ? "true" : "false"); break;
    case JNUM:  ai_buf_printf(b, "%.15g", v->num); break;
    case JSTR:  jq(b, v->str); break;
    case JARR:
        ai_buf_putc(b, '[');
        for (i = 0; i < v->n; i++) { if (i) ai_buf_putc(b, ','); jdump(b, v->v[i]); }
        ai_buf_putc(b, ']');
        break;
    case JOBJ:
        ai_buf_putc(b, '{');
        for (i = 0; i < v->n; i++) {
            if (i) ai_buf_putc(b, ',');
            jq(b, v->k[i]);
            ai_buf_putc(b, ':');
            jdump(b, v->v[i]);
        }
        ai_buf_putc(b, '}');
        break;
    default: ai_buf_puts(b, "null"); break;
    }
}

static void jfree(jval *v) {
    size_t i;
    if (!v) return;
    if (v->t == JSTR) free(v->str);
    for (i = 0; i < v->n; i++) {
        if (v->t == JOBJ) free(v->k[i]);
        jfree(v->v[i]);
    }
    free(v->k);
    free(v->v);
    free(v);
}

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static unsigned hex4(const char **pp, const char *e, int *ok) {
    unsigned v = 0;
    int i;
    for (i = 0; i < 4; i++) {
        int d;
        if (*pp >= e) { *ok = 0; return 0; }
        d = hexval(**pp);
        if (d < 0) { *ok = 0; return 0; }
        v = (v << 4) | (unsigned)d;
        (*pp)++;
    }
    return v;
}

static void put_utf8(ai_buf *b, unsigned cp) {
    char t[5];
    int n = 0;
    if (cp < 0x80) {
        t[n++] = (char)cp;
    } else if (cp < 0x800) {
        t[n++] = (char)(0xC0 | (cp >> 6));
        t[n++] = (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        t[n++] = (char)(0xE0 | (cp >> 12));
        t[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        t[n++] = (char)(0x80 | (cp & 0x3F));
    } else {
        t[n++] = (char)(0xF0 | (cp >> 18));
        t[n++] = (char)(0x80 | ((cp >> 12) & 0x3F));
        t[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        t[n++] = (char)(0x80 | (cp & 0x3F));
    }
    t[n] = 0;
    ai_buf_puts(b, t);
}

static char *jstr_parse(const char **pp, const char *e, int *ok) {
    const char *p = *pp;
    ai_buf b = {NULL, 0, 0};
    if (p >= e || *p != '"') { *ok = 0; return NULL; }
    p++;
    while (p < e && *p != '"') {
        if (*p == '\\') {
            char esc, out;
            p++;
            if (p >= e) goto fail;
            esc = *p;
            if (esc == 'u') {
                unsigned cp;
                p++;
                cp = hex4(&p, e, ok);
                if (!*ok) goto fail;
                if (cp >= 0xD800 && cp <= 0xDBFF && p + 6 <= e && p[0] == '\\' && p[1] == 'u') {
                    const char *q = p + 2;
                    int ok2 = 1;
                    unsigned lo = hex4(&q, e, &ok2);
                    if (ok2 && lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        p = q;
                    }
                }
                put_utf8(&b, cp);
            } else {
                switch (esc) {
                case 'n': out = '\n'; break;
                case 'r': out = '\r'; break;
                case 't': out = '\t'; break;
                case 'b': out = '\b'; break;
                case 'f': out = '\f'; break;
                case '"': out = '"'; break;
                case '\\': out = '\\'; break;
                case '/': out = '/'; break;
                default: goto fail;
                }
                ai_buf_putc(&b, out);
                p++;
            }
        } else {
            ai_buf_putc(&b, *p);
            p++;
        }
    }
    if (p >= e || *p != '"') goto fail;
    p++;
    *pp = p;
    return b.data ? b.data : xstrdup("");
fail:
    ai_buf_free(&b);
    *ok = 0;
    return NULL;
}

static jval *jparse_value(const char **pp, const char *e, int *ok, int depth);
static void jskip(const char **pp, const char *e) {
    while (*pp < e && (**pp == ' ' || **pp == '\n' || **pp == '\r' || **pp == '\t')) (*pp)++;
}

static int jpush(jval *v, char *key, jval *val) {
    jval **nv = (jval **)realloc(v->v, (v->n + 1) * sizeof *nv);
    if (!nv) return -1;
    v->v = nv;
    if (v->t == JOBJ) {
        char **nk = (char **)realloc(v->k, (v->n + 1) * sizeof *nk);
        if (!nk) return -1;
        v->k = nk;
        v->k[v->n] = key;
    }
    v->v[v->n] = val;
    v->n++;
    return 0;
}

static jval *jnew(jtype t) {
    jval *v = (jval *)calloc(1, sizeof *v);
    if (v) v->t = t;
    return v;
}

static jval *jparse_value(const char **pp, const char *e, int *ok, int depth) {
    const char *p = *pp;
    jval *v;

    if (depth > 128) { *ok = 0; return NULL; }
    jskip(&p, e);
    if (p >= e) { *ok = 0; return NULL; }

    if (*p == '{') {
        p++;
        v = jnew(JOBJ);
        if (!v) { *ok = 0; return NULL; }
        jskip(&p, e);
        if (p < e && *p == '}') { p++; *pp = p; return v; }
        for (;;) {
            char *key;
            jval *val;
            jskip(&p, e);
            if (p >= e || *p != '"') { jfree(v); *ok = 0; return NULL; }
            key = jstr_parse(&p, e, ok);
            if (!key) { jfree(v); return NULL; }
            jskip(&p, e);
            if (p >= e || *p != ':') { free(key); jfree(v); *ok = 0; return NULL; }
            p++;
            val = jparse_value(&p, e, ok, depth + 1);
            if (!val) { free(key); jfree(v); return NULL; }
            if (jpush(v, key, val) != 0) {
                free(key); jfree(val); jfree(v); *ok = 0; return NULL;
            }
            jskip(&p, e);
            if (p < e && *p == ',') { p++; continue; }
            if (p < e && *p == '}') { p++; break; }
            jfree(v); *ok = 0; return NULL;
        }
        *pp = p;
        return v;
    }

    if (*p == '[') {
        p++;
        v = jnew(JARR);
        if (!v) { *ok = 0; return NULL; }
        jskip(&p, e);
        if (p < e && *p == ']') { p++; *pp = p; return v; }
        for (;;) {
            jval *val = jparse_value(&p, e, ok, depth + 1);
            if (!val) { jfree(v); return NULL; }
            if (jpush(v, NULL, val) != 0) { jfree(val); jfree(v); *ok = 0; return NULL; }
            jskip(&p, e);
            if (p < e && *p == ',') { p++; continue; }
            if (p < e && *p == ']') { p++; break; }
            jfree(v); *ok = 0; return NULL;
        }
        *pp = p;
        return v;
    }

    if (*p == '"') {
        char *s = jstr_parse(&p, e, ok);
        if (!s) return NULL;
        v = jnew(JSTR);
        if (!v) { free(s); *ok = 0; return NULL; }
        v->str = s;
        *pp = p;
        return v;
    }

    if (e - p >= 4 && !strncmp(p, "true", 4)) {
        p += 4;
        v = jnew(JBOOL); if (!v) { *ok = 0; return NULL; }
        v->b = 1; *pp = p; return v;
    }
    if (e - p >= 5 && !strncmp(p, "false", 5)) {
        p += 5;
        v = jnew(JBOOL); if (!v) { *ok = 0; return NULL; }
        v->b = 0; *pp = p; return v;
    }
    if (e - p >= 4 && !strncmp(p, "null", 4)) {
        p += 4;
        v = jnew(JNULL); if (!v) { *ok = 0; return NULL; }
        *pp = p; return v;
    }

    if (*p == '-' || (*p >= '0' && *p <= '9')) {
        char tmp[64], *end;
        size_t n = 0;
        while (p < e && n < sizeof tmp - 1) {
            char c = *p;
            if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E') {
                tmp[n++] = c;
                p++;
            } else break;
        }
        tmp[n] = 0;
        v = jnew(JNUM);
        if (!v) { *ok = 0; return NULL; }
        v->num = strtod(tmp, &end);
        if (end == tmp || *end) { jfree(v); *ok = 0; return NULL; }
        *pp = p;
        return v;
    }

    *ok = 0;
    return NULL;
}

static jval *json_parse(const char *s, int *ok) {
    const char *p = s, *e = s + strlen(s);
    jval *v;
    *ok = 1;
    v = jparse_value(&p, e, ok, 0);
    if (!v) { *ok = 0; return NULL; }
    jskip(&p, e);
    if (p != e) { jfree(v); *ok = 0; return NULL; }
    return v;
}

static jval *jget(jval *v, const char *key) {
    size_t i;
    if (!v || v->t != JOBJ) return NULL;
    for (i = 0; i < v->n; i++)
        if (!strcmp(v->k[i], key)) return v->v[i];
    return NULL;
}

static jval *jidx(jval *v, size_t i) {
    if (!v || (v->t != JARR && v->t != JOBJ) || i >= v->n) return NULL;
    return v->v[i];
}

static const char *jstr(jval *v) { return v && v->t == JSTR ? v->str : NULL; }
static double jnum(jval *v, double d) { return v && v->t == JNUM ? v->num : d; }

/* ---------- public JSON accessors ---------- */

ai_json *ai_json_parse(const char *text) {
    int ok = 1;
    if (!text) return NULL;
    return (ai_json *)json_parse(text, &ok);
}

void ai_json_free(ai_json *j) { jfree((jval *)j); }

ai_json *ai_json_get(const ai_json *j, const char *key) {
    return (ai_json *)jget((jval *)j, key);
}

ai_json *ai_json_at(const ai_json *j, size_t index) {
    return (ai_json *)jidx((jval *)j, index);
}

const char *ai_json_str(const ai_json *j, const char *fallback) {
    const char *s = jstr((jval *)j);
    return s ? s : fallback;
}

double ai_json_num(const ai_json *j, double fallback) {
    return jnum((jval *)j, fallback);
}

int ai_json_bool(const ai_json *j, int fallback) {
    const jval *v = (const jval *)j;
    if (!v) return fallback;
    if (v->t == JBOOL) return v->b;
    if (v->t == JNUM) return v->num != 0;
    if (v->t == JSTR) {
        const char *s = v->str;
        if (!strcmp(s, "true") || !strcmp(s, "yes") || !strcmp(s, "1")) return 1;
        if (!strcmp(s, "false") || !strcmp(s, "no") || !strcmp(s, "0")) return 0;
    }
    return fallback;
}

size_t ai_json_len(const ai_json *j) {
    const jval *v = (const jval *)j;
    return v && (v->t == JARR || v->t == JOBJ) ? v->n : 0;
}

int ai_json_typeof(const ai_json *j) {
    return j ? (int)((const jval *)j)->t : AI_JSON_NULL;
}

struct ai_args { jval *root; };

double ai_arg_num(ai_args *a, const char *key, double def) {
    jval *v = a && a->root ? jget(a->root, key) : NULL;
    if (!v) return def;
    if (v->t == JNUM) return v->num;
    if (v->t == JSTR) {
        char *end;
        double d = strtod(v->str, &end);
        if (end != v->str && *end == 0) return d;
    }
    return def;
}

long ai_arg_int(ai_args *a, const char *key, long def) {
    return (long)ai_arg_num(a, key, (double)def);
}

const char *ai_arg_str(ai_args *a, const char *key, const char *def) {
    jval *v = a && a->root ? jget(a->root, key) : NULL;
    return jstr(v) ? jstr(v) : def;
}

int ai_arg_bool(ai_args *a, const char *key, int def) {
    jval *v = a && a->root ? jget(a->root, key) : NULL;
    if (!v) return def;
    if (v->t == JBOOL) return v->b;
    if (v->t == JNUM) return v->num != 0;
    if (v->t == JSTR)
        return !strcmp(v->str, "true") || !strcmp(v->str, "1") || !strcmp(v->str, "yes");
    return def;
}

/* ---------- local expression evaluator (no network) ---------- */

typedef struct { const char *p; int ok, depth; } ex;

static void exws(ex *x) {
    while (*x->p == ' ' || *x->p == '\t' || *x->p == '\n' || *x->p == '\r') x->p++;
}

static double ex_add(ex *x);
static double ex_unary(ex *x);

static double ex_primary(ex *x) {
    double v;
    char *end;
    exws(x);
    if (!x->ok) return 0;
    if (*x->p == '(') {
        if (++x->depth > 64) { x->ok = 0; return 0; }
        x->p++;
        v = ex_add(x);
        exws(x);
        if (*x->p == ')') x->p++; else x->ok = 0;
        x->depth--;
        return v;
    }
    if (!strncmp(x->p, "sqrt", 4)) {
        if (++x->depth > 64) { x->ok = 0; return 0; }
        x->p += 4;
        exws(x);
        if (*x->p != '(') { x->depth--; x->ok = 0; return 0; }
        x->p++;
        v = ex_add(x);
        exws(x);
        if (*x->p != ')') { x->depth--; x->ok = 0; return 0; }
        x->p++;
        x->depth--;
        if (v < 0) { x->ok = 0; return 0; }
        return sqrt(v);
    }
    if (!strncmp(x->p, "abs", 3)) {
        if (++x->depth > 64) { x->ok = 0; return 0; }
        x->p += 3;
        exws(x);
        if (*x->p != '(') { x->depth--; x->ok = 0; return 0; }
        x->p++;
        v = ex_add(x);
        exws(x);
        if (*x->p != ')') { x->depth--; x->ok = 0; return 0; }
        x->p++;
        x->depth--;
        return fabs(v);
    }
    v = strtod(x->p, &end);
    if (end == x->p) { x->ok = 0; return 0; }
    x->p = end;
    return v;
}

static double ex_power(ex *x) {
    double base = ex_primary(x);
    exws(x);
    if (*x->p == '^') {
        x->p++;
        return pow(base, ex_unary(x));
    }
    return base;
}

static double ex_unary(ex *x) {
    double v;
    exws(x);
    if (*x->p == '-' || *x->p == '+') {
        char op = *x->p++;
        if (++x->depth > 64) { x->ok = 0; return 0; }
        v = ex_unary(x);
        x->depth--;
        return op == '-' ? -v : v;
    }
    return ex_power(x);
}

static double ex_mul(ex *x) {
    double v = ex_unary(x);
    for (;;) {
        char c;
        exws(x);
        c = *x->p;
        if (c != '*' && c != '/' && c != '%') break;
        x->p++;
        {
            double r = ex_unary(x);
            if ((c == '/' || c == '%') && r == 0) { x->ok = 0; return 0; }
            if (c == '*') v *= r;
            else if (c == '/') v /= r;
            else v = fmod(v, r);
        }
    }
    return v;
}

static double ex_add(ex *x) {
    double v = ex_mul(x);
    for (;;) {
        char c;
        exws(x);
        c = *x->p;
        if (c != '+' && c != '-') break;
        x->p++;
        {
            double r = ex_mul(x);
            if (c == '+') v += r; else v -= r;
        }
    }
    return v;
}

static int eval_expr(const char *s, double *out) {
    ex x;
    double v;
    if (!s || !*s) return 0;
    x.p = s;
    x.ok = 1;
    x.depth = 0;
    v = ex_add(&x);
    exws(&x);
    if (!x.ok || *x.p || v != v || (v - v) != 0) return 0;
    *out = v;
    return 1;
}

static char *fmt_num(double v) {
    char buf[64];
    snprintf(buf, sizeof buf, "%.10g", v);
    return xstrdup(buf);
}

double ai_calc(const char *expr, int *ok) {
    double v = 0;
    int good = eval_expr(expr, &v);
    if (ok) *ok = good;
    return good ? v : 0;
}

char *ai_calc_str(const char *expr) {
    double v;
    return eval_expr(expr, &v) ? fmt_num(v) : NULL;
}

double ai_number_h(ai_t *h, const char *prompt, double fallback) {
    char *s = ai_ask_h(h, prompt, 0), *end;
    double v;
    if (!s) return fallback;
    v = strtod(s, &end);
    if (end == s) v = fallback;
    ai_free(s);
    return v;
}

double ai_number(const char *prompt, double fallback) {
    return ai_number_h(NULL, prompt, fallback);
}

int ai_bool_h(ai_t *h, const char *prompt, int fallback) {
    char *s = ai_ask_h(h, prompt, 0);
    const char *p;
    int v = fallback;
    if (s) {
        p = s;
        while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') p++;
        if (*p == 'y' || *p == 'Y' || *p == 't' || *p == 'T' || *p == '1') v = 1;
        else if (*p == 'n' || *p == 'N' || *p == 'f' || *p == 'F' || *p == '0') v = 0;
        ai_free(s);
    }
    return v;
}

int ai_bool(const char *prompt, int fallback) {
    return ai_bool_h(NULL, prompt, fallback);
}

/* ---------- cache: 64 in-memory entries + one file per key ---------- */

static unsigned long long fnv(unsigned long long h, const char *s) {
    while (s && *s) { h ^= (unsigned char)*s++; h *= 1099511628211ULL; }
    return h;
}

static void make_key(ai_t *h, const char *tag, const char *a, const char *b,
                     int with_tools, char out[64]) {
    unsigned long long k = 1469598103934665603ULL;
    size_t i;
    k = fnv(k, tag);
    k = fnv(k, h->cfg.base_url);
    k = fnv(k, h->cfg.model);
    k = fnv(k, h->cfg.system);
    k = fnv(k, h->cfg.json_mode ? "json" : "text");
    k = fnv(k, a);
    if (b) k = fnv(k, b);
    if (with_tools) {
        for (i = 0; i < h->ntools; i++) {
            k = fnv(k, h->tools[i].name);
            k = fnv(k, h->tools[i].description);
            k = fnv(k, h->tools[i].params);
        }
    }
    snprintf(out, 64, "%s%016llx", tag, k);
}

static char *mem_get(ai_t *h, const char *key) {
    ai_centry *e, *prev = NULL;
    for (e = h->mem; e; prev = e, e = e->next) {
        if (!strcmp(e->key, key)) {
            if (prev) { /* touch: move to the front */
                prev->next = e->next;
                e->next = h->mem;
                h->mem = e;
            }
            return xstrdup(e->val);
        }
    }
    return NULL;
}

static void mem_put(ai_t *h, const char *key, const char *val) {
    ai_centry *e;
    for (e = h->mem; e; e = e->next) {
        if (!strcmp(e->key, key)) {
            char *v = xstrdup(val);
            if (!v) return;
            free(e->val);
            e->val = v;
            return;
        }
    }
    if (h->nmem >= AI_MEM_MAX) {
        ai_centry **pp = &h->mem;
        while ((*pp)->next) pp = &(*pp)->next;
        e = *pp;
        *pp = NULL;
        free(e->key); free(e->val); free(e);
        h->nmem--;
    }
    e = (ai_centry *)calloc(1, sizeof *e);
    if (!e) return;
    e->key = xstrdup(key);
    e->val = xstrdup(val);
    if (!e->key || !e->val) { free(e->key); free(e->val); free(e); return; }
    e->next = h->mem;
    h->mem = e;
    h->nmem++;
}

static void cache_path(ai_t *h, const char *key, char *out, size_t cap) {
    snprintf(out, cap, "%s/%s.cache", h->cfg.cache_dir, key);
    if (cap) out[cap - 1] = 0;
}

static char *read_whole_file(const char *path) {
    FILE *f = fopen(path, "rb");
    long sz;
    char *b;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    sz = ftell(f);
    if (sz < 0) { fclose(f); return NULL; }
    rewind(f);
    b = (char *)malloc((size_t)sz + 1);
    if (!b) { fclose(f); return NULL; }
    if (fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); fclose(f); return NULL; }
    b[sz] = 0;
    fclose(f);
    return b;
}

static char *disk_get(ai_t *h, const char *key) {
    char path[4096];
    if (!h->cfg.cache_dir || !*h->cfg.cache_dir) return NULL;
    cache_path(h, key, path, sizeof path);
    if (h->cfg.cache_ttl > 0) {
        struct stat st;
        if (stat(path, &st) == 0 && st.st_mtime + (time_t)h->cfg.cache_ttl <= time(NULL)) {
            remove(path);
            return NULL;
        }
    }
    return read_whole_file(path);
}

static void disk_put(ai_t *h, const char *key, const char *val) {
    char path[4096], tmp[4100];
    FILE *f;
    if (!h->cfg.cache_dir || !*h->cfg.cache_dir) return;
    ai_mkdir(h->cfg.cache_dir);
    cache_path(h, key, path, sizeof path);
    path[sizeof path - 1] = 0;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    tmp[sizeof tmp - 1] = 0;
    f = fopen(tmp, "wb");
    if (!f) return;
    fwrite(val, 1, strlen(val), f);
    fclose(f);
    remove(path); /* Windows rename() will not replace an existing file */
    rename(tmp, path);
}

static char *cache_get(ai_t *h, const char *key) {
    char *v = mem_get(h, key);
    if (!v) v = disk_get(h, key);
    if (v) {
        mem_put(h, key, v);
        h->stats.cache_hits++;
    } else {
        h->stats.cache_misses++;
    }
    return v;
}

static void cache_put(ai_t *h, const char *key, const char *val) {
    mem_put(h, key, val);
    disk_put(h, key, val);
}

static int ends_with(const char *s, const char *suf) {
    size_t n = strlen(s), m = strlen(suf);
    return n >= m && !strcmp(s + n - m, suf);
}

void ai_cache_clear(ai_t *h) {
    if (!h) h = ai_default();
    if (!h) return;
    mem_clear(h);
    if (!h->cfg.cache_dir || !*h->cfg.cache_dir) return;
#if defined(_WIN32)
    {
        WIN32_FIND_DATAA fd;
        HANDLE it;
        char pattern[4200];
        snprintf(pattern, sizeof pattern, "%s/*", h->cfg.cache_dir);
        pattern[sizeof pattern - 1] = 0;
        it = FindFirstFileA(pattern, &fd);
        if (it != INVALID_HANDLE_VALUE) {
            do {
                if (ends_with(fd.cFileName, ".cache") || ends_with(fd.cFileName, ".tmp")) {
                    char path[4096];
                    snprintf(path, sizeof path, "%s/%s", h->cfg.cache_dir, fd.cFileName);
                    path[sizeof path - 1] = 0;
                    remove(path);
                }
            } while (FindNextFileA(it, &fd));
            FindClose(it);
        }
    }
#else
    {
        DIR *d = opendir(h->cfg.cache_dir);
        struct dirent *de;
        if (!d) return;
        while ((de = readdir(d)) != NULL) {
            if (ends_with(de->d_name, ".cache") || ends_with(de->d_name, ".tmp")) {
                char path[4096];
                snprintf(path, sizeof path, "%s/%s", h->cfg.cache_dir, de->d_name);
                path[sizeof path - 1] = 0;
                remove(path);
            }
        }
        closedir(d);
    }
#endif
}

/* ---------- HTTP (libcurl) ---------- */

static ai_t *g_ai;

static int is_local(const char *u) {
    return strstr(u, "localhost") || strstr(u, "127.0.0.1") ||
           strstr(u, "[::1]") || strstr(u, "0.0.0.0");
}

static ai_status check_cfg(ai_t *h) {
    if (!h->cfg.base_url || !*h->cfg.base_url) {
        set_err(h, AI_ERR_CONFIG, "missing base_url");
        return AI_ERR_CONFIG;
    }
    if ((!h->cfg.api_key || !*h->cfg.api_key) && !is_local(h->cfg.base_url)) {
        set_err(h, AI_ERR_CONFIG, "missing API key: set AI_API_KEY or cfg.api_key");
        return AI_ERR_CONFIG;
    }
    return AI_OK;
}

#ifdef AI_USE_LIBCURL
static size_t write_cb(char *p, size_t s, size_t n, void *ud) {
    ai_buf *b = (ai_buf *)ud;
    size_t len = s * n;
    return ai_buf_add(b, p, len) == 0 ? len : 0;
}
#endif /* AI_USE_LIBCURL */

static void ai_sleep_ms(int ms) {
    if (ms <= 0) return;
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    {
        struct timespec ts;
        ts.tv_sec = ms / 1000;
        ts.tv_nsec = (long)(ms % 1000) * 1000000L;
        nanosleep(&ts, NULL);
    }
#endif
}

static void retry_wait(long code, int attempt) {
    int ms = code == 429 ? 3000 * (attempt + 1) : 250 * (attempt + 1);
    ai_sleep_ms(ms > 6000 ? 6000 : ms);
}

/* ---------- streaming: server-sent events ---------- */

typedef struct {
    ai_t *h;
    ai_buf line;   /* partial line from the last read */
    ai_buf raw;    /* whole body, used for error messages */
    ai_buf text;   /* accumulated assistant text */
    ai_stream_cb cb;
    void *ud;
    int done;
    int cancelled;
    int has_err;
    char err[256];
} ai_sse;

static void sse_line(ai_sse *s, char *line, size_t n) {
    const char *p, *e;
    jval *root, *err, *usage, *choices, *delta;
    const char *content;
    int ok = 1;

    if (s->done) return;
    while (n && (line[n - 1] == '\r' || line[n - 1] == '\n')) n--;
    line[n] = 0;
    if (n < 5 || strncmp(line, "data:", 5) != 0) return;
    p = line + 5;
    e = line + n;
    while (p < e && (*p == ' ' || *p == '\t')) p++;
    if (e - p == 6 && !strncmp(p, "[DONE]", 6)) { s->done = 1; return; }
    if (p == e) return;

    root = json_parse(p, &ok);
    if (!root) return;
    err = jget(root, "error");
    if (err) {
        const char *m = jstr(jget(err, "message"));
        if (!m) m = jstr(err);
        s->has_err = 1;
        s->done = 1;
        snprintf(s->err, sizeof s->err, "%s", m ? m : "request rejected");
        jfree(root);
        return;
    }
    usage = jget(root, "usage");
    if (usage) {
        s->h->stats.prompt_tokens += (unsigned long)jnum(jget(usage, "prompt_tokens"), 0);
        s->h->stats.completion_tokens += (unsigned long)jnum(jget(usage, "completion_tokens"), 0);
    }
    choices = jget(root, "choices");
    delta = jget(jidx(choices, 0), "delta");
    content = jstr(jget(delta, "content"));
    if (content && *content) {
        ai_buf_puts(&s->text, content);
        if (s->cb && s->cb(content, s->ud) != 0) {
            s->cancelled = 1;
            s->done = 1;
        }
    }
    jfree(root);
}

static void sse_feed(ai_sse *s, const char *p, size_t n) {
    size_t i, start = 0;
    if (!n) return;
    if (ai_buf_add(&s->raw, p, n) != 0) return;
    for (i = 0; i < n; i++) {
        if (p[i] != '\n') continue;
        if (ai_buf_add(&s->line, p + start, i - start) == 0 && s->line.data)
            sse_line(s, s->line.data, s->line.len);
        s->line.len = 0;
        if (s->line.data) s->line.data[0] = 0;
        start = i + 1;
    }
    if (start < n) ai_buf_add(&s->line, p + start, n - start);
}

static void sse_finish(ai_sse *s) {
    if (s->line.data && s->line.len) sse_line(s, s->line.data, s->line.len);
    s->line.len = 0;
    if (s->line.data) s->line.data[0] = 0;
}

static void sse_free(ai_sse *s) {
    ai_buf_free(&s->line);
    ai_buf_free(&s->raw);
    ai_buf_free(&s->text);
}

#ifndef AI_USE_LIBCURL
static long status_from_headers(const char *path) {
    FILE *f = fopen(path, "r");
    char line[512];
    long code = 0;
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "HTTP/", 5)) {
            const char *sp = strchr(line, ' ');
            if (sp) code = strtol(sp + 1, NULL, 10);
        }
    }
    fclose(f);
    return code;
}
#endif

static ai_status set_http_err(ai_t *h, long code, const char *body) {
    jval *r = NULL;
    const char *m = NULL;
    ai_status st = AI_ERR_HTTP;
    int ok = 1;
    if (body && *body) r = json_parse(body, &ok);
    if (r) {
        jval *e = jget(r, "error");
        if (e) {
            m = jstr(jget(e, "message"));
            if (!m) m = jstr(e);
        }
    }
    if (code == 401 || code == 403) st = AI_ERR_AUTH;
    else if (code == 429) st = AI_ERR_RATE;
    else if (code == 408) st = AI_ERR_TIMEOUT;
    if (m) set_err(h, st, "HTTP %ld: %s", code, m);
    else if (body && *body) set_err(h, st, "HTTP %ld: %.160s", code, body);
    else set_err(h, st, "HTTP %ld", code);
    jfree(r);
    return st;
}

#ifdef AI_USE_LIBCURL
static ai_status http_post(ai_t *h, const char *path, const char *body,
                           char **out, long *status) {
    char url[2048], auth[1200];
    int attempt, attempts;

    *out = NULL;
    if (status) *status = 0;
    if (check_cfg(h) != AI_OK) return AI_ERR_CONFIG;
    snprintf(url, sizeof url, "%s%s", h->cfg.base_url, path);
    attempts = h->cfg.retries + 1;
    if (attempts < 1) attempts = 1;

    for (attempt = 0; attempt < attempts; attempt++) {
        ai_buf resp = {NULL, 0, 0};
        CURL *c = h->curl;
        struct curl_slist *hdrs = NULL;
        CURLcode rc;
        long code = 0;

        if (c) curl_easy_reset(c);
        else c = h->curl = curl_easy_init();
        if (!c) { set_err(h, AI_ERR_NOMEM, "curl init failed"); return AI_ERR_NOMEM; }
        hdrs = curl_slist_append(hdrs, "Content-Type: application/json");
        if (h->cfg.api_key && *h->cfg.api_key) {
            snprintf(auth, sizeof auth, "Authorization: Bearer %s", h->cfg.api_key);
            hdrs = curl_slist_append(hdrs, auth);
        }
        curl_easy_setopt(c, CURLOPT_URL, url);
        curl_easy_setopt(c, CURLOPT_POST, 1L);
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, body);
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)strlen(body));
        curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdrs);
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_cb);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &resp);
        curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, (long)h->cfg.timeout_ms);
        curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 10000L);
        curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(c, CURLOPT_USERAGENT, "ai.h/" AI_VERSION);

        rc = curl_easy_perform(c);
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
        curl_slist_free_all(hdrs);
        h->stats.requests++;

        if (rc != CURLE_OK) {
            ai_status est = (rc == CURLE_OPERATION_TIMEDOUT) ? AI_ERR_TIMEOUT : AI_ERR_NET;
            if (attempt + 1 < attempts) {
                ai_buf_free(&resp);
                retry_wait(0, attempt);
                continue;
            }
            set_err(h, est, "network: %s", curl_easy_strerror(rc));
            ai_buf_free(&resp);
            return est;
        }
        if ((code == 429 || code >= 500) && attempt + 1 < attempts) {
            ai_buf_free(&resp);
            retry_wait(code, attempt);
            continue;
        }
        if (code < 200 || code >= 300) {
            ai_status est = set_http_err(h, code, resp.data);
            if (status) *status = code;
            ai_buf_free(&resp);
            return est;
        }
        *out = resp.data ? resp.data : xstrdup("");
        if (status) *status = code;
        clear_err(h);
        return AI_OK;
    }
    set_err(h, AI_ERR, "request failed");
    return AI_ERR;
}

static size_t stream_write_cb(char *p, size_t s, size_t n, void *ud) {
    ai_sse *st = (ai_sse *)ud;
    size_t len = s * n;
    sse_feed(st, p, len);
    return st->cancelled ? 0 : len;
}

static ai_status http_stream_post(ai_t *h, const char *path, const char *body,
                                  ai_stream_cb cb, void *ud, char **out) {
    char url[2048], auth[1200];
    ai_sse s;
    CURL *c;
    struct curl_slist *hdrs = NULL;
    CURLcode rc;
    long code = 0;

    *out = NULL;
    memset(&s, 0, sizeof s);
    s.h = h;
    s.cb = cb;
    s.ud = ud;
    if (check_cfg(h) != AI_OK) return AI_ERR_CONFIG;
    snprintf(url, sizeof url, "%s%s", h->cfg.base_url, path);
    c = h->curl;
    if (c) curl_easy_reset(c);
    else c = h->curl = curl_easy_init();
    if (!c) { set_err(h, AI_ERR_NOMEM, "curl init failed"); return AI_ERR_NOMEM; }
    hdrs = curl_slist_append(hdrs, "Content-Type: application/json");
    hdrs = curl_slist_append(hdrs, "Accept: text/event-stream");
    if (h->cfg.api_key && *h->cfg.api_key) {
        snprintf(auth, sizeof auth, "Authorization: Bearer %s", h->cfg.api_key);
        hdrs = curl_slist_append(hdrs, auth);
    }
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_POST, 1L);
    curl_easy_setopt(c, CURLOPT_POSTFIELDS, body);
    curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)strlen(body));
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdrs);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, stream_write_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &s);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, (long)h->cfg.timeout_ms);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 10000L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "ai.h/" AI_VERSION);

    rc = curl_easy_perform(c);
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(hdrs);
    h->stats.requests++;
    sse_finish(&s);

    if (s.cancelled) {
        set_err(h, AI_ERR_CANCEL, "cancelled");
        sse_free(&s);
        return AI_ERR_CANCEL;
    }
    if (s.has_err) {
        set_err(h, AI_ERR_API, "api: %s", s.err);
        sse_free(&s);
        return AI_ERR_API;
    }
    if (rc != CURLE_OK) {
        ai_status est = (rc == CURLE_OPERATION_TIMEDOUT) ? AI_ERR_TIMEOUT : AI_ERR_NET;
        set_err(h, est, "network: %s", curl_easy_strerror(rc));
        sse_free(&s);
        return est;
    }
    if (code < 200 || code >= 300) {
        ai_status est = set_http_err(h, code, s.raw.data);
        sse_free(&s);
        return est;
    }
    *out = s.text.data ? s.text.data : xstrdup("");
    s.text.data = NULL;
    clear_err(h);
    sse_free(&s);
    return AI_OK;
}

#else /* system curl binary: no libcurl headers or -lcurl needed */

#if defined(_WIN32)
/* curl's config parser treats '\' as an escape; forward slashes are safe. */
static void ai_fwd_slashes(char *p) {
    for (; *p; p++)
        if (*p == '\\') *p = '/';
}

static FILE *ai_temp_file(char *path, size_t cap) {
    const char *dir = getenv("TEMP");
    unsigned attempt;
    if (!dir || !*dir) dir = getenv("TMP");
    if (!dir || !*dir) dir = getenv("TMPDIR");
    if (!dir || !*dir) dir = ".";
    for (attempt = 0; attempt < 500; attempt++) {
        int fd;
        snprintf(path, cap, "%s/ai-%lu-%lu-%u.tmp", dir,
                 (unsigned long)_getpid(), (unsigned long)time(NULL), attempt);
        if (cap) path[cap - 1] = 0;
        ai_fwd_slashes(path);
        fd = _open(path, _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY,
                   _S_IREAD | _S_IWRITE);
        if (fd >= 0) {
            FILE *f = _fdopen(fd, "wb");
            if (!f) _close(fd);
            return f;
        }
        if (errno != EEXIST) return NULL;
    }
    return NULL;
}
#else
static FILE *ai_temp_file(char *path, size_t cap) {
    const char *dir = getenv("TMPDIR");
    int fd;
    if (!dir || !*dir) dir = "/tmp";
    if (snprintf(path, cap, "%s/ai-XXXXXX", dir) >= (int)cap) return NULL;
    fd = mkstemp(path);
    if (fd < 0) return NULL;
    return fdopen(fd, "wb");
}
#endif

static void shell_quote(ai_buf *b, const char *s) {
#if defined(_WIN32)
    ai_buf_puts(b, "\"");
    for (; *s; s++)
        if (*s != '"') ai_buf_putc(b, *s);
    ai_buf_puts(b, "\"");
#else
    ai_buf_puts(b, "'");
    for (; *s; s++) {
        if (*s == '\'') ai_buf_puts(b, "'\\''");
        else ai_buf_putc(b, *s);
    }
    ai_buf_puts(b, "'");
#endif
}

static int curl_timed_out(int pclose_rc, const char *errmsg) {
#ifdef _WIN32
    if (pclose_rc == 28) return 1;
#else
    if (pclose_rc != -1 && WIFEXITED(pclose_rc) && WEXITSTATUS(pclose_rc) == 28) return 1;
#endif
    return errmsg && (strstr(errmsg, "timed out") || strstr(errmsg, "(28)"));
}

static void cfg_line(FILE *f, const char *key, const char *val) {
    fputs(key, f);
    fputs(" = \"", f);
    for (; *val; val++) {
        if (*val == '\n' || *val == '\r') {
            fputc(' ', f); /* never let a value start a new config line */
            continue;
        }
        if (*val == '\\' || *val == '"') fputc('\\', f);
        fputc(*val, f);
    }
    fputs("\"\n", f);
}

static ai_status set_curl_err(ai_t *h, const char *errpath, int pclose_rc) {
    char *errmsg = read_whole_file(errpath);
    ai_status st;
    if (errmsg) {
        size_t n = strlen(errmsg);
        while (n && (errmsg[n - 1] == '\n' || errmsg[n - 1] == '\r' || errmsg[n - 1] == ' '))
            errmsg[--n] = 0;
    }
    st = curl_timed_out(pclose_rc, errmsg) ? AI_ERR_TIMEOUT : AI_ERR_NET;
    if (!errmsg || !*errmsg)
        set_err(h, st, st == AI_ERR_TIMEOUT ? "request timed out" : "request failed (is curl installed?)");
    else if (!strncmp(errmsg, "curl:", 5))
        set_err(h, st, "%s", errmsg);
    else
        set_err(h, st, "curl: %s", errmsg);
    free(errmsg);
    return st;
}

static ai_status http_once(ai_t *h, const char *url, const char *body,
                           char **out, long *status) {
    char bodypath[1024] = "", cfgpath[1024] = "", respath[1024] = "", errpath[1024] = "";
    FILE *bf = NULL, *cf = NULL, *rf = NULL, *ef = NULL, *p = NULL;
    ai_buf cmd = {NULL, 0, 0};
    char codebuf[64] = "", auth[1200];
    char *resp = NULL;
    ai_status st = AI_ERR_NET;
    int code = 0, ok, pclose_rc;

    *out = NULL;
    if (status) *status = 0;

    bf = ai_temp_file(bodypath, sizeof bodypath);
    cf = ai_temp_file(cfgpath, sizeof cfgpath);
    rf = ai_temp_file(respath, sizeof respath);
    ef = ai_temp_file(errpath, sizeof errpath);
    if (!bf || !cf || !rf || !ef) {
        set_err(h, AI_ERR, "cannot create temp files");
        goto done;
    }
    fclose(rf); rf = NULL;
    fclose(ef); ef = NULL;

    {
        size_t n = strlen(body);
        ok = fwrite(body, 1, n, bf) == n;
        if (fclose(bf) != 0) ok = 0;
        bf = NULL;
        if (!ok) {
            set_err(h, AI_ERR, "cannot write request body");
            goto done;
        }
    }

    cfg_line(cf, "url", url);
    cfg_line(cf, "header", "Content-Type: application/json");
    if (h->cfg.api_key && *h->cfg.api_key) {
        snprintf(auth, sizeof auth, "Authorization: Bearer %s", h->cfg.api_key);
        cfg_line(cf, "header", auth);
    }
    {
        char at[1100];
        snprintf(at, sizeof at, "@%s", bodypath);
        cfg_line(cf, "data-binary", at);
    }
    cfg_line(cf, "output", respath);
    cfg_line(cf, "stderr", errpath);
    cfg_line(cf, "write-out", "%{http_code}");
    fprintf(cf, "silent\nshow-error\nconnect-timeout = 10\nmax-time = %.3f\n",
            (double)h->cfg.timeout_ms / 1000.0);
    if (fclose(cf) != 0) {
        cf = NULL;
        set_err(h, AI_ERR, "cannot write curl config");
        goto done;
    }
    cf = NULL;

    ai_buf_puts(&cmd, "curl --config ");
    shell_quote(&cmd, cfgpath);
    p = AI_POPEN(cmd.data, "r");
    if (!p) {
        set_err(h, AI_ERR_NET, "cannot run curl (is it installed?)");
        goto done;
    }
    if (fgets(codebuf, sizeof codebuf, p)) code = (int)strtol(codebuf, NULL, 10);
    pclose_rc = AI_PCLOSE(p);
    p = NULL;
    h->stats.requests++;

    resp = read_whole_file(respath);
    if (code == 0) {
        st = set_curl_err(h, errpath, pclose_rc);
        goto done;
    }
    if (code < 200 || code >= 300) {
        st = set_http_err(h, code, resp);
        if (status) *status = code;
        goto done;
    }
    *out = resp ? resp : xstrdup("");
    resp = NULL;
    if (status) *status = code;
    st = AI_OK;

done:
    if (bf) fclose(bf);
    if (cf) fclose(cf);
    if (rf) fclose(rf);
    if (ef) fclose(ef);
    if (p) AI_PCLOSE(p);
    if (bodypath[0]) remove(bodypath);
    if (cfgpath[0]) remove(cfgpath);
    if (respath[0]) remove(respath);
    if (errpath[0]) remove(errpath);
    free(resp);
    ai_buf_free(&cmd);
    return st;
}

static ai_status http_post(ai_t *h, const char *path, const char *body,
                           char **out, long *status) {
    char url[2048];
    int attempt, attempts;
    ai_status st;
    long code = 0;

    *out = NULL;
    if (status) *status = 0;
    if (check_cfg(h) != AI_OK) return AI_ERR_CONFIG;
    snprintf(url, sizeof url, "%s%s", h->cfg.base_url, path);
    attempts = h->cfg.retries + 1;
    if (attempts < 1) attempts = 1;

    for (attempt = 0; attempt < attempts; attempt++) {
        code = 0;
        st = http_once(h, url, body, out, &code);
        if (st == AI_OK) {
            if (status) *status = code;
            clear_err(h);
            return AI_OK;
        }
        if ((st == AI_ERR_NET || st == AI_ERR_TIMEOUT || code == 429 || code >= 500) && attempt + 1 < attempts) {
            retry_wait(code, attempt);
            continue;
        }
        return st;
    }
    set_err(h, AI_ERR, "request failed");
    return AI_ERR;
}

static ai_status http_stream_post(ai_t *h, const char *path, const char *body,
                                  ai_stream_cb cb, void *ud, char **out) {
    char url[2048], auth[1200];
    char bodypath[1024] = "", cfgpath[1024] = "", errpath[1024] = "", hdrpath[1024] = "";
    FILE *bf = NULL, *cf = NULL, *ef = NULL, *hf = NULL, *p = NULL;
    ai_buf cmd = {NULL, 0, 0};
    ai_sse s;
    char line[4096];
    long code = 0;
    ai_status st = AI_ERR_NET;
    int ok, pclose_rc;

    *out = NULL;
    memset(&s, 0, sizeof s);
    s.h = h;
    s.cb = cb;
    s.ud = ud;

    if (!h->cfg.base_url || !*h->cfg.base_url) {
        set_err(h, AI_ERR_CONFIG, "missing base_url");
        return AI_ERR_CONFIG;
    }
    if ((!h->cfg.api_key || !*h->cfg.api_key) && !is_local(h->cfg.base_url)) {
        set_err(h, AI_ERR_CONFIG, "missing API key: set AI_API_KEY or cfg.api_key");
        return AI_ERR_CONFIG;
    }
    snprintf(url, sizeof url, "%s%s", h->cfg.base_url, path);

    bf = ai_temp_file(bodypath, sizeof bodypath);
    cf = ai_temp_file(cfgpath, sizeof cfgpath);
    ef = ai_temp_file(errpath, sizeof errpath);
    hf = ai_temp_file(hdrpath, sizeof hdrpath);
    if (!bf || !cf || !ef || !hf) {
        set_err(h, AI_ERR, "cannot create temp files");
        goto done;
    }
    fclose(ef);
    ef = NULL;
    fclose(hf);
    hf = NULL;

    {
        size_t n = strlen(body);
        ok = fwrite(body, 1, n, bf) == n;
        if (fclose(bf) != 0) ok = 0;
        bf = NULL;
        if (!ok) {
            set_err(h, AI_ERR, "cannot write request body");
            goto done;
        }
    }

    cfg_line(cf, "url", url);
    cfg_line(cf, "header", "Content-Type: application/json");
    cfg_line(cf, "header", "Accept: text/event-stream");
    if (h->cfg.api_key && *h->cfg.api_key) {
        snprintf(auth, sizeof auth, "Authorization: Bearer %s", h->cfg.api_key);
        cfg_line(cf, "header", auth);
    }
    {
        char at[1100];
        snprintf(at, sizeof at, "@%s", bodypath);
        cfg_line(cf, "data-binary", at);
    }
    cfg_line(cf, "stderr", errpath);
    cfg_line(cf, "dump-header", hdrpath);
    fprintf(cf, "silent\nshow-error\nno-buffer\nconnect-timeout = 10\nmax-time = %.3f\n",
            (double)h->cfg.timeout_ms / 1000.0);
    if (fclose(cf) != 0) {
        cf = NULL;
        set_err(h, AI_ERR, "cannot write curl config");
        goto done;
    }
    cf = NULL;

    ai_buf_puts(&cmd, "curl --config ");
    shell_quote(&cmd, cfgpath);
    p = AI_POPEN(cmd.data, "r");
    if (!p) {
        set_err(h, AI_ERR_NET, "cannot run curl (is it installed?)");
        goto done;
    }
    while (!s.done && fgets(line, sizeof line, p)) sse_feed(&s, line, strlen(line));
    pclose_rc = AI_PCLOSE(p);
    p = NULL;
    h->stats.requests++;
    sse_finish(&s);

    if (s.cancelled) {
        set_err(h, AI_ERR_CANCEL, "cancelled");
        st = AI_ERR_CANCEL;
        goto done;
    }
    if (s.has_err) {
        set_err(h, AI_ERR_API, "api: %s", s.err);
        st = AI_ERR_API;
        goto done;
    }
    code = status_from_headers(hdrpath);
    if (code == 0) {
        st = set_curl_err(h, errpath, pclose_rc);
        goto done;
    }
    if (code < 200 || code >= 300) {
        st = set_http_err(h, code, s.raw.data);
        goto done;
    }
    *out = s.text.data ? s.text.data : xstrdup("");
    s.text.data = NULL;
    if (!*out) {
        set_err(h, AI_ERR_NOMEM, "out of memory");
        goto done;
    }
    clear_err(h);
    st = AI_OK;

done:
    if (bf) fclose(bf);
    if (cf) fclose(cf);
    if (ef) fclose(ef);
    if (hf) fclose(hf);
    if (p) AI_PCLOSE(p);
    if (bodypath[0]) remove(bodypath);
    if (cfgpath[0]) remove(cfgpath);
    if (errpath[0]) remove(errpath);
    if (hdrpath[0]) remove(hdrpath);
    ai_buf_free(&cmd);
    sse_free(&s);
    return st;
}
#endif /* AI_USE_LIBCURL */

/* ---------- errors and stats ---------- */

const char *ai_strerror(ai_status s) {
    switch (s) {
    case AI_OK: return "ok";
    case AI_ERR: return "error";
    case AI_ERR_CONFIG: return "configuration error";
    case AI_ERR_NET: return "network error";
    case AI_ERR_HTTP: return "http error";
    case AI_ERR_PARSE: return "parse error";
    case AI_ERR_API: return "api error";
    case AI_ERR_TOOL: return "tool error";
    case AI_ERR_NOMEM: return "out of memory";
    case AI_ERR_AUTH: return "authentication error";
    case AI_ERR_RATE: return "rate limited";
    case AI_ERR_TIMEOUT: return "timeout";
    case AI_ERR_CANCEL: return "cancelled";
    }
    return "unknown error";
}

const char *ai_last_error(ai_t *h) {
    if (!h) h = g_ai;
    return h && h->err[0] ? h->err : NULL;
}

ai_status ai_last_status(ai_t *h) {
    if (!h) h = g_ai;
    return h ? h->status : AI_ERR;
}

ai_stats ai_get_stats(ai_t *h) {
    ai_stats z = {0, 0, 0, 0, 0};
    if (!h) h = g_ai;
    return h ? h->stats : z;
}

/* ---------- request building and tool dispatch ---------- */

static void emit_params(ai_buf *b, const char *params, int required) {
    const char *p = params;
    int first = 1;
    while (p && *p) {
        const char *k, *ke, *t = NULL;
        while (*p == ',' || *p == ' ' || *p == '\t') p++;
        if (!*p) break;
        k = p;
        while (*p && *p != ':' && *p != ',') p++;
        ke = p;
        while (ke > k && (ke[-1] == ' ' || ke[-1] == '\t')) ke--;
        if (*p == ':') {
            p++;
            while (*p == ' ' || *p == '\t') p++;
            t = p;
            while (*p && *p != ',') p++;
        }
        if (!first) ai_buf_puts(b, ",");
        first = 0;
        jq_n(b, k, (size_t)(ke - k));
        if (!required) {
            const char *type = "string";
            if (t) {
                size_t n = 0;
                while (t + n < p && t[n] != ' ' && t[n] != '\t') n++;
                if (n == 6 && !strncmp(t, "number", 6)) type = "number";
                else if (n == 7 && !strncmp(t, "integer", 7)) type = "integer";
                else if (n == 7 && !strncmp(t, "boolean", 7)) type = "boolean";
            }
            ai_buf_printf(b, ":{\"type\":\"%s\"}", type);
        }
    }
}

static void emit_tools(ai_buf *b, ai_t *h) {
    size_t i;
    if (!h->ntools) return;
    ai_buf_puts(b, ",\"tools\":[");
    for (i = 0; i < h->ntools; i++) {
        const ai_tool *t = &h->tools[i];
        if (i) ai_buf_puts(b, ",");
        ai_buf_puts(b, "{\"type\":\"function\",\"function\":{\"name\":");
        jq(b, t->name);
        ai_buf_puts(b, ",\"description\":");
        jq(b, t->description ? t->description : "");
        ai_buf_puts(b, ",\"parameters\":{\"type\":\"object\",\"properties\":{");
        emit_params(b, t->params, 0);
        ai_buf_puts(b, "},\"required\":[");
        emit_params(b, t->params, 1);
        ai_buf_puts(b, "]}}}");
    }
    ai_buf_puts(b, "],\"tool_choice\":\"auto\"");
}

static char *build_chat_ex(ai_t *h, const ai_msg *msgs, size_t n,
                           int with_tools, int stream) {
    ai_buf b = {NULL, 0, 0};
    size_t i;
    ai_buf_puts(&b, "{\"model\":");
    jq(&b, h->cfg.model);
    ai_buf_printf(&b, ",\"temperature\":%g,\"max_tokens\":%d,\"messages\":[",
                  h->cfg.temperature, h->cfg.max_tokens);
    for (i = 0; i < n; i++) {
        if (i) ai_buf_puts(&b, ",");
        ai_buf_puts(&b, "{\"role\":");
        jq(&b, msgs[i].role ? msgs[i].role : "user");
        ai_buf_puts(&b, ",\"content\":");
        jq(&b, msgs[i].content ? msgs[i].content : "");
        ai_buf_puts(&b, "}");
    }
    ai_buf_puts(&b, "]");
    if (with_tools) emit_tools(&b, h);
    if (h->cfg.json_mode) ai_buf_puts(&b, ",\"response_format\":{\"type\":\"json_object\"}");
    if (stream) ai_buf_puts(&b, ",\"stream\":true");
    ai_buf_puts(&b, "}");
    return b.data;
}

static char *build_chat(ai_t *h, const ai_msg *msgs, size_t n, int with_tools) {
    return build_chat_ex(h, msgs, n, with_tools, 0);
}

static const ai_tool *find_tool(ai_t *h, const char *name) {
    size_t i;
    if (!name) return NULL;
    for (i = 0; i < h->ntools; i++)
        if (!strcmp(h->tools[i].name, name)) return &h->tools[i];
    return NULL;
}

static char *run_tool(ai_t *h, const char *name, const char *args_json) {
    const ai_tool *t = find_tool(h, name);
    jval *args;
    ai_args a;
    ai_buf out = {NULL, 0, 0};
    int ok = 1, rc;

    if (!t || !t->fn) {
        set_err(h, AI_ERR_TOOL, "unknown tool '%s'", name ? name : "(null)");
        return NULL;
    }
    args = json_parse(args_json && *args_json ? args_json : "{}", &ok);
    if (!args || args->t != JOBJ) {
        jfree(args);
        set_err(h, AI_ERR_TOOL, "tool '%s': arguments must be a JSON object", name);
        return NULL;
    }
    a.root = args;
    rc = t->fn(&a, &out, t->userdata);
    jfree(args);
    if (rc != AI_OK) {
        if (out.data && out.len > 0)
            set_err(h, AI_ERR_TOOL, "tool '%s': %s", name, out.data);
        else
            set_err(h, AI_ERR_TOOL, "tool '%s' failed (%d)", name, rc);
        ai_buf_free(&out);
        return NULL;
    }
    if (!out.data) out.data = xstrdup("");
    return out.data;
}

static const char *fn_args_json(jval *fn, char **owned) {
    jval *a = jget(fn, "arguments");
    *owned = NULL;
    if (a && a->t == JSTR) return a->str && *a->str ? a->str : "{}";
    if (a && a->t == JOBJ) {
        ai_buf b = {NULL, 0, 0};
        jdump(&b, a);
        *owned = b.data;
        if (b.data) return b.data;
    }
    return "{}";
}

static char *chat_response(ai_t *h, const char *resp) {
    jval *root, *err, *usage, *choices, *c0, *msg, *tc, *t0, *fn;
    char *out = NULL;
    int ok = 1;

    root = json_parse(resp, &ok);
    if (!root) {
        set_err(h, AI_ERR_PARSE, "invalid JSON from API");
        return NULL;
    }
    err = jget(root, "error");
    if (err) {
        const char *m = jstr(jget(err, "message"));
        if (!m) m = jstr(err);
        set_err(h, AI_ERR_API, "api: %s", m ? m : "request rejected");
        jfree(root);
        return NULL;
    }
    usage = jget(root, "usage");
    if (usage) {
        h->stats.prompt_tokens += (unsigned long)jnum(jget(usage, "prompt_tokens"), 0);
        h->stats.completion_tokens += (unsigned long)jnum(jget(usage, "completion_tokens"), 0);
    }
    choices = jget(root, "choices");
    c0 = jidx(choices, 0);
    if (!c0) {
        set_err(h, AI_ERR_PARSE, "api: no choices in response");
        jfree(root);
        return NULL;
    }
    msg = jget(c0, "message");
    tc = jget(msg, "tool_calls");
    t0 = jidx(tc, 0);
    if (t0) {
        char *owned = NULL;
        fn = jget(t0, "function");
        out = run_tool(h, jstr(jget(fn, "name")), fn_args_json(fn, &owned));
        free(owned);
    } else {
        const char *content = jstr(jget(msg, "content"));
        out = xstrdup(content ? content : "");
    }
    jfree(root);
    return out;
}

/* ---------- built-in math tools ---------- */

static int t_add(ai_args *a, ai_buf *o, void *ud) {
    (void)ud;
    ai_buf_printf(o, "%.10g", ai_arg_num(a, "a", 0) + ai_arg_num(a, "b", 0));
    return AI_OK;
}
static int t_sub(ai_args *a, ai_buf *o, void *ud) {
    (void)ud;
    ai_buf_printf(o, "%.10g", ai_arg_num(a, "a", 0) - ai_arg_num(a, "b", 0));
    return AI_OK;
}
static int t_mul(ai_args *a, ai_buf *o, void *ud) {
    (void)ud;
    ai_buf_printf(o, "%.10g", ai_arg_num(a, "a", 0) * ai_arg_num(a, "b", 0));
    return AI_OK;
}
static int t_div(ai_args *a, ai_buf *o, void *ud) {
    double b = ai_arg_num(a, "b", 0);
    (void)ud;
    if (b == 0) return AI_ERR_TOOL;
    ai_buf_printf(o, "%.10g", ai_arg_num(a, "a", 0) / b);
    return AI_OK;
}
static int t_pow(ai_args *a, ai_buf *o, void *ud) {
    (void)ud;
    ai_buf_printf(o, "%.10g", pow(ai_arg_num(a, "a", 0), ai_arg_num(a, "b", 0)));
    return AI_OK;
}
static int t_sqrt(ai_args *a, ai_buf *o, void *ud) {
    double x = ai_arg_num(a, "x", 0);
    (void)ud;
    if (x < 0) return AI_ERR_TOOL;
    ai_buf_printf(o, "%.10g", sqrt(x));
    return AI_OK;
}
static int t_percent(ai_args *a, ai_buf *o, void *ud) {
    (void)ud;
    ai_buf_printf(o, "%.10g", ai_arg_num(a, "percent", 0) * ai_arg_num(a, "value", 0) / 100);
    return AI_OK;
}

static const ai_tool math_tools[] = {
    {"add", "a+b", "a:number,b:number", t_add, NULL, AI_TOOL_CACHE},
    {"sub", "a-b", "a:number,b:number", t_sub, NULL, AI_TOOL_CACHE},
    {"mul", "a*b", "a:number,b:number", t_mul, NULL, AI_TOOL_CACHE},
    {"div", "a/b", "a:number,b:number", t_div, NULL, AI_TOOL_CACHE},
    {"pow", "a^b", "a:number,b:number", t_pow, NULL, AI_TOOL_CACHE},
    {"sqrt", "sqrt(x)", "x:number", t_sqrt, NULL, AI_TOOL_CACHE},
    {"percent_of", "percent% of value", "percent:number,value:number", t_percent, NULL, AI_TOOL_CACHE},
};

void ai_set_tools(ai_t *h, const ai_tool *tools, size_t n) {
    if (!h) h = ai_default();
    if (!h) return;
    free(h->tools);
    h->tools = NULL;
    h->ntools = 0;
    if (tools && n) ai_add_tools(h, tools, n);
}

void ai_add_tools(ai_t *h, const ai_tool *tools, size_t n) {
    size_t i;
    ai_tool *nt;
    if (!h) h = ai_default();
    if (!h || !tools || !n) return;
    nt = (ai_tool *)realloc(h->tools, (h->ntools + n) * sizeof *nt);
    if (!nt) return;
    h->tools = nt;
    for (i = 0; i < n; i++)
        if (!find_tool(h, tools[i].name)) h->tools[h->ntools++] = tools[i];
}

void ai_use_math(ai_t *h) {
    ai_add_tools(h, math_tools, sizeof math_tools / sizeof math_tools[0]);
}

/* ---------- built-in relative file tools ---------- */

static int safe_rel_path(const char *p) {
    size_t i;
    if (!p || !*p || p[0] == '/' || p[0] == '\\' || strstr(p, "..")) return 0;
    if (((p[0] >= 'a' && p[0] <= 'z') || (p[0] >= 'A' && p[0] <= 'Z')) && p[1] == ':') return 0;
    for (i = 0; p[i]; i++)
        if ((unsigned char)p[i] < 0x20) return 0;
    return 1;
}

static void mk_parents(const char *path) {
    char tmp[4096], *p;
    snprintf(tmp, sizeof tmp, "%s", path);
    tmp[sizeof tmp - 1] = 0;
    for (p = tmp; *p; p++) {
        if (*p == '/' || *p == '\\') {
            char c = *p;
            *p = 0;
            if (*tmp) ai_mkdir(tmp);
            *p = c;
        }
    }
}

static int t_write_file(ai_args *a, ai_buf *out, void *ud) {
    const char *path = ai_arg_str(a, "path", "");
    const char *content = ai_arg_str(a, "content", "");
    FILE *f;
    size_t n, w;
    int cr;
    (void)ud;
    if (!safe_rel_path(path)) { ai_buf_puts(out, "invalid relative path"); return AI_ERR_TOOL; }
    mk_parents(path);
    f = fopen(path, "wb");
    if (!f) { ai_buf_printf(out, "cannot open '%s'", path); return AI_ERR_TOOL; }
    n = strlen(content);
    w = fwrite(content, 1, n, f);
    cr = fclose(f);
    if (w != n || cr != 0) {
        ai_buf_printf(out, "write failed for '%s'", path);
        return AI_ERR_TOOL;
    }
    ai_buf_printf(out, "wrote %lu bytes to %s", (unsigned long)n, path);
    return AI_OK;
}

static int t_read_file(ai_args *a, ai_buf *out, void *ud) {
    const char *path = ai_arg_str(a, "path", "");
    FILE *f;
    char buf[512];
    size_t n;
    (void)ud;
    if (!safe_rel_path(path)) { ai_buf_puts(out, "invalid relative path"); return AI_ERR_TOOL; }
    f = fopen(path, "rb");
    if (!f) { ai_buf_printf(out, "cannot open '%s'", path); return AI_ERR_TOOL; }
    while (out->len < 65536 && (n = fread(buf, 1, sizeof buf, f)) > 0)
        ai_buf_add(out, buf, n);
    if (out->len >= 65536) ai_buf_puts(out, "\n...(truncated)");
    fclose(f);
    return AI_OK;
}

static int t_edit_file(ai_args *a, ai_buf *out, void *ud) {
    const char *path = ai_arg_str(a, "path", "");
    const char *find = ai_arg_str(a, "find", "");
    const char *rep = ai_arg_str(a, "replace", "");
    char *txt, *hit;
    size_t flen, rlen, pre, suf, w1, w2, w3;
    FILE *f;
    int cr;
    (void)ud;

    if (!safe_rel_path(path)) { ai_buf_puts(out, "invalid relative path"); return AI_ERR_TOOL; }
    if (!*find) { ai_buf_puts(out, "find text cannot be empty"); return AI_ERR_TOOL; }
    txt = read_whole_file(path);
    if (!txt) { ai_buf_printf(out, "cannot read '%s'", path); return AI_ERR_TOOL; }
    hit = strstr(txt, find);
    if (!hit) {
        free(txt);
        ai_buf_printf(out, "target text not found in '%s'", path);
        return AI_ERR_TOOL;
    }
    flen = strlen(find);
    if (strstr(hit + flen, find)) {
        free(txt);
        ai_buf_printf(out, "multiple matches in '%s'; include more surrounding context", path);
        return AI_ERR_TOOL;
    }
    rlen = strlen(rep);
    pre = (size_t)(hit - txt);
    suf = strlen(hit + flen);
    f = fopen(path, "wb");
    if (!f) {
        free(txt);
        ai_buf_printf(out, "cannot open '%s' for write", path);
        return AI_ERR_TOOL;
    }
    w1 = pre ? fwrite(txt, 1, pre, f) : 0;
    w2 = rlen ? fwrite(rep, 1, rlen, f) : 0;
    w3 = suf ? fwrite(hit + flen, 1, suf, f) : 0;
    cr = fclose(f);
    free(txt);
    if (w1 != pre || w2 != rlen || w3 != suf || cr != 0) {
        ai_buf_printf(out, "write failed for '%s'", path);
        return AI_ERR_TOOL;
    }
    ai_buf_printf(out, "edited %s", path);
    return AI_OK;
}

static int t_list_files(ai_args *a, ai_buf *out, void *ud) {
    const char *dir = ai_arg_str(a, "dir", ".");
    (void)ud;
    if (!dir || !*dir) dir = ".";
    if (!safe_rel_path(dir)) { ai_buf_puts(out, "invalid relative path"); return AI_ERR_TOOL; }
#if defined(_WIN32)
    {
        WIN32_FIND_DATAA fd;
        HANDLE it;
        char pattern[4200];
        snprintf(pattern, sizeof pattern, "%s/*", dir);
        pattern[sizeof pattern - 1] = 0;
        it = FindFirstFileA(pattern, &fd);
        if (it == INVALID_HANDLE_VALUE) { ai_buf_printf(out, "cannot open '%s'", dir); return AI_ERR_TOOL; }
        do {
            if (strcmp(fd.cFileName, ".") && strcmp(fd.cFileName, "..")) {
                ai_buf_puts(out, fd.cFileName);
                ai_buf_putc(out, '\n');
            }
        } while (FindNextFileA(it, &fd));
        FindClose(it);
    }
#else
    {
        DIR *d = opendir(dir);
        struct dirent *de;
        if (!d) { ai_buf_printf(out, "cannot open '%s'", dir); return AI_ERR_TOOL; }
        while ((de = readdir(d)) != NULL) {
            if (strcmp(de->d_name, ".") && strcmp(de->d_name, "..")) {
                ai_buf_puts(out, de->d_name);
                ai_buf_putc(out, '\n');
            }
        }
        closedir(d);
    }
#endif
    return AI_OK;
}

static const ai_tool file_tools[] = {
    {"write_file", "Create or overwrite a file at relative path; both path and content are required", "path:string,content:string", t_write_file, NULL, 0},
    {"edit_file", "Replace a unique exact text match in a relative file", "path:string,find:string,replace:string", t_edit_file, NULL, 0},
    {"read_file", "Read a relative file", "path:string", t_read_file, NULL, 0},
    {"list_files", "List files in a relative directory", "dir:string", t_list_files, NULL, 0},
};

void ai_use_files(ai_t *h) {
    ai_add_tools(h, file_tools, sizeof file_tools / sizeof file_tools[0]);
}

ai_t *ai_default(void) {
    if (!g_ai) {
        g_ai = ai_open(NULL);
        if (g_ai) ai_use_math(g_ai);
    }
    return g_ai;
}

void ai_shutdown(void) {
    ai_close(g_ai);
    g_ai = NULL;
}

static int try_gemini_fallback(ai_t *h, ai_config *saved) {
    const char *gk = gemini_env_key();
    if (h->status != AI_ERR_RATE || !gk || !h->cfg.base_url ||
        strstr(h->cfg.base_url, "googleapis.com"))
        return 0;
    *saved = h->cfg;
    h->cfg.base_url = AI_GEMINI_BASE_URL;
    h->cfg.api_key = gk;
    h->cfg.model = AI_GEMINI_MODEL;
    clear_err(h);
    return 1;
}

static char *chat_once(ai_t *h, const ai_msg *msgs, size_t n, int with_tools) {
    char *body = build_chat(h, msgs, n, with_tools), *resp = NULL, *out;
    long code = 0;
    ai_config saved;
    int switched = 0;
    if (!body) {
        set_err(h, AI_ERR_NOMEM, "out of memory");
        return NULL;
    }
    if (http_post(h, "/chat/completions", body, &resp, &code) != AI_OK) {
        free(body);
        free(resp);
        if (!try_gemini_fallback(h, &saved)) return NULL;
        switched = 1;
        body = build_chat(h, msgs, n, with_tools);
        if (!body || http_post(h, "/chat/completions", body, &resp, &code) != AI_OK) {
            h->cfg = saved;
            free(body);
            free(resp);
            return NULL;
        }
    }
    if (switched) h->cfg = saved;
    free(body);
    out = chat_response(h, resp);
    free(resp);
    return out;
}

char *ai_ask_h(ai_t *h, const char *prompt, int fresh) {
    ai_msg msgs[2];
    char key[64], *out;

    if (!h) h = ai_default();
    if (!h || !prompt) return NULL;
    clear_err(h);
    make_key(h, "ask", prompt, NULL, 0, key);
    if (h->cfg.cache && !fresh) {
        char *v = cache_get(h, key);
        if (v) return v;
    }
    msgs[0].role = "system";
    msgs[0].content = h->cfg.system;
    msgs[1].role = "user";
    msgs[1].content = prompt;
    out = chat_once(h, msgs, 2, 0);
    if (out && h->cfg.cache) cache_put(h, key, out);
    return out;
}

char *ai_ask(const char *prompt) { return ai_ask_h(NULL, prompt, 0); }
char *ai_ask_fresh(const char *prompt) { return ai_ask_h(NULL, prompt, 1); }

static char *ask_vfmt(ai_t *h, const char *fmt, va_list ap) {
    char *prompt, *out;
    if (!h) h = ai_default();
    if (!h || !fmt) return NULL;
    prompt = xvfmt(fmt, ap);
    if (!prompt) {
        set_err(h, AI_ERR_NOMEM, "out of memory");
        return NULL;
    }
    out = ai_ask_h(h, prompt, 0);
    free(prompt);
    return out;
}

char *ai_askf_h(ai_t *h, const char *fmt, ...) {
    va_list ap;
    char *out;
    va_start(ap, fmt);
    out = ask_vfmt(h, fmt, ap);
    va_end(ap);
    return out;
}

char *ai_askf(const char *fmt, ...) {
    va_list ap;
    char *out;
    va_start(ap, fmt);
    out = ask_vfmt(NULL, fmt, ap);
    va_end(ap);
    return out;
}

static int print_or_err(ai_t *h, char *s) {
    if (s) { puts(s); free(s); return 0; }
    {
        const char *e = ai_last_error(h);
        fprintf(stderr, "error: %s\n", e ? e : "request failed");
    }
    return -1;
}

int ai_say(const char *prompt) {
    return print_or_err(NULL, ai_ask(prompt));
}

int ai_sayf(const char *fmt, ...) {
    va_list ap;
    char *s;
    va_start(ap, fmt);
    s = ask_vfmt(NULL, fmt, ap);
    va_end(ap);
    return print_or_err(NULL, s);
}

static int tools_pure(ai_t *h) {
    size_t i;
    for (i = 0; i < h->ntools; i++)
        if (!(h->tools[i].flags & AI_TOOL_CACHE)) return 0;
    return 1;
}

char *ai_do_h(ai_t *h, const char *instruction) {
    ai_msg msgs[2];
    char key[64], *out;
    double v;
    int cacheable;

    if (!h) h = ai_default();
    if (!h || !instruction) return NULL;
    if (eval_expr(instruction, &v)) return fmt_num(v);
    clear_err(h);
    cacheable = h->cfg.cache && tools_pure(h);
    make_key(h, "do", instruction, NULL, 1, key);
    if (cacheable) {
        char *c = cache_get(h, key);
        if (c) return c;
    }
    msgs[0].role = "system";
    msgs[0].content = h->cfg.system;
    msgs[1].role = "user";
    msgs[1].content = instruction;
    out = chat_once(h, msgs, 2, 1);
    if (out && cacheable) cache_put(h, key, out);
    return out;
}

char *ai_do(const char *instruction) { return ai_do_h(NULL, instruction); }

char *ai_call(ai_t *h, const char *name, const char *args_json) {
    unsigned long long k;
    char key[64], *out;
    const ai_tool *t;
    int cacheable;

    if (!h) h = ai_default();
    if (!h || !name || !args_json) return NULL;
    clear_err(h);
    t = find_tool(h, name);
    cacheable = h->cfg.cache && t && (t->flags & AI_TOOL_CACHE);
    k = fnv(1469598103934665603ULL, "call");
    k = fnv(k, name);
    k = fnv(k, args_json);
    snprintf(key, sizeof key, "call%016llx", k);
    if (cacheable) {
        char *v = cache_get(h, key);
        if (v) return v;
    }
    out = run_tool(h, name, args_json);
    if (out && cacheable) cache_put(h, key, out);
    return out;
}

char *ai_chat(ai_t *h, const ai_msg *msgs, size_t n) {
    if (!h) h = ai_default();
    if (!h || !msgs || n == 0) return NULL;
    clear_err(h);
    return chat_once(h, msgs, n, 0);
}

/* ---------- streaming API ---------- */

static char *stream_request(ai_t *h, const ai_msg *msgs, size_t n,
                            ai_stream_cb cb, void *ud, int cache) {
    char key[64];
    char *body, *out = NULL;

    if (cache) {
        make_key(h, "ask", msgs[n - 1].content, NULL, 0, key);
        if (h->cfg.cache) {
            char *v = cache_get(h, key);
            if (v) {
                if (cb && cb(v, ud) != 0) {
                    ai_free(v);
                    set_err(h, AI_ERR_CANCEL, "cancelled");
                    return NULL;
                }
                return v;
            }
        }
    }
    body = build_chat_ex(h, msgs, n, 0, 1);
    if (!body) {
        set_err(h, AI_ERR_NOMEM, "out of memory");
        return NULL;
    }
    if (http_stream_post(h, "/chat/completions", body, cb, ud, &out) != AI_OK) {
        free(body);
        return NULL;
    }
    free(body);
    if (out && cache && h->cfg.cache) cache_put(h, key, out);
    return out;
}

char *ai_ask_stream_h(ai_t *h, const char *prompt, ai_stream_cb cb, void *ud) {
    ai_msg msgs[2];
    if (!h) h = ai_default();
    if (!h || !prompt) return NULL;
    clear_err(h);
    msgs[0].role = "system";
    msgs[0].content = h->cfg.system;
    msgs[1].role = "user";
    msgs[1].content = prompt;
    return stream_request(h, msgs, 2, cb, ud, 1);
}

char *ai_ask_stream(const char *prompt, ai_stream_cb cb, void *ud) {
    return ai_ask_stream_h(NULL, prompt, cb, ud);
}

char *ai_chat_stream(ai_t *h, const ai_msg *msgs, size_t n,
                     ai_stream_cb cb, void *ud) {
    if (!h) h = ai_default();
    if (!h || !msgs || n == 0) return NULL;
    clear_err(h);
    return stream_request(h, msgs, n, cb, ud, 0);
}

/* ---------- multi-step tool loop ---------- */

typedef struct {
    char *role;
    char *content;
    char *tool_calls;
    char *tool_call_id;
} ai_rmsg;

static void rmsg_free_all(ai_rmsg *v, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        free(v[i].role);
        free(v[i].content);
        free(v[i].tool_calls);
        free(v[i].tool_call_id);
    }
    free(v);
}

static int rmsg_push(ai_rmsg **v, size_t *n, size_t *cap,
                     const char *role, const char *content,
                     const char *tool_calls, const char *tool_call_id) {
    ai_rmsg *m;
    char *r, *c = NULL, *tc = NULL, *id = NULL;

    if (*n == *cap) {
        size_t nc = *cap ? *cap * 2 : 8;
        ai_rmsg *nv = (ai_rmsg *)realloc(*v, nc * sizeof *nv);
        if (!nv) return -1;
        *v = nv;
        *cap = nc;
    }
    r = xstrdup(role ? role : "user");
    if (content) c = xstrdup(content);
    if (tool_calls) tc = xstrdup(tool_calls);
    if (tool_call_id) id = xstrdup(tool_call_id);
    if (!r || (content && !c) || (tool_calls && !tc) || (tool_call_id && !id)) {
        free(r);
        free(c);
        free(tc);
        free(id);
        return -1;
    }
    m = &(*v)[(*n)++];
    m->role = r;
    m->content = c;
    m->tool_calls = tc;
    m->tool_call_id = id;
    return 0;
}

static char *build_run_body(ai_t *h, const ai_rmsg *m, size_t n) {
    ai_buf b = {NULL, 0, 0};
    size_t i;

    ai_buf_puts(&b, "{\"model\":");
    jq(&b, h->cfg.model);
    ai_buf_printf(&b, ",\"temperature\":%g,\"max_tokens\":%d,\"messages\":[",
                  h->cfg.temperature, h->cfg.max_tokens);
    for (i = 0; i < n; i++) {
        if (i) ai_buf_puts(&b, ",");
        ai_buf_puts(&b, "{\"role\":");
        jq(&b, m[i].role);
        ai_buf_puts(&b, ",\"content\":");
        if (m[i].content) jq(&b, m[i].content);
        else ai_buf_puts(&b, "null");
        if (m[i].tool_calls) {
            ai_buf_puts(&b, ",\"tool_calls\":");
            ai_buf_puts(&b, m[i].tool_calls);
        }
        if (m[i].tool_call_id) {
            ai_buf_puts(&b, ",\"tool_call_id\":");
            jq(&b, m[i].tool_call_id);
        }
        ai_buf_puts(&b, "}");
    }
    ai_buf_puts(&b, "]");
    emit_tools(&b, h);
    if (h->cfg.json_mode) ai_buf_puts(&b, ",\"response_format\":{\"type\":\"json_object\"}");
    ai_buf_puts(&b, "}");
    return b.data;
}

/* 0 = final answer, 1 = tools ran and history grew, -1 = error */
static int run_round(ai_t *h, ai_rmsg **msgs, size_t *n, size_t *cap,
                     const char *resp, char **final) {
    jval *root, *usage, *choices, *c0, *msg, *tc;
    char *content = NULL, *calls = NULL;
    size_t i, count;
    int ok = 1;

    *final = NULL;
    root = json_parse(resp, &ok);
    if (!root) {
        set_err(h, AI_ERR_PARSE, "invalid JSON from API");
        return -1;
    }
    if (jget(root, "error")) {
        jval *err = jget(root, "error");
        const char *m = jstr(jget(err, "message"));
        if (!m) m = jstr(err);
        set_err(h, AI_ERR_API, "api: %s", m ? m : "request rejected");
        jfree(root);
        return -1;
    }
    usage = jget(root, "usage");
    if (usage) {
        h->stats.prompt_tokens += (unsigned long)jnum(jget(usage, "prompt_tokens"), 0);
        h->stats.completion_tokens += (unsigned long)jnum(jget(usage, "completion_tokens"), 0);
    }
    choices = jget(root, "choices");
    c0 = jidx(choices, 0);
    if (!c0) {
        set_err(h, AI_ERR_PARSE, "api: no choices in response");
        jfree(root);
        return -1;
    }
    msg = jget(c0, "message");
    content = xstrdup(jstr(jget(msg, "content")) ? jstr(jget(msg, "content")) : "");
    if (!content) {
        set_err(h, AI_ERR_NOMEM, "out of memory");
        jfree(root);
        return -1;
    }
    tc = jget(msg, "tool_calls");
    count = tc && tc->t == JARR ? tc->n : 0;
    if (count == 0) {
        *final = content;
        jfree(root);
        return 0;
    }

    {
        ai_buf cb = {NULL, 0, 0};
        ai_buf_puts(&cb, "[");
        for (i = 0; i < count; i++) {
            jval *t0 = jidx(tc, i), *fn = jget(t0, "function");
            const char *id = jstr(jget(t0, "id"));
            const char *name = jstr(jget(fn, "name"));
            char *owned = NULL;
            const char *args = fn_args_json(fn, &owned);
            char idbuf[48];
            if (!id || !*id) {
                snprintf(idbuf, sizeof idbuf, "call_%lu", (unsigned long)i);
                id = idbuf;
            }
            if (i) ai_buf_puts(&cb, ",");
            ai_buf_puts(&cb, "{\"id\":");
            jq(&cb, id);
            ai_buf_puts(&cb, ",\"type\":\"function\",\"function\":{\"name\":");
            jq(&cb, name ? name : "");
            ai_buf_puts(&cb, ",\"arguments\":");
            jq(&cb, args);
            ai_buf_puts(&cb, "}}");
            free(owned);
        }
        ai_buf_puts(&cb, "]");
        calls = cb.data;
    }
    if (!calls ||
        rmsg_push(msgs, n, cap, "assistant",
                  content && *content ? content : NULL, calls, NULL) != 0) {
        free(content);
        free(calls);
        jfree(root);
        set_err(h, AI_ERR_NOMEM, "out of memory");
        return -1;
    }
    free(calls);
    free(content);

    for (i = 0; i < count; i++) {
        jval *t0 = jidx(tc, i), *fn = jget(t0, "function");
        const char *id = jstr(jget(t0, "id"));
        const char *name = jstr(jget(fn, "name"));
        char *owned = NULL;
        const char *args = fn_args_json(fn, &owned);
        char idbuf[48], ebuf[600];
        char *out;
        if (!id || !*id) {
            snprintf(idbuf, sizeof idbuf, "call_%lu", (unsigned long)i);
            id = idbuf;
        }
        out = run_tool(h, name, args);
        free(owned);
        if (!out) {
            const char *e = ai_last_error(h);
            snprintf(ebuf, sizeof ebuf, "error: %s", e ? e : "tool failed");
            out = xstrdup(ebuf);
        }
        if (!out || rmsg_push(msgs, n, cap, "tool", out, NULL, id) != 0) {
            free(out);
            jfree(root);
            set_err(h, AI_ERR_NOMEM, "out of memory");
            return -1;
        }
        free(out);
    }
    jfree(root);
    return 1;
}

char *ai_run_h(ai_t *h, const char *instruction, int max_steps) {
    ai_rmsg *msgs = NULL;
    size_t n = 0, cap = 0;
    char *body, *resp = NULL, *final = NULL;
    long code = 0;
    int step, r, switched = 0;
    ai_config saved;
    double v;

    if (!h) h = ai_default();
    if (!h || !instruction) return NULL;
    if (eval_expr(instruction, &v)) return fmt_num(v);
    clear_err(h);
    if (!h->ntools) return ai_ask_h(h, instruction, 0);
    if (max_steps <= 0) max_steps = 8;
    if (max_steps > 24) max_steps = 24;
    {
        ai_buf sb = {NULL, 0, 0};
        ai_buf_puts(&sb, "Use the provided tools directly instead of printing code in chat. Only read/list existing files if the task asks to inspect or edit them.");
        if (h->cfg.system && *h->cfg.system && strcmp(h->cfg.system, AI_DEF_SYS) != 0) {
            ai_buf_puts(&sb, " ");
            ai_buf_puts(&sb, h->cfg.system);
        }
        if (!sb.data || rmsg_push(&msgs, &n, &cap, "system", sb.data, NULL, NULL) != 0 ||
            rmsg_push(&msgs, &n, &cap, "user", instruction, NULL, NULL) != 0) {
            ai_buf_free(&sb);
            rmsg_free_all(msgs, n);
            set_err(h, AI_ERR_NOMEM, "out of memory");
            return NULL;
        }
        ai_buf_free(&sb);
    }

    for (step = 0; step < max_steps; step++) {
        body = build_run_body(h, msgs, n);
        if (!body) {
            set_err(h, AI_ERR_NOMEM, "out of memory");
            break;
        }
        if (http_post(h, "/chat/completions", body, &resp, &code) != AI_OK) {
            free(body);
            if (!switched && try_gemini_fallback(h, &saved)) {
                switched = 1;
                step--;
                continue;
            }
            if (h->status == AI_ERR_HTTP && step + 1 < max_steps &&
                (strstr(h->err, "tool call validation") ||
                 strstr(h->err, "tool_use_failed") ||
                 strstr(h->err, "did not match schema"))) {
                char nudge[640];
                snprintf(nudge, sizeof nudge,
                         "Your tool call was rejected (%s). Retry the tool call with all required arguments.",
                         h->err);
                if (rmsg_push(&msgs, &n, &cap, "user", nudge, NULL, NULL) == 0) {
                    clear_err(h);
                    continue;
                }
            }
            break;
        }
        free(body);
        r = run_round(h, &msgs, &n, &cap, resp, &final);
        free(resp);
        resp = NULL;
        if (r < 0) break;
        if (r == 0) {
            if (switched) h->cfg = saved;
            rmsg_free_all(msgs, n);
            return final;
        }
    }
    if (switched) h->cfg = saved;
    if (!h->err[0]) set_err(h, AI_ERR_TOOL, "no answer after %d tool steps", max_steps);
    free(final);
    rmsg_free_all(msgs, n);
    return NULL;
}

char *ai_run(const char *instruction) { return ai_run_h(NULL, instruction, 0); }

/* ---------- conversations ---------- */

struct ai_conv {
    ai_t *h;
    ai_msg *m;
    size_t n, cap;
};

static int conv_push(ai_conv *c, const char *role, const char *content) {
    char *r, *t;
    if (c->n == c->cap) {
        size_t nc = c->cap ? c->cap * 2 : 8;
        ai_msg *nm = (ai_msg *)realloc(c->m, nc * sizeof *nm);
        if (!nm) return -1;
        c->m = nm;
        c->cap = nc;
    }
    r = xstrdup(role ? role : "user");
    t = xstrdup(content ? content : "");
    if (!r || !t) {
        free(r);
        free(t);
        return -1;
    }
    c->m[c->n].role = r;
    c->m[c->n].content = t;
    c->n++;
    return 0;
}

static void conv_clear(ai_conv *c) {
    size_t i;
    for (i = 0; i < c->n; i++) {
        free((void *)c->m[i].role);
        free((void *)c->m[i].content);
    }
    c->n = 0;
}

ai_conv *ai_conv_new(ai_t *h) {
    ai_conv *c;
    if (!h) h = ai_default();
    if (!h) return NULL;
    c = (ai_conv *)calloc(1, sizeof *c);
    if (!c) return NULL;
    c->h = h;
    if (conv_push(c, "system", h->cfg.system) != 0) {
        set_err(h, AI_ERR_NOMEM, "out of memory");
        ai_conv_free(c);
        return NULL;
    }
    return c;
}

void ai_conv_free(ai_conv *c) {
    if (!c) return;
    conv_clear(c);
    free(c->m);
    free(c);
}

int ai_conv_add(ai_conv *c, const char *role, const char *content) {
    if (!c || !role || !content) return -1;
    if (conv_push(c, role, content) != 0) {
        set_err(c->h, AI_ERR_NOMEM, "out of memory");
        return -1;
    }
    return 0;
}

static char *conv_turn(ai_conv *c, const char *text, ai_stream_cb cb, void *ud, int stream) {
    char *r;
    if (!c || !text) return NULL;
    if (conv_push(c, "user", text) != 0) {
        set_err(c->h, AI_ERR_NOMEM, "out of memory");
        return NULL;
    }
    r = stream ? ai_chat_stream(c->h, c->m, c->n, cb, ud) : ai_chat(c->h, c->m, c->n);
    if (!r) {
        /* Roll back the failed user turn so retries do not duplicate it. */
        c->n--;
        free((void *)c->m[c->n].role);
        free((void *)c->m[c->n].content);
        return NULL;
    }
    if (conv_push(c, "assistant", r) != 0) {
        set_err(c->h, AI_ERR_NOMEM, "out of memory");
        ai_free(r);
        return NULL;
    }
    return r;
}

char *ai_conv_send(ai_conv *c, const char *text) {
    return conv_turn(c, text, NULL, NULL, 0);
}

char *ai_conv_send_stream(ai_conv *c, const char *text,
                          ai_stream_cb cb, void *ud) {
    return conv_turn(c, text, cb, ud, 1);
}

void ai_conv_reset(ai_conv *c) {
    if (!c) return;
    conv_clear(c);
    if (conv_push(c, "system", c->h->cfg.system) != 0)
        set_err(c->h, AI_ERR_NOMEM, "out of memory");
}

size_t ai_conv_len(const ai_conv *c) { return c ? c->n : 0; }

/* ---------- runtime configuration ---------- */

static int replace_str(char **dst, const char *v) {
    char *n = xstrdup(v ? v : "");
    if (!n) return -1;
    free(*dst);
    *dst = n;
    return 0;
}

int ai_set_model(ai_t *h, const char *model) {
    if (!h) h = ai_default();
    if (!h || !model || !*model) return -1;
    if (replace_str(&h->model, model) != 0) return -1;
    h->cfg.model = h->model;
    return 0;
}

int ai_set_system(ai_t *h, const char *system) {
    if (!h) h = ai_default();
    if (!h || !system) return -1;
    if (replace_str(&h->system, system) != 0) return -1;
    h->cfg.system = h->system;
    return 0;
}

int ai_set_base_url(ai_t *h, const char *base_url) {
    size_t n;
    if (!h) h = ai_default();
    if (!h || !base_url || !*base_url) return -1;
    if (replace_str(&h->base_url, base_url) != 0) return -1;
    n = strlen(h->base_url);
    while (n > 0 && h->base_url[n - 1] == '/') h->base_url[--n] = 0;
    h->cfg.base_url = h->base_url;
    return 0;
}

int ai_set_key(ai_t *h, const char *api_key) {
    if (!h) h = ai_default();
    if (!h) return -1;
    if (replace_str(&h->api_key, api_key ? api_key : "") != 0) return -1;
    h->cfg.api_key = h->api_key;
    return 0;
}

void ai_set_temperature(ai_t *h, double temperature) {
    if (!h) h = ai_default();
    if (!h) return;
    h->cfg.temperature = temperature < 0 ? 0 : temperature;
}

void ai_set_max_tokens(ai_t *h, int max_tokens) {
    if (!h) h = ai_default();
    if (!h || max_tokens <= 0) return;
    h->cfg.max_tokens = max_tokens;
}

void ai_set_timeout(ai_t *h, int timeout_ms) {
    if (!h) h = ai_default();
    if (!h || timeout_ms <= 0) return;
    h->cfg.timeout_ms = timeout_ms;
}

void ai_set_cache(ai_t *h, int on) {
    if (!h) h = ai_default();
    if (!h) return;
    h->cfg.cache = on ? 1 : 0;
}

void ai_set_json_mode(ai_t *h, int on) {
    if (!h) h = ai_default();
    if (!h) return;
    h->cfg.json_mode = on ? 1 : 0;
}

void ai_use_groq(ai_t *h) {
    if (!h) h = ai_default();
    if (!h) return;
    ai_set_base_url(h, "https://api.groq.com/openai/v1");
    ai_set_model(h, AI_DEFAULT_MODEL);
}

void ai_use_openai(ai_t *h) {
    if (!h) h = ai_default();
    if (!h) return;
    ai_set_base_url(h, "https://api.openai.com/v1");
    ai_set_model(h, "gpt-4o-mini");
}

void ai_use_ollama(ai_t *h) {
    if (!h) h = ai_default();
    if (!h) return;
    ai_set_base_url(h, "http://localhost:11434/v1");
    ai_set_model(h, "llama3.1");
    if (!h->cfg.api_key || !*h->cfg.api_key) ai_set_key(h, "ollama");
}

void ai_use_openrouter(ai_t *h) {
    if (!h) h = ai_default();
    if (!h) return;
    ai_set_base_url(h, "https://openrouter.ai/api/v1");
    ai_set_model(h, "openai/gpt-4o-mini");
}

void ai_use_gemini(ai_t *h) {
    const char *gk;
    if (!h) h = ai_default();
    if (!h) return;
    ai_set_base_url(h, AI_GEMINI_BASE_URL);
    ai_set_model(h, AI_GEMINI_MODEL);
    gk = gemini_env_key();
    if (gk) ai_set_key(h, gk);
}

/* ---------- JSON mode ---------- */

ai_json *ai_ask_json(ai_t *h, const char *prompt) {
    char *s, *p;
    ai_json *j;
    int old;

    if (!h) h = ai_default();
    if (!h || !prompt) return NULL;
    old = h->cfg.json_mode;
    h->cfg.json_mode = 1;
    s = ai_ask_h(h, prompt, 0);
    h->cfg.json_mode = old;
    if (!s) return NULL;
    p = s;
    while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++;
    if (!strncmp(p, "```", 3)) {
        char *end;
        p += 3;
        if (!strncmp(p, "json", 4)) p += 4;
        while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++;
        end = strstr(p, "```");
        if (end) *end = 0;
    }
    j = ai_json_parse(p);
    if (!j) set_err(h, AI_ERR_PARSE, "model did not return valid JSON");
    ai_free(s);
    return j;
}

char *ai_raw(ai_t *h, const char *request_json) {
    char *resp = NULL;
    long code = 0;

    if (!h) h = ai_default();
    if (!h || !request_json) return NULL;
    clear_err(h);
    if (http_post(h, "/chat/completions", request_json, &resp, &code) != AI_OK) {
        free(resp);
        return NULL;
    }
    return resp;
}

#undef AI_POPEN
#undef AI_PCLOSE
#undef AI_VSNPRINTF_COUNT

#endif /* AI_IMPLEMENTED */
#endif /* AI_IMPLEMENTATION */
