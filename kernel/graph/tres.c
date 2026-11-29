#include "tres.h"
#include "input/input_dispatch.h"
#include "process/scheduler.h"
#include "memory/memory.h"
#include "sysregs.h"
#include "graphics.h"
#include "graphic_types.h"
#include "tools/tools.h"
#include "math/math.h"
#include "memory/mm_process.h"
#include "memory/mmu.h"
#include "memory/addr.h"
#include "memory/page_allocator.h"
#include "console/kio.h"
#include "exceptions/irq.h"
#include "header_utils/composite.h"
#include "theme/theme.h"
#include "menu/render.h"
#include "kernel_processes/windows/dos.h"

linked_list_t *window_list;
window_frame *focused_window;

float zoom_scale = 1.f;

uint16_t win_ids = 1;
bool dirty_windows = false;

int_point global_win_offset = {};

draw_ctx non_win_ctx;

typedef struct window_tab {
    int_point offset;
    draw_ctx win_ctx;
    uint16_t pid;
} window_tab;

void init_window_manager(){
    window_list = linked_list_create();
}

int find_window(void *node, void *key){
    if (!node || !key) return -1;
    window_frame* frame = (window_frame*)node;
    uint16_t wid = *(uint16_t*)key;
    if (frame->win_id == wid) return 0;
    return -1;
}

gpu_point win_to_screen(window_frame *frame, gpu_point point){
    int_point frame_loc = (int_point){frame->x+global_win_offset.x, frame->y+global_win_offset.y};
    if ((int32_t)point.x > frame_loc.x && (int32_t)point.x < frame_loc.x + (int32_t)frame->width && (int32_t)point.y > frame_loc.y && (int32_t)point.y < frame_loc.y + (int32_t)frame->height)
        return (gpu_point){ point.x-frame->x, point.y-frame->y};
    return (gpu_point){};
}

extern process_t *win_system_proc;

bool convert_mouse_position(mouse_data *in){
    process_t *p = get_current_proc();
    if (p == win_system_proc) return true;
    linked_list_node_t *node = linked_list_find(window_list, PHYS_TO_VIRT_P(&p->win_id), PHYS_TO_VIRT_P(find_window));
    if (node && node->data){
        window_frame* frame = (window_frame*)node->data;
        gpu_rect rect = {{frame->x, frame->y + MENU_HEIGHT}, {frame->width, frame->height - MENU_HEIGHT}};
        if (mouse_in_rect(rect, in->position)){
            in->position.x -= frame->x;
            in->position.y -= frame->y;
            return true;
        }
    }
    in->raw = (mouse_input){};
    in->position = (gpu_point){};
    return false;
}

i32 calculate_distance(i32 ep, i32 es, i32 np, i32 ns, i32 existing){
    i32 ef_min = ep;
    i32 ef_max = ep + es;
    
    i32 nf_min = np;
    i32 nf_max = np + ns;
    
    if (nf_max < ef_min || nf_min > ef_max) return 0;  
    
    i32 a = nf_max - ef_min + 10;
    i32 b = ef_max - nf_min + 10;
    
    if (existing) return existing > 0 ? a : b;
    
    return a < b ? a : -b;
}

int_point window_frame_intersect(window_frame *new_frame, window_frame *existing_frame, int_point existing_move){
    i32 horizontal = calculate_distance(existing_frame->x, existing_frame->width, new_frame->x, new_frame->width,existing_move.x);
    i32 vertical = calculate_distance(existing_frame->y, existing_frame->height, new_frame->y, new_frame->height,existing_move.y);
    return (int_point){ abs(horizontal) < abs(vertical) ? horizontal : 0, abs(horizontal) < abs(vertical) ? 0 : vertical };
}

