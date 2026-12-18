// AMD FSR 3.1 on the PS5 - the upscaler, then frame generation - behind the interface of fsr3_sdk.h: AMD's FidelityFX SDK built from source with its
// Vulkan backend and precompiled shaders (third_party/FidelityFX), where the desktop loads AMD's Windows DLLs
// (fsr3_sdk.c). The context and its shared images are made as in the Savage Wind PS5 port (runtime/nvn/vulkan/fsr3.cpp
// and ffx_shaders.cpp there). No FSR 4.
// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef __PROSPERO__
#include <FidelityFX/host/backends/vk/ffx_vk.h>
#include <FidelityFX/host/ffx_frameinterpolation.h>
#include <FidelityFX/host/ffx_fsr3upscaler.h>
#include <FidelityFX/host/ffx_opticalflow.h>
#include <ffx_shader_blobs.h>
#include "ffx_fsr3upscaler_vk.h"
#include "ffx_shaders_vk.h"

#include <atomic>
#include <exception>
#include <stdlib.h>
#include <string.h>

extern "C" {
#include "../../settings.h"
#include "fsr3_sdk.h"
bool vk_temporal_enabled(void);
uint64_t renderer_present_count(void);
}

// ------------------------------------------------------------------ what the SDK's backend asks of its host
extern "C" FfxErrorCode ffxGetPermutationBlobByIndex(FfxEffect effect, FfxPass pass, FfxBindStage, uint32_t options,
                                                     FfxShaderBlob *out) {
    enum { PERM_FP16 = 1 << 7 };  // (set when the GPU has 16-bit floats, integers and storage: device.c enables them then)
    if (effect == FFX_EFFECT_FRAMEINTERPOLATION && pass < FFX_FRAMEINTERPOLATION_PASS_COUNT) {
        memcpy(out, &ffx_fi_blobs[(options & (1 << 2)) != 0][pass], sizeof *out);
        return FFX_OK;
    }
    if (effect == FFX_EFFECT_OPTICALFLOW && pass < FFX_OPTICALFLOW_PASS_COUNT) {
        memcpy(out, &ffx_of_blobs[pass], sizeof *out);
        return FFX_OK;
    }
    if (effect != FFX_EFFECT_FSR3UPSCALER || pass >= FFX_FSR3UPSCALER_PASS_COUNT || !ffx_fu_blobs[0][pass].data) {
        LOG("[fsr3] no shader for effect %d pass %d options 0x%x\n", (int)effect, (int)pass, (unsigned)options);
        return FFX_ERROR_INVALID_ARGUMENT;
    }
    memcpy(out, &ffx_fu_blobs[(options & PERM_FP16) != 0][pass], sizeof *out);
    return FFX_OK;
}
extern "C" FfxErrorCode ffxIsWave64(FfxEffect, uint32_t, bool &wave64) { wave64 = false; return FFX_OK; }
FfxErrorCode ffxSetFrameGenerationConfigToSwapchainVK(FfxFrameGenerationConfig const *) { return FFX_OK; }

// ------------------------------------------------------------------ the context
static struct {
    FfxFsr3UpscalerContext ctx;
    FfxInterface iface;
    FfxUInt32 shared_ctx;
    FfxResourceInternal shared[3];  // dilated depth, dilated motion vectors, previous nearest depth: the host's in 3.1
    int shared_n;
    bool have_ctx, have_shared;
    void *scratch;
    uint32_t w, h, ow, oh;    // (w / h: the largest render size the context takes; ow / oh: the output)
    uint32_t last_w, last_h;  // (the render size of the last frame dispatched)
} fsr;
static std::atomic<bool> failed;

extern "C" bool vk_fsr3_available(void) { return !failed.load(std::memory_order_acquire); }

static void message(FfxMsgType type, const wchar_t *msg) {
    char buf[512];  // (by code unit: the console's C library takes wchar_t as 16 bits, the compiler as 32)
    size_t n = 0;
    for (; msg[n] && n + 1 < sizeof buf; n++) buf[n] = msg[n] < 128 ? (char)msg[n] : '?';
    buf[n] = 0;
    LOG("[fsr3] %s: %s\n", type == FFX_MESSAGE_TYPE_ERROR ? "error" : "warning", buf);
}

