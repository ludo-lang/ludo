#include "bindings.h"

bool bind_externs(const ludo_checked_program *checked, ludo_arena *arena, const binder *with,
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
        const char *name = ludo_arena_text(arena, text, length);
        if (name == NULL) {
            return false;
        }
        const ludo_extern_class class_id = checked->types[fact->type].extern_class;
        if (class_id == LUDO_EXTERN_IMAGE) {
            ludo_image_binding *image = &images[image_count++];
            *image = (ludo_image_binding){.name = name, .decl = it};
            if (!with->image(with->context, image)) {
                return false;
            }
        } else if (class_id == LUDO_EXTERN_STORAGE) {
            ludo_storage_binding *slot = &slots[slot_count++];
            *slot = (ludo_storage_binding){.name = name, .decl = it};
            if (!with->slot(with->context, slot)) {
                return false;
            }
        }
    }
    constants->images = images;
    constants->image_count = image_count;
    constants->storage_slots = slots;
    constants->storage_slot_count = slot_count;
    return true;
}

typedef struct minted {
    uint32_t images;
    uint32_t slots;
} minted;

static bool mint_image(void *context, ludo_image_binding *binding) {
    minted *so_far = context;
    binding->id = ++so_far->images;
    return true;
}

static bool mint_slot(void *context, ludo_storage_binding *binding) {
    minted *so_far = context;
    binding->id = ++so_far->slots;
    return true;
}

bool bind_stubbed(const ludo_checked_program *checked, ludo_arena *arena,
                  ludo_host_constants *constants) {
    minted none = {0};
    const binder stub = {.image = mint_image, .slot = mint_slot, .context = &none};
    return bind_externs(checked, arena, &stub, constants);
}
