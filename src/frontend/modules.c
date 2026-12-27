/* Modules (#146): the mapping a caller supplies, what one `use` names in it
   (ch4 3, 7), and the program those uses reach. Nothing here searches: a name
   is looked up among the claims, a path among the targets the caller gave. */
#include "session.h"

#include <stdint.h>
#include <string.h>

/* ---- Supplying the mapping ------------------------------------------------ */

static ludo_span span_of(const library *claim) { return claim->root->ast.nodes[claim->line].span; }

/* ch7 6.3: both claims are locations, and neither is in the message. */
static bool refuse(ludo_session *session, ludo_diagnostic *out, const char *code,
                   const char *message, const library *earlier, const library *later) {
    char *name = ludo_arena_alloc(&session->check_arena, later->length + 1);
    ludo_secondary *other = ludo_arena_alloc(&session->check_arena, sizeof *other);
    if (name == NULL || other == NULL) {
        return false;
    }
    memcpy(name, later->name, later->length);
    name[later->length] = '\0';
    *other = (ludo_secondary){span_of(earlier), "the other claim"};
    *out = (ludo_diagnostic){.code = code,
                             .message = message,
                             .primary = span_of(later),
                             .entity = name,
                             .secondary = other,
                             .secondary_count = 1};
    return true;
}

static bool in_range(const ludo_session *session, const ludo_module_mapping *m) {
    if (m->file_count > session->count) {
        return false;
    }
    for (size_t i = 0; i < m->directory_count; i++) {
        if (m->directories[i].parent > m->directory_count) {
            return false;
        }
    }
    for (size_t i = 0; i < m->file_count; i++) {
        if (m->directory_of[i] > m->directory_count ||
            (m->module_names != NULL && m->module_names[i] == NULL)) {
            return false;
        }
    }
    for (size_t i = 0; i < m->path_count; i++) {
        if (m->paths[i].target == 0 || m->paths[i].target > session->count) {
            return false;
        }
    }
    for (size_t i = 0; i < m->asset_count; i++) {
        if (m->assets[i].directory == 0 || m->assets[i].directory > m->directory_count) {
            return false;
        }
    }
    return true;
}

static ludo_node_id next_claim(const ludo_ast *ast, ludo_node_id line) {
    while (line != 0 && ast->nodes[line].kind != LUDO_AST_LIBRARY) {
        line = ast->nodes[line].next_sibling;
    }
    return line;
}

/* The claims, in source order. Counts them when out is NULL. */
static size_t read_claims(const ludo_module_mapping *m, const ludo_parsed_file *const *files,
                          library *out) {
    size_t count = 0;
    for (size_t i = 0; i < m->file_count; i++) {
        const ludo_parsed_file *file = files[i];
        const ludo_ast *ast = &file->ast;
        for (ludo_node_id it = next_claim(ast, ast->nodes[ast->root].first_child);
             it != 0 && m->directory_of[i] != 0;
             it = next_claim(ast, ast->nodes[it].next_sibling)) {
            library claim = {.root = file, .line = it, .directory = m->directory_of[i] - 1};
            claim.name = ludo_node_text(file, it, &claim.length);
            size_t token = ast->nodes[it].token;
            if (token >= file->token_count || file->tokens[token].kind != LUDO_TOK_IDENT) {
                continue; /* no name was read; reported by the parser */
            }
            if (out != NULL) {
                out[count] = claim;
            }
            count++;
        }
    }
    return count;
}