extern "C" void vk_fsr3_release(void) {  // (the caller has waited for the last dispatch; also undoes a half-made context)
    while (fsr.shared_n) fsr.iface.fpDestroyResource(&fsr.iface, fsr.shared[--fsr.shared_n], fsr.shared_ctx);
    if (fsr.have_shared) fsr.iface.fpDestroyBackendContext(&fsr.iface, fsr.shared_ctx);
    if (fsr.have_ctx) ffxFsr3UpscalerContextDestroy(&fsr.ctx);
    free(fsr.scratch);
    fsr.scratch = NULL;
    fsr.have_shared = fsr.have_ctx = false;
    fsr.w = fsr.h = fsr.ow = fsr.oh = fsr.last_w = fsr.last_h = 0;
}

// The backend's device functions: a KHR name the device was not made with is the core function it was promoted to (the
// backend calls vkGetBufferMemoryRequirements2KHR unchecked), and its debug labels do nothing without the extension
static VKAPI_ATTR void VKAPI_CALL no_label(VkCommandBuffer, const VkDebugUtilsLabelEXT *) {}
static VKAPI_ATTR void VKAPI_CALL no_label_end(VkCommandBuffer) {}
static PFN_vkVoidFunction VKAPI_PTR device_proc(VkDevice dev, const char *name) {
    PFN_vkVoidFunction f = vkGetDeviceProcAddr(dev, name);
    if (f) return f;
    if (!strcmp(name, "vkCmdBeginDebugUtilsLabelEXT")) return (PFN_vkVoidFunction)no_label;
    if (!strcmp(name, "vkCmdEndDebugUtilsLabelEXT")) return (PFN_vkVoidFunction)no_label_end;
    size_t n = strlen(name);
    char core[128];
    if (n <= 3 || n >= sizeof core || strcmp(name + n - 3, "KHR")) return NULL;
    memcpy(core, name, n - 3);
    core[n - 3] = 0;
    return vkGetDeviceProcAddr(dev, core);
}

static bool step(FfxErrorCode e, const char *what) {
    if (e != FFX_OK) LOG("[fsr3] %s failed: 0x%08x\n", what, (unsigned)e);
    return e == FFX_OK;
}

static bool make_context(uint32_t mw, uint32_t mh, uint32_t ow, uint32_t oh) {
    enum { CONTEXTS = FFX_FSR3UPSCALER_CONTEXT_COUNT + 1 };  // (+ the shared images')
    size_t n = (ffxGetScratchMemorySizeVK(g_vk.phys, CONTEXTS) + 63) & ~(size_t)63;
    fsr.scratch = aligned_alloc(64, n);
    if (!fsr.scratch) { LOG("[fsr3] no memory for the context: %zu bytes\n", n); return false; }
    memset(fsr.scratch, 0, n);
    static VkDeviceContext dc;  // (the backend keeps a pointer to it)
    dc = {g_vk.dev, g_vk.phys, device_proc};
    FfxFsr3UpscalerContextDescription cd = {};
    if (!step(ffxGetInterfaceVK(&cd.backendInterface, ffxGetDeviceVK(&dc), fsr.scratch, n, CONTEXTS), "backend")) return false;
    fsr.iface = cd.backendInterface;
    cd.flags = FFX_FSR3UPSCALER_ENABLE_AUTO_EXPOSURE | FFX_FSR3UPSCALER_ENABLE_DYNAMIC_RESOLUTION;
    cd.maxRenderSize = {mw, mh};
    cd.maxUpscaleSize = {ow, oh};
    cd.fpMessage = message;
    if (!step(ffxFsr3UpscalerContextCreate(&fsr.ctx, &cd), "context creation")) return false;
    fsr.have_ctx = true;
    FfxFsr3UpscalerSharedResourceDescriptions sd = {};
    if (!step(ffxFsr3UpscalerGetSharedResourceDescriptions(&fsr.ctx, &sd), "shared image descriptions")) return false;
    if (!step(fsr.iface.fpCreateBackendContext(&fsr.iface, FFX_EFFECT_SHAREDRESOURCES, nullptr, &fsr.shared_ctx), "shared context")) return false;
    fsr.have_shared = true;
    const FfxCreateResourceDescription *rd[3] = {&sd.dilatedDepth, &sd.dilatedMotionVectors, &sd.reconstructedPrevNearestDepth};
    for (; fsr.shared_n < 3; fsr.shared_n++)
        if (!step(fsr.iface.fpCreateResource(&fsr.iface, rd[fsr.shared_n], fsr.shared_ctx, &fsr.shared[fsr.shared_n]), "shared image")) return false;
    fsr.w = mw, fsr.h = mh, fsr.ow = ow, fsr.oh = oh;
    LOG("[fsr3] context created: up to %ux%u -> %ux%u\n", mw, mh, ow, oh);
    return true;
}

