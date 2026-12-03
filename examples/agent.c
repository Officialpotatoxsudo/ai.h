#define AI_IMPLEMENTATION
#include "../ai.h"

#include <stdio.h>

static int on_delta(const char *delta, void *ud) {
    (void)ud;
    fputs(delta, stdout);
    fflush(stdout);
    return 0;
}

int main(void) {
    ai_t *h = ai_open(NULL);
    ai_conv *c;
    char *r;

    if (!h) return 1;

    fputs("stream: ", stdout);
    r = ai_ask_stream_h(h, "Say exactly: streaming works", on_delta, NULL);
    printf("%s%s\n", r ? "\n  " : "", r ? r : ai_last_error(h));
    ai_free(r);

    r = ai_run_h(h, "add 17 and 25, then divide the result by 6", 4);
    printf("run: %s\n", r ? r : ai_last_error(h));
    ai_free(r);

    c = ai_conv_new(h);
    r = ai_conv_send(c, "My name is Ada. Remember it.");
    printf("conv: %s\n", r ? r : ai_last_error(h));
    ai_free(r);
    r = ai_conv_send(c, "What is my name?");
    printf("conv: %s\n", r ? r : ai_last_error(h));
    ai_free(r);
    ai_conv_free(c);

    ai_close(h);
    return 0;
}
