#define AI_IMPLEMENTATION
#include "../ai.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void calc_tests(void) {
    int ok = 0;
    char *s;

    assert(fabs(ai_calc("2*(3+4)", &ok) - 14) < 1e-9 && ok);
    assert(fabs(ai_calc("2^3^2", &ok) - 512) < 1e-9 && ok);
    assert(fabs(ai_calc("-2^2", &ok) + 4) < 1e-9 && ok);
    assert(fabs(ai_calc("sqrt(144)+1", &ok) - 13) < 1e-9 && ok);
    assert(fabs(ai_calc("abs(-7)", &ok) - 7) < 1e-9 && ok);
    assert(ai_calc("2+", &ok) == 0 && !ok);
    assert(ai_calc("1/0", &ok) == 0 && !ok);
    assert(ai_calc("1%0", &ok) == 0 && !ok);
    assert(ai_calc("sqrt(-1)", &ok) == 0 && !ok);
    assert(ai_calc("(-2)^0.5", &ok) == 0 && !ok);
    assert(ai_calc("1e308*1e308", &ok) == 0 && !ok);
    {
        char deep[300];
        int i;
        for (i = 0; i < 80; i++) deep[i] = '(';
        deep[80] = '1';
        for (i = 0; i < 80; i++) deep[81 + i] = ')';
        deep[161] = 0;
        assert(ai_calc(deep, &ok) == 0 && !ok);
        for (i = 0; i < 80; i++) deep[i] = '-';
        deep[80] = '1';
        deep[81] = 0;
        assert(ai_calc(deep, &ok) == 0 && !ok);
    }

    s = ai_calc_str("7%4");
    assert(s && !strcmp(s, "3"));
    ai_free(s);
}

typedef struct {
    char buf[1024];
    size_t n;
    int calls;
} sink;

static int on_delta(const char *delta, void *ud) {
    sink *s = (sink *)ud;
    size_t n = strlen(delta);
    if (s->n + n < sizeof s->buf) {
        memcpy(s->buf + s->n, delta, n);
        s->n += n;
        s->buf[s->n] = 0;
    }
    s->calls++;
    return 0;
}

static int on_stop(const char *delta, void *ud) {
    sink *s = (sink *)ud;
    (void)delta;
    s->calls++;
    return 1;
}

static int custom_tool(ai_args *a, ai_buf *out, void *ud) {
    int *hits = (int *)ud;
    const char *tag = ai_arg_str(a, "tag", "?");
    int flag = ai_arg_bool(a, "flag", 0);
    long n = ai_arg_int(a, "n", 0);
    double val = ai_arg_num(a, "val", 0);
    (*hits)++;
    ai_buf_printf(out, "%s:%d:%ld:%.1f", tag, flag, n, val);
    return AI_OK;
}