static FfxResource resource(VkImage image, VkFormat format, uint32_t w, uint32_t h, bool output, const wchar_t *name) {
    FfxResourceDescription rd = {};
    rd.type = FFX_RESOURCE_TYPE_TEXTURE2D;
    rd.format = ffxGetSurfaceFormatVK(format);
    rd.width = w, rd.height = h, rd.depth = 1, rd.mipCount = 1;
    rd.usage = output ? FFX_RESOURCE_USAGE_UAV : format == VK_FORMAT_D32_SFLOAT ? FFX_RESOURCE_USAGE_DEPTHTARGET : FFX_RESOURCE_USAGE_READ_ONLY;
    return ffxGetResourceVK((void *)image, rd, name, FFX_RESOURCE_STATE_COMMON);  // (COMMON: GENERAL, as it is left)
}

static bool dispatch(VkCommandBuffer cb, const Fsr3Frame *f) {
    // (as fsr3_sdk.c: one context for every render size up to the output's, the game lowers its own in some scenes)
    uint32_t mw = f->w > f->ow ? f->w : f->ow, mh = f->h > f->oh ? f->h : f->oh;
    if (fsr.have_ctx && (f->w > fsr.w || f->h > fsr.h || f->ow != fsr.ow || f->oh != fsr.oh)) {
        vk_wait_seq(vk_pending_seq() - 1);  // (the frames before this one may still use it)
        vk_fsr3_release();
    }
    if (!fsr.have_ctx && !make_context(mw, mh, f->ow, f->oh)) return false;
    bool resized = fsr.last_w && (fsr.last_w != f->w || fsr.last_h != f->h);  // (the history doesn't line up any more)
    fsr.last_w = f->w, fsr.last_h = f->h;
    FfxFsr3UpscalerDispatchDescription dd = {};
    dd.commandList = ffxGetCommandListVK(cb);
    dd.color = resource(f->color, f->color_format, f->w, f->h, false, L"FSR3_Color");
    dd.depth = resource(f->depth, VK_FORMAT_D32_SFLOAT, f->w, f->h, false, L"FSR3_Depth");
    dd.motionVectors = resource(f->motion, VK_FORMAT_R16G16_SFLOAT, f->w, f->h, false, L"FSR3_MotionVectors");
    dd.output = resource(f->output, VK_FORMAT_R16G16B16A16_SFLOAT, f->ow, f->oh, true, L"FSR3_Output");
    dd.dilatedDepth = fsr.iface.fpGetResource(&fsr.iface, fsr.shared[0]);
    dd.dilatedMotionVectors = fsr.iface.fpGetResource(&fsr.iface, fsr.shared[1]);
    dd.reconstructedPrevNearestDepth = fsr.iface.fpGetResource(&fsr.iface, fsr.shared[2]);
    dd.jitterOffset = {f->jitter[0], f->jitter[1]};
    dd.motionVectorScale = {1, 1};  // (the motion vectors are in pixels)
    dd.renderSize = {f->w, f->h};
    dd.upscaleSize = {f->ow, f->oh};
    dd.enableSharpening = f->sharpness > 0;
    dd.sharpness = f->sharpness;
    dd.frameTimeDelta = f->dt_ms;
    dd.preExposure = 1;
    dd.reset = f->reset || resized;
    dd.cameraNear = f->near_z;
    dd.cameraFar = f->far_z;
    dd.cameraFovAngleVertical = f->fov_y;
    dd.viewSpaceToMetersFactor = 0.01f;
    return step(ffxFsr3UpscalerContextDispatch(&fsr.ctx, &dd), "dispatch");
}

extern "C" bool vk_fsr3_dispatch(VkCommandBuffer cb, const Fsr3Frame *f) {
    if (failed.load(std::memory_order_acquire)) return false;
    bool ok = false;
    if (f->hdr) LOG("[fsr3] the shaders built in are for SDR pictures only\n");
    else try { ok = dispatch(cb, f); }
    catch (const std::exception &e) { LOG("[fsr3] %s\n", e.what()); }
    catch (...) { LOG("[fsr3] unknown exception\n"); }
    // (off for this run: the game goes on with regular rendering. The context stays until vk_fsr3_release, this frame's
    // commands may already use it)
    if (!ok) failed.store(true, std::memory_order_release);
    return ok;
}

