// Clear Skies: does Clarity draw SDR as SDR and HDR as HDR when Savage Wind uses its HDR tone-mapping shader for both?
//
//   render_test [folder with libshaderc_shared.so.1]      (Linux; without a folder, the system's shaderc)
//
// Run with the layer turned on (tests/run_tests.sh does that). Draws a range of scene colours and bloom, dark to far
// above white, into a float image with the composite as Savage Wind writes it and with its HDR version, pushing the
// settings Savage Wind 0.7.2 pushes (hdr.c, vk_hdr_params), on an SDR and an HDR10 swapchain (headless: no window), and
// compares the pictures. The first GPU is used: run it on lavapipe (VK_DRIVER_FILES) to keep off the real one.
// Exit code 77: skipped, no headless surfaces here.
//   RENDER_TEST_HDR=<file.frag>    the HDR version's GLSL from a file instead of the stand-in
//   RENDER_TEST_DUMP=<file>        the pictures' floats, one case after the other, to compare two builds of the layer
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/vk_min.h"

// ------------------------------------------------------------------ the shaders

static const char k_vs[] =
    "#version 460\n"
    "layout(location = 0) out vec4 v0;\n"
    "void main() { vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2); v0 = vec4(p, 0, 1);\n"
    "  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n";

#define HEAD \
    "#version 460\n" \
    "layout(set = 1, binding = 32) uniform sampler2D t0;\n" \
    "layout(set = 1, binding = 33) uniform sampler2D t1;\n" \
    "layout(location = 0) in vec4 v0;\n" \
    "layout(location = 0) out vec4 c0;\n"

static const char k_plain[] = HEAD
    "void main() {\n"
    "  vec3 c = min(texture(t0, v0.xy).rgb, vec3(uintBitsToFloat(0x461c4000u))) + texture(t1, v0.xy).rgb;\n"
    "  float l = dot(c, vec3(uintBitsToFloat(0x3e99096cu), 0.5866, 0.1145));\n"
    "  c0 = vec4(1.0 - exp2(c * uintBitsToFloat(0xbfb8aa3bu)), l);\n"
    "}\n";

static const char k_hdr[] = HEAD  // (as in layer_test.c)
    "layout(push_constant) uniform VkHdrParams { vec4 p[5]; } sw_hdr;\n"
    "float psy_srgb_decode(float x) { return x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4); }\n"
    "void main() {\n"
    "  vec3 x = min(texture(t0, v0.xy).rgb, vec3(10000.0)) + min(texture(t1, v0.xy).rgb, vec3(10000.0)) * sw_hdr.p[1].z;\n"
    "  float l = max(x.r * 0.2989 + x.g * 0.5866 + x.b * 0.1144, 0.0);\n"
    "  vec3 c = vec3(1.0) - exp(-x);\n"
    "  if (sw_hdr.p[4].x > 0.5) c *= psy_srgb_decode(l);\n"
    "  c0 = vec4(c * sw_hdr.p[0].x, 1.0);\n"
    "}\n";

static void *g_sc;
static int g_optimise;  // (as Savage Wind does with fragment shaders when AMD's own shader compiler is used)
static uint32_t *spirv(const char *src, int stage, size_t *bytes) {
    void *(*init)(void) = (void *(*)(void))dlsym(g_sc, "shaderc_compiler_initialize");
    void *(*opts)(void) = (void *(*)(void))dlsym(g_sc, "shaderc_compile_options_initialize");
    void (*env)(void *, int, uint32_t) = (void (*)(void *, int, uint32_t))dlsym(g_sc, "shaderc_compile_options_set_target_env");
    void *(*comp)(void *, const char *, size_t, int, const char *, const char *, void *) =
        (void *(*)(void *, const char *, size_t, int, const char *, const char *, void *))dlsym(g_sc, "shaderc_compile_into_spv");
    int (*status)(void *) = (int (*)(void *))dlsym(g_sc, "shaderc_result_get_compilation_status");
    size_t (*len)(void *) = (size_t (*)(void *))dlsym(g_sc, "shaderc_result_get_length");
    const char *(*data)(void *) = (const char *(*)(void *))dlsym(g_sc, "shaderc_result_get_bytes");
    const char *(*err)(void *) = (const char *(*)(void *))dlsym(g_sc, "shaderc_result_get_error_message");
    void *o = opts();
    env(o, 0, (1u << 22) | (3u << 12));
    if (g_optimise) ((void (*)(void *, int))dlsym(g_sc, "shaderc_compile_options_set_optimization_level"))(o, 2);
    void *r = comp(init(), src, strlen(src), stage, "test", "main", o);
    if (status(r)) { printf("FAIL: test shader didn't compile: %s\n", err(r)); exit(1); }
    *bytes = len(r);
    uint32_t *out = malloc(*bytes);
    memcpy(out, data(r), *bytes);
    return out;
}

