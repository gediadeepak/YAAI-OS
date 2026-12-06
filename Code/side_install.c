#include "side_install.h"
#include "boot_update.h"
#include <stddef.h>

static const Guid fs_guid = {0x964e5b22,0x6459,0x11d2,{0x8e,0x39,0,0xa0,0xc9,0x69,0x72,0x3b}};
static const Guid path_guid = {0x09576e91,0x6d3f,0x11d2,{0x8e,0x39,0,0xa0,0xc9,0x69,0x72,0x3b}};
static const Guid block_guid = {0x964e5b21,0x6459,0x11d2,{0x8e,0x39,0,0xa0,0xc9,0x69,0x72,0x3b}};
static const Guid partition_guid = {0x8cf2f62c,0xbc9b,0x4821,{0x80,0x8d,0xec,0x9e,0xc4,0x21,0xa1,0xa0}};
static const Guid global_guid = {0x8be4df61,0x93ca,0x11d2,{0xaa,0x0d,0,0xe0,0x98,0x03,0x2b,0x8c}};
static const uint16_t boot_file[] = u"\\EFI\\YAAI\\YAAIX64.EFI";
static const uint16_t label[] = u"YAAI OS";
static const uint64_t not_found = UINT64_C(0x800000000000000e);
static const uint64_t create = UINT64_C(0x8000000000000003);

typedef struct {
    TableHeader header;
    UnusedService before_get[6];
    uint64_t (*get)(const uint16_t *,const Guid *,uint32_t *,uint64_t *,void *);
    UnusedService next;
    uint64_t (*set)(const uint16_t *,const Guid *,uint32_t,uint64_t,const void *);
} BootVariables;
_Static_assert(offsetof(BootVariables,get) == 72 && offsetof(BootVariables,set) == 88,"UEFI variables ABI");

typedef struct {
    uint8_t partition[42];
    uint8_t file[4 + sizeof(boot_file)];
    uint8_t end[4];
} BootPath;

static int equal(const void *left,const void *right,unsigned count)
{
    const uint8_t *a = left, *b = right;
    for (unsigned i = 0; i < count; ++i) if (a[i] != b[i]) return 0;
    return 1;
}

static void copy(void *destination,const void *source,unsigned count)
{
    uint8_t *a = destination;
    const uint8_t *b = source;
    for (unsigned i = 0; i < count; ++i) a[i] = b[i];
}

static int read_marker(File *root,const uint16_t *path)
{
    static const char marker[] = "YAAI-SIDE-INSTALL-V1";
    char bytes[sizeof(marker)];
    File *file = 0;
    if (root->open(root,&file,path,1,0)) return 0;
    uint64_t count = sizeof(bytes);
    int match = !file->read(file,&count,bytes) && count == sizeof(marker) - 1 &&
                equal(bytes,marker,sizeof(marker) - 1);
    file->close(file);
    return match;
}

int side_installed(File *root) { return read_marker(root,u"\\EFI\\YAAI\\READY.CFG"); }

static int missing(File *root,const uint16_t *name)
{
    File *file = 0;
    uint64_t status = root->open(root,&file,name,1,0);
    if (!status) file->close(file);
    return status == not_found;
}

static int target_path(BootServices *services,void *device,BootPath *path)
{
    const uint8_t *p = 0, *info = 0, *hard_drive = 0;
    BlockIO *disk = 0;
    // EFI_PARTITION_INFO_PROTOCOL. The partition type is GPT and System is true.
    if (services->handle_protocol(device,&partition_guid,(void **)&info) ||
        info[4] != 2 || info[5] || info[6] || info[7] || info[8] != 1 ||
        services->handle_protocol(device,&block_guid,(void **)&disk) || !disk->media ||
        !disk->media->present || !disk->media->logical_partition || disk->media->removable ||
        disk->media->read_only || services->handle_protocol(device,&path_guid,(void **)&p))
        return 0;
    for (unsigned offset = 0; offset < 4096;) {
        if (4096 - offset < 4) return 0;
        const uint8_t *node = p + offset;
        unsigned length = node[2] | (unsigned)node[3] << 8;
        if (length < 4 || length > 4096 - offset) return 0;
        // Only internal disks. Reject USB nodes even when their media are reported fixed.
        if (node[0] == 3 && (node[1] == 5 || node[1] == 15 || node[1] == 16)) return 0;
        if (node[0] == 4 && node[1] == 1 && length == 42 && node[40] == 2 && node[41] == 2)
            hard_drive = node;
        if (node[0] == 0x7f) {
            if (!hard_drive || node[1] != 0xff || length != 4) return 0;
            copy(path->partition,hard_drive,42);
            path->file[0] = 4; path->file[1] = 4;
            path->file[2] = sizeof(path->file); path->file[3] = 0;
            copy(path->file + 4,boot_file,sizeof(boot_file));
            copy(path->end,node,4);
            return 1;
        }
        offset += length;
    }
    return 0;
}

static int install_files(File *root,const void *image,uint64_t size)
{
    File *dir = 0, *file = 0;
    if (root->open(root,&dir,u"\\EFI",create,16)) return 0;
    if (dir->close(dir) || root->open(root,&dir,u"\\EFI\\YAAI",create,16)) return 0;
    if (dir->close(dir) || root->open(root,&file,boot_file,create,0)) return 0;
    uint64_t count = size;
    int success = !file->write(file,&count,image) && count == size && !file->flush(file);
    if (file->close(file) || !success) return 0;
    static const char marker[] = "YAAI-SIDE-INSTALL-V1";
    if (root->open(root,&file,u"\\EFI\\YAAI\\READY.CFG",create,0)) return 0;
    count = sizeof(marker) - 1;
    success = !file->write(file,&count,marker) && count == sizeof(marker) - 1 && !file->flush(file);
    return !file->close(file) && success;
}