// ================================================================== frame generation
// AMD FSR 3 frame interpolation and optical flow, driven directly as the Savage Wind desktop build does (its
// runtime/nvn/vulkan/framegen.cpp) instead of through AMD's frame generation swapchain, which is Windows only. One frame
// between the last one and this, from both pictures (with and without the HUD), the depth and the motion vectors the
// temporal upscaler had. device.c makes the pictures and presents the result. Any failure: off for this run.
enum { G_OF_VECTOR, G_OF_SCD, G_DEPTH, G_MOTION = G_DEPTH + 2, G_PREV_DEPTH = G_MOTION + 2, G_COUNT = G_PREV_DEPTH + 2 };
static struct {
    FfxInterface shared, iface;
    void *scratch_shared, *scratch;
    FfxUInt32 shared_ctx;
    FfxOpticalflowContext of;
    FfxFrameInterpolationContext fi;
    FfxResourceInternal res[G_COUNT];  // what the two effects exchange (the depths and motion: two, alternating)
    int nres;
    bool have_shared, have_of, have_fi, live;
    uint32_t w, h, rw, rh, last_w, last_h;  // the picture's size, the largest render size, the last frame's render size
    unsigned toggle;
    uint64_t id, last_frame;
    FgFrame in;           // a frame's inputs (vk_fg_prepare)
    uint64_t in_frame;    // which frame's (+ 1; 0: none)
    VkQueryPool pool;     // GPU time: two timestamps a frame, read once they are there
    uint64_t pool_i;
    double gpu_ms, gpu_max;
    unsigned gpu_n;
} fg;
static std::atomic<bool> fg_failed;

extern "C" bool vk_fg_wanted(void) {
    return g_settings.frame_gen == FG_FSR && vk_temporal_enabled() && settings_game_hz() == 60 && !g_vk.sc_hdr &&
           !fg_failed.load(std::memory_order_acquire);
}
extern "C" void vk_fg_prepare(VkCommandBuffer, const FgFrame *f) { fg.in = *f, fg.in_frame = renderer_present_count() + 1; }

static bool fg_step(FfxErrorCode e, const char *what) {
    if (e != FFX_OK) LOG("[fg] %s failed: 0x%08x\n", what, (unsigned)e);
    return e == FFX_OK;
}

static void fg_release(void) {  // (the caller has waited for the last dispatch)
    while (fg.nres) fg.shared.fpDestroyResource(&fg.shared, fg.res[--fg.nres], fg.shared_ctx);
    if (fg.have_fi) ffxFrameInterpolationContextDestroy(&fg.fi);
    if (fg.have_of) ffxOpticalflowContextDestroy(&fg.of);
    if (fg.have_shared) fg.shared.fpDestroyBackendContext(&fg.shared, fg.shared_ctx);
    free(fg.scratch), free(fg.scratch_shared);
    fg.scratch = fg.scratch_shared = NULL;
    fg.have_fi = fg.have_of = fg.have_shared = fg.live = false;
}

static bool fg_backend(FfxInterface *i, void **scratch, size_t contexts) {
    size_t n = (ffxGetScratchMemorySizeVK(g_vk.phys, contexts) + 255) & ~(size_t)255;
    if (!(*scratch = aligned_alloc(256, n))) { LOG("[fg] no memory for the context: %zu bytes\n", n); return false; }
    memset(*scratch, 0, n);
    static VkDeviceContext dc;  // (the backend keeps a pointer to it)
    dc = {g_vk.dev, g_vk.phys, device_proc};
    return fg_step(ffxGetInterfaceVK(i, ffxGetDeviceVK(&dc), *scratch, n, contexts), "backend");
}