void check_collisions(window_frame *frame){
    //TODO: doesn't seem to be accounting for toolbars
    int_point move_dist = {};
    
    for (linked_list_node_t *node = window_list->head; node; node= node->next){
        window_frame *ex_frame = node->data;
        if (!ex_frame || ex_frame == frame) continue;
        int_point new_move_dist = window_frame_intersect(frame, ex_frame, move_dist);
        if (new_move_dist.x){
            frame->x += new_move_dist.x;
            move_dist.x = new_move_dist.x;
            node = window_list->head;
        }
        if (new_move_dist.y){
            frame->y += new_move_dist.y;
            move_dist.y = new_move_dist.y;
            node = window_list->head;
        }
    }
}

window_frame* create_window_prog(i32 x, i32 y, u32 width, u32 height, char *prog, int argc, const char** argv){
    height -= TOOLBAR_HEIGHT;
    irq_flags_t irq = irq_save_disable();
    if (win_ids == UINT16_MAX){ 
        irq_restore(irq);
        return 0; 
    }
    if (zoom_scale != 1){ 
        irq_restore(irq);
        return 0; 
    }
    
    if (!prog){
        irq_restore(irq);
        return 0; 
    }
    
    window_frame *frame = (window_frame*)zalloc(sizeof(window_frame));
    frame->win_id = win_ids++;
    frame->width = width;
    frame->height = height;
    frame->x = x;
    frame->y = y;
    
    check_collisions(frame);
    
    draw_ctx *screen_ctx = gpu_get_ctx();
    int32_t sx = global_win_offset.x + frame->x;
    int32_t sy = global_win_offset.y + frame->y;

    if (sx >= (int32_t)screen_ctx->width || sy >= (int32_t)screen_ctx->height || sx + frame->width <= 0 || sy + frame->height <= 0) 
        global_win_offset = (int_point){-frame->x + 10,-frame->y + 10};
    
    linked_list_push_front(window_list, PHYS_TO_VIRT_P(frame));
    gpu_create_window(x,y, width, height, &frame->win_ctx);

    process_t *p = execute(prog, argc, argv, 0);
    if (!p){
        irq_restore(irq);
        return 0;
    }
    p->win_id = frame->win_id;
    frame->pid = p->id;
    sys_set_focus(p->id);
    dirty_windows = true;
    irq_restore(irq);

    return frame;
}

window_frame* create_window(i32 x, i32 y, u32 width, u32 height){
    if (width < 0x100 || height < 0x100) return 0; 

    return create_window_prog(x, y, width, height, "/boot/redos/system/launcher.red", 0, 0);
}

void resize_window_proc(process_t *proc, u32 width, u32 height){
    linked_list_node_t *node = linked_list_find(window_list, PHYS_TO_VIRT_P(&proc->win_id), PHYS_TO_VIRT_P(find_window));
    if (node && node->data){
        window_frame* frame = (window_frame*)node->data;
        mm_remove_vma(&proc->mm, proc->win_fb_va, proc->win_fb_va + proc->win_fb_size);
        for (uintptr_t va = proc->win_fb_va; va < proc->win_fb_va + proc->win_fb_size; va += PAGE_SIZE) mmu_unmap_and_get_pa((uint64_t*)proc->mm.ttbr0, va, 0);
        mmu_flush_asid(proc->mm.asid);
        proc->win_fb_va = 0;
        proc->win_fb_phys = 0;
        proc->win_fb_size = 0;
        gpu_resize_window(width, height, &frame->win_ctx);
        frame->width = width;
        frame->height = height;
        check_collisions(frame);
        dirty_windows = true;
    }
}

void resize_window(uint32_t width, uint32_t height){
    process_t *proc = get_current_proc();
    resize_window_proc(proc, width, height);
}