// ------------------------------------------------------------------ the Vulkan this needs (vulkan_core.h's layouts)

typedef uint64_t H;  // (a non-dispatchable handle)
typedef struct { int32_t sType; const void *pNext; const char *app; uint32_t appv; const char *eng; uint32_t engv, api; } AppInfo;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; const AppInfo *app; uint32_t nl; const char *const *l; uint32_t ne; const char *const *e; } InstInfo;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; uint32_t family, count; const float *prio; } QueueInfo;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; uint32_t nq; const QueueInfo *q; uint32_t nl; const char *const *l; uint32_t ne; const char *const *e; const void *features; } DevInfo;
typedef struct { int32_t sType; void *pNext; uint32_t on; } DynRender;
typedef struct { uint32_t ntypes; struct { VkFlags flags; uint32_t heap; } types[32]; uint32_t nheaps; struct { uint64_t size; VkFlags flags; } heaps[16]; } MemProps;
typedef struct { uint64_t size, align; uint32_t types; } MemReq;
typedef struct { int32_t sType; const void *pNext; uint64_t size; uint32_t type; } MemInfo;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; uint64_t size; VkFlags usage; int32_t share; uint32_t nq; const uint32_t *q; } BufInfo;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; int32_t type, format; uint32_t w, h, d, mips, layers; int32_t samples, tiling; VkFlags usage; int32_t share; uint32_t nq; const uint32_t *q; int32_t layout; } ImgInfo;
typedef struct { VkFlags aspect; uint32_t mip, mips, layer, layers; } Range;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; H image; int32_t type, format, swz[4]; Range r; } ViewInfo;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; int32_t mag, min, mip, u, v, w; float bias; uint32_t aniso; float maxa; uint32_t cmp; int32_t op; float lo, hi; int32_t border; uint32_t unnorm; } SampInfo;
typedef struct { uint32_t binding; int32_t type; uint32_t count; VkFlags stages; const H *samplers; } Binding;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; uint32_t n; const Binding *b; } SetLayoutInfo;
typedef struct { VkFlags stages; uint32_t off, size; } PushRange;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; uint32_t n; const H *sets; uint32_t np; const PushRange *p; } LayoutInfo;
typedef struct { int32_t type; uint32_t n; } PoolSize;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; uint32_t max, n; const PoolSize *s; } PoolInfo;
typedef struct { int32_t sType; const void *pNext; H pool; uint32_t n; const H *layouts; } SetInfo;
typedef struct { H sampler, view; int32_t layout; } DescImg;
typedef struct { int32_t sType; const void *pNext; H set; uint32_t binding, elem, n; int32_t type; const DescImg *img; const void *buf; const H *tbv; } WriteSet;
typedef struct { int32_t sType; const void *pNext; uint32_t view; uint32_t nc; const int32_t *c; int32_t depth, stencil; } PipeRender;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; uint32_t nb; const void *b; uint32_t na; const void *a; } VertexIn;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; int32_t topo; uint32_t restart; } InAsm;
typedef struct { float x, y, w, h, n, f; } Viewport;
typedef struct { int32_t x, y; uint32_t w, h; } Rect;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; uint32_t nv; const Viewport *v; uint32_t ns; const Rect *s; } ViewState;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; uint32_t clamp, discard; int32_t poly; VkFlags cull; int32_t front; uint32_t bias; float a, b, c, line; } Raster;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; int32_t samples; uint32_t shade; float min; const uint32_t *mask; uint32_t a2c, a2o; } Multi;
typedef struct { uint32_t on; int32_t f[6]; VkFlags mask; } BlendAtt;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; uint32_t logic; int32_t op; uint32_t n; const BlendAtt *a; float k[4]; } Blend;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; uint32_t family; } CmdPoolInfo;
typedef struct { int32_t sType; const void *pNext; H pool; int32_t level; uint32_t n; } CmdInfo;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; const void *inherit; } BeginInfo;
typedef struct { int32_t sType; const void *pNext; VkFlags src, dst; int32_t from, to; uint32_t qs, qd; H image; Range r; } ImgBarrier;
typedef struct { uint64_t off; uint32_t row, height; VkFlags aspect; uint32_t mip, layer, layers; int32_t x, y, z; uint32_t w, h, d; } Copy;
typedef struct { int32_t sType; const void *pNext; H view; int32_t layout, resolve; H rview; int32_t rlayout, load, store; float clear[4]; } AttInfo;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; Rect area; uint32_t layers, mask, n; const AttInfo *c, *d, *s; } RenderInfo;
typedef struct { int32_t sType; const void *pNext; uint32_t nw; const H *w; const VkFlags *ws; uint32_t n; const VkCommandBuffer *cb; uint32_t ns; const H *s; } Submit;
typedef struct { int32_t sType; const void *pNext; VkFlags flags; } HeadlessInfo;

