#include "syscalls/syscalls.h"
#include "files/system_module.h"
#define MOG_MODULE "FILEASSOC"
#define MOG_LEVEL MOG_VERBOSE
#include "utils/mog.h"
#include "math/math.h"
#include "memory/memory.h"

hash_map_t *filemap; // path => id
chunk_array_t *progmap; // id => program

FS_RESULT assoc_open(const char *path, file *fd){
    if (path && *path == '/') path++;
    if (!fd || !filemap || !path) return FS_RESULT_NOTFOUND;
    void* idv = 0;
    u64 id = 0;
    if (!hash_map_has_key(filemap, path, strlen(path), &idv)){
        if (!progmap) progmap = chunk_array_create(sizeof(string), 64);
        id = chunk_array_push(progmap, &(string){});
        mog(INFO,"Creating new entry for %s. Id %i",path,id);
        hash_map_put_dictionary(filemap, path, (void*)id);
    } else id = (u64)idv;
    string *str = chunk_array_get(progmap, id);
    // mog(VERBOSE,"File extension %s has id %i. Size %x",path,id,str->length);
    fd->id = id;
    fd->data_type = 0;
    fd->cursor = 0;
    fd->sync_type = cursor_sync_head;
    fd->size = str->length;
    return FS_RESULT_SUCCESS;
}

size_t assoc_read(file *fd, char *buf, size_t size, file_offset offset){
    if (!progmap) return 0;
    if (fd->id > chunk_array_count(progmap)) return 0;
    string *str = chunk_array_get(progmap, fd->id);
    if (!str) return 0;
    size_t s = min(str->length,size);
    memcpy(buf, str->data, s);
    return s;
}

size_t assoc_write(file *fd, const char *buf, size_t size, file_offset offset){
    if (!progmap) return 0;
    if (fd->id > chunk_array_count(progmap)) return 0;
    string *str = chunk_array_get(progmap, fd->id);
    if (!str) return 0;
    if (str->data) string_free(*str);
    *str = string_from_literal_length(buf, size);
    return size;
}

bool assoc_stat(const char *path, fs_stat *out_stat){
    return false;
}

size_t assoc_readdir(const char *path, void *buf, size_t size, file_offset *offset){
    return 0;
}

system_module assoc_mod = {
    .name = "file associationn",
    .mount = "assoc",
    .version = VERSION_NUM(0, 1, 0, 0),
    .open =     assoc_open,
    .read =     assoc_read,
    .write =    assoc_write,
    .getstat =  assoc_stat,
    .readdir =  assoc_readdir,
};

int main(int argc, char* argv[]){
    
    filemap = hash_map_create(64);
    
    load_fsmodule(&assoc_mod, true);

    while (true){}
    
    return 0;
}