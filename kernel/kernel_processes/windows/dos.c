#include "dos.h"
#include "graph/graphics.h"
#include "theme/theme.h"
#include "ui/uno/uno.h"
#include "input/input_dispatch.h"
#include "console/kio.h"
#include "math/math.h"
#include "graph/tres.h"
#include "syscalls/syscalls.h"
#include "exceptions/irq.h"
#include "image/png.h"
#include "graph/tres.h"
#include "input_keycodes.h"
#include "wincomp.h"
#include "ui/color/color.h"
#include "utils/cursor/cursor_manager.h"
#include "menu.h"
#include "filesystem/modules/fs_isolation.h"
#include "overlay.h"

typedef enum { right_move, left_move, down_move, up_move } dos_movement;
u16 move_shortcuts[4];

typedef enum { window_mode, doodle_mode, mode_count } dos_mode;
u16 mode_shortcuts[mode_count];

u16 sid_g = 0;
u16 sid_f = 0;
u16 newwin_s = 0;
u16 copy_s = 0;
u16 paste_s = 0;
u16 overlay_s = 0;

static dos_mode mode;
draw_ctx *dos_ctx;

bool overlay_visible;

extern float zoom_scale;

static void draw_window(window_frame *frame){
    int_point fixed_point = { global_win_offset.x + frame->x - BORDER_SIZE, global_win_offset.y + frame->y + (frame->is_aux ? TOOLBAR_HEIGHT-BORDER_SIZE : -BORDER_SIZE) };
    gpu_size fixed_size = { frame->width + BORDER_SIZE*2, frame->height + BORDER_SIZE*2 + (frame->is_aux ? 0 : TOOLBAR_HEIGHT) };
    fixed_point.x /= zoom_scale;
    fixed_point.y /= zoom_scale;
    fixed_size.width /= zoom_scale;
    fixed_size.height /= zoom_scale;
    bool use_shadows = system_theme.use_window_shadows;
    bool focused = focused_window == frame;
    gpu_size win_size = {fixed_size.width - (BORDER_SIZE*2), fixed_size.height - (frame->is_aux ? 0 : TOOLBAR_HEIGHT) - (BORDER_SIZE*2)};

    if (use_shadows && focused)
        rectangle(dos_ctx, (rect_ui_config){
            .border_size = BORDER_SIZE * 1.5,
            .border_color = 0x44000000,
        }, (common_ui_config){ .point = (int_point){(uint32_t)fixed_point.x,(uint32_t)fixed_point.y}, .size = {fixed_size.width+BORDER_SIZE*1.5,fixed_size.height+BORDER_SIZE*1.5}, });
    
    DRAW(rectangle(dos_ctx, (rect_ui_config){
        .border_size = BORDER_SIZE,
        .border_color = saturate_color(system_theme.palette.background + 0x222222, focused ? 0 : -90),
    }, (common_ui_config){
        .point = fixed_point,
        .size = fixed_size,
        .background_color = saturate_color(system_theme.palette.background + 0x111111, focused ? 0 : -90),
        .foreground_color = COLOR_WHITE,
    }), { 
        if (!frame->is_aux){
            label(dos_ctx, (text_ui_config){
                .slice = { frame->info.name, frame->info.name_length},
                .font_size = 3,
            }, (common_ui_config){
                .point = RELATIVE(5, BORDER_SIZE+5),
                .size = { parent.size.width-200, 30 },
                .foreground_color = system_theme.palette.accent,
            });
            bool close_pressed = false;
            button(dos_ctx, (rect_ui_config){}, (common_ui_config){
                .point = RELATIVE(parent.size.width - (BORDER_SIZE * 2) - 40 - BORDER_SIZE,BORDER_SIZE),
                .size = {30, 30},
                .background_color = 0xFFB40000,
            }, &close_pressed);
            if (close_pressed){
                send_signal(SIG_QUIT, frame->pid);
            }
#ifdef FEATURE_DEBUGGING
            bool aux_pressed = false; 
            button(dos_ctx, (rect_ui_config){}, (common_ui_config){
                .point = RELATIVE(parent.size.width - (BORDER_SIZE * 2) - 80 - BORDER_SIZE,BORDER_SIZE),
                .size = {30, 30},
                .background_color = 0xFF40b0bc,
            }, &aux_pressed);
            if (aux_pressed){
                if (!frame->aux || !frame->aux->win_id){
                    new_aux_window(frame);
                    print("New aux window with debugger and with this proc id, %x",frame->aux);
                }
            }
#endif
            rectangle(dos_ctx, (rect_ui_config){}, (common_ui_config){
                .point = {fixed_point.x + BORDER_SIZE, fixed_point.y + (frame->is_aux ? 0 : TOOLBAR_HEIGHT)},
                .size = {win_size.width - (BORDER_SIZE), BORDER_SIZE},
                .background_color = 0x33000000,
            });
        }
    });
}

