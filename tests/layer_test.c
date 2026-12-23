// Clear Skies: a test of the layer outside the game.
//
//   layer_test.exe <folder with libshaderc_shared.dll>      (Windows)
//   layer_test [folder with libshaderc_shared.so.1]          (Linux: without a folder, the system's shaderc)
//
// Run with the layer turned on (tests/run_tests.ps1 or tests/run_tests.sh does that). Compiles a stand-in for the tone-map composite as
// Savage Wind writes it (the same constants, bindings and interface) and an ordinary fragment shader, creates a
// Vulkan device on the first GPU and calls vkCreateShaderModule with both. The layer's log (clearskies.log) then
// says whether Clarity was compiled and swapped in; run_tests checks it.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define SHADERC_FILE "libshaderc_shared.dll"
#define VULKAN_FILE "vulkan-1.dll"
#else
#include <dlfcn.h>
typedef void *HMODULE;
#define MAX_PATH 4096
#define GetProcAddress dlsym
// RTLD_GLOBAL: Savage Wind links shaderc, so the layer finds it already loaded; the test does the same. With
// LAYER_TEST_NO_GAME_SHADERC=1 it plays a game that brings none (TOTK's port): the test keeps its copy to itself
// (RTLD_LOCAL), and the layer has to find one of its own.
#define LoadLibraryA(p) dlopen((p), RTLD_NOW | (getenv("LAYER_TEST_NO_GAME_SHADERC") ? RTLD_LOCAL : RTLD_GLOBAL))
#define SHADERC_FILE "libshaderc_shared.so.1"
#define VULKAN_FILE "libvulkan.so.1"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/vk_min.h"

typedef struct { VkStructureType sType; const void *pNext; const char *app; uint32_t appv; const char *eng; uint32_t engv; uint32_t api; } AppInfo;
typedef struct { VkStructureType sType; const void *pNext; VkFlags flags; const AppInfo *app; uint32_t nl; const char *const *l; uint32_t ne; const char *const *e; } InstInfo;
typedef struct { VkStructureType sType; const void *pNext; VkFlags flags; uint32_t family, count; const float *prio; } QueueInfo;
typedef struct { VkStructureType sType; const void *pNext; VkFlags flags; uint32_t nq; const QueueInfo *q; uint32_t nl; const char *const *l; uint32_t ne; const char *const *e; const void *features; } DevInfo;

static const char k_tonemap[] =  // shaped like Savage Wind's translation of BOTW's composite
    "#version 460\n"
    "layout(set = 1, binding = 32) uniform sampler2D t0;\n"
    "layout(set = 1, binding = 33) uniform sampler2D t1;\n"
    "layout(location = 0) in vec4 v0;\n"
    "layout(location = 0) out vec4 c0;\n"
    "void main() {\n"
    "  vec3 c = min(texture(t0, v0.xy).rgb, vec3(uintBitsToFloat(0x461c4000u))) + texture(t1, v0.xy).rgb;\n"
    "  float l = dot(c, vec3(uintBitsToFloat(0x3e99096cu), 0.5866, 0.1145));\n"
    "  c0 = vec4(1.0 - exp2(c * uintBitsToFloat(0xbfb8aa3bu)), l);\n"
    "}\n";

// shaped like Savage Wind 0.6's HDR version of the composite (hdr.c), made from the same source; SLOPE: the division as
// written, or as an optimiser leaves it
#define DIVIDED "/ 12.92"
#define MULTIPLIED "* uintBitsToFloat(0x3d9e8391u)"
#define HDR(SLOPE) \
    "#version 460\n" \
    "layout(set = 1, binding = 32) uniform sampler2D t0;\n" \
    "layout(set = 1, binding = 33) uniform sampler2D t1;\n" \
    "layout(location = 0) in vec4 v0;\n" \
    "layout(location = 0) out vec4 c0;\n" \
    "layout(push_constant) uniform VkHdrParams { vec4 p[5]; } sw_hdr;\n" \
    "float psy_srgb_decode(float x) { return x <= 0.04045 ? x " SLOPE " : pow((x + 0.055) / 1.055, 2.4); }\n" \
    "void main() {\n" \
    "  vec3 x = min(texture(t0, v0.xy).rgb, vec3(10000.0)) + min(texture(t1, v0.xy).rgb, vec3(10000.0)) * sw_hdr.p[1].z;\n" \
    "  float l = max(x.r * 0.2989 + x.g * 0.5866 + x.b * 0.1144, 0.0);\n" \
    "  vec3 c = vec3(1.0) - exp(-x);\n" \
    "  if (sw_hdr.p[4].x > 0.5) c *= psy_srgb_decode(l);\n" \
    "  c0 = vec4(c * sw_hdr.p[0].x, 1.0);\n" \
    "}\n"

