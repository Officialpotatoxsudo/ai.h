# ai.h

Single-header AI runtime for C (v0.2.0). OpenAI-compatible: works with
OpenAI, Groq, OpenRouter, LM Studio, Ollama, and any `/v1/chat/completions`
endpoint.

```c
#define AI_IMPLEMENTATION      /* in exactly one .c file */
#include "ai.h"

int main(void) {
    char *s = ai_ask("Explain pointers in one sentence.");
    if (!s) { fprintf(stderr, "%s\n", ai_last_error(NULL)); return 1; }
    printf("%s\n", s);
    ai_free(s);
}
```

```sh
export AI_API_KEY=gsk_...     # default provider: Groq (qwen/qwen3.8-27b)
cc -std=c11 main.c -lm -o app
./app
```

**The model chooses, C executes.** Registered tools and arithmetic run as plain
C functions; the model routes intent. Prompt responses are cached in RAM and on
disk (`.ai-cache/`).

## Compilers & Transport

Uses only the C standard library plus small POSIX / `_WIN32` shims. Compiles
cleanly with `-Wall -Wextra -Wpedantic` on:

- GCC / Clang (`-std=c99` to `-std=c2x`, `gnu89`)
- MinGW-w64 / LLVM-MinGW (x86_64, i686, ARM64)
- MSVC 2015+ / Visual Studio (compile as C)
- C++11/17 (`extern "C"`)

HTTPS uses the system `curl` binary (preinstalled on macOS, Windows 10+, and
Linux). Define `AI_USE_LIBCURL` to link `libcurl` directly for connection reuse
without child processes:

```sh
cc -std=c11 -DAI_USE_LIBCURL main.c -lcurl -lm -o app
```

Windows notes: Dev-C++ needs `-std=c11`; MSVC needs VS2015+ for `snprintf`; on
pre-Windows 10, put `curl.exe` on `PATH`.

## Configuration

### Environment & compile-time defaults

| Env var | Macro override | Default |
|---|---|---|
| `AI_BASE_URL` | `AI_DEFAULT_BASE_URL` | `https://api.groq.com/openai/v1` |
| `AI_API_KEY` / `OPENAI_API_KEY` | `AI_DEFAULT_API_KEY` | `""` (falls back to `GEMINI_API_KEY` / `GOOGLE_API_KEY`; not needed for localhost) |
| `AI_MODEL` | `AI_DEFAULT_MODEL` | `qwen/qwen3.8-27b` |
| `AI_CACHE_DIR` | — | `.ai-cache` |

Local Ollama example:

```sh
export AI_BASE_URL=http://localhost:11434/v1
export AI_MODEL=llama3.1
```

> Do not bake production keys into distributed binaries with `-DAI_DEFAULT_API_KEY`;
> strings compiled into a binary can be extracted.

### Handles & `ai_config`

```c
ai_config cfg;
ai_config_default(&cfg);          /* compile-time defaults, then env */
cfg.model       = "gpt-4o-mini";
cfg.base_url    = "https://api.openai.com/v1";
cfg.temperature = 0.2;
cfg.max_tokens  = 1024;
cfg.timeout_ms  = 20000;
cfg.cache_ttl   = 3600;           /* seconds; 0 = never expire */

ai_t *h = ai_open(&cfg);
/* ... */
ai_close(h);
```

Passing `NULL` for `ai_t *h` uses the lazy global handle (`ai_default()`, which
loads math tools). Call `ai_shutdown()` on exit to free it.

- `ai_config` fields: `base_url`, `api_key`, `model`, `system`, `temperature`
  (`0.0`), `max_tokens` (`4096`), `timeout_ms` (`30000`), `retries` (`2` on
  `429`/`5xx`/network/timeout), `cache` (`1`), `cache_dir` (`".ai-cache"`),
  `cache_ttl` (`0`), `json_mode` (`0`).
- String setters (`0` on success, `-1` on error): `ai_set_model`,
  `ai_set_system`, `ai_set_base_url`, `ai_set_key`.
- Value setters (`void`): `ai_set_temperature`, `ai_set_max_tokens`,
  `ai_set_timeout`, `ai_set_cache`, `ai_set_json_mode`.
- Presets: `ai_use_groq`, `ai_use_openai`, `ai_use_ollama`, `ai_use_openrouter`, `ai_use_gemini` (`GEMINI_API_KEY` / `GOOGLE_API_KEY` also auto-fallback on `429` rate limit).

## API

Every returned `char *` must be freed with `ai_free()` (safe on `NULL`).

### Prompting & chat

- `ai_ask(prompt)` / `ai_ask_fresh(prompt)` / `ai_ask_h(h, prompt, fresh)` —
  prompt → text (`fresh` skips cache read).
- `ai_askf(fmt, ...)` / `ai_askf_h(h, fmt, ...)` — `printf`-formatted prompt → text.
- `ai_say(prompt)` / `ai_sayf(fmt, ...)` — one-liner: ask, print to `stdout` (or error to `stderr`), free (`0` on ok, `-1` on error).
- `ai_chat(h, msgs, n)` — send `ai_msg` array (`{role, content}`), uncached.
- `ai_raw(h, request_json)` — POST raw JSON to `/chat/completions`, return raw body.

### Streaming

```c
static int on_text(const char *delta, void *ud) {
    fputs(delta, stdout);
    fflush(stdout);
    return 0;               /* nonzero cancels -> returns NULL, AI_ERR_CANCEL */
}

char *full = ai_ask_stream("Write a haiku about C.", on_text, NULL);
ai_free(full);
```

- `ai_ask_stream(prompt, cb, ud)` / `ai_ask_stream_h(h, prompt, cb, ud)` — SSE
  streaming; caches full output on completion (on cache hit, calls `cb` once).
