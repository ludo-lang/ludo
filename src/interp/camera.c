#include "camera.h"

#include <math.h>

const char *ludo_camera_problem(const ludo_camera *camera) {
    if (!isfinite(camera->position.x) || !isfinite(camera->position.y) || !isfinite(camera->zoom) ||
        !isfinite(camera->angle)) {
        return "a camera's position, zoom and angle must be finite, and none of them NaN";
    }
    return camera->zoom > 0.0f ? NULL : "a camera's zoom must be greater than 0";
}

bool ludo_camera_is_centred(const ludo_checked_program *program, ludo_node_id call) {
    const ludo_ast_node *nodes = program->ast.nodes;
    ludo_node_id desc = 0; /* the last argument, with a receiver or without */
    for (ludo_node_id it = nodes[call].first_child; it != 0; it = nodes[it].next_sibling) {
        desc = it;
    }
    while (nodes[desc].kind == LUDO_AST_GROUP) {
        desc = nodes[desc].first_child;
    }
    if (nodes[desc].kind != LUDO_AST_AGGREGATE) {
        return false;
    }
    for (ludo_node_id it = nodes[desc].first_child; it != 0; it = nodes[it].next_sibling) {
        if (nodes[it].kind == LUDO_AST_NAMED_ITEM &&
            program->facts[it].index == LUDO_FIELD_POSITION) {
            return false;
        }
    }
    return true;
}

ludo_camera ludo_camera_identity(ludo_vec2 canvas) {
    return (ludo_camera){.position = {canvas.x / 2.0f, canvas.y / 2.0f}, .zoom = 1.0f};
}

/* logical = zoom * turned(world) + offset. In doubles, so that what is left of the rounding is a
   float's own, however far from the centre the camera is. */
typedef struct mapping {
    double zoom;
    double cosine;
    double sine;
    double offset_x;
    double offset_y;
} mapping;

static mapping mapping_of(const ludo_camera *camera, ludo_vec2 canvas) {
    mapping m = {.zoom = (double)camera->zoom,
                 .cosine = cos((double)camera->angle),
                 .sine = sin((double)camera->angle)};
    const double x = (double)camera->position.x;
    const double y = (double)camera->position.y;
    m.offset_x = (double)canvas.x / 2.0 - m.zoom * (x * m.cosine + y * m.sine);
    m.offset_y = (double)canvas.y / 2.0 - m.zoom * (y * m.cosine - x * m.sine);
    return m;
}

ludo_vec2 ludo_camera_to_logical(const ludo_camera *camera, ludo_vec2 canvas, ludo_vec2 point) {
    const mapping m = mapping_of(camera, canvas);
    const double x = (double)point.x;
    const double y = (double)point.y;
    return (ludo_vec2){(float)(m.zoom * (x * m.cosine + y * m.sine) + m.offset_x),
                       (float)(m.zoom * (y * m.cosine - x * m.sine) + m.offset_y)};
}

ludo_vec2 ludo_camera_to_world(const ludo_camera *camera, ludo_vec2 canvas, ludo_vec2 point) {
    const mapping m = mapping_of(camera, canvas);
    const double x = ((double)point.x - m.offset_x) / m.zoom;
    const double y = ((double)point.y - m.offset_y) / m.zoom;
    return (ludo_vec2){(float)(x * m.cosine - y * m.sine), (float)(y * m.cosine + x * m.sine)};
}
