// SPDX-License-Identifier: GPL-3.0-or-later
//
// libidroid_pvr_lock.so: lightweight, constructor-free Vulkan shim for PowerVR
// devices (Tensor G5 / Pixel 10). Serializes command-buffer lifecycle and
// dynamic-rendering calls to avoid the RemoveDynamicRenderState refcount race
// reported in tiann/iDroid#3347.
//
// Unlike libidroid_vulkan.so, this library does NOT link libadrenotools or
// linkernsbypass and has NO __attribute__((constructor)), avoiding the SIGILL
// crash in libdl.so on Android 17 DP21.

#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <vulkan/vulkan.h>

static pthread_once_t g_init_once = PTHREAD_ONCE_INIT;
static PFN_vkGetInstanceProcAddr g_real_gipa;
static PFN_vkGetDeviceProcAddr g_real_gdpa;
static PFN_vkCreateDevice g_real_create_device;
static PFN_vkGetPhysicalDeviceProperties g_real_get_props;

static pthread_mutex_t g_pvr_cb_lock = PTHREAD_MUTEX_INITIALIZER;
static VkDevice g_pvr_dev;
static int g_pvr_enabled;
static PFN_vkBeginCommandBuffer g_pvr_BeginCommandBuffer;
static PFN_vkEndCommandBuffer g_pvr_EndCommandBuffer;
static PFN_vkResetCommandBuffer g_pvr_ResetCommandBuffer;
static PFN_vkFreeCommandBuffers g_pvr_FreeCommandBuffers;
static PFN_vkResetCommandPool g_pvr_ResetCommandPool;
static PFN_vkDestroyCommandPool g_pvr_DestroyCommandPool;
static PFN_vkCmdBeginRendering g_pvr_CmdBeginRendering;
static PFN_vkCmdEndRendering g_pvr_CmdEndRendering;
static PFN_vkCmdExecuteCommands g_pvr_CmdExecuteCommands;
static PFN_vkQueueSubmit g_pvr_QueueSubmit;
static PFN_vkQueueSubmit2 g_pvr_QueueSubmit2;
static PFN_vkDestroyImage g_pvr_DestroyImage;
static PFN_vkDestroyImageView g_pvr_DestroyImageView;

static void init_system_vulkan(void) {
    void* lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        fprintf(stderr, "pvr-lock: dlopen(libvulkan.so) failed: %s\n", dlerror());
        return;
    }
    g_real_gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    if (!g_real_gipa)
        fprintf(stderr, "pvr-lock: vkGetInstanceProcAddr not found in libvulkan.so\n");
}

static VkResult VKAPI_CALL pvr_BeginCommandBuffer(VkCommandBuffer cb,
                                                  const VkCommandBufferBeginInfo* info) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    VkResult r = g_pvr_BeginCommandBuffer(cb, info);
    pthread_mutex_unlock(&g_pvr_cb_lock);
    return r;
}

static VkResult VKAPI_CALL pvr_EndCommandBuffer(VkCommandBuffer cb) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    VkResult r = g_pvr_EndCommandBuffer(cb);
    pthread_mutex_unlock(&g_pvr_cb_lock);
    return r;
}

static VkResult VKAPI_CALL pvr_ResetCommandBuffer(VkCommandBuffer cb,
                                                  VkCommandBufferResetFlags flags) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    VkResult r = g_pvr_ResetCommandBuffer(cb, flags);
    pthread_mutex_unlock(&g_pvr_cb_lock);
    return r;
}

static void VKAPI_CALL pvr_FreeCommandBuffers(VkDevice dev, VkCommandPool pool, uint32_t n,
                                              const VkCommandBuffer* cbs) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    g_pvr_FreeCommandBuffers(dev, pool, n, cbs);
    pthread_mutex_unlock(&g_pvr_cb_lock);
}

static VkResult VKAPI_CALL pvr_ResetCommandPool(VkDevice dev, VkCommandPool pool,
                                                VkCommandPoolResetFlags flags) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    VkResult r = g_pvr_ResetCommandPool(dev, pool, flags);
    pthread_mutex_unlock(&g_pvr_cb_lock);
    return r;
}

static void VKAPI_CALL pvr_DestroyCommandPool(VkDevice dev, VkCommandPool pool,
                                              const VkAllocationCallbacks* alloc) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    g_pvr_DestroyCommandPool(dev, pool, alloc);
    pthread_mutex_unlock(&g_pvr_cb_lock);
}

static void VKAPI_CALL pvr_CmdBeginRendering(VkCommandBuffer cb, const VkRenderingInfo* ri) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    g_pvr_CmdBeginRendering(cb, ri);
    pthread_mutex_unlock(&g_pvr_cb_lock);
}