ludo_frontend_status ludo_session_supply(ludo_session *session, const ludo_module_mapping *mapping,
                                         const ludo_diagnostic **diagnostics, size_t *count) {
    *diagnostics = NULL;
    *count = 0;
    if (session->supplied || !in_range(session, mapping)) {
        return LUDO_FRONTEND_MISUSE;
    }
    ludo_arena *arena = &session->check_arena;
    const ludo_parsed_file **files = ludo_arena_alloc(arena, (session->count + 1) * sizeof *files);
    if (files == NULL) {
        return LUDO_FRONTEND_OUT_OF_MEMORY;
    }
    for (const parsed_unit *it = session->files; it != NULL; it = it->next) {
        files[it->file.id - 1] = &it->file;
    }
    size_t claims = read_claims(mapping, files, NULL);
    library *libraries = ludo_arena_alloc(arena, (claims + 1) * sizeof *libraries);
    ludo_diagnostic *refused = ludo_arena_alloc(arena, (claims + 1) * sizeof *refused);
    if (libraries == NULL || refused == NULL) {
        return LUDO_FRONTEND_OUT_OF_MEMORY;
    }
    (void)read_claims(mapping, files, libraries);
    size_t errors = 0;
    for (size_t i = 0; i < claims; i++) {
        const library *later = &libraries[i];
        for (size_t k = 0; k < i; k++) {
            const library *earlier = &libraries[k];
            bool held = true;
            if (earlier->directory == later->directory) {
                held = refuse(session, &refused[errors], "bootstrap:check-second-library",
                              "a directory carries one `library` line, and this is its second",
                              earlier, later); /* ch4 2.2.2 */
            } else if (mapping->directories[earlier->directory].in_libs &&
                       mapping->directories[later->directory].in_libs &&
                       earlier->length == later->length &&
                       memcmp(earlier->name, later->name, later->length) == 0) {
                held = refuse(session, &refused[errors], "bootstrap:check-duplicate-library",
                              "two libraries claim this name, and in one program a name is one "
                              "library",
                              earlier, later); /* ch4 6.2, 7.4 */
            } else {
                continue;
            }
            if (!held) {
                return LUDO_FRONTEND_OUT_OF_MEMORY;
            }
            errors++;
            break;
        }
    }
    if (errors != 0) {
        *diagnostics = refused;
        *count = errors;
        return LUDO_FRONTEND_MISUSE;
    }
    session->supplied = true;
    session->mapping = *mapping;
    session->libraries = libraries;
    session->library_count = claims;
    return LUDO_FRONTEND_OK;
}

/* ---- Resolving one use ------------------------------------------------------ */

bool ludo_key_names(const char *key, size_t key_length, const char *claim, size_t claim_length) {
    if (key_length != claim_length) {
        return false;
    }
    for (size_t i = 0; i < key_length; i++) {
        if (key[i] != claim[i] && !(key[i] == '-' && claim[i] == '_')) {
            return false;
        }
    }
    return true;
}

/* ch4 2.1, 3.2: the library a directory is in, whose root is the nearest
   enclosing directory with a claim, or NULL for one of the program's own.
   directory is 1 + its index, or 0. */
static const library *owner_of(const ludo_session *session, size_t directory) {
    const ludo_module_mapping *m = &session->mapping;
    for (size_t steps = 0; directory != 0 && steps < m->directory_count; steps++) {
        for (size_t i = 0; i < session->library_count; i++) {
            if (session->libraries[i].directory == directory - 1) {
                return &session->libraries[i];
            }
        }
        directory = m->directories[directory - 1].parent;
    }
    return NULL;
}

static const library *owner(const ludo_session *session, const ludo_parsed_file *file) {
    const ludo_module_mapping *m = &session->mapping;
    return owner_of(session, file->id <= m->file_count ? m->directory_of[file->id - 1] : 0);
}

bool ludo_asset_crosses_library(const ludo_session *session, const ludo_parsed_file *file,
                                ludo_node_id item) {
    for (size_t i = 0; i < session->mapping.asset_count; i++) {
        const ludo_asset_target *asset = &session->mapping.assets[i];
        if (asset->from == file->id && asset->item == item) {
            return owner(session, file) != owner_of(session, asset->directory);
        }
    }
    return false;
}

static const ludo_parsed_file *path_target(const ludo_session *session,
                                           const ludo_parsed_file *file, ludo_node_id use) {
    for (size_t i = 0; i < session->mapping.path_count; i++) {
        const ludo_path_target *path = &session->mapping.paths[i];
        if (path->from != file->id || path->use != use) {
            continue;
        }
        for (const parsed_unit *it = session->files; it != NULL; it = it->next) {
            if (it->file.id == path->target) {
                return &it->file;
            }
        }
    }
    return NULL;
}