static const char k_hdr[] = HDR(DIVIDED), k_hdr_mul[] = HDR(MULTIPLIED);

static const char k_near[] =  // the same sRGB decode, luma, textures and push block, but no clamp to 10000: not the composite
    "#version 460\n"
    "layout(set = 1, binding = 32) uniform sampler2D t0;\n"
    "layout(set = 1, binding = 33) uniform sampler2D t1;\n"
    "layout(location = 0) in vec4 v0;\n"
    "layout(location = 0) out vec4 c0;\n"
    "layout(push_constant) uniform P { vec4 p[5]; } pc;\n"
    "float decode(float x) { return x <= 0.04045 ? x * uintBitsToFloat(0x3d9e8391u) : pow((x + 0.055) / 1.055, 2.4); }\n"
    "void main() {\n"
    "  vec3 x = texture(t0, v0.xy).rgb + texture(t1, v0.xy).rgb * pc.p[1].z;\n"
    "  c0 = vec4(vec3(decode(x.r * 0.2989 + x.g * 0.5866 + x.b * 0.1144)), 1.0);\n"
    "}\n";

static const char k_push[] =  // a shader with settings in push constants and the same two textures, but not the composite
    "#version 460\n"
    "layout(set = 1, binding = 32) uniform sampler2D t0;\n"
    "layout(set = 1, binding = 33) uniform sampler2D t1;\n"
    "layout(location = 0) in vec4 v0;\n"
    "layout(location = 0) out vec4 c0;\n"
    "layout(push_constant) uniform P { vec4 p; } pc;\n"
    "void main() {\n"
    "  vec3 x = min(texture(t0, v0.xy).rgb, vec3(10000.0)) + texture(t1, v0.xy).rgb * pc.p.x;\n"
    "  c0 = vec4(x * 0.2989, 1.0);\n"
    "}\n";

static const char k_other[] =  // any other fragment shader (three textures: not the composite)
    "#version 460\n"
    "layout(set = 1, binding = 32) uniform sampler2D t0;\n"
    "layout(set = 1, binding = 33) uniform sampler2D t1;\n"
    "layout(set = 1, binding = 34) uniform sampler2D t2;\n"
    "layout(location = 0) in vec4 v0;\n"
    "layout(location = 0) out vec4 c0;\n"
    "void main() { c0 = texture(t0, v0.xy) + texture(t1, v0.xy) * texture(t2, v0.xy) * uintBitsToFloat(0x461c4000u); }\n";

static const char k_totk[] =  // shaped like the TOTK PC recomp's translation of the composite (set 1, bindings 0 to 4)
    "#version 460\n"
    "layout(set = 1, binding = 0) uniform Support { vec4 s[4]; } support;\n"
    "layout(set = 1, binding = 1) uniform sampler2D t0;\n"
    "layout(set = 1, binding = 2) uniform sampler2D t1;\n"
    "layout(set = 1, binding = 3) uniform C3 { vec4 c[4]; } c3;\n"
    "layout(set = 1, binding = 4) uniform C4 { vec4 c[4]; } c4;\n"
    "layout(location = 0) in vec4 v0;\n"
    "layout(location = 0) out vec4 c0;\n"
    "void main() {\n"
    "  vec3 c = min(texture(t0, v0.xy).rgb, vec3(10000.0)) * c3.c[0].x + texture(t1, v0.xy).rgb * c4.c[0].x;\n"
    "  float l = dot(c, vec3(0.2989, 0.5866, 0.1145)) * support.s[0].x;\n"
    "  c0 = vec4(1.0 - exp2(c * -1.442695), l);\n"
    "}\n";

