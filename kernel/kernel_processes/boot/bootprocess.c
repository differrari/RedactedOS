#include "bootprocess.h"
#include "../kprocess_loader.h"
#include "console/kio.h"
#include "syscalls/syscalls.h"
#include "theme/theme.h"
#include "input/input_dispatch.h"
#include "usb/usb.h"
#include "graph/graphics.h"
#include "kernel_processes/boot/screensaver.h"
#include "kernel_processes/boot/login_screen.h"
#include "kernel_processes/windows/dos.h"
#include "tools/tools.h"
#include "files/helpers.h"
#include "process/scheduler.h"
#define MOG_MODULE "BOOT"
#define MOG_LEVEL MOG_VERBOSE
#include "utils/mog.h"

typedef struct {
    process_t *proc;
    u16 procid;
    i8 stop_count;
    string path;
    bool prevent_restart;
} service_status;

enum {
    bsm_none,
    bsm_screensaver,
    bsm_login,
    bsm_services,
    bsm_userland
} boot_state;

process_t *current_proc;

void visual_init(){
    disable_visual();
    gpu_size screen_size = gpu_get_screen_size();
    mouse_config((gpu_point){(i32)screen_size.width/2,(i32)screen_size.height/2}, screen_size);
}

hash_map_t *loaded_services;

process_t* run_service(char *path){
    process_t *proc = execute(path, 0, 0, EXEC_MODE_KEEP_FOCUS);
    proc->priority = PROC_PRIORITY_LOW;
    return proc;
}

void load_service(const char *directory, const char *service){
    if (strlen(service) && *service == '.') return;
    string full_name = string_format("%s/%s",directory,service);
    process_t *proc = run_service(full_name.data);
    if (!proc){
        mog(ERROR," failed to load service %s",service);
    } else {
        if (!loaded_services) loaded_services  = hash_map_create(16);
        service_status *status = zalloc(sizeof(service_status));
        *status = (service_status){
            .path = full_name,
            .stop_count = 0,
            .prevent_restart = false,
            .proc = proc,
            .procid = proc->id,
        };
        hash_map_put_dictionary(loaded_services, service, status);
    }
}

void bootsm_transition(int new_state){
    boot_state = new_state;
    switch (boot_state) {
        case bsm_none: break;
        case bsm_screensaver: current_proc = start_screensaver(); break;
        case bsm_login: current_proc = present_login(); break;
        case bsm_services: {
            traverse_directory("/boot/redos/services", false, load_service);
            current_proc = 0;
            break;
        }
        case bsm_userland: {
            if (system_config.headless){
                const char *argv = system_config.headless ? "headless" : "";
                current_proc = execute("/boot/redos/system/terminal.red", 1, &argv, EXEC_MODE_DEFAULT);
            } else if (!system_config.use_windows){
                current_proc = execute("/boot/redos/system/launcher.red", 0, 0, EXEC_MODE_DEFAULT);
            }
            else
                current_proc = create_windowing_system();
        } break;
    }
}

void bootsm_advance(){
    switch (boot_state) {
        case bsm_none: 
            if (system_config.use_login){
                bootsm_transition(bsm_login);
                break;
            }
            if (!system_config.headless){
                bootsm_transition(bsm_screensaver);
                break;
            }
            bootsm_transition(bsm_services); break;
        case bsm_screensaver: bootsm_transition(bsm_services); break;
        case bsm_login: bootsm_transition(system_config.headless ? bsm_services : bsm_screensaver); break;
        case bsm_services: bootsm_transition(bsm_userland); break;
        case bsm_userland: bootsm_transition(bsm_none); break;
    }
}

void check_single_service(void *key, uint64_t keylen, void *value){
    service_status *status = value;
    if (!status) return;
    if (!status->prevent_restart && (!status->proc || status->proc->state == STOPPED || status->proc->id != status->procid)){
        status->stop_count++;
        if (status->stop_count >= 3){
            mog(ERROR,"Service %v has crashed too many times. Will not be restarted",(string_slice){key,keylen});
            status->prevent_restart = true;
            return;
        }
        mog(INFO,"Service %v has crashed %i times. Restarting",(string_slice){key,keylen},status->stop_count);
        status->proc = run_service(status->path.data);
        if (status->proc) status->procid = status->proc->id;
    }
}

void check_services(){
    if (!loaded_services) return;
    hash_map_for_each(loaded_services, check_single_service);
}

void eval_bootsm(){
    if (!current_proc || current_proc->state == STOPPED) bootsm_advance();
    else check_services();
}

int eval_bootscreen(int argc, char* argv[]) {
    usb_start_polling();
    if (!system_config.headless) visual_init();
    bootsm_advance();
    while (1){
        eval_bootsm();
        msleep(25);
    }
    return 1;
}

void init_bootprocess() {
    create_kernel_process("bootsm",eval_bootscreen, 0, 0);
}