gpu_point click_loc;
window_frame* clicked_frame;

static inline void calc_click(void *node){
    window_frame* frame = (window_frame*)node;
    gpu_rect rect = {{global_win_offset.x + frame->x, global_win_offset.y + frame->y}, {frame->width, frame->height}};
    if (mouse_in_rect(rect, click_loc))
        clicked_frame = frame;
}

static inline void redraw_win(void *node){
    window_frame* frame = (window_frame*)node;
    draw_window(frame);
    frame->win_ctx.full_redraw = true; 
    if (!frame->win_ctx.fb) return;
    commit_frame(&frame->win_ctx, frame, true);
}

bool use_desktop_img = false;
u32 *img;
draw_ctx img_draw_ctx;
image_info img_info;

static inline void draw_desktop(){
    if (img)
        fb_draw_img(dos_ctx, 0, 0, img, img_info.width, img_info.height);
    // else
    //     gpu_clear(system_theme.bg_color);
}

uint32_t calc_average(uint32_t *color, size_t count){
    uint64_t pixr = 0;
    uint64_t pixg = 0;
    uint64_t pixb = 0;
    for (size_t i = 0; i < count; i++) {
        pixr += (color[i] >> 16) & 0xFF;
        pixg += (color[i] >> 8) & 0xFF;
        pixb += (color[i] >> 0) & 0xFF;
    }
    pixr /= count;
    pixg /= count;
    pixb /= count;
    return (0xFF << 24) | ((pixr & 0xFF) << 16) | ((pixg & 0xFF) << 8) | ((pixb & 0xFF) << 0);
}

void setup_desktop_bg(){
    img_info = (image_info){ dos_ctx->width,dos_ctx->height };
    img = zalloc(img_info.width * img_info.height * sizeof(u32));
    img_draw_ctx = (draw_ctx){
        .width = img_info.width,
        .height = img_info.height,
        .stride = img_info.width * sizeof(u32),
        .fb = img
    };
    file fd = {};
    if (openf("/boot/redos/desktop.png", &fd) == FS_RESULT_SUCCESS){
        void *imgf = zalloc(fd.size);
        readf(&fd, imgf, fd.size);
        image_info info = png_get_info(imgf, fd.size);
        bool need_resize = img_info.width != info.width || img_info.height != info.height;
        void *oimg = need_resize ? zalloc(info.width * info.height * sizeof(uint32_t)) : img;
        png_read_image(imgf, fd.size, oimg);
        if (need_resize){
            rescale_image(info.width, info.height, img_info.width, img_info.height, oimg, img);
            release(oimg);
        }
        system_theme.palette.background = calc_average(img, img_info.width * img_info.height);
        system_theme.palette.accent = text_color_for_base(system_theme.palette.background);
        release(imgf);
        closef(&fd);
    } else {
        fb_fill_rect(&img_draw_ctx, 0, 0, img_draw_ctx.width, img_draw_ctx.height, system_theme.palette.background);
    }
}