// shaped like the TOTK PC recomp's HDR tone map (shaders/hdr_tonemap.frag): the same bindings, no push block
#define TOTK_HDR(CLAMP, SLOPE) \
    "#version 460\n" \
    "layout(set = 1, binding = 0) uniform Support { vec4 s[4]; } support;\n" \
    "layout(set = 1, binding = 1) uniform sampler2D t0;\n" \
    "layout(set = 1, binding = 2) uniform sampler2D t1;\n" \
    "layout(set = 1, binding = 3) uniform C3 { vec4 c[4]; } c3;\n" \
    "layout(set = 1, binding = 4) uniform C4 { vec4 c[4]; } c4;\n" \
    "layout(location = 0) in vec4 v0;\n" \
    "layout(location = 0) out vec4 c0;\n" \
    "float decode(float x) { return x <= 0.04045 ? x " SLOPE " : pow((x + 0.055) / 1.055, 2.4); }\n" \
    "void main() {\n" \
    "  vec3 c = " CLAMP " * c3.c[0].x + texture(t1, v0.xy).rgb * c4.c[0].x;\n" \
    "  c = vec3(1.0) - exp(-c);\n" \
    "  c0 = vec4(vec3(decode(c.r), decode(c.g), decode(c.b)) * support.s[3].x, 1.0);\n" \
    "}\n"
#define CLAMPED "min(texture(t0, v0.xy).rgb, vec3(10000.0))"
static const char k_totk_hdr[] = TOTK_HDR(CLAMPED, DIVIDED), k_totk_hdr_mul[] = TOTK_HDR(CLAMPED, MULTIPLIED),
                  k_totk_near[] = TOTK_HDR("texture(t0, v0.xy).rgb", MULTIPLIED);  // (no clamp: not the composite)

typedef void *(*PFN_init)(void);
typedef void (*PFN_set_env)(void *, int, uint32_t);
typedef void *(*PFN_compile)(void *, const char *, size_t, int, const char *, const char *, void *);
typedef int (*PFN_status)(void *);
typedef size_t (*PFN_len)(void *);
typedef const char *(*PFN_bytes)(void *);

static HMODULE g_sc;
static uint32_t *spirv(const char *src, int optimise, size_t *bytes) {
    PFN_init ci = (PFN_init)(void *)GetProcAddress(g_sc, "shaderc_compiler_initialize");
    PFN_init oi = (PFN_init)(void *)GetProcAddress(g_sc, "shaderc_compile_options_initialize");
    PFN_set_env env = (PFN_set_env)(void *)GetProcAddress(g_sc, "shaderc_compile_options_set_target_env");
    PFN_compile comp = (PFN_compile)(void *)GetProcAddress(g_sc, "shaderc_compile_into_spv");
    PFN_status st = (PFN_status)(void *)GetProcAddress(g_sc, "shaderc_result_get_compilation_status");
    PFN_len len = (PFN_len)(void *)GetProcAddress(g_sc, "shaderc_result_get_length");
    PFN_bytes by = (PFN_bytes)(void *)GetProcAddress(g_sc, "shaderc_result_get_bytes");
    PFN_bytes err = (PFN_bytes)(void *)GetProcAddress(g_sc, "shaderc_result_get_error_message");
    void *c = ci(), *o = oi();
    env(o, 0, (1u << 22) | (3u << 12));
    if (optimise)  // (shaderc_optimization_level_performance, as Savage Wind does with AMD's own shader compiler)
        ((void (*)(void *, int))(void *)GetProcAddress(g_sc, "shaderc_compile_options_set_optimization_level"))(o, 2);
    void *r = comp(c, src, strlen(src), 1, "test.frag", "main", o);
    if (st(r)) { printf("FAIL: test shader didn't compile: %s\n", err(r)); return NULL; }
    *bytes = len(r);
    uint32_t *out = malloc(*bytes);
    memcpy(out, by(r), *bytes);
    return out;
}

#define GET(type, name) type name = (type)(void *)gipa(inst, #name)