static void VKAPI_CALL pvr_CmdEndRendering(VkCommandBuffer cb) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    g_pvr_CmdEndRendering(cb);
    pthread_mutex_unlock(&g_pvr_cb_lock);
}

static void VKAPI_CALL pvr_CmdExecuteCommands(VkCommandBuffer cb, uint32_t n,
                                              const VkCommandBuffer* cbs) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    g_pvr_CmdExecuteCommands(cb, n, cbs);
    pthread_mutex_unlock(&g_pvr_cb_lock);
}

static VkResult VKAPI_CALL pvr_QueueSubmit(VkQueue q, uint32_t n, const VkSubmitInfo* submits,
                                           VkFence fence) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    VkResult r = g_pvr_QueueSubmit(q, n, submits, fence);
    pthread_mutex_unlock(&g_pvr_cb_lock);
    return r;
}

static VkResult VKAPI_CALL pvr_QueueSubmit2(VkQueue q, uint32_t n, const VkSubmitInfo2* submits,
                                            VkFence fence) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    VkResult r = g_pvr_QueueSubmit2(q, n, submits, fence);
    pthread_mutex_unlock(&g_pvr_cb_lock);
    return r;
}

static void VKAPI_CALL pvr_DestroyImage(VkDevice dev, VkImage img,
                                        const VkAllocationCallbacks* alloc) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    g_pvr_DestroyImage(dev, img, alloc);
    pthread_mutex_unlock(&g_pvr_cb_lock);
}

static void VKAPI_CALL pvr_DestroyImageView(VkDevice dev, VkImageView view,
                                            const VkAllocationCallbacks* alloc) {
    pthread_mutex_lock(&g_pvr_cb_lock);
    g_pvr_DestroyImageView(dev, view, alloc);
    pthread_mutex_unlock(&g_pvr_cb_lock);
}

static PFN_vkVoidFunction VKAPI_CALL shim_GetDeviceProcAddr(VkDevice dev, const char* name) {
    if (!g_real_gdpa) return NULL;
    if (g_pvr_enabled && dev == g_pvr_dev && name) {
        if (!strcmp(name, "vkBeginCommandBuffer") && g_pvr_BeginCommandBuffer)
            return (PFN_vkVoidFunction)pvr_BeginCommandBuffer;
        if (!strcmp(name, "vkEndCommandBuffer") && g_pvr_EndCommandBuffer)
            return (PFN_vkVoidFunction)pvr_EndCommandBuffer;
        if (!strcmp(name, "vkResetCommandBuffer") && g_pvr_ResetCommandBuffer)
            return (PFN_vkVoidFunction)pvr_ResetCommandBuffer;
        if (!strcmp(name, "vkFreeCommandBuffers") && g_pvr_FreeCommandBuffers)
            return (PFN_vkVoidFunction)pvr_FreeCommandBuffers;
        if (!strcmp(name, "vkResetCommandPool") && g_pvr_ResetCommandPool)
            return (PFN_vkVoidFunction)pvr_ResetCommandPool;
        if (!strcmp(name, "vkDestroyCommandPool") && g_pvr_DestroyCommandPool)
            return (PFN_vkVoidFunction)pvr_DestroyCommandPool;
        if ((!strcmp(name, "vkCmdBeginRendering") || !strcmp(name, "vkCmdBeginRenderingKHR")) &&
            g_pvr_CmdBeginRendering)
            return (PFN_vkVoidFunction)pvr_CmdBeginRendering;
        if ((!strcmp(name, "vkCmdEndRendering") || !strcmp(name, "vkCmdEndRenderingKHR")) &&
            g_pvr_CmdEndRendering)
            return (PFN_vkVoidFunction)pvr_CmdEndRendering;
        if (!strcmp(name, "vkCmdExecuteCommands") && g_pvr_CmdExecuteCommands)
            return (PFN_vkVoidFunction)pvr_CmdExecuteCommands;
        if (!strcmp(name, "vkQueueSubmit") && g_pvr_QueueSubmit)
            return (PFN_vkVoidFunction)pvr_QueueSubmit;
        if ((!strcmp(name, "vkQueueSubmit2") || !strcmp(name, "vkQueueSubmit2KHR")) &&
            g_pvr_QueueSubmit2)
            return (PFN_vkVoidFunction)pvr_QueueSubmit2;
        if (!strcmp(name, "vkDestroyImage") && g_pvr_DestroyImage)
            return (PFN_vkVoidFunction)pvr_DestroyImage;
        if (!strcmp(name, "vkDestroyImageView") && g_pvr_DestroyImageView)
            return (PFN_vkVoidFunction)pvr_DestroyImageView;
    }
    return g_real_gdpa(dev, name);
}

