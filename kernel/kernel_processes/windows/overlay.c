#include "overlay.h"
#include "draw/draw.h"
#include "menu.h"
#include "theme/theme.h"
#include "header_utils/composite.h"
#include "graph/graphics.h"
#include "graph/tres.h"

draw_ctx overlay_ctx;
extern draw_ctx *dos_ctx;

void draw_overlay(window_frame *focused_window){
    if (!dos_ctx || !focused_window) return;
    if (!overlay_ctx.fb) overlay_ctx = dummy_draw_ctx(dos_ctx->width,dos_ctx->height);
    gpu_rect overlay_rect = {{0, MENU_HEIGHT}, {dos_ctx->width, dos_ctx->height-MENU_HEIGHT}};
    fb_clear(&overlay_ctx, 0);
    // fb_fill_rect(&overlay_ctx, overlay_rect.point.x, overlay_rect.point.y, overlay_rect.size.width, overlay_rect.size.height, system_theme.palette.background - 0x77111111);
    
    system_prompt_t *popup = focused_window->popup;
    if (popup){
        draw_system_prompt(popup);
        fb_draw_partial_img(&overlay_ctx, popup->ctx.fb, popup->point.x, popup->point.y + MENU_HEIGHT, popup->ctx.width, popup->ctx.height, (image_transform){
            .start_x = 0,
            .start_y = 0,
            .img_width = min(popup->ctx.width,overlay_rect.size.width-100),
            .img_height = min(popup->ctx.height,overlay_rect.size.height-100), 
        });
    }
    
    copy_overlay(overlay_rect);
}

void copy_overlay(gpu_rect rect){
    fb_draw_partial_img(dos_ctx, overlay_ctx.fb, rect.point.x, rect.point.y, overlay_ctx.width, overlay_ctx.height, (image_transform){
        .start_x = rect.point.x,
        .start_y = rect.point.y,
        .img_width = rect.size.width,
        .img_height = rect.size.height, 
    });
}