#define AI_IMPLEMENTATION
#include "../ai.h"

#include <stdio.h>

static int word_count(ai_args *a, ai_buf *out, void *ud) {
    const char *s = ai_arg_str(a, "text", "");
    int n = 0, in = 0;
    (void)ud;
    for (; *s; s++) {
        if (*s == ' ' || *s == '\n' || *s == '\t') in = 0;
        else if (!in) { in = 1; n++; }
    }
    ai_buf_printf(out, "%d", n);
    return AI_OK;
}

int main(void) {
    static const ai_tool tools[] = {
        {"word_count", "Count words in a piece of text", "text:string", word_count, NULL, AI_TOOL_CACHE},
    };
    ai_t *h = ai_open(NULL);
    char *r;

    if (!h) return 1;
    ai_set_tools(h, tools, 1);
    ai_use_math(h);

    r = ai_call(h, "word_count", "{\"text\":\"the quick brown fox\"}");
    printf("direct: %s\n", r ? r : "error");
    ai_free(r);

    r = ai_do_h(h, "how many words are in: the quick brown fox");
    if (r) printf("routed: %s\n", r);
    else fprintf(stderr, "routed: %s (needs AI_API_KEY)\n", ai_last_error(h));
    ai_free(r);

    ai_close(h);
    return 0;
}