void setup_shortcuts(){
    sid_f = sys_subscribe_shortcut_current((keypress){ 
        .modifier = KEY_MOD_LMETA,
        .keys = { KEY_F, 0, 0, 0, 0, 0}
    });
    sid_g = sys_subscribe_shortcut_current((keypress){ 
        .modifier = KEY_MOD_LMETA,
        .keys = { KEY_G, 0, 0, 0, 0, 0}
    });
    newwin_s = sys_subscribe_shortcut_current((keypress){
        .modifier = KEY_MOD_LMETA,
        .keys = { KEY_ENTER, 0, 0, 0, 0, 0}
    });
    
    // copy_s = sys_subscribe_shortcut_current((keypress){
    //     .modifier = KEY_MOD_LMETA,
    //     .keys = { KEY_C, 0, 0, 0, 0, 0}
    // });
    
    // paste_s = sys_subscribe_shortcut_current((keypress){
    //     .modifier = KEY_MOD_LMETA,
    //     .keys = { KEY_V, 0, 0, 0, 0, 0}
    // });

    overlay_s = sys_subscribe_shortcut_current((keypress){
        .modifier = KEY_MOD_LALT,
        .keys = { KEY_V }
    });
    
    for (int i = 0; i < 4; i++)
        move_shortcuts[i] = sys_subscribe_shortcut_current((keypress){
            .modifier = KEY_MOD_LMETA,
            .keys = { KEY_RIGHT + i, 0, 0, 0, 0, 0}
        });
    
    for (int i = 0; i < mode_count; i++)
        mode_shortcuts[i] = sys_subscribe_shortcut_current((keypress){
            .modifier = KEY_MOD_LALT,
            .keys = { KEY_1 + i }
        });
}

int window_mode_cursors[] = {
    [window_mode] = cursor_crosshair,
    [doodle_mode] = cursor_pencil
};

void check_shortcuts(){
    if (sys_shortcut_triggered_current(sid_g)){
        global_win_offset = (int_point){0,0};
        dirty_windows = true;
    }
    if (sys_shortcut_triggered_current(sid_f) && focused_window){
        global_win_offset = (int_point){-focused_window->x + BORDER_SIZE * 5,-focused_window->y + BORDER_SIZE * 5};
        dirty_windows = true;
    }
    if (sys_shortcut_triggered_current(newwin_s))
        new_managed_window();
    if (sys_shortcut_triggered_current(overlay_s)){
        overlay_visible = !overlay_visible;
        switch_cursor(overlay_visible ? cursor_pointer : window_mode_cursors[mode]);
        dirty_windows = true;
    }
    // if (sys_shortcut_triggered_current(copy_s)){
    //     print("Copy");
    //     //TODO: How do normal applications know they're supposed to copy/paste?
    // }
    // if (sys_shortcut_triggered_current(paste_s)){
    //     print("Paste");
    //     //TODO: How do normal applications know they're supposed to copy/paste?
    // }
    for (int i = 0; i < 4; i++)
        if (sys_shortcut_triggered_current(move_shortcuts[i])){
            int sign = i % 2 == 0 ? -1 : 1;
            switch_focus(i < 2 ? sign : 0, i >= 2 ? sign : 0);   
        }
    for (int i = 0; i < mode_count; i++)
        if (sys_shortcut_triggered_current(mode_shortcuts[i])){
            mode = i;
            switch_cursor(window_mode_cursors[mode]);
            dirty_windows = true;
        }
}

void refresh_desktop_colors(){
    setup_desktop_bg();
    draw_desktop();
    dirty_windows = true;
}

static inline window_frame* get_current_mouse_window(gpu_point loc){
    click_loc = loc;
    clicked_frame = 0;
    linked_list_for_each(window_list, calc_click);
    return clicked_frame;
}