static VkInstance g_inst;
static VkDevice g_dev;
static VkPhysicalDevice g_phys;
static PFN_vkGetInstanceProcAddr g_gipa;
static PFN_vkGetDeviceProcAddr g_gdpa;
#define CHECK(x) do { int r_ = (int)(x); if (r_) { printf("FAIL: %s: %d\n", #x, r_); exit(1); } } while (0)

static PFN_vkVoidFunction get(const char *name) {
    PFN_vkVoidFunction f = g_dev ? g_gdpa(g_dev, name) : g_gipa(g_inst, name);
    if (!f) { printf("FAIL: no %s\n", name); exit(1); }
    return f;
}
#define FN(ret, name, ...) ((ret (*)(__VA_ARGS__))get(name))

static H memory(MemReq q, VkFlags want) {
    static MemProps mp;
    if (!mp.ntypes) {
        void (*f)(VkPhysicalDevice, MemProps *) = (void (*)(VkPhysicalDevice, MemProps *))g_gipa(g_inst, "vkGetPhysicalDeviceMemoryProperties");
        f(g_phys, &mp);
    }
    for (uint32_t i = 0; i < mp.ntypes; i++)
        if ((q.types >> i & 1) && (mp.types[i].flags & want) == want) {
            MemInfo mi = {5, NULL, q.size, i};
            H m = 0;
            CHECK(FN(VkResult, "vkAllocateMemory", VkDevice, const MemInfo *, const void *, H *)(g_dev, &mi, NULL, &m));
            return m;
        }
    printf("FAIL: no memory type\n");
    exit(1);
}

#define W 64  // scene brightness, dark to far above white
#define ROWS 8  // different colours and bloom

static H buffer(size_t bytes, float **map) {
    BufInfo bi = {12, NULL, 0, bytes, 3 /* transfer source and destination */, 0, 0, NULL};
    H b = 0;
    MemReq q;
    CHECK(FN(VkResult, "vkCreateBuffer", VkDevice, const BufInfo *, const void *, H *)(g_dev, &bi, NULL, &b));
    FN(void, "vkGetBufferMemoryRequirements", VkDevice, H, MemReq *)(g_dev, b, &q);
    H m = memory(q, 2 | 4 /* host visible, coherent */);
    CHECK(FN(VkResult, "vkBindBufferMemory", VkDevice, H, H, uint64_t)(g_dev, b, m, 0));
    CHECK(FN(VkResult, "vkMapMemory", VkDevice, H, uint64_t, uint64_t, VkFlags, void **)(g_dev, m, 0, bytes, 0, (void **)map));
    return b;
}