void get_window_ctx(draw_ctx* out_ctx){
    if (!out_ctx) return;
    process_t *p = get_current_proc();

    if (!system_config.use_windows){
        draw_ctx *ctx = gpu_get_ctx();
        memcpy(out_ctx, ctx, sizeof(draw_ctx));
        if (non_win_ctx.fb)
            pfree(non_win_ctx.fb, ctx->width * ctx->height * 4);
        out_ctx->fb = palloc(ctx->width * ctx->height * 4, MEM_PRIV_SHARED, MEM_RW, true);
        non_win_ctx = *ctx;
        non_win_ctx.fb = out_ctx->fb;
        sys_set_focus(p->id);
    } else {
        linked_list_node_t *node = linked_list_find(window_list, PHYS_TO_VIRT_P(&p->win_id), PHYS_TO_VIRT_P(find_window));
        if (!node || !node->data) return;
    
        window_frame* frame = (window_frame*)node->data;
        if (out_ctx->width && out_ctx->height)
            resize_window(out_ctx->width, out_ctx->height);
    
        if (frame->pid != p->id){
            if (sys_get_focused_pid() == frame->pid)
                sys_set_focus(p->id);
            frame->pid = p->id;
            if (p->graphics_ctx.fb){
                if (p->graphics_ctx.width != frame->width || p->graphics_ctx.width != frame->height){
                    pfree(p->graphics_ctx.fb,p->graphics_ctx.width*p->graphics_ctx.height*sizeof(u32));
                    p->graphics_ctx = (draw_ctx){};
                }
            }
            if (!p->graphics_ctx.fb){
                p->graphics_ctx = frame->win_ctx;
                p->graphics_ctx.fb = (uint32_t*)palloc(frame->width * frame->height * 4, MEM_PRIV_SHARED, MEM_RW, true);
            }
            frame->win_ctx = p->graphics_ctx;
        }
        *out_ctx = frame->win_ctx;
    }

    if (!p || !p->mm.ttbr0) return;

    size_t fb_size = (size_t)out_ctx->width * (size_t)out_ctx->height * sizeof(u32);
    if (!fb_size) return;

    paddr_t pa = pt_va_to_pa(out_ctx->fb);
    size_t map_size = count_pages(fb_size, PAGE_SIZE) * PAGE_SIZE;

    if (p->win_fb_va && (p->win_fb_size != map_size || p->win_fb_phys != pa)) {
        mm_remove_vma(&p->mm, p->win_fb_va, p->win_fb_va + p->win_fb_size);
        for (uintptr_t va = p->win_fb_va; va < p->win_fb_va + p->win_fb_size; va += PAGE_SIZE) mmu_unmap_and_get_pa((uint64_t*)p->mm.ttbr0, va, 0);
        mmu_flush_asid(p->mm.asid);
        p->win_fb_va = 0;
        p->win_fb_phys = 0;
        p->win_fb_size = 0;
    }

    if (!p->win_fb_va) {
        uintptr_t user_fb = mm_alloc_mmap(&p->mm, fb_size, MEM_RW, VMA_KIND_SPECIAL, 0);
        if (!user_fb) return;

        for (size_t off = 0; off < map_size; off += PAGE_SIZE) mmu_map_4kb((uint64_t*)p->mm.ttbr0, user_fb + off, pa + off, MAIR_IDX_NORMAL, MEM_RW | MEM_NORM, MEM_PRIV_USER);
        mmu_flush_asid(p->mm.asid);

        p->win_fb_va = user_fb;
        p->win_fb_phys = pa;
        p->win_fb_size = map_size;
    }

    out_ctx->fb = (uint32_t*)p->win_fb_va;
}