static bool fg_create(const FgPictures *p, uint32_t rw, uint32_t rh) {
    if (!fg_backend(&fg.shared, &fg.scratch_shared, 1) || !fg_backend(&fg.iface, &fg.scratch, 2)) return false;
    if (!fg_step(fg.shared.fpCreateBackendContext(&fg.shared, FFX_EFFECT_SHAREDAPIBACKEND, nullptr, &fg.shared_ctx), "shared context")) return false;
    fg.have_shared = true;
    FfxOpticalflowContextDescription od = {};
    od.backendInterface = fg.iface;
    od.resolution = {p->w, p->h};
    if (!fg_step(ffxOpticalflowContextCreate(&fg.of, &od), "optical flow context")) return false;
    fg.have_of = true;
    FfxFrameInterpolationContextDescription fd = {};
    fd.backendInterface = fg.iface;
    fd.maxRenderSize = {rw, rh};
    fd.displaySize = {p->w, p->h};
    fd.backBufferFormat = ffxGetSurfaceFormatVK(p->color_format);
    fd.previousInterpolationSourceFormat = ffxGetSurfaceFormatVK(p->format);
    if (!fg_step(ffxFrameInterpolationContextCreate(&fg.fi, &fd), "interpolation context")) return false;
    fg.have_fi = true;
    FfxOpticalflowSharedResourceDescriptions ord = {};
    FfxFrameInterpolationSharedResourceDescriptions frd = {};
    if (!fg_step(ffxOpticalflowGetSharedResourceDescriptions(&fg.of, &ord), "optical flow images") ||
        !fg_step(ffxFrameInterpolationGetSharedResourceDescriptions(&fg.fi, &frd), "interpolation images")) return false;
    const FfxCreateResourceDescription *rd[G_COUNT] = {&ord.opticalFlowVector, &ord.opticalFlowSCD, &frd.dilatedDepth, &frd.dilatedDepth,
        &frd.dilatedMotionVectors, &frd.dilatedMotionVectors, &frd.reconstructedPrevNearestDepth, &frd.reconstructedPrevNearestDepth};
    for (; fg.nres < G_COUNT; fg.nres++)
        if (!fg_step(fg.shared.fpCreateResource(&fg.shared, rd[fg.nres], fg.shared_ctx, &fg.res[fg.nres]), "shared image")) return false;
    fg.w = p->w, fg.h = p->h, fg.rw = rw, fg.rh = rh;
    fg.live = true;
    LOG("[fg] frame generation context created: %ux%u, render up to %ux%u\n", fg.w, fg.h, rw, rh);
    return true;
}

static FfxResource fg_res(unsigned i) { return fg.shared.fpGetResource(&fg.shared, fg.res[i]); }

// The GPU's time for a generated frame: the pair written 8 frames ago is read (not there yet: left out), then used again
static int fg_stamp(VkCommandBuffer cb) {
    if (!fg.pool) {
        VkQueryPoolCreateInfo qi = {};
        qi.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qi.queryCount = 16;
        if (vkCreateQueryPool(g_vk.dev, &qi, NULL, &fg.pool) != VK_SUCCESS) return -1;
    }
    uint32_t k = (uint32_t)(fg.pool_i % 8) * 2;
    uint64_t t[2];
    if (fg.pool_i >= 8 && vkGetQueryPoolResults(g_vk.dev, fg.pool, k, 2, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
        double ms = (double)(t[1] - t[0]) * g_vk.props.limits.timestampPeriod / 1e6;
        fg.gpu_ms += ms, fg.gpu_n++;
        if (ms > fg.gpu_max) fg.gpu_max = ms;
    }
    fg.pool_i++;
    vkCmdResetQueryPool(cb, fg.pool, k, 2);
    vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, fg.pool, k);
    return (int)k;
}
extern "C" double vk_fg_gpu_ms(double *max) {  // (the average since the last call)
    double ms = fg.gpu_n ? fg.gpu_ms / fg.gpu_n : 0;
    *max = fg.gpu_max;
    fg.gpu_ms = fg.gpu_max = 0, fg.gpu_n = 0;
    return ms;
}

