#pragma once

#include "graphic_types.h"
#include "process/process.h"

typedef struct {
    draw_ctx ctx;
    gpu_point point;
    process_t *proc;
} system_prompt_t;

void draw_system_prompt(system_prompt_t *prompt);

system_prompt_t* new_system_prompt(process_t *proc);