static H image(VkFlags usage, H *view) {  // (RGBA32F: the pictures can be compared exactly)
    ImgInfo ii = {14, NULL, 0, 1, 109, W, ROWS, 1, 1, 1, 1, 0, usage, 0, 0, NULL, 0};
    H img = 0;
    MemReq q;
    CHECK(FN(VkResult, "vkCreateImage", VkDevice, const ImgInfo *, const void *, H *)(g_dev, &ii, NULL, &img));
    FN(void, "vkGetImageMemoryRequirements", VkDevice, H, MemReq *)(g_dev, img, &q);
    CHECK(FN(VkResult, "vkBindImageMemory", VkDevice, H, H, uint64_t)(g_dev, img, memory(q, 0), 0));
    ViewInfo vi = {15, NULL, 0, img, 1, 109, {0}, {1, 0, 1, 0, 1}};
    CHECK(FN(VkResult, "vkCreateImageView", VkDevice, const ViewInfo *, const void *, H *)(g_dev, &vi, NULL, view));
    return img;
}

static H g_layout, g_out_layout, g_set, g_target, g_target_view, g_read, g_vs, g_queue_pool;
static float *g_pixels;
static VkCommandBuffer g_cb;
static void *g_queue;
static size_t g_vs_bytes;

static void begin(void) {
    BeginInfo b = {42, NULL, 1, NULL};
    CHECK(FN(VkResult, "vkBeginCommandBuffer", VkCommandBuffer, const BeginInfo *)(g_cb, &b));
}
static void submit(void) {
    CHECK(FN(VkResult, "vkEndCommandBuffer", VkCommandBuffer)(g_cb));
    Submit s = {4, NULL, 0, NULL, NULL, 1, &g_cb, 0, NULL};
    CHECK(FN(VkResult, "vkQueueSubmit", void *, uint32_t, const Submit *, H)(g_queue, 1, &s, 0));
    CHECK(FN(VkResult, "vkQueueWaitIdle", void *)(g_queue));
}
static void barrier(H img, int from, int to) {
    ImgBarrier b = {45, NULL, 0x10000, 0x18000, from, to, ~0u, ~0u, img, {1, 0, 1, 0, 1}};  // (memory write -> read, write)
    FN(void, "vkCmdPipelineBarrier", VkCommandBuffer, VkFlags, VkFlags, VkFlags, uint32_t, const void *, uint32_t, const void *, uint32_t, const ImgBarrier *)
        (g_cb, 0x10000, 0x10000, 0, 0, NULL, 0, NULL, 1, &b);
}

static H module(const uint32_t *code, size_t bytes) {
    VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, bytes, code};
    H m = 0;
    CHECK(((PFN_vkCreateShaderModule)get("vkCreateShaderModule"))(g_dev, &mi, NULL, &m));
    return m;
}

static H pipeline(const char *glsl) {
    size_t n;
    uint32_t *fs = spirv(glsl, 1, &n);
    VkPipelineShaderStageCreateInfo st[2] = {{18, NULL, 0, 1, g_vs, "main", NULL}, {18, NULL, 0, 16, module(fs, n), "main", NULL}};
    int32_t fmt = 109;
    PipeRender pr = {1000044002, NULL, 0, 1, &fmt, 0, 0};
    VertexIn vi = {19, NULL, 0, 0, NULL, 0, NULL};
    InAsm ia = {20, NULL, 0, 3, 0};
    Viewport vp = {0, 0, W, ROWS, 0, 1};
    Rect sc = {0, 0, W, ROWS};
    ViewState vs = {22, NULL, 0, 1, &vp, 1, &sc};
    Raster rs = {23, NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1.0f};
    Multi ms = {24, NULL, 0, 1, 0, 0, NULL, 0, 0};
    BlendAtt ba = {0, {0}, 0xF};
    Blend bs = {26, NULL, 0, 0, 0, 1, &ba, {0}};
    VkGraphicsPipelineCreateInfo ci = {28, &pr, 0, 2, st, &vi, &ia, NULL, &vs, &rs, &ms, NULL, &bs, NULL, g_layout, 0, 0, 0, -1};
    H p = 0;
    CHECK(((PFN_vkCreateGraphicsPipelines)get("vkCreateGraphicsPipelines"))(g_dev, 0, 1, &ci, NULL, &p));
    return p;
}