static void boot_name(uint16_t name[9],unsigned id)
{
    const char hex[] = "0123456789ABCDEF";
    copy(name,u"Boot",8);
    for (unsigned i = 0; i < 4; ++i) name[4 + i] = (uint8_t)hex[(id >> (12 - i * 4)) & 15];
    name[8] = 0;
}

static int register_boot(BootVariables *vars,const BootPath *path)
{
    if (!vars || !vars->get || !vars->set) return 0;
    uint8_t entry[6 + sizeof(label) + sizeof(*path)] = {1,0,0,0,sizeof(*path),0};
    copy(entry + 6,label,sizeof(label));
    copy(entry + 6 + sizeof(label),path,sizeof(*path));
    uint16_t order[256], name[9], available = 0;
    uint64_t size = sizeof(order) - 2;
    uint64_t status = vars->get(u"BootOrder",&global_guid,0,&size,order);
    if (status == not_found) size = 0;
    else if (status || size % 2 || size > sizeof(order) - 2) return 0;
    unsigned count = (unsigned)size / 2;
    for (unsigned i = 0; i < count; ++i) {
        uint8_t existing[sizeof(entry)];
        uint64_t length = sizeof(existing);
        boot_name(name,order[i]);
        if (!vars->get(name,&global_guid,0,&length,existing) && length == sizeof(entry) &&
            equal(existing,entry,sizeof(entry))) return 1;
    }
    // Look for a free variable as well as a free order slot. Never replace an OEM entry.
    for (unsigned id = 1; id <= 1024; ++id) {
        unsigned i = 0;
        while (i < count && order[i] != id) ++i;
        if (i < count) continue;
        boot_name(name,id);
        uint64_t length = 0;
        if (vars->get(name,&global_guid,0,&length,0) == not_found) {
            available = (uint16_t)id;
            break;
        }
    }
    if (!available || vars->set(name,&global_guid,7,sizeof(entry),entry)) return 0;
    order[count++] = available;
    if (!vars->set(u"BootOrder",&global_guid,7,count * 2,order)) return 1;
    vars->set(name,&global_guid,0,0,0);
    return 0;
}

int side_install(SystemTable *system,void *image_handle,void *source,const void *image,uint64_t size)
{
    BootServices *services = system->boot_services;
    void **handles = 0;
    uint64_t count = 0;
    if (!boot_image_valid(image,size)) return SIDE_FAILED;
    if (services->locate_handles(2,&block_guid,0,&count,&handles) == 0) {
        for (uint64_t i = 0; i < count; ++i) services->connect_controller(handles[i],0,0,1);
        services->free_pool(handles);
    }
    if (services->locate_handles(2,&fs_guid,0,&count,&handles)) return SIDE_NONE;
    File *target = 0;
    void *device = 0;
    BootPath path;
    unsigned found = 0;
    for (uint64_t i = 0; i < count; ++i) {
        FileSystem *fs = 0;
        File *root = 0;
        BootPath candidate;
        if (handles[i] == source || !target_path(services,handles[i],&candidate) ||
            services->handle_protocol(handles[i],&fs_guid,(void **)&fs) || fs->open_volume(fs,&root))
            continue;
        if (read_marker(root,u"\\YAAI-ESP.TXT") && missing(root,u"\\EFI\\Microsoft") &&
            (missing(root,u"\\EFI\\YAAI") || side_installed(root))) {
            if (++found == 1) { target = root; path = candidate; device = handles[i]; continue; }
        }
        root->close(root);
    }
    services->free_pool(handles);
    if (found != 1) {
        if (target) target->close(target);
        return SIDE_NONE;
    }
    int success = side_installed(target) || install_files(target,image,size);
    target->close(target);
    if (!success) return SIDE_FAILED;

    // Ask firmware to load the written file through its full device path before registering it.
    const uint8_t *prefix = 0;
    if (services->handle_protocol(device,&path_guid,(void **)&prefix)) return SIDE_FAILED;
    unsigned used = 0;
    while (used <= 4092 && prefix[used] != 0x7f) {
        unsigned length = prefix[used + 2] | (unsigned)prefix[used + 3] << 8;
        if (length < 4 || length > 4092 - used) return SIDE_FAILED;
        used += length;
    }
    if (used > 4092 || prefix[used + 1] != 0xff) return SIDE_FAILED;
    void *buffer = 0, *child = 0;
    if (services->allocate_pool(2,used + sizeof(path.file) + sizeof(path.end),&buffer))
        return SIDE_FAILED;
    copy(buffer,prefix,used);
    copy((uint8_t *)buffer + used,path.file,sizeof(path.file) + sizeof(path.end));
    uint64_t load = services->load_image(0,image_handle,buffer,0,0,&child);
    services->free_pool(buffer);
    if (load) return SIDE_FAILED;
    services->unload_image(child);
    return register_boot(system->runtime_services,&path) ? SIDE_READY : SIDE_BOOT_FAILED;
}
