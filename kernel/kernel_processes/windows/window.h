#pragma once

#include "types.h"
#include "graphic_types.h"
#include "system_prompt.h"
#include "environment/window_info.h"

typedef struct window_frame {
    u16 win_id;
    u32 x, y;
    u32 width, height;
    draw_ctx win_ctx;
    u16 pid;
    window_info_t info;
    struct window_frame *aux;
    system_prompt_t *popup;
    bool is_aux;
} window_frame;