static bool fg_dispatch(VkCommandBuffer cb, const FgPictures *p, bool reset) {
    const FgFrame *f = &fg.in;
    if (fg.live && (fg.w != p->w || fg.h != p->h || f->w > fg.rw || f->h > fg.rh)) {
        vk_wait_seq(vk_pending_seq() - 1);  // (the frames before this one may still use it)
        fg_release();
    }
    if (!fg.live) {
        if (!fg_create(p, f->w > p->w ? f->w : p->w, f->h > p->h ? f->h : p->h)) return false;
        reset = true;
    }
    fg.last_w = f->w, fg.last_h = f->h;
    fg.toggle ^= 1;
    fg.id++;
    FfxCommandList cl = ffxGetCommandListVK(cb);
    FfxFrameInterpolationPrepareDescription pd = {};
    pd.commandList = cl;
    pd.renderSize = {f->w, f->h};
    pd.jitterOffset = {f->jitter[0], f->jitter[1]};
    pd.motionVectorScale = {1, 1};  // (the motion vectors are in pixels)
    pd.frameTimeDelta = f->dt_ms;
    pd.cameraNear = f->near_z;
    pd.cameraFar = f->far_z;
    pd.cameraFovAngleVertical = f->fov_y;
    pd.viewSpaceToMetersFactor = 0.01f;
    pd.depth = resource(f->depth, VK_FORMAT_D32_SFLOAT, f->w, f->h, false, L"FG_Depth");
    pd.motionVectors = resource(f->motion, VK_FORMAT_R16G16_SFLOAT, f->w, f->h, false, L"FG_MotionVectors");
    pd.frameID = fg.id;
    pd.dilatedDepth = fg_res(G_DEPTH + fg.toggle);
    pd.dilatedMotionVectors = fg_res(G_MOTION + fg.toggle);
    pd.reconstructedPrevDepth = fg_res(G_PREV_DEPTH + fg.toggle);
    if (!fg_step(ffxFrameInterpolationPrepare(&fg.fi, &pd), "prepare")) return false;

    FfxResource hudless = resource(p->hudless, p->format, p->w, p->h, false, L"FG_HudlessColor");
    FfxOpticalflowDispatchDescription od = {};
    od.commandList = cl;
    od.color = hudless;
    od.reset = reset;
    od.backbufferTransferFunction = FFX_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
    od.opticalFlowVector = fg_res(G_OF_VECTOR);
    od.opticalFlowSCD = fg_res(G_OF_SCD);
    if (!fg_step(ffxOpticalflowContextDispatch(&fg.of, &od), "optical flow")) return false;

    FfxFrameInterpolationDispatchDescription dd = {};
    static int debug = -1;  // ODYSSEY_FG_DEBUG_VIEW=1: AMD's debug view in place of the generated frames
    if (debug < 0) debug = getenv("ODYSSEY_FG_DEBUG_VIEW") != NULL;
    dd.flags = debug ? FFX_FRAMEINTERPOLATION_DISPATCH_DRAW_DEBUG_VIEW : 0;
    dd.commandList = cl;
    dd.displaySize = {p->w, p->h};
    dd.renderSize = {f->w, f->h};
    dd.currentBackBuffer = resource(p->color, p->color_format, p->w, p->h, false, L"FG_Color");
    dd.currentBackBuffer_HUDLess = hudless;
    dd.output = resource(p->output, p->format, p->w, p->h, true, L"FG_Output");
    dd.interpolationRect = {0, 0, (int)p->w, (int)p->h};
    dd.opticalFlowVector = od.opticalFlowVector;
    dd.opticalFlowSceneChangeDetection = od.opticalFlowSCD;
    dd.opticalFlowBufferSize = {p->w / 8, p->h / 8};
    dd.opticalFlowScale = {1.0f / p->w, 1.0f / p->h};
    dd.opticalFlowBlockSize = 8;
    dd.cameraNear = f->near_z;
    dd.cameraFar = f->far_z;
    dd.cameraFovAngleVertical = f->fov_y;
    dd.viewSpaceToMetersFactor = 0.01f;
    dd.frameTimeDelta = f->dt_ms;
    dd.reset = reset;
    dd.backBufferTransferFunction = FFX_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
    dd.minMaxLuminance[0] = 0;
    dd.minMaxLuminance[1] = 1;
    dd.frameID = fg.id;
    dd.dilatedDepth = pd.dilatedDepth;
    dd.dilatedMotionVectors = pd.dilatedMotionVectors;
    dd.reconstructedPrevDepth = pd.reconstructedPrevDepth;
    return fg_step(ffxFrameInterpolationDispatch(&fg.fi, &dd), "interpolation");
}

// Records the frame between the last one given here and this one into p->output. false: nothing to show (no 3D scene this
// frame, or no frame right before it to start from).
extern "C" bool vk_fg_generate(VkCommandBuffer cb, const FgPictures *p, uint64_t frame) {
    if (fg.in_frame != frame + 1 || fg_failed.load(std::memory_order_acquire)) return false;
    bool reset = fg.in.reset || !fg.live || fg.last_frame + 1 != frame || fg.last_w != fg.in.w || fg.last_h != fg.in.h;
    fg.last_frame = frame;
    bool ok = false;
    int k = fg_stamp(cb);
    try { ok = fg_dispatch(cb, p, reset); }
    catch (const std::exception &e) { LOG("[fg] %s\n", e.what()); }
    catch (...) { LOG("[fg] unknown exception\n"); }
    if (k >= 0) vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, fg.pool, (uint32_t)k + 1);
    vk_full_barrier(cb);
    if (!ok) {  // (the contexts stay: this frame's commands may already use them)
        LOG("[fg] frame generation off for this run\n");
        fg_failed.store(true, std::memory_order_release);
    }
    return ok && !reset;
}
#endif