typedef struct { float px[W * ROWS * 4]; } Pic;
static FILE *g_dump;

// One frame as Savage Wind draws it: the tone map with its push (NULL: the game's own shader, which has none), then the
// push of the pass that presents it (present: NULL on an SDR swapchain).
static Pic draw(H pipe, const float *push, const float *present, uint32_t present_bytes) {
    static Pic p;
    PFN_vkCmdPushConstants pc = (PFN_vkCmdPushConstants)get("vkCmdPushConstants");
    begin();
    barrier(g_target, 0, 2);
    AttInfo at = {1000044001, NULL, g_target_view, 2, 0, 0, 0, 1, 0, {0}};
    RenderInfo ri = {1000044000, NULL, 0, {0, 0, W, ROWS}, 1, 0, 1, &at, NULL, NULL};
    FN(void, "vkCmdBeginRendering", VkCommandBuffer, const RenderInfo *)(g_cb, &ri);
    FN(void, "vkCmdBindPipeline", VkCommandBuffer, int32_t, H)(g_cb, 0, pipe);
    FN(void, "vkCmdBindDescriptorSets", VkCommandBuffer, int32_t, H, uint32_t, uint32_t, const H *, uint32_t, const uint32_t *)
        (g_cb, 0, g_layout, 1, 1, &g_set, 0, NULL);
    if (push) pc(g_cb, g_layout, 16, 0, 80, push);
    FN(void, "vkCmdDraw", VkCommandBuffer, uint32_t, uint32_t, uint32_t, uint32_t)(g_cb, 3, 1, 0, 0);
    FN(void, "vkCmdEndRendering", VkCommandBuffer)(g_cb);
    if (present) pc(g_cb, g_out_layout, 16, 0, present_bytes, present);
    barrier(g_target, 2, 6);
    Copy c = {0, 0, 0, 1, 0, 0, 1, 0, 0, 0, W, ROWS, 1};
    FN(void, "vkCmdCopyImageToBuffer", VkCommandBuffer, H, int32_t, H, uint32_t, const Copy *)(g_cb, g_target, 6, g_read, 1, &c);
    submit();
    memcpy(p.px, g_pixels, sizeof p.px);
    if (g_dump) fwrite(p.px, 1, sizeof p.px, g_dump);
    return p;
}

static float diff(const Pic *a, const Pic *b, float *mean) {  // the largest and the mean difference, colour only
    float d = 0, s = 0;
    for (int i = 0; i < W * ROWS * 4; i++) {
        if (i % 4 == 3) continue;
        float x = fabsf(a->px[i] - b->px[i]);
        if (!(x <= 1e6f)) x = 1e6f;  // (a NaN is a difference)
        s += x;
        if (x > d) d = x;
    }
    if (mean) *mean = s / (W * ROWS * 3);
    return d;
}
static float level(const Pic *a) {
    float s = 0;
    for (int i = 0; i < W * ROWS * 4; i++) if (i % 4 != 3) s += a->px[i];
    return s / (W * ROWS * 3);
}

static int g_fails;
static void same(const char *what, const Pic *a, const Pic *want) {
    float mean, d = diff(a, want, &mean);
    int ok = d <= 1e-6f;  // (the same formulas, from two programs)
    if (!ok) g_fails++;
    printf("%-4s %s", ok ? "ok" : "FAIL", what);
    if (!ok) printf(" (largest difference %.3f, mean %.3f; mean level %.3f, wanted %.3f)", d, mean, level(a), level(want));
    printf("\n");
}

static H g_surface;
static H swapchain(int format, int space, H old) {
    VkSwapchainCreateInfoKHR ci = {1000001000, NULL, 0, g_surface, 4, format, space, {W, W}, 1, 16, 0, 0, NULL, 1, 1, 2, 1, old};
    H s = 0;
    CHECK(((PFN_vkCreateSwapchainKHR)get("vkCreateSwapchainKHR"))(g_dev, &ci, NULL, &s));
    return s;
}