- `ai_chat_stream(h, msgs, n, cb, ud)` — streams `ai_msg` array, uncached.
- Cancelling via nonzero `cb` return aborts the transfer, sets `AI_ERR_CANCEL`,
  returns `NULL`, and does not cache partial text.

### Local math & scalar helpers

- `ai_calc(expr, &ok)` / `ai_calc_str(expr)` — offline evaluator (`+ - * / % ^`,
  unary `+/-`, `(...)` depth 64, `sqrt()`, `abs()`). Never touches the network.
- `ai_number(prompt, fallback)` / `ai_number_h(h, prompt, fallback)` — parse
  `double` from model reply.
- `ai_bool(prompt, fallback)` / `ai_bool_h(h, prompt, fallback)` — parse `y/t/1`
  or `n/f/0` from model reply.

### Tools & agent loop

```c
static int word_count(ai_args *a, ai_buf *out, void *ud) {
    const char *s = ai_arg_str(a, "text", "");
    (void)ud;
    ai_buf_printf(out, "%lu", (unsigned long)strlen(s));
    return AI_OK;
}

static const ai_tool tools[] = {
    {"word_count", "Count characters in text", "text:string", word_count, NULL, AI_TOOL_CACHE},
};

ai_t *h = ai_open(NULL);
ai_set_tools(h, tools, 1);   /* replaces tool list; strings must outlive handle */
ai_add_tools(h, more, 1);    /* appends tools without replacing existing ones */
ai_use_math(h);              /* idempotent; adds add/sub/mul/div/pow/sqrt/percent_of */
ai_use_files(h);             /* idempotent; adds write_file/edit_file/read_file/list_files (relative paths) */
```

- `params` format: comma-separated `name:type` (`string`, `number`, `integer`,
  `boolean`), all marked `required` in JSON Schema.
- Tool helpers: `ai_arg_str`, `ai_arg_num`, `ai_arg_int`, `ai_arg_bool`,
  `ai_buf_puts`, `ai_buf_printf`, `ai_buf_free`.
- `AI_TOOL_CACHE` marks a pure tool: `ai_call` caches pure tools; `ai_do` caches
  only when all registered tools have `AI_TOOL_CACHE`.
- Execution:
  - `ai_call(h, name, args_json)` — invoke C tool directly (offline).
  - `ai_do(instr)` / `ai_do_h(h, instr)` — tries `ai_calc` first; else model
    picks one tool and C returns its raw output.
  - `ai_run(instr)` / `ai_run_h(h, instr, max_steps)` — tries `ai_calc` first;
    multi-step tool loop (`max_steps`: `0` → `8`, max `24`). Tool errors feed
    back to the model; rounds are uncached.

### Conversations

```c
ai_conv *c = ai_conv_new(NULL);
char *a = ai_conv_send(c, "My name is Ada.");
ai_free(a);
char *b = ai_conv_send(c, "What is my name?");
ai_free(b);
ai_conv_free(c);
```

- `ai_conv_new(h)`, `ai_conv_free(c)`, `ai_conv_add(c, role, content)`,
  `ai_conv_send(c, text)`, `ai_conv_send_stream(c, text, cb, ud)`,
  `ai_conv_reset(c)`, `ai_conv_len(c)`.
- Failed sends roll back the pending user turn so retries do not duplicate it.
- Close `h` after freeing conversations that borrow it.

### JSON

- `ai_ask_json(h, prompt)` — sets `json_mode` for one request, strips optional
  ` ```json ` fences, and parses into `ai_json *`.
- Parser & accessors: `ai_json_parse`, `ai_json_free`, `ai_json_get`,
  `ai_json_at`, `ai_json_str`, `ai_json_num`, `ai_json_bool`, `ai_json_len`,
  `ai_json_typeof` (`AI_JSON_NULL`, `AI_JSON_BOOL`, `AI_JSON_NUM`, `AI_JSON_STR`,
  `AI_JSON_ARR`, `AI_JSON_OBJ`). Children are borrowed; free only the root.

### Errors, stats & cache

- `ai_last_status(h)` returns `ai_status`: `AI_OK` (`0`), `AI_ERR`,
  `AI_ERR_CONFIG`, `AI_ERR_NET`, `AI_ERR_HTTP`, `AI_ERR_PARSE`, `AI_ERR_API`,
  `AI_ERR_TOOL`, `AI_ERR_NOMEM`, `AI_ERR_AUTH` (`401`/`403`), `AI_ERR_RATE`
  (`429`), `AI_ERR_TIMEOUT` (`408`/timeout), `AI_ERR_CANCEL`.
- `ai_last_error(h)` returns the last error string (`NULL` if none);
  `ai_strerror(s)` returns a static label.
- `ai_get_stats(h)` returns `ai_stats` (`requests`, `cache_hits`,
  `cache_misses`, `prompt_tokens`, `completion_tokens`).
- `ai_cache_clear(h)` clears the 64-entry LRU RAM cache and `.ai-cache/` files.
  Cache keys hash tag, `base_url`, `model`, `system`, `json_mode`, prompt, and
  (for `ai_do`) tool signatures; `temperature` is excluded.

## Build & Test

```sh
make            # examples + tests
make test       # offline test suite (tests/mock_server.py)
make asan       # offline tests under ASan + UBSan
make libcurl    # offline tests with -DAI_USE_LIBCURL -lcurl
make clean      # remove binaries, dSYMs, and cache dirs
```

## Notes

- Handles (`ai_t`) and conversations (`ai_conv`) are not thread-safe; use one
  handle per thread.
- Cache files in `.ai-cache/` are unencrypted plaintext.
- On older MinGW CRTs, prefer `%d`/`%lu` over `%zu` in tool output.
- License: MIT ([LICENSE](LICENSE)).
