#define AI_IMPLEMENTATION
#include "../ai.h"

#include <stdio.h>

int main(void) {
    char *r;
    int ok;

    printf("2*(3+4)    = %.2f\n", ai_calc("2*(3+4)", &ok));
    printf("sqrt(2)    = %.4f\n", ai_calc("sqrt(2)", &ok));

    r = ai_call(NULL, "mul", "{\"a\":128,\"b\":4}");
    printf("mul 128*4  = %s\n", r ? r : "error");
    ai_free(r);

    r = ai_call(NULL, "percent_of", "{\"percent\":15,\"value\":240}");
    printf("15%% of 240 = %s\n", r ? r : "error");
    ai_free(r);

    ai_shutdown();
    return 0;
}