int main(int argc, char **argv) {
    char path[4096] = "libshaderc_shared.so.1";
    if (argc > 1) snprintf(path, sizeof path, "%s/libshaderc_shared.so.1", argv[1]);
    if (!(g_sc = dlopen(path, RTLD_NOW | RTLD_GLOBAL)) && argc < 2) g_sc = dlopen("libshaderc.so.1", RTLD_NOW | RTLD_GLOBAL);
    void *vk = dlopen("libvulkan.so.1", RTLD_NOW);
    if (!g_sc || !vk) { printf("FAIL: can't load %s\n", g_sc ? "libvulkan.so.1" : path); return 1; }
    g_gipa = (PFN_vkGetInstanceProcAddr)dlsym(vk, "vkGetInstanceProcAddr");
    static char file[1 << 20];
    const char *hdr_glsl = k_hdr, *env = getenv("RENDER_TEST_HDR");
    if (env) {
        FILE *f = fopen(env, "rb");
        if (!f || !fread(file, 1, sizeof file - 1, f)) { printf("FAIL: can't read RENDER_TEST_HDR\n"); return 1; }
        fclose(f);
        hdr_glsl = file;
    }
    if ((env = getenv("RENDER_TEST_DUMP"))) g_dump = fopen(env, "wb");

    static const char *const iext[] = {"VK_KHR_surface", "VK_EXT_headless_surface", "VK_EXT_swapchain_colorspace"}, *const dext[] = {"VK_KHR_swapchain"};
    AppInfo app = {0, NULL, "clearskies-test", 1, NULL, 0, (1u << 22) | (3u << 12)};
    InstInfo ii = {1, NULL, 0, &app, 0, NULL, 3, iext};
    VkResult made = ((PFN_vkCreateInstance)g_gipa(NULL, "vkCreateInstance"))((const VkInstanceCreateInfo *)&ii, NULL, &g_inst);
    if (made == -7) { printf("skipped: this Vulkan has no headless surface or no swapchain colour spaces\n"); return 77; }
    CHECK(made);
    uint32_t n = 1;
    FN(VkResult, "vkEnumeratePhysicalDevices", VkInstance, uint32_t *, VkPhysicalDevice *)(g_inst, &n, &g_phys);
    if (!g_phys) { printf("FAIL: no GPU\n"); return 1; }
    HeadlessInfo hi = {1000256000, NULL, 0};
    CHECK(FN(VkResult, "vkCreateHeadlessSurfaceEXT", VkInstance, const HeadlessInfo *, const void *, H *)(g_inst, &hi, NULL, &g_surface));
    float prio = 1.0f;
    QueueInfo qi = {2, NULL, 0, 0, 1, &prio};
    DynRender dr = {1000044003, NULL, 1};
    DevInfo di = {3, &dr, 0, 1, &qi, 0, NULL, 1, dext, NULL};
    VkDevice dev = NULL;
    PFN_vkGetDeviceProcAddr gdpa = (PFN_vkGetDeviceProcAddr)get("vkGetDeviceProcAddr");
    CHECK(((PFN_vkCreateDevice)get("vkCreateDevice"))(g_phys, (const VkDeviceCreateInfo *)&di, NULL, &dev));
    g_dev = dev, g_gdpa = gdpa;
    FN(void, "vkGetDeviceQueue", VkDevice, uint32_t, uint32_t, void **)(g_dev, 0, 0, &g_queue);
    CmdPoolInfo cp = {39, NULL, 2, 0};
    CHECK(FN(VkResult, "vkCreateCommandPool", VkDevice, const CmdPoolInfo *, const void *, H *)(g_dev, &cp, NULL, &g_queue_pool));
    CmdInfo ca = {40, NULL, g_queue_pool, 0, 1};
    CHECK(FN(VkResult, "vkAllocateCommandBuffers", VkDevice, const CmdInfo *, VkCommandBuffer *)(g_dev, &ca, &g_cb));

    // the scene and the bloom: grey, coloured and saturated light from 1/256 to 64
    float *up;
    size_t pic = W * ROWS * 4 * sizeof(float);
    H upload = buffer(2 * pic, &up);
    static const float tint[ROWS][3] = {{1, 1, 1}, {1, .6f, .3f}, {.3f, .6f, 1}, {1, .1f, .05f}, {.2f, 1, .2f}, {.1f, .1f, 1}, {1, 1, .2f}, {.9f, .4f, .8f}};
    for (int y = 0; y < ROWS; y++)
        for (int x = 0; x < W; x++)
            for (int c = 0; c < 4; c++) {
                float l = exp2f(-8.0f + 14.0f * x / (W - 1));
                up[(y * W + x) * 4 + c] = c < 3 ? l * tint[y][c] : 1.0f;
                up[W * ROWS * 4 + (y * W + x) * 4 + c] = c < 3 ? (y & 1) * 0.1f * l * tint[ROWS - 1 - y][c] : 1.0f;
            }
    H view[2], tex[2] = {image(2 | 4, &view[0]), image(2 | 4, &view[1])};
    g_target = image(16 | 1, &g_target_view);
    g_read = buffer(pic, &g_pixels);
    begin();
    for (int i = 0; i < 2; i++) {
        barrier(tex[i], 0, 7);
        Copy c = {i * pic, 0, 0, 1, 0, 0, 1, 0, 0, 0, W, ROWS, 1};
        FN(void, "vkCmdCopyBufferToImage", VkCommandBuffer, H, H, int32_t, uint32_t, const Copy *)(g_cb, upload, tex[i], 7, 1, &c);
        barrier(tex[i], 7, 5);
    }
    submit();

    SampInfo si = {31, NULL, 0, 0, 0, 0, 2, 2, 2, 0, 0, 1, 0, 0, 0, 0, 0, 0};
    H samp = 0, sets[2] = {0}, pool = 0;
    CHECK(FN(VkResult, "vkCreateSampler", VkDevice, const SampInfo *, const void *, H *)(g_dev, &si, NULL, &samp));
    Binding b[2] = {{32, 1, 1, 16, NULL}, {33, 1, 1, 16, NULL}};
    for (int i = 0; i < 2; i++) {
        SetLayoutInfo sl = {32, NULL, 0, i ? 2 : 0, b};
        CHECK(FN(VkResult, "vkCreateDescriptorSetLayout", VkDevice, const SetLayoutInfo *, const void *, H *)(g_dev, &sl, NULL, &sets[i]));
    }
    PushRange range = {16, 0, 80}, out_range = {16, 0, 16};
    LayoutInfo li = {30, NULL, 0, 2, sets, 1, &range}, lo = {30, NULL, 0, 0, NULL, 1, &out_range};
    CHECK(FN(VkResult, "vkCreatePipelineLayout", VkDevice, const LayoutInfo *, const void *, H *)(g_dev, &li, NULL, &g_layout));
    CHECK(FN(VkResult, "vkCreatePipelineLayout", VkDevice, const LayoutInfo *, const void *, H *)(g_dev, &lo, NULL, &g_out_layout));
    PoolSize ps = {1, 2};
    PoolInfo pi = {33, NULL, 0, 1, 1, &ps};
    CHECK(FN(VkResult, "vkCreateDescriptorPool", VkDevice, const PoolInfo *, const void *, H *)(g_dev, &pi, NULL, &pool));
    SetInfo sa = {34, NULL, pool, 1, &sets[1]};
    CHECK(FN(VkResult, "vkAllocateDescriptorSets", VkDevice, const SetInfo *, H *)(g_dev, &sa, &g_set));
    for (int i = 0; i < 2; i++) {
        DescImg im = {samp, view[i], 5};
        WriteSet ws = {35, NULL, g_set, 32 + (uint32_t)i, 0, 1, 1, &im, NULL, NULL};
        FN(void, "vkUpdateDescriptorSets", VkDevice, uint32_t, const WriteSet *, uint32_t, const void *)(g_dev, 1, &ws, 0, NULL);
    }
    uint32_t *vs = spirv(k_vs, 0, &g_vs_bytes);
    g_vs = module(vs, g_vs_bytes);
    H plain = pipeline(k_plain), hdr = pipeline(hdr_glsl);
    g_optimise = 1;
    H hdr_opt = pipeline(hdr_glsl);

    // Savage Wind's pushes at its default HDR settings (peak 1000, game and HUD 203 nits, blend 18%). p[1].z: bloom;
    // p[2].x: 0 the game's own curve ("Vanilla", and SDR), 1 PsychoV, -1 tone mapper off; p[4].y: off, but in HDR.
#define PUSH(white, bloom, tm, keep) {white, 1000.0f / 203.0f, .18f, 1, 0, 1, bloom, 0, tm, 1, 1, 1, 1, 1, 0, .1f, 0, keep, 0, 0}
    static const float sdr50[20] = PUSH(1, .5f, 0, 0), sdr200[20] = PUSH(1, 2, 0, 0), off_sdr[20] = PUSH(1, 1, -1, 0),
                       psycho[20] = PUSH(1, 1, 1, 0), vanilla[20] = PUSH(1, 1, 0, 0), vanilla50[20] = PUSH(1, .5f, 0, 0),
                       off_hdr[20] = PUSH(1, 1, -1, 1), psycho_white[20] = PUSH(1.5f, 1, 1, 0), vanilla_white[20] = PUSH(1.5f, .5f, 0, 0);
    static const float as_float[4] = {1000, 203, 203, 1000}, as_8bit[2] = {203, 0};  // hdr_game_write's, hdr_write's
#define SDR(push) draw(hdr, push, NULL, 0)
#define HDR(push) draw(hdr, push, as_float, sizeof as_float)
#define FG(push) draw(hdr, push, as_8bit, sizeof as_8bit)
    H sc = swapchain(44, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, 0);
    Pic want = draw(plain, NULL, NULL, 0), p;
    p = SDR(sdr50), same("SDR, Bloom 50%: as with the game's own shader", &p, &want);
    p = SDR(sdr200), same("SDR, Bloom 200%", &p, &want);
    p = SDR(off_sdr), same("SDR, tone mapper off", &p, &want);
    p = draw(hdr_opt, sdr50, NULL, 0), same("SDR, Bloom 50%, the game's shader optimised", &p, &want);

    sc = swapchain(64, VK_COLOR_SPACE_HDR10_ST2084_EXT, sc);
    Pic high = HDR(psycho), high_white = HDR(psycho_white);
    float top = 0;
    for (int i = 0; i < W * ROWS * 4; i++) if (i % 4 != 3 && high.px[i] > top) top = high.px[i];
    int above = top > 1.5f;
    if (!above) g_fails++;
    printf("%-4s HDR: highlights above white (brightest %.2f)\n", above ? "ok" : "FAIL", top);
    p = HDR(vanilla), same("HDR, Vanilla: as before", &p, &high);
    p = draw(hdr_opt, psycho, as_float, sizeof as_float), same("HDR, the game's shader optimised", &p, &high);
    p = HDR(vanilla50), same("HDR, Vanilla, Bloom 50%", &p, &high);
    p = HDR(vanilla_white), same("HDR, Vanilla, its own game white", &p, &high_white);
    p = HDR(off_hdr), same("HDR, tone mapper off", &p, &high);
    p = draw(plain, NULL, as_8bit, sizeof as_8bit), same("HDR10 with frame generation, the game's own shader", &p, &want);
    p = FG(sdr50), same("HDR10 with frame generation, Bloom 50%: SDR", &p, &want);
    p = FG(off_sdr), same("HDR10 with frame generation, tone mapper off: SDR", &p, &want);
    p = HDR(psycho), same("HDR again", &p, &high);
    p = HDR(vanilla50), same("HDR, Vanilla, Bloom 50%, after frame generation", &p, &high);

    sc = swapchain(44, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, sc);
    p = SDR(sdr50), same("back to SDR, Bloom 50%", &p, &want);
    if (g_dump) fclose(g_dump);
    printf(g_fails ? "%d check(s) failed\n" : "all pictures ok\n", g_fails);
    return g_fails ? 1 : 0;
}
