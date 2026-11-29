#pragma once

#include "process/process.h"
#include "graphic_types.h"
#include "graph/tres.h"

process_t* create_windowing_system();

void dos_rerender_inside(window_frame *frame);

extern draw_ctx *dos_ctx;

static inline bool window_visible(window_frame *frame){
    if (!dos_ctx || !frame) return false;
    int_point fixed_point = { global_win_offset.x + frame->x - BORDER_SIZE, global_win_offset.y + frame->y + (frame->is_aux ? TOOLBAR_HEIGHT-BORDER_SIZE : -BORDER_SIZE) };
    gpu_size fixed_size = { frame->width + BORDER_SIZE*2, frame->height + BORDER_SIZE*2 + (frame->is_aux ? 0 : TOOLBAR_HEIGHT) };
    return !(fixed_point.x >= (i32)dos_ctx->width || fixed_point.y >= (i32)dos_ctx->height || fixed_point.x + fixed_size.width <= 0 || fixed_point.y + fixed_size.height <= 0);
}