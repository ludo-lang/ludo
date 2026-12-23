/* A program of several files, for the test binaries: paths and sources in
   memory, and the mapping driver/ would have read off a disk (ch4 7, 8.2). The
   first file is the entry file. */
#ifndef LUDO_TEST_PROGRAM_H
#define LUDO_TEST_PROGRAM_H

#include "ludo_frontend.h"
#include "test.h"

#include <string.h>

enum { TEST_PROGRAM_ROOM = 16, TEST_PATH_ROOM = 96 };

typedef struct test_file {
    const char *path; /* from the entry file's directory: "libs/geo/geo.ludo" */
    const char *source;
    size_t length; /* 0: the source is a C string */
} test_file;

/* The mapping's arrays, which the session borrows. */
typedef struct test_program {
    const ludo_parsed_file *files[TEST_PROGRAM_ROOM];
    ludo_directory directories[TEST_PROGRAM_ROOM];
    size_t directory_of[TEST_PROGRAM_ROOM];
    char names[TEST_PROGRAM_ROOM][TEST_PATH_ROOM];
    const char *module_names[TEST_PROGRAM_ROOM];
    ludo_path_target paths[TEST_PROGRAM_ROOM];
    ludo_module_mapping mapping;
} test_program;

static size_t test_directory_length(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash != NULL ? (size_t)(slash - path) : 0;
}

/* Every directory is the one of some file; the entry file's is "". */
static void test_directories(const test_file *files, size_t count, test_program *out) {
    const char *names[TEST_PROGRAM_ROOM];
    size_t lengths[TEST_PROGRAM_ROOM];
    size_t known = 0;
    for (size_t i = 0; i < count; i++) {
        size_t length = test_directory_length(files[i].path);
        size_t at = 0;
        while (at < known &&
               (lengths[at] != length || memcmp(names[at], files[i].path, length) != 0)) {
            at++;
        }
        if (at == known) {
            names[known] = files[i].path;
            lengths[known++] = length;
        }
        out->directory_of[i] = at + 1;
    }
    for (size_t i = 0; i < known; i++) {
        bool library = lengths[i] > 5 && memcmp(names[i], "libs/", 5) == 0 &&
                       memchr(names[i] + 5, '/', lengths[i] - 5) == NULL;
        size_t parent = 0;
        for (size_t k = 0; k < known; k++) {
            bool above = lengths[k] < lengths[i] && memcmp(names[k], names[i], lengths[k]) == 0 &&
                         (lengths[k] == 0 || names[i][lengths[k]] == '/');
            if (above && (parent == 0 || lengths[k] > lengths[parent - 1])) {
                parent = k + 1;
            }
        }
        out->directories[i] = (ludo_directory){parent, library};
    }
    out->mapping.directory_count = known;
}

/* What a `use` of the path would bind (ch4 3.4). */
static bool test_stem(const char *path, char *out) {
    const char *slash = strrchr(path, '/');
    const char *name = slash != NULL ? slash + 1 : path;
    const char *dot = strrchr(name, '.');
    size_t length = dot != NULL ? (size_t)(dot - name) : strlen(name);
    if (length >= TEST_PATH_ROOM) {
        return false;
    }
    memcpy(out, name, length);
    out[length] = '\0';
    return true;
}

/* The path a reference written in `from` names, or false if it has no room. */
static bool test_join(const char *from, const char *key, size_t length, char *out) {
    size_t used = test_directory_length(from);
    if (used + length + 2 > TEST_PATH_ROOM) {
        return false;
    }
    memcpy(out, from, used);
    for (;;) {
        if (length >= 2 && memcmp(key, "./", 2) == 0) {
            key += 2;
            length -= 2;
        } else if (length >= 3 && memcmp(key, "../", 3) == 0) {
            key += 3;
            length -= 3;
            while (used != 0 && out[--used] != '/') {
            }
        } else {
            break;
        }
    }
    if (used != 0) {
        out[used++] = '/';
    }
    memcpy(out + used, key, length);
    out[used + length] = '\0';
    return true;
}

/* Parses every file and builds the mapping, and supplies nothing. */
static bool test_program_parse(ludo_session *session, const test_file *files, size_t count,
                               test_program *out) {
    *out = (test_program){0};
    if (count > TEST_PROGRAM_ROOM) {
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        size_t length = files[i].length != 0 ? files[i].length : strlen(files[i].source);
        if (ludo_parse_file(session, files[i].path, files[i].source, length, &out->files[i]) !=
                LUDO_FRONTEND_OK ||
            !test_stem(files[i].path, out->names[i])) {
            return false;
        }
        out->module_names[i] = out->names[i];
    }
    test_directories(files, count, out);
    size_t paths = 0;
    for (size_t i = 0; i < count; i++) {
        const ludo_ast *ast = &out->files[i]->ast;
        for (ludo_node_id it = ast->nodes[ast->root].first_child; it != 0;
             it = ast->nodes[it].next_sibling) {
            char path[TEST_PATH_ROOM];
            size_t length = 0;
            const char *key = ludo_node_text(out->files[i], it, &length);
            if (ast->nodes[it].kind != LUDO_AST_USE || length < 4 || key[1] != '.') {
                continue;
            }
            if (!test_join(files[i].path, key + 1, length - 2, path)) {
                return false;
            }
            for (size_t k = 0; k < count; k++) {
                if (strcmp(files[k].path, path) == 0) {
                    if (paths == TEST_PROGRAM_ROOM) {
                        return false;
                    }
                    out->paths[paths++] =
                        (ludo_path_target){out->files[i]->id, it, out->files[k]->id};
                }
            }
        }
    }
    out->mapping.directories = out->directories;
    out->mapping.directory_of = out->directory_of;
    out->mapping.file_count = count;
    out->mapping.module_names = out->module_names;
    out->mapping.paths = out->paths;
    out->mapping.path_count = paths;
    return true;
}

/* Parses, supplies and checks: NULL on a host failure or a refused mapping. */
static const ludo_checked_program *test_program_check(ludo_session *session, const test_file *files,
                                                      size_t count, test_program *out) {
    const ludo_diagnostic *refused = NULL;
    size_t refusals = 0;
    const ludo_checked_program *checked = NULL;
    if (!test_program_parse(session, files, count, out) ||
        ludo_session_supply(session, &out->mapping, &refused, &refusals) != LUDO_FRONTEND_OK ||
        ludo_check_program(session, out->files[0], &checked) != LUDO_FRONTEND_OK) {
        return NULL;
    }
    for (size_t i = 0; i < checked->diagnostic_count; i++) {
        const ludo_diagnostic *it = &checked->diagnostics[i];
        (void)fprintf(stderr, "%s:%zu: %s: %s\n", files[it->primary.file - 1].path,
                      it->primary.offset, it->code, it->message);
    }
    return checked;
}

#endif
