#define AI_IMPLEMENTATION
#include "../ai.h"

#include <stdio.h>

int main(void) {
    char *a = ai_ask("Explain pointers in one sentence.");
    char *b;

    if (!a) {
        const char *e = ai_last_error(NULL);
        fprintf(stderr, "error: %s\n", e ? e : "unknown");
        return 1;
    }
    printf("%s\n", a);

    b = ai_ask("Explain pointers in one sentence."); /* second call: cache */
    printf("(cached) %s\n", b ? b : "");

    ai_free(a);
    ai_free(b);
    ai_shutdown();
    return 0;
}