int window_system(){
    disable_visual();
    dos_ctx = gpu_get_ctx();
    refresh_desktop_colors();
    setup_shortcuts();
    switch_cursor(cursor_crosshair);
    
    gpu_point start_point = {0,0};
    bool drawing = false;
    bool dragging = false;
    
    int redraw_repeat = 0;
    
    while (1){
        bool active = false;
        check_shortcuts();
        if (mouse_button_pressed(MMB) && !overlay_visible){//TODO: all the infinite canvas behavior can be removed and replaced with infcanvas.h (by adding an implementable function pointer to can_interact_with_infcanvas to prevent action while within a window)
            active = true;
            if (!dragging && !drawing){
                dragging = true;
                start_point = get_mouse_pos();
            }
            if (dragging && !get_current_mouse_window(get_mouse_pos())){
                gpu_point end_point = get_mouse_pos();
                global_win_offset.x += end_point.x-start_point.x;
                global_win_offset.y += end_point.y-start_point.y;
                dirty_windows = true;
                start_point = end_point;
            }
        } 
        else dragging = false;
        if (mouse_button_pressed(LMB) && !overlay_visible){
            if (!drawing && !dragging){
                drawing = true;
                start_point = get_mouse_pos();
            }
            active = true;
            switch (mode){
                case doodle_mode: {
                    gpu_point p = get_mouse_pos();
                    if (p.x != start_point.x || p.y != start_point.y){
                        fb_draw_line(&img_draw_ctx, start_point.x, start_point.y, p.x, p.y, 0xFFFFFFFF);
                        start_point = p;
                        dirty_windows = true;
                    }
                } break;
                default: break;
            }
        } else if (drawing && !overlay_visible){
            switch (mode){
                case window_mode: {
                    gpu_point end_point = get_mouse_pos();
                    gpu_size size = {abs(end_point.x - start_point.x), abs(end_point.y - start_point.y)};
                    window_frame *ini_wf = get_current_mouse_window(start_point);
                    window_frame *curr_win = get_current_mouse_window(end_point);
                    if (size.width < 0x10 && size.height < 0x10){
                        //Small movements are counted as clicks
                        if (curr_win && focused_window != curr_win) sys_set_focus(curr_win->pid);
                    } else if (
                        !linked_list_count(window_list) || 
                        !curr_win ||
                        (curr_win != ini_wf && curr_win != focused_window && ini_wf != focused_window)
                    ){
                        //Others create a window unless they happen fully within a window or intersect with the focused window, as we consider those to happen inside the window itself
                        int_point fixed_point = { min(end_point.x,start_point.x),min(end_point.y,start_point.y) };
                        disable_interrupt();
                        create_window(fixed_point.x - global_win_offset.x,fixed_point.y - global_win_offset.y, size.width, size.height);
                    }
                } break;
                default: break;
            }
            drawing = false;
        }
        if (system_theme.use_desktop_zoom && !overlay_visible){
            i8 scroll = get_raw_mouse_in().scroll;
            if (scroll){
                if (!get_current_mouse_window(get_mouse_pos())){
                    zoom_scale += -scroll;
                    zoom_scale = clampf(zoom_scale, 0.25f, 5);
                    dirty_windows = true;
                }
            }
        }
        disable_interrupt();
        gpu_point curr_mouse = get_mouse_pos();
        //TODO: move the window mouse position & button translation here so we can simplify that logic
        bool in_menu = draw_menu(dos_ctx,curr_mouse,mouse_button_pressed(LMB));
        window_frame *curr_frame = get_current_mouse_window(curr_mouse);
        if (curr_frame || in_menu){
            if (mouse_any_button_pressed() && curr_frame && curr_mouse.y-curr_frame->y <= MENU_HEIGHT) dirty_windows = true;
            if (switch_cursor(cursor_pointer)){
                dirty_windows = true;
                redraw_repeat = 5;
            }
        } else {
            if (switch_cursor(window_mode_cursors[mode])){
                dirty_windows = true;
                redraw_repeat = 5;
            }
        }
        if (dirty_windows){
            active = true;
            draw_desktop();
            draw_menu(dos_ctx,curr_mouse,mouse_button_pressed(LMB));
            linked_list_for_each(window_list, redraw_win);
            if (overlay_visible)
                draw_overlay(focused_window);
            dirty_windows = false;
        }
        if (redraw_repeat){
            redraw_repeat--;
            dos_ctx->full_redraw = true;
        }
        render_cursor();
        gpu_flush();
        enable_interrupt();
        if (!active && !dirty_windows && !mouse_button_pressed(LMB) && !mouse_button_pressed(MMB)) msleep(25);
    }
    return 0;
}

process_t *win_system_proc;

process_t* create_windowing_system(){
    if (!win_system_proc)
        win_system_proc = create_kernel_process("dos", window_system, 0, 0);
    return win_system_proc;
}

extern gpu_point mouse_loc;

void dos_rerender_inside(window_frame *frame){
    gpu_rect window_rect = (gpu_rect){{global_win_offset.x + frame->x,global_win_offset.y + frame->y},{frame->width,frame->height+TOOLBAR_HEIGHT}};//TODO: make window use rect directly
    if (overlay_visible && window_visible(frame))
        copy_overlay(window_rect);
    if (mouse_in_rect(window_rect,mouse_loc))
        render_cursor();
}