static bool is_identifier(const char *text, size_t length) {
    ludo_lexer lexer;
    ludo_lexer_init(&lexer, text, length);
    ludo_token token = ludo_lex_next(&lexer);
    return token.kind == LUDO_TOK_IDENT && token.length == length;
}

/* ch4 3.4: the extension is written, and the file's stem is the bound name. */
static resolved_use resolve_path(const ludo_session *session, const ludo_parsed_file *file,
                                 ludo_node_id use, const char *key, size_t length) {
    static const char extension[] = ".ludo";
    const size_t suffix = sizeof extension - 1;
    size_t start = length;
    while (start != 0 && key[start - 1] != '/') {
        start--;
    }
    if (length - start < suffix || memcmp(key + length - suffix, extension, suffix) != 0) {
        return (resolved_use){.status = USE_NO_EXTENSION};
    }
    resolved_use found = {.name = key + start, .length = length - start - suffix};
    if (!is_identifier(found.name, found.length)) {
        return (resolved_use){.status = USE_BAD_STEM};
    }
    found.target = path_target(session, file, use);
    found.status = found.target == NULL                                   ? USE_NO_FILE
                   : owner(session, file) != owner(session, found.target) ? USE_CROSSES_LIBRARY
                                                                          : USE_RESOLVED;
    return found;
}

resolved_use ludo_resolve_use(const ludo_session *session, const ludo_parsed_file *file,
                              ludo_node_id use) {
    size_t length = 0;
    const char *key = ludo_node_text(file, use, &length);
    size_t token = file->ast.nodes[use].token;
    if (token >= file->token_count || file->tokens[token].kind != LUDO_TOK_STRING ||
        file->tokens[token].error != LUDO_LEX_OK || length < 2) {
        return (resolved_use){.status = USE_UNREAD};
    }
    key++; /* the quotes */
    length -= 2;
    if ((length >= 2 && memcmp(key, "./", 2) == 0) || (length >= 3 && memcmp(key, "../", 3) == 0)) {
        return resolve_path(session, file, use, key, length);
    }
    for (size_t i = 0; i < session->library_count; i++) {
        const library *entry = &session->libraries[i];
        if (session->mapping.directories[entry->directory].in_libs &&
            ludo_key_names(key, length, entry->name, entry->length)) {
            return (resolved_use){USE_RESOLVED, entry->root, entry->name, entry->length};
        }
    }
    return (resolved_use){.status = USE_NO_LIBRARY, .name = key, .length = length};
}

/* ---- The program ------------------------------------------------------------ */

const ludo_module *ludo_program_module(const ludo_checked_program *program, ludo_node_id id) {
    if (id == 0 || id >= program->ast.count) {
        return NULL;
    }
    size_t index = program->module_of_file[program->ast.nodes[id].span.file];
    return index != 0 ? &program->modules[index - 1] : NULL;
}

ludo_node_id ludo_program_declaration(const ludo_checked_program *program, ludo_node_id node) {
    const ludo_module *module = ludo_program_module(program, node);
    const ludo_ast_node *nodes = program->ast.nodes;
    const ludo_span at = nodes[node].span;
    ludo_node_id it = nodes[module->base + module->file->ast.root].first_child;
    while (it != 0 && nodes[it].span.offset + nodes[it].span.length <= at.offset) {
        it = nodes[it].next_sibling;
    }
    const ludo_ast_kind kind = it != 0 ? nodes[it].kind : LUDO_AST_ERROR;
    return kind == LUDO_AST_FN || kind == LUDO_AST_FRAME || kind == LUDO_AST_CONST ||
                   kind == LUDO_AST_PERSIST || kind == LUDO_AST_EXTERN_ITEM ||
                   kind == LUDO_AST_EXTERN_FN || kind == LUDO_AST_TYPE_DECL
               ? it
               : 0;
}

const ludo_token *ludo_program_token(const ludo_checked_program *program, ludo_node_id id) {
    const ludo_module *module = ludo_program_module(program, id);
    size_t token = module != NULL ? program->ast.nodes[id].token : SIZE_MAX;
    return module != NULL && token < module->file->token_count ? &module->file->tokens[token]
                                                               : NULL;
}

