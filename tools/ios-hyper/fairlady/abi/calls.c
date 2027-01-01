// SPDX-License-Identifier: MIT
// Function pointers from the driver and the Objective-C frontend remain
// native arm64e C function pointers. Clang owns every cross-ABI call.
#include <stdint.h>
#include <stddef.h>
#include <pthread.h>
#include <dlfcn.h>
#include <stdatomic.h>
#include <string.h>
#include <vulkan/vulkan_core.h>
#if !defined(__arm64e__) || !__has_feature(ptrauth_calls)
#error Apple arm64e C ABI required
#endif

void plz_call_mark(void (*mark)(uint32_t), uint32_t step) { mark(step); }
void plz_call_start(void (*start)(void)) { start(); }
void plz_call_release(void (*release)(void *,void *,uint64_t), void *ctx, void *data, uint64_t size) {
    release(ctx, data, size);
}
void plz_call_context(void (*callback)(void *), void *ctx) { callback(ctx); }
uint32_t plz_call_seed(uint32_t (*seed)(const void *), const void *ctx) { return seed(ctx); }
void plz_call_diagnostic(void (*hook)(uint32_t,uint64_t,uint64_t,uint64_t),
                         uint32_t event, uint64_t id, uint64_t stage, uint64_t arg) {
    hook(event,id,stage,arg);
}

// Publish only the two fixed Rust std entry points. The operating system
// gets typed callbacks formed by Clang, not function addresses from rustc.
extern void *plz_std_thread_start(void *);
extern void plz_std_key_drop(void *);
int plz_pthread_create(pthread_t *thread, const pthread_attr_t *attr, void *arg) {
    int rc=pthread_create(thread, attr, plz_std_thread_start, arg);
    return rc;
}
int plz_pthread_key_create(pthread_key_t *key) {
    return pthread_key_create(key, plz_std_key_drop);
}

// This port has a single bundled ICD. Hold its handle for the process
// lifetime. Query the driver for EVERY request and refuse a mismatched
// address rather than returning some other device's table.
static _Atomic(PFN_vkGetInstanceProcAddr) get_instance;
static _Atomic(PFN_vkGetDeviceProcAddr) get_device;
static pthread_mutex_t load_lock = PTHREAD_MUTEX_INITIALIZER;
static void *library;
int plz_vk_open(const char *path) {
    if (!path || strcmp(path, "/hakios/lib/libvulkan_freedreno.dylib")) return 0;
    if (pthread_mutex_lock(&load_lock)) return 0;
    if (!library) {
        void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (lib) {
            PFN_vkGetInstanceProcAddr addr = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
            if (addr) {
                atomic_store(&get_instance,addr);
                library=lib;
            } else dlclose(lib);
        }
    }
    int loaded = library != NULL;
    pthread_mutex_unlock(&load_lock);
    return loaded;
}

// Generated from this build's public Vulkan declarations, with one typed
// C call per signature and separate instance/device dispatch slots.
#include "dispatch.inc"

uint32_t plz_vk_resolve(VkInstance instance, VkDevice device, const char *name) {
    if (!name || (instance && device)) return 0;
    PFN_vkVoidFunction f;
    if (device) {
        PFN_vkGetDeviceProcAddr fn = atomic_load(&get_device);
        if (!fn) return 0;
        f=fn(device,name);
    } else {
        PFN_vkGetInstanceProcAddr fn = atomic_load(&get_instance);
        if (!fn) return 0;
        f=fn(instance,name);
    }
    if (!f) return 0;
    if (!strcmp(name,"vkGetInstanceProcAddr")) return 1;
    if (!strcmp(name,"vkGetDeviceProcAddr")) {
        PFN_vkGetDeviceProcAddr existing=NULL, actual=(PFN_vkGetDeviceProcAddr)f;
        if (!atomic_compare_exchange_strong(&get_device,&existing,actual) && existing!=actual) return 0;
        return 2;
    }
    unsigned low=0, high=sizeof(commands)/sizeof(commands[0]);
    while (low < high) {
        unsigned index=low+(high-low)/2;
        int order=strcmp(name,commands[index]);
        if (order<0) high=index;
        else if (order>0) low=index+1;
        else {
            unsigned slot=2*index+(device!=NULL);
            PFN_vkVoidFunction existing=NULL;
            if (!atomic_compare_exchange_strong(&targets[slot],&existing,f) && existing!=f) {
                return 0;
            }
            return 3+slot;
        }
    }
    return 0;
}

void plz_call_event(void (*callback)(void *,uint64_t), void *ctx, uint64_t value) { callback(ctx, value); }
