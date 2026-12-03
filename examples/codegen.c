#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#define AI_IMPLEMENTATION
#include "../ai.h"

#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#define codegen_pid() (long)_getpid()
#define popen _popen
#define pclose _pclose
#else
#include <unistd.h>
#define codegen_pid() (long)getpid()
#endif

static int safe_c_name(const char *p) {
    size_t n;
    if (!p || !*p || p[0] == '/' || strstr(p, "..")) return 0;
    for (n = 0; p[n]; n++) {
        char c = p[n];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' || c == '/'))
            return 0;
    }
    return n > 2 && n <= 512 && !strcmp(p + n - 2, ".c");
}

static int tool_run_c(ai_args *a, ai_buf *out, void *ud) {
    const char *path = ai_arg_str(a, "path", "");
    char bin[128], cmd[1200], buf[256];
    int ch, rc;
    FILE *p;
    (void)ud;
    if (!safe_c_name(path)) { ai_buf_puts(out, "invalid .c path"); return AI_ERR_TOOL; }
    printf("Compile and run %s? [y/N]: ", path);
    fflush(stdout);
    ch = getchar();
    if (ch != '\n' && ch != EOF) {
        int next;
        while ((next = getchar()) != '\n' && next != EOF) {}
    }
    if (ch != 'y' && ch != 'Y') {
        ai_buf_puts(out, "user declined execution");
        return AI_OK;
    }
#ifdef _WIN32
    snprintf(bin, sizeof bin, "ai_codegen_%ld.exe", codegen_pid());
    snprintf(cmd, sizeof cmd, "gcc -std=c11 %s -lm -o %s 2>&1 && %s 2>&1", path, bin, bin);
#else
    snprintf(bin, sizeof bin, "/tmp/ai_codegen_%ld", codegen_pid());
    snprintf(cmd, sizeof cmd, "cc -std=c11 %s -lm -o %s 2>&1 && %s 2>&1", path, bin, bin);
#endif
    p = popen(cmd, "r");
    if (!p) { ai_buf_puts(out, "popen failed"); return AI_ERR_TOOL; }
    while (out->len < 32768 && fgets(buf, sizeof buf, p)) ai_buf_puts(out, buf);
    rc = pclose(p);
    remove(bin);
    if (rc != 0 && !out->len) ai_buf_printf(out, "exit %d", rc);
    return AI_OK;
}

int main(int argc, char **argv) {
    static const ai_tool run_tools[] = {
        {"run_c", "Compile and run a .c file after user approval", "path:string", tool_run_c, NULL, 0},
    };
    char buf[1024];
    ai_t *h;
    char *r;

    h = ai_open(NULL);
    if (!h) return 1;
    ai_use_files(h);
    ai_add_tools(h, run_tools, 1);

    if (argc > 1) {
        r = ai_run_h(h, argv[1], 12);
        if (r) printf("%s\n", r);
        else fprintf(stderr, "error: %s\n", ai_last_error(h));
        ai_free(r);
    } else {
        while (printf("\nTask: "), fflush(stdout), fgets(buf, sizeof buf, stdin)) {
            if (!buf[0] || buf[0] == '\n') continue;
            r = ai_run_h(h, buf, 12);
            if (r) printf("%s\n", r);
            else fprintf(stderr, "error: %s\n", ai_last_error(h));
            ai_free(r);
        }
    }
    ai_close(h);
    return 0;
}
