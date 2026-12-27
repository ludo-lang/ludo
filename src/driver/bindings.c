#include "bindings.h"

#include <string.h>

bool bind_stubbed(const ludo_checked_program *checked, ludo_arena *arena,
                  ludo_host_constants *constants) {
    const ludo_ast *ast = &checked->ast;
    size_t externs = 0;
    for (ludo_node_id it = 1; it < ast->count; it++) {
        externs += ast->nodes[it].kind == LUDO_AST_EXTERN_ITEM ? 1u : 0u;
    }
    ludo_image_binding *images = ludo_arena_alloc(arena, (externs + 1) * sizeof *images);
    ludo_storage_binding *slots = ludo_arena_alloc(arena, (externs + 1) * sizeof *slots);
    if (images == NULL || slots == NULL) {
        return false;
    }
    size_t image_count = 0;
    size_t slot_count = 0;
    for (ludo_node_id it = 1; it < ast->count; it++) {
        const ludo_node_fact *fact = &checked->facts[it];
        if (ast->nodes[it].kind != LUDO_AST_EXTERN_ITEM || fact->state != LUDO_CHECK_CHECKED) {
            continue;
        }
        size_t length = 0;
        const char *text = ludo_program_text(checked, it, &length);
        char *name = ludo_arena_alloc(arena, length + 1);
        if (name == NULL) {
            return false;
        }
        memcpy(name, text, length);
        name[length] = '\0';
        /* A font or a shader gets no binding, and the evaluator refuses to load
           one: the reference program declares neither. */
        const ludo_extern_class class_id = checked->types[fact->type].extern_class;
        if (class_id == LUDO_EXTERN_IMAGE) {
            images[image_count] =
                (ludo_image_binding){.name = name, .id = (uint32_t)image_count + 1u, .decl = it};
            image_count++;
        } else if (class_id == LUDO_EXTERN_STORAGE) {
            slots[slot_count] =
                (ludo_storage_binding){.name = name, .id = (uint32_t)slot_count + 1u, .decl = it};
            slot_count++;
        }
    }
    constants->images = images;
    constants->image_count = image_count;
    constants->storage_slots = slots;
    constants->storage_slot_count = slot_count;
    return true;
}
