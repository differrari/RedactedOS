#include "theme.h"
#include "syscalls/syscalls.h"
#include "data/format/toml.h"
#include "default.h"
#include "console/kio.h"
#include "math/math.h"
#include "std/memory.h"
#include "files/helpers.h"
#include "files/vfs.h"

gpu_point default_boot_offsets[BOOTSCREEN_NUM_SYMBOLS] = BOOTSCREEN_OFFSETS;
boot_theme_t boot_theme = {
    .logo_repeat = BOOTSCREEN_REPEAT,
    .logo_screen_div = BOOTSCREEN_DIV,
    .logo_asymmetry = BOOTSCREEN_ASYMM,
    .logo_padding = BOOTSCREEN_PADDING,
    .logo_inner_x_const = BOOTSCREEN_INNER_X_CONST,
    .logo_outer_x_div = BOOTSCREEN_OUTER_X_DIV,
    .logo_upper_y_div = BOOTSCREEN_UPPER_Y_DIV,
    .logo_lower_y_const = BOOTSCREEN_LOWER_Y_CONST,
    .logo_points_count = BOOTSCREEN_NUM_SYMBOLS,
    .logo_steps = BOOTSCREEN_NUM_SYMBOLS-1,
    .logo_points = default_boot_offsets,
    .play_startup_sound = false,
};

system_theme_t system_theme = {
    .palette = {
        .background = BG_COLOR,
        .foreground = FG_COLOR,
        .error = 0xFF000000,
        .accent = 0xFFCCCCCC
    },
    .cursor_color_deselected = CURSOR_COLOR_DESELECTED,
    .cursor_color_selected = CURSOR_COLOR_SELECTED,
    .use_window_shadows = true,
    .use_desktop_zoom = true,
};

system_config_t system_config = {
    .panic_text = PANIC_TEXT,
    .default_pwd = DEFAULT_PWD,
    .system_name = SYSTEM_NAME,
    .app_directory = "boot",
    .use_net = false,
    .preferred_screen_size = { 1920,1080 },
    .headless = false,
    .use_login = false,
    .use_windows = true,
};

gpu_point parse_gpu_point(char *value, size_t value_len){
    const char *cursor = value;
    cursor = seek_to(cursor, ',');
    uint32_t x = parse_int64(value, cursor-value-1) & UINT32_MAX;
    uint32_t y = parse_int64(cursor, value_len-(cursor-value)) & UINT32_MAX;
    return (gpu_point){x,y};
}

gpu_size parse_gpu_size(char *value, size_t value_len){
    const char *cursor = value;
    cursor = seek_to(cursor, ',');
    uint32_t x = parse_int64(value, cursor-value-1) & UINT32_MAX;
    uint32_t y = parse_int64(cursor, value_len-(cursor-value)) & UINT32_MAX;
    return (gpu_size){x,y};
}

gpu_point* parse_gpu_point_array(char *value, size_t value_len){
    int depth = 0;
    int count = 0;
    char *orig = value;
    char *last_comma = value;
    do {
        if (*value == '[') depth++;
        if (*value == ']') depth--;
        if (*value == ',' && depth == 0){ count++; last_comma = value + 1; }
        value++;
        value_len--;
    } while (*value && value_len);
    for (; last_comma < value; last_comma++){
        if (*last_comma > ' ' && *last_comma < '~'){
            count++;
            break;
        }
    }
    boot_theme.logo_points_count = count;
    gpu_point *points = zalloc(count * sizeof(gpu_point));
    for (int i = 0; i < count; i++){
        char *start_index = 0;
        do {
            if (*orig == '[') start_index = orig + 1;
            if (*orig == ']' && start_index) { points[i] = parse_gpu_point(start_index, (orig-start_index)); break; } 
            orig++;
        } while (orig);
    }
    
    return points;
}

#define parse_toml(k,dest,func) if ((size_t)strstart_case(#k, key.data,true) == key.length) dest.k = func(value.data,value.length)
#define parse_toml_str(k,dest) if ((size_t)strstart_case(#k, key.data,true) == key.length) dest.k = string_from_literal_length(value.data,value.length).data

void parse_theme_kvp(string_slice key, string_slice value, void *context){
    parse_toml(background,              system_theme.palette, parse_hex_u64);
    parse_toml(foreground,              system_theme.palette, parse_hex_u64);
    parse_toml(accent,                  system_theme.palette, parse_hex_u64);
    parse_toml(error,                   system_theme.palette, parse_hex_u64);
    parse_toml(cursor_color_deselected, system_theme, parse_hex_u64);
    parse_toml(cursor_color_selected,   system_theme, parse_hex_u64);
    parse_toml(use_window_shadows,      system_theme, parse_int_u64);
    parse_toml(use_desktop_zoom,        system_theme, parse_int_u64);
    
    parse_toml_str(panic_text,  system_config);
    parse_toml_str(system_name, system_config);
    parse_toml_str(app_directory, system_config);
    parse_toml(use_net, system_config, parse_int_u64);
    parse_toml(preferred_screen_size, system_config, parse_gpu_size);
    
    parse_toml(logo_points_count,   boot_theme,parse_int_u64);
    parse_toml(logo_repeat,         boot_theme,parse_int_u64);
    parse_toml(logo_screen_div,     boot_theme,parse_int_u64);
    parse_toml(logo_padding,        boot_theme,parse_int_u64);
    parse_toml(logo_inner_x_const,  boot_theme,parse_int_u64);
    parse_toml(logo_outer_x_div,    boot_theme,parse_int_u64);
    parse_toml(logo_upper_y_div,    boot_theme,parse_int_u64);
    parse_toml(logo_lower_y_const,  boot_theme,parse_int_u64);
    parse_toml(play_startup_sound,  boot_theme,parse_int_u64);

    parse_toml(logo_asymmetry, boot_theme, parse_gpu_point);

    parse_toml(logo_steps, boot_theme, parse_int_u64);

    parse_toml(logo_points, boot_theme, parse_gpu_point_array);

    parse_toml(headless, system_config, parse_int_u64);
    parse_toml(use_login, system_config, parse_int_u64);
    parse_toml(use_windows, system_config, parse_int_u64);

}

size_t reload(file*, const char *, size_t, file_offset);

bool load_theme(){
    char *theme_name = read_full_file("/home/theme", 0);
    
    if (!theme_name) theme_name = "theme.config";
    
    string path = string_format("/boot/redos/%s",theme_name);
    
    char *buf = read_full_file(path.data, 0);
    if (!buf) return false;

    read_toml(buf, parse_theme_kvp, 0);
    
    make_entry(DIR_AS_FILE, backing_virtual, entry_file, DATA_SIG_THEME, (buffer){
       .buffer = &system_theme.palette,
       .buffer_size = sizeof(theme_palette),
       .limit = sizeof(theme_palette),
       .options = buffer_read_only
    });
    
    make_complex_entry("reload", backing_command, entry_file, DATA_SIG_CMD, (file_actions){.write = reload }, (string){});

    return true;
}

extern void refresh_desktop_colors();

size_t reload(file* fd, const char *buf, size_t size, file_offset offset){
    load_theme();
    refresh_desktop_colors();
    return 0;
}

system_module theme_mod = (system_module){
    .name = "theme",
    .mount = "theme",
    .version = VERSION_NUM(0, 1, 0, 0),
    .init = load_theme,
    .open = vfs_open,
    .write = vfs_write,
    .read = vfs_read,
    .getstat = vfs_stat,
    .readdir = vfs_list,
};