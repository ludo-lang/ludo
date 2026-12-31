/* ch7's stream, which is stderr, and the way every command starts. */
#include "report.h"

#include <stdio.h>
#include <stdlib.h>

bool print_diagnostics(const ludo_session *session, const ludo_diagnostic *diagnostics,
                       size_t count) {
    for (size_t i = 0; i < count; i++) {
        size_t size = ludo_diagnostic_json(session, &diagnostics[i], NULL, 0);
        char *json = malloc(size); /* ludo-allow-malloc */
        if (json == NULL) {
            return false;
        }
        (void)ludo_diagnostic_json(session, &diagnostics[i], json, size);
        (void)fwrite(json, 1, size, stderr);
        (void)fputc('\n', stderr);
        free(json); /* ludo-allow-malloc */
    }
    return true;
}

int load_and_check(const char *path, const load_observer *observer, loaded_program *program,
                   const ludo_checked_program **checked) {
    load_status status = load_program(path, observer, program);
    if (status == LOAD_REJECTED) {
        return print_diagnostics(program->session, program->diagnostics, program->diagnostic_count)
                   ? 1
                   : 2;
    }
    if (status == LOAD_FAILED) {
        (void)fprintf(stderr, "ludo: %s%s%s\n", program->message, program->path != NULL ? " " : "",
                      program->path != NULL ? program->path : "");
        return 2;
    }
    if (ludo_check_program(program->session, program->entry, checked) != LUDO_FRONTEND_OK) {
        (void)fputs("ludo: frontend resource exhausted\n", stderr);
        return 2;
    }
    return 0;
}

int report_browser_tool(const char *path) {
    (void)fprintf(stderr, "ludo: %s is a tool, and no tool runs in a browser\n", path);
    return 2;
}