const char *ludo_node_text(const ludo_parsed_file *file, ludo_node_id id, size_t *length) {
    const ludo_ast_node *node = ludo_ast_get(&file->ast, id);
    if (node == NULL || node->token >= file->token_count) {
        *length = 0;
        return "";
    }
    const ludo_token *token = &file->tokens[node->token];
    *length = token->length;
    return file->source + token->offset;
}

const char *ludo_program_text(const ludo_checked_program *program, ludo_node_id id,
                              size_t *length) {
    const ludo_module *module = ludo_program_module(program, id);
    const ludo_token *token = ludo_program_token(program, id);
    *length = token != NULL ? token->length : 0;
    return token != NULL ? module->file->source + token->offset : "";
}

/* One module on the walk's stack, and the item to look at next. */
typedef struct visit {
    const ludo_parsed_file *file;
    ludo_node_id item;
} visit;

/* Depth first, so a module is finished after the modules it uses. The stack is
   ours: a chain of uses is as long as the program makes it. */
static size_t order_modules(const ludo_session *session, const ludo_parsed_file *entry,
                            ludo_module *modules, size_t *module_of_file, visit *stack) {
    size_t depth = 0;
    size_t count = 0;
    stack[depth++] = (visit){entry, entry->ast.nodes[entry->ast.root].first_child};
    module_of_file[entry->id] = SIZE_MAX; /* on the stack, and not finished */
    while (depth != 0) {
        visit *top = &stack[depth - 1];
        if (top->item == 0) {
            modules[count] = (ludo_module){.file = top->file};
            module_of_file[top->file->id] = ++count;
            depth--;
            continue;
        }
        const ludo_ast_node *node = &top->file->ast.nodes[top->item];
        resolved_use use = {.status = USE_UNREAD};
        if (node->kind == LUDO_AST_USE) {
            use = ludo_resolve_use(session, top->file, top->item);
        }
        top->item = node->next_sibling;
        if (use.status == USE_RESOLVED && module_of_file[use.target->id] == 0) {
            module_of_file[use.target->id] = SIZE_MAX;
            stack[depth++] =
                (visit){use.target, use.target->ast.nodes[use.target->ast.root].first_child};
        }
    }
    return count;
}

static ludo_node_id shifted(ludo_node_id id, ludo_node_id base) { return id != 0 ? id + base : 0; }

bool ludo_link_program(ludo_session *session, const ludo_parsed_file *entry,
                       ludo_checked_program *program) {
    ludo_arena *arena = &session->check_arena;
    size_t files = session->count + 1;
    ludo_module *modules = ludo_arena_alloc(arena, files * sizeof *modules);
    size_t *module_of_file = ludo_arena_alloc(arena, files * sizeof *module_of_file);
    visit *stack = ludo_arena_alloc(arena, files * sizeof *stack);
    if (modules == NULL || module_of_file == NULL || stack == NULL) {
        return false;
    }
    memset(module_of_file, 0, files * sizeof *module_of_file);
    *program = (ludo_checked_program){
        .file = entry, .modules = modules, .module_of_file = module_of_file, .ast = entry->ast};
    program->module_count = order_modules(session, entry, modules, module_of_file, stack);
    if (program->module_count == 1) {
        return true;
    }
    size_t total = entry->ast.count;
    for (size_t i = 0; i + 1 < program->module_count; i++) {
        modules[i].base = total;
        if (modules[i].file->ast.count > SIZE_MAX / sizeof(ludo_ast_node) - total) {
            return false;
        }
        total += modules[i].file->ast.count;
    }
    ludo_ast_node *nodes = ludo_arena_alloc(arena, total * sizeof *nodes);
    if (nodes == NULL) {
        return false;
    }
    for (size_t i = 0; i < program->module_count; i++) {
        const ludo_ast *ast = &modules[i].file->ast;
        ludo_node_id base = modules[i].base;
        for (size_t k = 0; k < ast->count; k++) {
            ludo_ast_node node = ast->nodes[k];
            node.first_child = shifted(node.first_child, base);
            node.last_child = shifted(node.last_child, base);
            node.next_sibling = shifted(node.next_sibling, base);
            nodes[base + k] = node;
        }
    }
    program->ast.nodes = nodes;
    program->ast.count = total;
    return true;
}
