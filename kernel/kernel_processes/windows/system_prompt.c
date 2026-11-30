#include "system_prompt.h"
#define MOG_MODULE "SYSTEM PROMPT"
#define MOG_LEVEL MOG_VERBOSE
#include "utils/mog.h"
#include "alloc/alloc.h"
#include "theme/theme.h"
#include "ui/uno/uno.h"

void draw_system_prompt(system_prompt_t *prompt){
    mog(VERBOSE,"Draw system prompt for %s",prompt->proc->name);
    gpu_size size = { prompt->ctx.width, prompt->ctx.height };
    DRAW(rectangle(&prompt->ctx, ((rect_ui_config){
        .border_color = system_theme.palette.accent,
        .border_size = 2,
        .border_padding = 1,
    }), ((common_ui_config){
        .background_color = system_theme.palette.background,
        .foreground_color = system_theme.palette.foreground,
        .size = size
    })), {
        label(&prompt->ctx, (text_ui_config){
           .slice = slice_from_literal(prompt->proc->name),
           .font_size = 3,
        }, (common_ui_config){
            .foreground_color = system_theme.palette.accent,
            .point = RELATIVE(0,0),
            .size = size,
            .horizontal_align = Leading,
            .vertical_align = Top,
        });
        label(&prompt->ctx, (text_ui_config){
           .slice = SLICE("Would you like to do the thing?"),
           .font_size = 2,
        }, (common_ui_config){
            .foreground_color = system_theme.palette.foreground,
            .point = RELATIVE(0,0),
            .size = size,
            .horizontal_align = HorizontalCenter,
            .vertical_align = VerticalCenter,
        });
        label(&prompt->ctx, (text_ui_config){
           .slice = SLICE("NO"),
           .font_size = 3,
        }, ((common_ui_config){
            .foreground_color = system_theme.palette.error,
            .size = size,
            .horizontal_align = Leading,
            .vertical_align = Bottom,
        }));
        label(&prompt->ctx, (text_ui_config){
            .slice = SLICE("Yes"),
            .font_size = 3,
        }, ((common_ui_config){
            .foreground_color = system_theme.palette.accent,
            .size = size,
            .horizontal_align = Trailing,
            .vertical_align = Bottom,
        }));
    });
}

extern draw_ctx *dos_ctx;

system_prompt_t* new_system_prompt(process_t *proc){
    system_prompt_t *prompt = new(system_prompt_t);
    prompt->ctx = dummy_draw_ctx(512, 256);
    prompt->point = (gpu_point){dos_ctx->width/2.f-prompt->ctx.width/2.f,dos_ctx->height/2.f-prompt->ctx.height/2.f};
    prompt->proc = proc;
    return prompt;
}