static VkResult VKAPI_CALL shim_CreateDevice(VkPhysicalDevice pd, const VkDeviceCreateInfo* info,
                                             const VkAllocationCallbacks* alloc, VkDevice* out) {
    if (!g_real_create_device) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult r = g_real_create_device(pd, info, alloc, out);
    if (r != VK_SUCCESS || !out || !*out || !g_real_gdpa || !g_real_get_props) return r;
    VkPhysicalDeviceProperties props;
    memset(&props, 0, sizeof props);
    g_real_get_props(pd, &props);
    if (props.vendorID == 0x1010 /* Imagination / PowerVR */) {
        pthread_mutex_lock(&g_pvr_cb_lock);
        g_pvr_dev = *out;
        g_pvr_BeginCommandBuffer =
            (PFN_vkBeginCommandBuffer)g_real_gdpa(*out, "vkBeginCommandBuffer");
        g_pvr_EndCommandBuffer = (PFN_vkEndCommandBuffer)g_real_gdpa(*out, "vkEndCommandBuffer");
        g_pvr_ResetCommandBuffer =
            (PFN_vkResetCommandBuffer)g_real_gdpa(*out, "vkResetCommandBuffer");
        g_pvr_FreeCommandBuffers =
            (PFN_vkFreeCommandBuffers)g_real_gdpa(*out, "vkFreeCommandBuffers");
        g_pvr_ResetCommandPool = (PFN_vkResetCommandPool)g_real_gdpa(*out, "vkResetCommandPool");
        g_pvr_DestroyCommandPool =
            (PFN_vkDestroyCommandPool)g_real_gdpa(*out, "vkDestroyCommandPool");
        g_pvr_CmdBeginRendering = (PFN_vkCmdBeginRendering)g_real_gdpa(*out, "vkCmdBeginRendering");
        if (!g_pvr_CmdBeginRendering)
            g_pvr_CmdBeginRendering =
                (PFN_vkCmdBeginRendering)g_real_gdpa(*out, "vkCmdBeginRenderingKHR");
        g_pvr_CmdEndRendering = (PFN_vkCmdEndRendering)g_real_gdpa(*out, "vkCmdEndRendering");
        if (!g_pvr_CmdEndRendering)
            g_pvr_CmdEndRendering = (PFN_vkCmdEndRendering)g_real_gdpa(*out, "vkCmdEndRenderingKHR");
        g_pvr_CmdExecuteCommands =
            (PFN_vkCmdExecuteCommands)g_real_gdpa(*out, "vkCmdExecuteCommands");
        g_pvr_QueueSubmit = (PFN_vkQueueSubmit)g_real_gdpa(*out, "vkQueueSubmit");
        g_pvr_QueueSubmit2 = (PFN_vkQueueSubmit2)g_real_gdpa(*out, "vkQueueSubmit2");
        if (!g_pvr_QueueSubmit2)
            g_pvr_QueueSubmit2 = (PFN_vkQueueSubmit2)g_real_gdpa(*out, "vkQueueSubmit2KHR");
        g_pvr_DestroyImage = (PFN_vkDestroyImage)g_real_gdpa(*out, "vkDestroyImage");
        g_pvr_DestroyImageView = (PFN_vkDestroyImageView)g_real_gdpa(*out, "vkDestroyImageView");
        g_pvr_enabled = 1;
        pthread_mutex_unlock(&g_pvr_cb_lock);
        fprintf(stderr,
                "pvr-lock: active (cb+dr+submit+destroy) for %s driver 0x%x (#3347)\n",
                props.deviceName, props.driverVersion);
    }
    return r;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance inst, const char* name) {
    pthread_once(&g_init_once, init_system_vulkan);
    if (!g_real_gipa || !name) return NULL;
    if (inst) {
        if (!strcmp(name, "vkCreateDevice")) {
            g_real_create_device = (PFN_vkCreateDevice)g_real_gipa(inst, "vkCreateDevice");
            g_real_gdpa = (PFN_vkGetDeviceProcAddr)g_real_gipa(inst, "vkGetDeviceProcAddr");
            g_real_get_props =
                (PFN_vkGetPhysicalDeviceProperties)g_real_gipa(inst, "vkGetPhysicalDeviceProperties");
            return g_real_create_device ? (PFN_vkVoidFunction)shim_CreateDevice : NULL;
        }
        if (!strcmp(name, "vkGetDeviceProcAddr")) {
            g_real_gdpa = (PFN_vkGetDeviceProcAddr)g_real_gipa(inst, "vkGetDeviceProcAddr");
            return g_real_gdpa ? (PFN_vkVoidFunction)shim_GetDeviceProcAddr : NULL;
        }
    }
    return g_real_gipa(inst, name);
}
