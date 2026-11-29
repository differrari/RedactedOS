#pragma once

#include "data/struct/chunk_array.h"
#include "keyboard_input.h"
#include "input_dispatch.h"

chunk_array_t *registered_shortcuts = 0;

typedef struct {
    keypress key;
    void (*action)(int);
    u16 id;
    int index;
} shortcut_t;

static inline void ensure_shortcuts(){
    if (!registered_shortcuts) registered_shortcuts = chunk_array_create(sizeof(shortcut_t), 16);
}

static void register_shortcut(keypress key, void (*action)(int), int index){
    ensure_shortcuts();
    u16 id = sys_subscribe_shortcut_current(key);
    chunk_array_push(registered_shortcuts, &(shortcut_t){
       .key = key,
       .action = action,
       .id = id,
       .index = index
    });
}

static void register_shortcut_sequence(keypress key, void (*action)(int), u32 amount){
    ensure_shortcuts();
    for (u32 i = 0; i < amount; i++){
        keypress k = key;
        for (int j = 0; j < 6; j++){
            if (k.keys[j]) k.keys[j] = k.keys[j]+i;
        }
        register_shortcut(k, action, i);
    }
}

static void check_shortcuts(){
    size_t n = chunk_array_count(registered_shortcuts);
    for (u32 i = 0; i < n; i++){
        shortcut_t *s = (shortcut_t*)chunk_array_get(registered_shortcuts, i);
        if (!s || !s->action) continue;
        if (sys_shortcut_triggered_current(s->id)){
            s->action(s->index);
        }
    }
}