int main(int argc, char **argv) {
    ai_t *h;
    ai_stats st;
    char *r, *r2;
    unsigned long req;

    if (argc < 2) {
        fprintf(stderr, "usage: %s BASE_URL\n", argv[0]);
        return 2;
    }
    setenv("AI_API_KEY", "test", 1);
    setenv("AI_BASE_URL", argv[1], 1);
    setenv("AI_MODEL", "mock", 1);
    setenv("AI_CACHE_DIR", "/tmp/ai-test-cache", 1);
    unsetenv("GEMINI_API_KEY");
    unsetenv("GOOGLE_API_KEY");

    ai_cache_clear(NULL);
    h = ai_default();
    assert(h);

    calc_tests();

    r = ai_call(h, "mul", "{\"a\":6,\"b\":7}");
    assert(r && !strcmp(r, "42"));
    ai_free(r);
    r = ai_call(h, "nope", "{}");
    assert(!r);
    assert(ai_last_status(h) == AI_ERR_TOOL);

    st = ai_get_stats(h);
    req = st.requests;
    r = ai_ask_h(h, "cache me", 0);
    assert(r && !strcmp(r, "echo:cache me"));
    r2 = ai_ask_h(h, "cache me", 0);
    assert(r2 && !strcmp(r, r2));
    assert(ai_get_stats(h).requests == req + 1);
    ai_free(r);
    ai_free(r2);

    req = ai_get_stats(h).requests;
    r = ai_ask_h(h, "cache me", 1);
    assert(r && !strcmp(r, "echo:cache me"));
    assert(ai_get_stats(h).requests == req + 1);
    ai_free(r);

    req = ai_get_stats(h).requests;
    r = ai_do_h(h, "multiply 6 by 7");
    assert(r && !strcmp(r, "42"));
    assert(ai_get_stats(h).requests == req + 1);
    r2 = ai_do_h(h, "multiply 6 by 7");
    assert(r2 && !strcmp(r2, "42"));
    assert(ai_get_stats(h).requests == req + 1);
    ai_free(r);
    ai_free(r2);

    r = ai_do_h(h, "2*(3+4)");
    assert(r && !strcmp(r, "14"));
    ai_free(r);

    r = ai_ask_h(h, "BAD_KEY", 1);
    assert(!r);
    assert(ai_last_status(h) == AI_ERR_AUTH);
    assert(strstr(ai_last_error(h), "bad key"));

    req = ai_get_stats(h).requests;
    r = ai_ask_h(h, "FAIL_ONCE", 1);
    assert(r && !strcmp(r, "echo:FAIL_ONCE"));
    assert(ai_get_stats(h).requests >= req + 2);
    ai_free(r);

    r = ai_raw(h, "{\"model\":\"mock\",\"messages\":[{\"role\":\"user\",\"content\":\"raw\"}]}");
    assert(r && strstr(r, "echo:raw"));
    ai_free(r);

    {
        const char *odd = "quote\" back\\slash\nnewline\ttab caf\xc3\xa9";
        r = ai_ask_h(h, odd, 1);
        assert(r && strstr(r, odd));
        ai_free(r);
    }

    {
        ai_msg m[] = {{"system", "s"}, {"user", "chat hi"}};
        r = ai_chat(h, m, 2);
        assert(r && strstr(r, "chat hi"));
        ai_free(r);
    }

    {
        sink sk;
        memset(&sk, 0, sizeof sk);
        req = ai_get_stats(h).requests;
        r = ai_ask_stream_h(h, "stream me", on_delta, &sk);
        assert(r && !strcmp(r, "echo:stream me"));
        assert(!strcmp(sk.buf, "echo:stream me"));
        assert(sk.calls >= 2);
        assert(ai_get_stats(h).requests == req + 1);
        ai_free(r);

        memset(&sk, 0, sizeof sk);
        r = ai_ask_stream_h(h, "stream me", on_delta, &sk);
        assert(r && !strcmp(r, "echo:stream me"));
        assert(!strcmp(sk.buf, "echo:stream me"));
        assert(sk.calls == 1);
        assert(ai_get_stats(h).requests == req + 1);
        ai_free(r);

        memset(&sk, 0, sizeof sk);
        r = ai_ask_stream_h(h, "BAD_KEY", on_delta, &sk);
        assert(!r);
        assert(ai_last_status(h) == AI_ERR_AUTH);

        memset(&sk, 0, sizeof sk);
        r = ai_ask_stream_h(h, "cancel me", on_stop, &sk);
        assert(!r);
        assert(sk.calls == 1);
        assert(ai_last_status(h) == AI_ERR_CANCEL);
        r = ai_ask_h(h, "cancel me", 0);
        assert(r && !strcmp(r, "echo:cancel me"));
        ai_free(r);

        memset(&sk, 0, sizeof sk);
        r = ai_ask_stream_h(h, "cancel me", on_stop, &sk);
        assert(!r);
        assert(sk.calls == 1);
        assert(ai_last_status(h) == AI_ERR_CANCEL);

        memset(&sk, 0, sizeof sk);
        r = ai_ask_stream_h(h, "STREAM_ERR", on_delta, &sk);
        assert(!r);
        assert(ai_last_status(h) == AI_ERR_API);
        assert(strstr(ai_last_error(h), "mid-stream failure"));

        {
            ai_msg m[] = {{"user", "chat stream"}};
            memset(&sk, 0, sizeof sk);
            r = ai_chat_stream(h, m, 1, on_delta, &sk);
            assert(r && !strcmp(r, "echo:chat stream"));
            assert(!strcmp(sk.buf, "echo:chat stream"));
            ai_free(r);
        }
    }

    {
        req = ai_get_stats(h).requests;
        r = ai_run_h(h, "chain add 2 and 3", 4);
        assert(r && !strcmp(r, "final:5"));
        assert(ai_get_stats(h).requests == req + 2);
        ai_free(r);

        r = ai_run_h(h, "recover div", 4);
        assert(r && strstr(r, "final:error:"));
        ai_free(r);

        r = ai_run_h(h, "loop forever", 2);
        assert(!r);
        assert(ai_last_status(h) == AI_ERR_TOOL);

        r = ai_run_h(h, "obj args", 4);
        assert(r && !strcmp(r, "final:42"));
        ai_free(r);
    }

    {
        ai_conv *cv = ai_conv_new(h);
        sink sk;
        assert(cv && ai_conv_len(cv) == 1);

        assert(ai_conv_add(cv, "user", "seed") == 0);
        assert(ai_conv_len(cv) == 2);

        r = ai_conv_send(cv, "conv one");
        assert(r && !strcmp(r, "echo:conv one"));
        assert(ai_conv_len(cv) == 4);
        ai_free(r);

        memset(&sk, 0, sizeof sk);
        r = ai_conv_send_stream(cv, "conv two", on_delta, &sk);
        assert(r && !strcmp(r, "echo:conv two"));
        assert(!strcmp(sk.buf, "echo:conv two"));
        assert(ai_conv_len(cv) == 6);
        ai_free(r);

        r = ai_conv_send(cv, "BAD_KEY");
        assert(!r);
        assert(ai_conv_len(cv) == 6);

        ai_conv_reset(cv);
        assert(ai_conv_len(cv) == 1);
        ai_conv_free(cv);
    }

    {
        ai_json *j = ai_ask_json(h, "give json");
        assert(j);
        assert(!strcmp(ai_json_str(ai_json_get(j, "prompt"), ""), "give json"));
        assert(ai_json_num(ai_json_get(j, "n"), 0) == 2);
        ai_json_free(j);

        j = ai_ask_json(h, "FENCED_JSON");
        assert(j);
        assert(ai_json_bool(ai_json_get(j, "ok"), 0) == 1);
        assert(ai_json_num(ai_json_get(j, "n"), 0) == 9);
        ai_json_free(j);
    }

    {
        ai_json *j = ai_json_parse("{\"a\":[1,{\"b\":true}],\"s\":\"\\u0041\\uD83D\\uDE00\"}");
        ai_json *arr, *obj;
        char deep[400];
        int i;
        assert(j);
        arr = ai_json_get(j, "a");
        obj = ai_json_at(arr, 1);
        assert(ai_json_len(arr) == 2);
        assert(ai_json_num(ai_json_at(arr, 0), 0) == 1);
        assert(ai_json_bool(ai_json_get(obj, "b"), 0) == 1);
        assert(!strcmp(ai_json_str(ai_json_get(j, "s"), ""), "A\xF0\x9F\x98\x80"));
        assert(ai_json_typeof(arr) == AI_JSON_ARR);
        ai_json_free(j);

        for (i = 0; i < 150; i++) deep[i] = '[';
        deep[150] = '1';
        for (i = 0; i < 150; i++) deep[151 + i] = ']';
        deep[301] = 0;
        assert(!ai_json_parse(deep));
        assert(!ai_json_parse("{\"a\":}"));
        assert(!ai_json_parse("[1,]"));
        assert(!ai_json_parse("{\"a\":1} extra"));
    }

    {
        int hits = 0;
        ai_tool ct[] = {{"ct", "custom", "tag:string,flag:boolean,n:integer,val:number", custom_tool, &hits, 0}};
        ai_config cfg;
        ai_t *ch;
        int i;

        ai_config_default(&cfg);
        cfg.retries = 0;
        cfg.cache = 1;
        ch = ai_open(&cfg);
        assert(ch);
        ai_set_tools(ch, ct, 1);
        r = ai_call(ch, "ct", "{\"tag\":\"hi\",\"flag\":true,\"n\":42,\"val\":3.5}");
        assert(r && !strcmp(r, "hi:1:42:3.5") && hits == 1);
        ai_free(r);
        r = ai_call(ch, "ct", "{\"tag\":\"hi\",\"flag\":true,\"n\":42,\"val\":3.5}");
        assert(r && !strcmp(r, "hi:1:42:3.5") && hits == 2);
        ai_free(r);

        ai_use_files(ch);
        ai_use_files(ch);
        r = ai_run_h(ch, "create hello c", 4);
        assert(r && strstr(r, "final:wrote "));
        ai_free(r);
        r = ai_run_h(ch, "TOOL_400_RECOVER", 4);
        assert(r && strstr(r, "final:wrote 2 bytes to .ai-test-dir/recovered.txt"));
        ai_free(r);
        remove(".ai-test-dir/recovered.txt");
        r = ai_run_h(ch, "edit hello c", 4);
        assert(r && strstr(r, "final:edited .ai-test-dir/hello.c"));
        ai_free(r);
        r = ai_call(ch, "read_file", "{\"path\":\".ai-test-dir/hello.c\"}");
        assert(r && strstr(r, "puts(\"edited\")"));
        ai_free(r);
        r = ai_call(ch, "edit_file", "{\"path\":\".ai-test-dir/hello.c\",\"find\":\"nope\",\"replace\":\"x\"}");
        assert(!r && ai_last_status(ch) == AI_ERR_TOOL && strstr(ai_last_error(ch), "not found"));
        r = ai_call(ch, "edit_file", "{\"path\":\".ai-test-dir/hello.c\",\"find\":\"o\",\"replace\":\"x\"}");
        assert(!r && ai_last_status(ch) == AI_ERR_TOOL && strstr(ai_last_error(ch), "multiple matches"));
        r = ai_call(ch, "edit_file", "{\"path\":\"../escape.txt\",\"find\":\"a\",\"replace\":\"b\"}");
        assert(!r && ai_last_status(ch) == AI_ERR_TOOL && strstr(ai_last_error(ch), "invalid relative path"));
        r = ai_call(ch, "list_files", "{\"dir\":\".ai-test-dir\"}");
        assert(r && strstr(r, "hello.c"));
        ai_free(r);
        r = ai_call(ch, "write_file", "{\"path\":\"../escape.txt\",\"content\":\"x\"}");
        assert(!r && ai_last_status(ch) == AI_ERR_TOOL && strstr(ai_last_error(ch), "invalid relative path"));
        remove(".ai-test-dir/hello.c");
        rmdir(".ai-test-dir");

        r = ai_ask_h(ch, "RATE_LIMIT", 1);
        assert(!r && ai_last_status(ch) == AI_ERR_RATE);

        /* Verify GEMINI_API_KEY env fallback when base_url targets Google */
        {
            ai_config gc;
            unsetenv("AI_API_KEY");
            unsetenv("OPENAI_API_KEY");
            setenv("AI_BASE_URL", AI_GEMINI_BASE_URL, 1);
            setenv("GEMINI_API_KEY", "gem_test_key", 1);
            ai_config_default(&gc);
            assert(!strcmp(gc.api_key, "gem_test_key"));
            ai_use_gemini(ch);
            setenv("AI_API_KEY", "test", 1);
            setenv("AI_BASE_URL", argv[1], 1);
            unsetenv("GEMINI_API_KEY");
            ai_set_base_url(ch, argv[1]);
            ai_set_key(ch, "test");
            ai_set_model(ch, "mock");
        }

        /* Exercise >64 in-memory LRU cache entries */
        for (i = 0; i < 70; i++) {
            r = ai_askf_h(ch, "lru_%d", i);
            assert(r);
            ai_free(r);
        }
        ai_close(ch);

        ai_config_default(&cfg);
        cfg.base_url = "https://example.com/v1";
        cfg.api_key = "";
        ch = ai_open(&cfg);
        assert(ch);
        r = ai_ask_h(ch, "no key", 1);
        assert(!r && ai_last_status(ch) == AI_ERR_CONFIG);
        ai_close(ch);
    }

    ai_cache_clear(h);
    req = ai_get_stats(h).requests;
    r = ai_ask_h(h, "cache me", 0);
    assert(r && ai_get_stats(h).requests == req + 1);
    ai_free(r);

    ai_shutdown();
    r = ai_ask_h(NULL, "cache me", 0);
    assert(r && !strcmp(r, "echo:cache me"));
    assert(ai_get_stats(NULL).requests == 0);
    ai_free(r);

    h = ai_default();
    assert(h);
    assert(ai_set_model(h, "mock") == 0);
    assert(ai_set_system(h, "You are terse.") == 0);
    assert(ai_set_base_url(h, argv[1]) == 0);
    assert(ai_set_key(h, "test") == 0);
    ai_set_temperature(h, 0.3);
    ai_set_max_tokens(h, 256);
    ai_set_timeout(h, 5000);
    ai_set_cache(h, 1);
    ai_set_json_mode(h, 0);
    assert(!strcmp(ai_strerror(AI_ERR_AUTH), "authentication error"));
    assert(!strcmp(ai_strerror(AI_ERR_RATE), "rate limited"));

    r = ai_askf_h(h, "fmt %s %d", "ok", 7);
    assert(r && !strcmp(r, "echo:fmt ok 7"));
    ai_free(r);
    assert(ai_say("say hi") == 0);
    assert(ai_sayf("say %d", 9) == 0);
    assert(ai_bool_h(h, "BOOL_YES", 0) == 1);
    assert(fabs(ai_number_h(h, "NUM_42", 0) - 42.5) < 1e-9);

    ai_use_math(h);
    ai_set_timeout(h, 100);
    r = ai_ask_h(h, "SLOW_TIMEOUT", 1);
    assert(!r);
    assert(ai_last_status(h) == AI_ERR_TIMEOUT);
    ai_set_timeout(h, 5000);

    ai_shutdown();
    puts("all tests passed");
    return 0;
}