void commit_frame(draw_ctx* frame_ctx, window_frame* frame, bool overwrite_focus){
    if (focused_window && frame == focused_window->popup) 
        dirty_windows = true;
    else {
        process_t *p = get_current_proc();
        draw_ctx *screen_ctx = gpu_get_ctx();
        if (!system_config.use_windows){
            memcpy(&non_win_ctx.dirty_rects, frame_ctx->dirty_rects, sizeof(non_win_ctx.dirty_rects));
            non_win_ctx.dirty_count = frame_ctx->dirty_count;
            non_win_ctx.full_redraw = frame_ctx->full_redraw;
            composite(&non_win_ctx, (int_point){}, 1, screen_ctx, (gpu_rect){ {0, MENU_HEIGHT}, {screen_ctx->width, screen_ctx->height-MENU_HEIGHT} });
        }
        if (!frame){
            linked_list_node_t *node = linked_list_find(window_list, PHYS_TO_VIRT_P(&p->win_id), PHYS_TO_VIRT_P(find_window));
            if (!node || !node->data) return;
            frame = (window_frame*)node->data;
        }
        if (frame->pid != p->id && !overwrite_focus)
            return;
    
        draw_ctx win_ctx = frame->win_ctx;
        memcpy(&win_ctx.dirty_rects, frame_ctx->dirty_rects, sizeof(win_ctx.dirty_rects));
        win_ctx.dirty_count = frame_ctx->dirty_count;
        win_ctx.full_redraw = frame_ctx->full_redraw;
        
        composite(&win_ctx, (int_point){ global_win_offset.x + frame->x, global_win_offset.y + frame->y + TOOLBAR_HEIGHT }, zoom_scale, screen_ctx, (gpu_rect){ {0, MENU_HEIGHT}, {screen_ctx->width, screen_ctx->height-MENU_HEIGHT} });
    
        frame_ctx->dirty_count = 0;
        frame_ctx->full_redraw = false;
    }
    
    dos_rerender_inside(frame);
}

void window_close_process(process_t *proc){
    u16 npid = proc && proc->win_id ? window_fallback_focus(proc->win_id, proc->id) : 0;
    if (npid){
        process_t *next = get_proc_by_pid(npid);
        if (next && next->focused && next->state != STOPPED && next->id && next->main_thread.pc && next->main_thread.sp && (is_privileged(next) || next->mm.ttbr0)) sys_set_focus(next->id);
    }
}

u16 window_fallback_focus(u16 win_id, u16 skip_id){
    linked_list_node_t *node = linked_list_find(window_list, PHYS_TO_VIRT_P(&win_id), PHYS_TO_VIRT_P(find_window));
    if (!node || !node->data) return 0;

    window_frame *frame = node->data;
    if (frame->pid != skip_id){
        process_t *proc = get_proc_by_pid(frame->pid);
        if (proc){
            proc->focused = true;
            return frame->pid;
        }
    }

    process_t *proc = get_all_processes();
    while (proc) {
        if (proc->state != STOPPED && proc->win_id == win_id && proc->id != skip_id){
            frame->pid = proc->id;
            if (proc->graphics_ctx.fb){
                frame->win_ctx.fb = proc->graphics_ctx.fb;
                proc->focused = true;
                if (proc->graphics_ctx.width != frame->width || proc->graphics_ctx.height != frame->height){
                    frame->width = proc->graphics_ctx.width;
                    frame->height = proc->graphics_ctx.height;
                    check_collisions(frame);
                    dirty_windows = true;
                    frame->win_ctx = proc->graphics_ctx;
                }
            }
            sys_set_focus(proc->id);
            return proc->id;
        }
        proc = proc->process_next;
    }

    release(node->data);
    ((window_frame*)node->data)->win_id = 0;
    linked_list_remove(window_list, node);
    dirty_windows = true;
    return 0;
}

void set_window_focus(uint16_t win_id){
    linked_list_node_t *node = linked_list_find(window_list, PHYS_TO_VIRT_P(&win_id), PHYS_TO_VIRT_P(find_window));
    if (!node || !node->data) return;
    focused_window = (window_frame*)node->data;
    dirty_windows = true;
}

void unset_window_focus(){
    focused_window = 0;
}

void refresh_window_info(u16 wid, window_info_t *info){
    linked_list_node_t *node = linked_list_find(window_list, &wid, find_window);
    if (!node || !node->data) return;

    window_frame *frame = node->data;
    frame->info = *info;
    dirty_windows = true;
}