int main(int argc, char **argv) {
    char p[MAX_PATH];
#ifdef _WIN32
    if (argc < 2) { printf("usage: layer_test <folder with libshaderc_shared.dll>\n"); return 2; }
    snprintf(p, sizeof p, "%s\\" SHADERC_FILE, argv[1]);
    g_sc = LoadLibraryA(p);
#else
    static const char *const system_names[] = {"libshaderc_shared.so.1", "libshaderc_shared.so", "libshaderc.so.1"};
    if (argc >= 2) {
        snprintf(p, sizeof p, "%s/" SHADERC_FILE, argv[1]);
        g_sc = LoadLibraryA(p);
    } else {
        for (size_t i = 0; !g_sc && i < sizeof system_names / sizeof system_names[0]; i++) {
            snprintf(p, sizeof p, "%s", system_names[i]);
            g_sc = LoadLibraryA(p);
        }
    }
#endif
    if (!g_sc) { printf("FAIL: can't load %s\n", p); return 1; }
    // Every shader, and how the run_tests scripts expect the layer to take it with each game. They read the log in this
    // order: the composite first, then Savage Wind's HDR version.
    static const struct { const char *what, *glsl; int optimise; } shaders[] = {
        {"tone-map", k_tonemap, 0},                     // Savage Wind: the composite
        {"HDR tone-map", k_hdr, 0},                     // Savage Wind: its HDR version, three forms
        {"HDR tone-map, optimised", k_hdr, 1},
        {"HDR tone-map, multiplied", k_hdr_mul, 0},
        {"TOTK tone-map", k_totk, 0},                   // TOTK: the composite
        {"TOTK HDR tone-map", k_totk_hdr, 0},           // TOTK: its HDR version, three forms
        {"TOTK HDR tone-map, optimised", k_totk_hdr, 1},
        {"TOTK HDR tone-map, multiplied", k_totk_hdr_mul, 0},
        {"other", k_other, 0},                          // the rest: never replaced
        {"push-constant", k_push, 0},
        {"no clamp", k_near, 0},
        {"no clamp, optimised", k_near, 1},
        {"TOTK, no clamp", k_totk_near, 0},
        {"TOTK, no clamp, optimised", k_totk_near, 1},
    };
    enum { NSHADERS = sizeof shaders / sizeof shaders[0] };
    uint32_t *code[NSHADERS];
    size_t size[NSHADERS];
    for (int i = 0; i < NSHADERS; i++)
        if (!(code[i] = spirv(shaders[i].glsl, shaders[i].optimise, &size[i]))) return 1;

    HMODULE vk = LoadLibraryA(VULKAN_FILE);
    if (!vk) { printf("FAIL: no Vulkan loader (" VULKAN_FILE ")\n"); return 1; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)(void *)GetProcAddress(vk, "vkGetInstanceProcAddr");
    VkInstance inst = NULL;
    PFN_vkCreateInstance create_inst = (PFN_vkCreateInstance)(void *)gipa(NULL, "vkCreateInstance");
    AppInfo app = {0, NULL, "clearskies-test", 1, NULL, 0, (1u << 22) | (3u << 12)};
    InstInfo ii = {1, NULL, 0, &app, 0, NULL, 0, NULL};
    VkResult r = create_inst((const VkInstanceCreateInfo *)&ii, NULL, &inst);
    if (r) { printf("FAIL: vkCreateInstance %d\n", r); return 1; }

    typedef VkResult (VKAPI_PTR *PFN_enum)(VkInstance, uint32_t *, VkPhysicalDevice *);
    GET(PFN_enum, vkEnumeratePhysicalDevices);
    GET(PFN_vkCreateDevice, vkCreateDevice);
    GET(PFN_vkGetDeviceProcAddr, vkGetDeviceProcAddr);
    uint32_t n = 1;
    VkPhysicalDevice phys = NULL;
    vkEnumeratePhysicalDevices(inst, &n, &phys);
    if (!phys) { printf("FAIL: no GPU\n"); return 1; }
    float prio = 1.0f;
    QueueInfo qi = {2, NULL, 0, 0, 1, &prio};
    DevInfo di = {3, NULL, 0, 1, &qi, 0, NULL, 0, NULL, NULL};
    VkDevice dev = NULL;
    if ((r = vkCreateDevice(phys, (const VkDeviceCreateInfo *)&di, NULL, &dev))) { printf("FAIL: vkCreateDevice %d\n", r); return 1; }

    PFN_vkCreateShaderModule csm = (PFN_vkCreateShaderModule)(void *)vkGetDeviceProcAddr(dev, "vkCreateShaderModule");
    typedef void (VKAPI_PTR *PFN_dsm)(VkDevice, VkShaderModule, const void *);
    PFN_dsm dsm = (PFN_dsm)(void *)vkGetDeviceProcAddr(dev, "vkDestroyShaderModule");
    VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, 0, NULL};
    int fails = 0;
    for (int i = 0; i < NSHADERS; i++) {
        VkShaderModule m = 0;
        mi.codeSize = size[i], mi.pCode = code[i];
        if ((r = csm(dev, &mi, NULL, &m)) || !m) { printf("FAIL: %s module %d\n", shaders[i].what, r); fails++; }
        if (m) dsm(dev, m, NULL);
    }
    PFN_vkDestroyDevice dd = (PFN_vkDestroyDevice)(void *)vkGetDeviceProcAddr(dev, "vkDestroyDevice");
    dd(dev, NULL);
    GET(PFN_vkDestroyInstance, vkDestroyInstance);
    vkDestroyInstance(inst, NULL);
    if (!fails) printf("ok: all %d shader modules created\n", NSHADERS);
    return fails ? 1 : 0;
}
