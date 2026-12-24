// Clear Skies: a Vulkan layer (VK_LAYER_CLEARSKIES_savage_wind; the name is kept so existing launchers still work).
//
// A recompiled game's port turns each of the game's shaders into SPIR-V and hands it to vkCreateShaderModule, or
// inline to vkCreateGraphicsPipelines (a stage with no module and a VkShaderModuleCreateInfo in its pNext chain). This
// layer sits between the game and the driver and watches both. When a fragment shader is the game's HDR -> LDR
// composite, as its game profile below recognises it (Savage Wind: BOTW's composite, by its constants: the 10000
// clamp, the 0.2989 luma weight and -log2(e), and by its two textures at bindings 32 and 33), the layer compiles
// Clarity with shaderc (the game's own copy, or one next to the layer, or the system's) and passes that to the driver
// instead. Nothing on disk is changed: the game's own SPIR-V cache keeps the original.
//
// The game profile comes from CLEARSKIES_GAME, or else from the program's file name. A game whose composite isn't
// known yet can be explored with dump = 1 in clearskies.ini's [debug] section (or CLEARSKIES_DUMP=1): the layer then
// writes small fragment shaders to clearskies-dump/ next to the ini, for tools/dump_report.py.
//
// Settings: clearskies.ini next to this library (or the file named by CLEARSKIES_INI). Log: clearskies.log next to
// the ini. Builds as clearskies_layer.dll on Windows and libclearskies_layer.so on Linux.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#else
#ifndef _GNU_SOURCE
#define _GNU_SOURCE  // (dladdr, RTLD_DEFAULT)
#endif
#include <dlfcn.h>
#include <limits.h>
#include <pthread.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "clarity_shader.h"
#include "vk_min.h"

#define LAYER_NAME "VK_LAYER_CLEARSKIES_savage_wind"

// ------------------------------------------------------------------ platform

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#define PATH_LEN (MAX_PATH * 3)  // (paths are kept in UTF-8: at most three bytes for each of Windows' characters)
#define SEP '\\'
#define SHADERC_NAME "libshaderc_shared.dll"
typedef SRWLOCK RwLock;
#define RWLOCK_INIT SRWLOCK_INIT
#define lock_excl(l) AcquireSRWLockExclusive(l)
#define unlock_excl(l) ReleaseSRWLockExclusive(l)
#define lock_shared(l) AcquireSRWLockShared(l)
#define unlock_shared(l) ReleaseSRWLockShared(l)
typedef HMODULE Lib;
static void *lib_sym(Lib l, const char *name) { return (void *)GetProcAddress(l, name); }
#else
#define EXPORT __attribute__((visibility("default")))
#define PATH_LEN PATH_MAX
#define SEP '/'
#define SHADERC_NAME "libshaderc_shared.so.1"
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
typedef pthread_rwlock_t RwLock;
#define RWLOCK_INIT PTHREAD_RWLOCK_INITIALIZER
#define lock_excl(l) pthread_rwlock_wrlock(l)
#define unlock_excl(l) pthread_rwlock_unlock(l)
#define lock_shared(l) pthread_rwlock_rdlock(l)
#define unlock_shared(l) pthread_rwlock_unlock(l)
typedef void *Lib;
static void *lib_sym(Lib l, const char *name) { return dlsym(l, name); }
#endif

// Files by their UTF-8 path. On Windows a folder's name can have letters the PC's own code page doesn't (a Russian or
// Japanese name on a Western Windows), so paths go to and from Windows as wide characters there, never through fopen,
// getenv or the ...A functions.
#ifdef _WIN32
static int to_utf8(const wchar_t *w, char *out, size_t n) {  // 0 (and an empty string) when it doesn't fit
    int ok = n && WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)n, NULL, NULL) > 0;
    if (!ok && n) out[0] = 0;
    return ok;
}
static int to_wide(const char *s, wchar_t *out, size_t n) {
    int ok = n && MultiByteToWideChar(CP_UTF8, 0, s, -1, out, (int)n) > 0;
    if (!ok && n) out[0] = 0;
    return ok;
}
static int module_path(HMODULE m, char *out, size_t n) {  // a loaded program's or library's file
    wchar_t w[MAX_PATH];
    DWORD k = GetModuleFileNameW(m, w, MAX_PATH);
    return k && k < MAX_PATH && to_utf8(w, out, n);
}
static FILE *open_file(const char *path, const char *mode) {
    wchar_t p[MAX_PATH + 64], m[8];
    return to_wide(path, p, sizeof p / sizeof p[0]) && to_wide(mode, m, 8) ? _wfopen(p, m) : NULL;
}
static void make_dir(const char *path) {
    wchar_t p[MAX_PATH + 64];
    if (to_wide(path, p, sizeof p / sizeof p[0])) _wmkdir(p);
}
// clearskies.ini, line by line. Notepad can save it as UTF-16, and Windows' own functions (the launcher's) read that too.
static int g_utf16;
static FILE *open_ini(const char *path) {
    FILE *f = open_file(path, "rb");
    g_utf16 = f && getc(f) == 0xFF && getc(f) == 0xFE;
    if (!f || g_utf16) return f;
    fclose(f);
    return open_file(path, "r");
}
static char *ini_line(char *line, int n, FILE *f) {
    if (!g_utf16) return fgets(line, n, f);
    int i = 0, lo, hi;
    while (i < n - 1 && (lo = getc(f)) != EOF && (hi = getc(f)) != EOF) {
        line[i++] = hi || lo > 126 ? '?' : (char)lo;  // (names and values are plain letters and numbers)
        if (!hi && lo == '\n') break;
    }
    line[i] = 0;
    return i ? line : NULL;
}
#else
#define open_ini(path) fopen(path, "r")
#define ini_line(line, n, f) fgets(line, n, f)
#define open_file(path, mode) fopen(path, mode)
static void make_dir(const char *path) { mkdir(path, 0755); }
#endif

// The running program's full path ("?" if unknown).
static void exe_path(char *out, size_t n) {
#ifdef _WIN32
    if (!module_path(NULL, out, n)) snprintf(out, n, "?");
#else
    snprintf(out, n, "?");
    ssize_t k = readlink("/proc/self/exe", out, n - 1);
    if (k > 0) out[k] = 0;
    else snprintf(out, n, "?");
#endif
}

// ------------------------------------------------------------------ log

static RwLock g_log_lock = RWLOCK_INIT;
static FILE *g_log;
static char g_dir[PATH_LEN];  // folder of this library, with a trailing separator

static void layer_dir(void) {
    if (g_dir[0]) return;
#ifdef _WIN32
    HMODULE self = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)(void *)&layer_dir, &self);
    if (!module_path(self, g_dir, sizeof g_dir)) { strcpy(g_dir, ".\\"); return; }
#else
    Dl_info info;
    if (!dladdr((void *)&layer_dir, &info) || !info.dli_fname || !strchr(info.dli_fname, '/')) {
        strcpy(g_dir, "./");
        return;
    }
    if (!realpath(info.dli_fname, g_dir)) snprintf(g_dir, sizeof g_dir, "%s", info.dli_fname);
#endif
    char *s = strrchr(g_dir, SEP);
    if (s) s[1] = 0;
}

static void ini_path(char *out, size_t n) {
#ifdef _WIN32
    wchar_t w[MAX_PATH];
    DWORD k = GetEnvironmentVariableW(L"CLEARSKIES_INI", w, MAX_PATH);
    if (k && k < MAX_PATH && to_utf8(w, out, n)) return;
#else
    const char *env = getenv("CLEARSKIES_INI");
    if (env && *env) { snprintf(out, n, "%s", env); return; }
#endif
    layer_dir();
    snprintf(out, n, "%sclearskies.ini", g_dir);
}

static void LOG(const char *fmt, ...) {
    lock_excl(&g_log_lock);
    if (!g_log) {
        char p[PATH_LEN + 64], ini[PATH_LEN + 32];
        ini_path(ini, sizeof ini);
        snprintf(p, sizeof p, "%s", ini);
        char *s = strrchr(p, SEP);
        snprintf(s ? s + 1 : p, sizeof p - (size_t)(s ? s + 1 - p : 0), "clearskies.log");
        g_log = open_file(p, "w");
    }
    if (g_log) {
#ifdef _WIN32
        SYSTEMTIME t;
        GetLocalTime(&t);
        fprintf(g_log, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
#else
        time_t now = time(NULL);
        struct tm t;
        localtime_r(&now, &t);
        fprintf(g_log, "[%02d:%02d:%02d] ", t.tm_hour, t.tm_min, t.tm_sec);
#endif
        va_list ap;
        va_start(ap, fmt);
        vfprintf(g_log, fmt, ap);
        va_end(ap);
        fflush(g_log);
    }
    unlock_excl(&g_log_lock);
}

// ------------------------------------------------------------------ settings

static float game_exposure(void);  // (the game's profile, below)
static int game_shows_sharpening_lines(const char *preset);
static float g_brightness = 1.0f;            // [clarity] brightness: times the game's exposure
static int g_preset = 0;                    // index into k_presets, or -1 for off
static float g_values[CLARITY_NPARAMS][3];  // the preset with clearskies.ini's overrides applied
static int g_noverrides;
static int g_dump;                          // [debug] dump = 1 (or CLEARSKIES_DUMP=1): write candidate shaders out

// A preset by its clearskies.ini name (or Cemu's number, or a short alias); -1 off, -2 unknown.
static int find_preset(const char *s) {
    static const struct { const char *alias, *id; } aliases[] = {
        {"recommended", "serfrost"}, {"dim", "serfrost_dim"}, {"bright", "serfrost_bright"},
        {"user", "custom"}, {"user_defined", "custom"},
    };
    if (!_stricmp(s, "off") || !_stricmp(s, "disabled") || !_stricmp(s, "none")) return -1;
    for (size_t i = 0; i < sizeof aliases / sizeof aliases[0]; i++)
        if (!_stricmp(s, aliases[i].alias)) s = aliases[i].id;
    char *end;
    long n = strtol(s, &end, 10);
    for (int i = 0; i < CLARITY_NPRESETS; i++)
        if (!_stricmp(s, k_presets[i].id) || (*s && !*end && n == k_presets[i].cemu_number)) return i;
    return -2;
}

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}

static void load_settings(void) {
    char path[PATH_LEN + 32];
    ini_path(path, sizeof path);
    float over[CLARITY_NPARAMS][3];
    int have[CLARITY_NPARAMS] = {0};
    g_preset = find_preset("serfrost");
    FILE *f = open_ini(path);
    if (!f) LOG("no %s: using Serfrost's preset\n", path);
    char line[512], section[64] = "";
    while (f && ini_line(line, sizeof line, f)) {
        char *s = trim(line);
        char *c = strpbrk(s, ";#");
        if (c) { *c = 0; s = trim(s); }
        if (!*s) continue;
        if (*s == '[') {
            char *e = strchr(s, ']');
            if (e) *e = 0;
            snprintf(section, sizeof section, "%s", trim(s + 1));
            continue;
        }
        if (!_stricmp(section, "launcher")) continue;  // (the launcher's own settings)
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = 0;
        char *key = trim(s), *val = trim(eq + 1);
        if (!_stricmp(section, "debug")) {
            if (!_stricmp(key, "dump")) g_dump = atoi(val) != 0;
            else LOG("unknown [debug] setting '%s' ignored\n", key);
            continue;
        }
        if (!_stricmp(key, "brightness")) {
            float b = strtof(val, NULL);
            if (b > 0.05f && b < 20.0f) g_brightness = b;
            else LOG("brightness '%s' ignored (from 0.05 to 20; 1 is the preset as made)\n", val);
            continue;
        }
        if (!_stricmp(key, "preset")) {
            int p = find_preset(val);
            if (p == -2) LOG("unknown preset '%s' (see clearskies.ini for the list): using serfrost\n", val);
            else g_preset = p;
            continue;
        }
        int k = -1;
        for (int i = 0; i < CLARITY_NPARAMS; i++)
            if (!_stricmp(key, k_params[i].name)) k = i;
        if (k < 0) { LOG("unknown setting '%s' ignored\n", key); continue; }
        // a number, or for colours three numbers (commas or spaces between; "vec3(...)" is fine too)
        int want = k_params[k].kind == 'v' ? 3 : 1, got = 0;
        char *q = val;
        if (!_strnicmp(q, "vec3", 4)) q += 4;
        while (got < want) {
            while (*q == ' ' || *q == '\t' || *q == ',' || *q == '(') q++;
            char *end;
            float v = strtof(q, &end);
            if (end == q) break;
            over[k][got++] = v;
            q = end;
        }
        if (got == 1 && want == 3) over[k][1] = over[k][2] = over[k][0], got = 3;  // (one number: all three)
        if (got != want) { LOG("setting '%s': '%s' is not %s\n", key, val, want == 3 ? "three numbers" : "a number"); continue; }
        have[k] = 1;
    }
    if (f) fclose(f);
    const char *dump_env = getenv("CLEARSKIES_DUMP");
    if (dump_env && *dump_env) g_dump = atoi(dump_env) != 0;
    if (g_preset >= 0) {
        memcpy(g_values, k_presets[g_preset].v, sizeof g_values);
        int no_lines = game_shows_sharpening_lines(k_presets[g_preset].id);
        for (int i = 0; i < CLARITY_NPARAMS; i++)
            if (no_lines && !strcmp(k_params[i].name, "lumapassing")) {
                g_values[i][0] = 0.0f;
                no_lines = !have[i];  // (a lumapassing in clearskies.ini is the player's choice and counts)
            }
        for (int i = 0; i < CLARITY_NPARAMS; i++)
            if (have[i]) { memcpy(g_values[i], over[i], sizeof g_values[i]); g_noverrides++; }
        LOG("preset: %s (Cemu's \"%s\")%s\n", k_presets[g_preset].id, k_presets[g_preset].title,
            g_noverrides ? ", with settings changed in clearskies.ini" : "");
        if (no_lines) LOG("this preset's sharpening (lumapassing) is off in this game: it would draw lines in the sky\n");
        float e = game_exposure();
        if (e != 1.0f || g_brightness != 1.0f)
            LOG("scene brightness into Clarity: x%.2f (the game %.2f, brightness %.2f)\n", e * g_brightness, e,
                g_brightness);
    } else {
        LOG("preset: off (the game's own look)\n");
    }
}

// ------------------------------------------------------------------ reading a shader

#define MAX_BINDINGS 16

typedef struct {
    int fragment, c_clamp, c_luma, c_log2e, b32, b33, b34, v0_noperspective, v0_flat;
    int push, c_srgb_slope, c_srgb_knee;  // (Savage Wind's HDR tone-mapping: a push-constant block, sRGB decode)
    int nbind;                            // every (set, binding) the shader declares, for the dump (at most 16)
    uint16_t bind_set[MAX_BINDINGS], bind_num[MAX_BINDINGS];
} ShaderInfo;

static int scan_spirv(const uint32_t *w, size_t n, ShaderInfo *si) {
    memset(si, 0, sizeof *si);
    if (n < 5 || w[0] != 0x07230203u) return 0;
    uint32_t bound = w[3];
    if (!bound || bound > (1u << 22)) return 0;
    unsigned char *loc0 = calloc(bound, 1), *noper = calloc(bound, 1), *flat = calloc(bound, 1), *input = calloc(bound, 1);
    int32_t *set_of = malloc(bound * sizeof *set_of), *bind_of = malloc(bound * sizeof *bind_of);
    if (!loc0 || !noper || !flat || !input || !set_of || !bind_of) {
        free(loc0); free(noper); free(flat); free(input); free(set_of); free(bind_of);
        return 0;
    }
    memset(set_of, 0, bound * sizeof *set_of);
    memset(bind_of, 0xff, bound * sizeof *bind_of);  // (-1: no binding)
    for (size_t i = 5; i < n;) {
        uint32_t wc = w[i] >> 16, op = w[i] & 0xFFFF;
        if (!wc || i + wc > n) break;
        const uint32_t *x = w + i;
        switch (op) {
        case 15:  // OpEntryPoint: ExecutionModel Fragment = 4
            if (wc >= 2 && x[1] == 4) si->fragment = 1;
            break;
        case 43:  // OpConstant (32-bit): result type, id, value
            if (wc == 4) {
                if (x[3] == 0x461c4000u) si->c_clamp = 1;       // 10000.0
                else if (x[3] == 0x3e99096cu) si->c_luma = 1;   // 0.2989
                else if (x[3] == 0xbfb8aa3bu) si->c_log2e = 1;  // -log2(e)
                // 12.92, or 1 / 12.92: an optimiser turns the division into a multiplication (Savage Wind has its
                // fragment shaders optimised when AMD's own shader compiler is used, as on Windows with older cards)
                else if (x[3] == 0x414eb852u || x[3] == 0x3d9e8391u) si->c_srgb_slope = 1;
                else if (x[3] == 0x3d25aee6u) si->c_srgb_knee = 1;   // 0.04045
            }
            break;
        case 71:  // OpDecorate: target, decoration, literals
            if (wc >= 3 && x[1] < bound) {
                if (x[2] == 33 && wc >= 4) {  // Binding
                    if (x[3] == 32) si->b32 = 1;
                    if (x[3] == 33) si->b33 = 1;
                    if (x[3] == 34) si->b34 = 1;
                    bind_of[x[1]] = (int32_t)x[3];
                } else if (x[2] == 34 && wc >= 4) set_of[x[1]] = (int32_t)x[3];  // DescriptorSet
                else if (x[2] == 30 && wc >= 4 && x[3] == 0) loc0[x[1]] = 1;  // Location 0
                else if (x[2] == 13) noper[x[1]] = 1;                          // NoPerspective
                else if (x[2] == 14) flat[x[1]] = 1;                           // Flat
            }
            break;
        case 59:  // OpVariable: result type, id, storage class (Input = 1)
            if (wc >= 4 && x[2] < bound && x[3] == 1) input[x[2]] = 1;
            if (wc >= 4 && x[3] == 9) si->push = 1;  // (PushConstant)
            break;
        }
        i += wc;
    }
    for (uint32_t id = 0; id < bound; id++) {
        if (input[id] && loc0[id]) { si->v0_noperspective = noper[id]; si->v0_flat = flat[id]; }
        if (bind_of[id] >= 0 && si->nbind < MAX_BINDINGS) {
            si->bind_set[si->nbind] = (uint16_t)set_of[id];
            si->bind_num[si->nbind++] = (uint16_t)bind_of[id];
        }
    }
    free(loc0); free(noper); free(flat); free(input); free(set_of); free(bind_of);
    return 1;
}

// ------------------------------------------------------------------ game profiles
//
// Each game Clear Skies knows: how its port's translation of the composite is recognised, where that shader takes
// the HDR scene and the bloom (descriptor set and bindings, which the Clarity shader then uses), and what the log
// calls each kind of shader it replaces. A game without a matcher yet is still named, so the log says so, and the dump
// helps find its composite.

typedef struct {
    const char *id, *title;
    const char *programs[4];               // its program's file names, without ".exe" (case is ignored)
    int (*kind)(const ShaderInfo *);       // 0: leave the shader alone; else a 1-based index into what[]
    const char *what[2];                   // for the log: "Clarity replaces <what>"
    int set, scene_binding, bloom_binding;
    const char *post;                      // GLSL: the game's own finishing step, game_post() (NULL: none)
    const char *note;                      // logged when the game has no matcher yet
    float exposure;                        // the scene's gain before Clarity's tone map (0: 1); brightness scales it
    const char *hdr;                       // GLSL: hdr_params() for Clarity in place of the game's HDR tone map (kind 2)
} Game;

// 1: the game's own composite. 2: Savage Wind's HDR version of it (Savage Wind 0.6+, HDR on), which it builds from
// the game's shader source: the same two textures, the same 10000 clamp and 0.2989 luma, its settings in a
// push-constant block, and its own curve (exp() instead of the game's exp2(x * -log2(e)), and an sRGB decode). It writes
// the same picture as the game's, so Clarity in its place draws exactly what Clarity in the game's shader draws, which
// keeps the presets showing even when Savage Wind uses its HDR tone-mapping. 0: anything else.
static int savage_wind_kind(const ShaderInfo *si) {
    if (!si->fragment || !si->c_clamp || !si->c_luma || !si->b32 || !si->b33 || si->b34) return 0;
    if (si->c_log2e && !si->push) return 1;
    if (si->push && si->c_srgb_slope && si->c_srgb_knee) return 2;
    return 0;
}

// The byte offset of the last member of the uniform block at (set, binding), or -1: where TOTK's port keeps its HDR
// settings in the support buffer (its HDR shader declares them past the translator's own fields, which can grow).
static long ubo_last_offset(const uint32_t *w, size_t n, uint32_t set, uint32_t binding) {
    if (n < 5 || w[0] != 0x07230203u) return -1;
    uint32_t bound = w[3];
    if (!bound || bound > (1u << 22)) return -1;
    uint32_t *a = calloc((size_t)bound * 5, sizeof *a);  // per id: set+1, binding+1, pointee, last offset+1, var type
    if (!a) return -1;
    uint32_t *set_of = a, *bind_of = a + bound, *pointee = a + 2 * bound, *last = a + 3 * bound, *var_type = a + 4 * bound;
    for (size_t i = 5; i < n;) {
        uint32_t wc = w[i] >> 16, op = w[i] & 0xFFFF;
        if (!wc || i + wc > n) break;
        const uint32_t *x = w + i;
        if (op == 71 && wc >= 4 && x[1] < bound) {  // OpDecorate DescriptorSet / Binding
            if (x[2] == 34) set_of[x[1]] = x[3] + 1;
            else if (x[2] == 33) bind_of[x[1]] = x[3] + 1;
        } else if (op == 32 && wc >= 4 && x[1] < bound) pointee[x[1]] = x[3];                 // OpTypePointer
        else if (op == 59 && wc >= 4 && x[2] < bound) var_type[x[2]] = x[1];                // OpVariable
        else if (op == 72 && wc >= 5 && x[1] < bound && x[3] == 35 && x[4] + 1 > last[x[1]])
            last[x[1]] = x[4] + 1;  // OpMemberDecorate Offset (before the struct's type: the largest is the last member's)
        i += wc;
    }
    long off = -1;
    for (uint32_t id = 0; id < bound && off < 0; id++)
        if (set_of[id] == set + 1 && bind_of[id] == binding + 1 && var_type[id] < bound) {
            uint32_t st = pointee[var_type[id]];
            if (st < bound && last[st]) off = (long)last[st] - 1;
        }
    free(a);
    return off;
}

static int has_binding(const ShaderInfo *si, int set, int binding) {
    for (int i = 0; i < si->nbind; i++)
        if (si->bind_set[i] == set && si->bind_num[i] == binding) return 1;
    return 0;
}

// TOTK PC recomp: the same composite as BOTW's (the 10000 clamp, the 0.2989 luma and -log2(e)), as its port
// translates it: fragment resources in set 1 from binding 0 (the port's support buffer), the HDR scene and the bloom at
// bindings 1 and 2, and the game's two constant buffers at 3 and 4 (which Clarity doesn't read).
// With HDR on, the port runs its own tone map in the composite's place (shaders/hdr_tonemap.frag): the same five
// bindings and the same clamp (its luma weight is rounded differently), and the sRGB constants of its curve instead
// of -log2(e). Clarity replaces it too,
// as in Savage Wind: the picture is Clarity's either way.
static int totk_kind(const ShaderInfo *si) {
    if (!si->fragment || !si->c_clamp || si->push || si->nbind != 5) return 0;
    for (int b = 0; b <= 4; b++)
        if (!has_binding(si, 1, b)) return 0;
    if (si->c_luma && si->c_log2e) return 1;
    if (si->c_srgb_slope && si->c_srgb_knee) return 2;
    return 0;
}

// TOTK's composite ends with a saturation step BOTW's doesn't have, part of the game's own grade (its strength comes
// from the game's constant buffers, so it changes with the scene): each colour moves away from its brightest channel
// by f = c4.y (1 - q^2) + c4.x, with q = dot(colour, (2/3, c3.z, c3.z)) - 1. Without it Clarity looks washed out.
// TOTK's composite is BOTW's with one more step after the tone map (a saturation curve from its set 1 bindings 3 and 4).
// Clarity replaces all of it, as it replaces BOTW's whole composite in Savage Wind: with nothing added, Clarity changes
// TOTK's own look as much as it changes Savage Wind's (measured at seven places both games share).


static const Game k_games[] = {
    {"savage_wind", "Savage Wind", {"savagewind", "savage_wind", "savage wind"}, savage_wind_kind,
     {"the tone-mapping composite", "Savage Wind's HDR tone-mapping"}, 1, 32, 33, NULL, NULL, 1.0f, k_hdr_savage_wind},
    {"totk", "TOTK PC recomp", {"totk"}, totk_kind, {"the tone-mapping composite", "TOTK's HDR tone-mapping"}, 1, 1, 2, NULL, NULL, 1.0f, k_hdr_totk},
    {"longshot", "Longshot", {"longshot-game", "longshot"}, NULL, {NULL, NULL}, 0, 0, 0, NULL,
     "Longshot is supported through its own mods, not this layer: the layer only watches here (dump = 1 works)."},
};
#define NGAMES (int)(sizeof k_games / sizeof k_games[0])

static const Game *g_game = &k_games[0];

static const Game *find_game(const char *id) {
    for (int i = 0; i < NGAMES; i++)
        if (!_stricmp(id, k_games[i].id)) return &k_games[i];
    return NULL;
}

// CLEARSKIES_GAME, else the running program's file name; Savage Wind (as before profiles) when neither says.
static float game_exposure(void) { return g_game->exposure > 0 ? g_game->exposure : 1.0f; }

// TOTK draws its picture in tiles of 64 pixels, and the sharpening of these five presets (lumapassing) makes their edges
// visible as thin lines in the sky. The other presets with that sharpening show none there (measured with every preset).
static int game_shows_sharpening_lines(const char *preset) {
    static const char *const presets[] = {"serfrost", "jamie", "complaining_gamer", "filmic", "godot_mexican"};
    if (strcmp(g_game->id, "totk")) return 0;
    for (size_t i = 0; i < sizeof presets / sizeof presets[0]; i++)
        if (!strcmp(preset, presets[i])) return 1;
    return 0;
}

static void pick_game(const char *exe) {
    const char *env = getenv("CLEARSKIES_GAME");
    if (env && *env) {
        const Game *g = find_game(env);
        if (g) { g_game = g; LOG("game: %s (CLEARSKIES_GAME)\n", g->title); return; }
        LOG("CLEARSKIES_GAME=%s isn't a game Clear Skies knows: going by the program's name\n", env);
    }
    const char *base = exe;
    for (const char *p = exe; *p; p++)
        if (*p == '/' || *p == '\\') base = p + 1;
    char name[PATH_LEN];
    snprintf(name, sizeof name, "%s", base);
    size_t len = strlen(name);
    if (len > 4 && !_stricmp(name + len - 4, ".exe")) name[len - 4] = 0;
    for (int i = 0; i < NGAMES; i++)
        for (int j = 0; j < 4 && k_games[i].programs[j]; j++)
            if (!_stricmp(name, k_games[i].programs[j])) {
                g_game = &k_games[i];
                LOG("game: %s\n", g_game->title);
                return;
            }
    g_game = &k_games[0];
    LOG("game: %s (the program's name isn't one Clear Skies knows; set CLEARSKIES_GAME to choose)\n", g_game->title);
}

static int tonemap_kind(const ShaderInfo *si) { return g_game->kind ? g_game->kind(si) : 0; }

// ------------------------------------------------------------------ compiling Clarity with the game's shaderc

typedef void *(*PFN_sc_init)(void);
typedef void (*PFN_sc_release)(void *);
typedef void (*PFN_sc_set_env)(void *, int, uint32_t);
typedef void *(*PFN_sc_compile)(void *, const char *, size_t, int, const char *, const char *, void *);
typedef int (*PFN_sc_status)(void *);
typedef size_t (*PFN_sc_length)(void *);
typedef const char *(*PFN_sc_bytes)(void *);

#ifdef _WIN32
static HMODULE load_beside(const char *dir) {  // libshaderc_shared.dll in this folder (its path ends in \)
    char p[PATH_LEN + 32];
    wchar_t w[MAX_PATH + 32];
    snprintf(p, sizeof p, "%s" SHADERC_NAME, dir);
    return to_wide(p, w, sizeof w / sizeof w[0]) ? LoadLibraryW(w) : NULL;
}

static Lib find_shaderc(void) {
    HMODULE m = GetModuleHandleA(SHADERC_NAME);
    if (m) return m;
    char dir[PATH_LEN];
    char *s = module_path(NULL, dir, sizeof dir) ? strrchr(dir, SEP) : NULL;  // the game's folder
    if (s) {
        s[1] = 0;
        if ((m = load_beside(dir))) return m;
    }
    layer_dir();  // (a copy shipped with Clear Skies, for games that don't bring their own)
    if ((m = load_beside(g_dir))) return m;
    if ((m = LoadLibraryA(SHADERC_NAME))) return m;
    return LoadLibraryA("shaderc_shared.dll");  // (the Vulkan SDK's name)
}
#else
static Lib open_lib(const char *path, const char *how) {
    Lib m = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (m && !dlsym(m, "shaderc_compile_into_spv")) { dlclose(m); m = NULL; }
    if (m) LOG("using shaderc %s (%s)\n", how, path);
    return m;
}

// The AppImage's game links libshaderc_shared.so.1 (bundled in its usr/lib), so it is normally loaded already.
static Lib find_shaderc(void) {
    Lib m = dlopen(NULL, RTLD_NOW);  // (the game and everything it links)
    if (m && dlsym(m, "shaderc_compile_into_spv")) return m;
    char p[PATH_LEN + 64];
    const char *appdir = getenv("APPDIR");  // (set by the AppImage runtime)
    if (appdir && *appdir) {
        snprintf(p, sizeof p, "%s/usr/lib/libshaderc_shared.so.1", appdir);
        if ((m = open_lib(p, "from the AppImage"))) return m;
    }
    exe_path(p, PATH_LEN);  // (an extracted AppImage, or a build of Savage Wind: <dir>/bin/savagewind)
    char *s = strrchr(p, '/');
    if (s) {
        strcpy(s + 1, "../lib/libshaderc_shared.so.1");
        if ((m = open_lib(p, "next to the game"))) return m;
        strcpy(s + 1, "libshaderc_shared.so.1");
        if ((m = open_lib(p, "next to the game"))) return m;
    }
    layer_dir();  // (a copy shipped with Clear Skies, for games that don't bring their own, such as TOTK's port)
    snprintf(p, sizeof p, "%slibshaderc_shared.so.1", g_dir);
    if ((m = open_lib(p, "next to Clear Skies"))) return m;
    static const char *const system_names[] = {"libshaderc_shared.so.1", "libshaderc_shared.so", "libshaderc.so.1",
                                               "libshaderc.so"};
    for (size_t i = 0; i < sizeof system_names / sizeof system_names[0]; i++)
        if ((m = open_lib(system_names[i], "from the system"))) return m;
    return NULL;
}
#endif

// Clarity's GLSL for the current settings; v0 interpolation as in the shader it replaces; hdr: in place of the game's
// HDR tone map (its highlights kept above white).
static long g_hdr_offset = 1440;  // (TOTK: where its HDR shader reads the support buffer's hdr; set from that shader)
static int round_int(float v) { return (int)(v + (v < 0 ? -0.5f : 0.5f)); }

static char *clarity_source(const ShaderInfo *si, int hdr) {
    const char *post = g_game->post ? g_game->post : k_no_post;
    const char *out = hdr ? k_hdr_out : k_sdr_out, *params = hdr ? g_game->hdr : "";
    size_t cap = sizeof k_interface + strlen(post) + strlen(out) + strlen(params) + sizeof k_cemu_functions +
                 sizeof k_main + 16384;
    char *s = malloc(cap);
    if (!s) return NULL;
    int n = snprintf(s, cap, "#version 460\n// Clarity (Cemu graphic packs, CC0) for %s: %s\n", g_game->title,
                     k_presets[g_preset].title);
    for (int i = 0; i < CLARITY_NPARAMS; i++) {
        const char *nm = k_params[i].name;
        const float *v = g_values[i];
        switch (k_params[i].kind) {
        case 'd': n += snprintf(s + n, cap - n, "#define %s %d\n", nm, round_int(v[0])); break;
        case 'i': n += snprintf(s + n, cap - n, "const int %s = %d;\n", nm, round_int(v[0])); break;
        case 'v': n += snprintf(s + n, cap - n, "const vec3 %s = vec3(%.6f, %.6f, %.6f);\n", nm, v[0], v[1], v[2]); break;
        default: n += snprintf(s + n, cap - n, "const float %s = %.6f;\n", nm, v[0]); break;
        }
    }
    n += snprintf(s + n, cap - n, "const float scene_gain = %.6f;\n",
                  game_exposure() * g_brightness);
    n += snprintf(s + n, cap - n, "#define V0_INTERP %s\n", si->v0_flat ? "flat" : si->v0_noperspective ? "noperspective" : "");
    n += snprintf(s + n, cap - n, k_interface, g_game->set, g_game->scene_binding, g_game->set, g_game->bloom_binding);
    n += snprintf(s + n, cap - n, "%s", post);
    n += snprintf(s + n, cap - n, params, (int)(g_hdr_offset / 16));
    n += snprintf(s + n, cap - n, "%s", out);
    memcpy(s + n, k_cemu_functions, sizeof k_cemu_functions - 1), n += (int)sizeof k_cemu_functions - 1;
    memcpy(s + n, k_main, sizeof k_main);
    return s;
}

static RwLock g_compile_lock = RWLOCK_INIT;
static uint32_t *g_spv[6];  // by v0 interpolation (smooth, noperspective, flat), then +3 for the HDR version
static size_t g_spv_words[6];
static int g_failed[6];

// Clarity's SPIR-V (compiled on first use, kept for the session), or NULL to leave the game's shader alone.
static const uint32_t *clarity_spirv(const ShaderInfo *si, int hdr, size_t *nwords) {
    int v = (si->v0_flat ? 2 : si->v0_noperspective ? 1 : 0) + (hdr ? 3 : 0);
    lock_excl(&g_compile_lock);
    if (!g_spv[v] && !g_failed[v]) {
        g_failed[v] = 1;
        Lib sc = find_shaderc();
        PFN_sc_init init = sc ? (PFN_sc_init)lib_sym(sc, "shaderc_compiler_initialize") : NULL;
        PFN_sc_release comp_release = sc ? (PFN_sc_release)lib_sym(sc, "shaderc_compiler_release") : NULL;
        PFN_sc_init opt_init = sc ? (PFN_sc_init)lib_sym(sc, "shaderc_compile_options_initialize") : NULL;
        PFN_sc_release opt_release = sc ? (PFN_sc_release)lib_sym(sc, "shaderc_compile_options_release") : NULL;
        PFN_sc_set_env set_env = sc ? (PFN_sc_set_env)lib_sym(sc, "shaderc_compile_options_set_target_env") : NULL;
        PFN_sc_compile compile = sc ? (PFN_sc_compile)lib_sym(sc, "shaderc_compile_into_spv") : NULL;
        PFN_sc_status status = sc ? (PFN_sc_status)lib_sym(sc, "shaderc_result_get_compilation_status") : NULL;
        PFN_sc_length length = sc ? (PFN_sc_length)lib_sym(sc, "shaderc_result_get_length") : NULL;
        PFN_sc_bytes bytes = sc ? (PFN_sc_bytes)lib_sym(sc, "shaderc_result_get_bytes") : NULL;
        PFN_sc_bytes errmsg = sc ? (PFN_sc_bytes)lib_sym(sc, "shaderc_result_get_error_message") : NULL;
        PFN_sc_release res_release = sc ? (PFN_sc_release)lib_sym(sc, "shaderc_result_release") : NULL;
        char *src = clarity_source(si, hdr);
        if (!init || !comp_release || !opt_init || !opt_release || !set_env || !compile || !status || !length || !bytes ||
            !errmsg || !res_release) {
            LOG(SHADERC_NAME " not found (next to the game, next to Clear Skies or on the system): Clarity is off\n");
        } else if (src) {
            void *c = init(), *o = opt_init();
            set_env(o, 0 /* vulkan */, (1u << 22) | (3u << 12) /* 1.3 */);
            void *r = compile(c, src, strlen(src), 1 /* fragment */, "clarity.frag", "main", o);
            if (status(r) == 0) {
                size_t len = length(r);
                g_spv[v] = malloc(len);
                if (g_spv[v]) {
                    memcpy(g_spv[v], bytes(r), len);
                    g_spv_words[v] = len / 4;
                    g_failed[v] = 0;
                    LOG("Clarity compiled%s (%zu bytes of SPIR-V)\n", hdr ? " for HDR" : "", len);
                }
            } else {
                LOG("Clarity failed to compile (check the values in clearskies.ini):\n%s\n", errmsg(r));
            }
            res_release(r);
            opt_release(o);
            comp_release(c);
        }
        free(src);
    }
    const uint32_t *out = g_spv[v];
    *nwords = g_spv_words[v];
    unlock_excl(&g_compile_lock);
    return out;
}

// ------------------------------------------------------------------ the dump ([debug] dump = 1)
//
// Every small fragment shader the game creates (at most 8 bindings and 256 KB), each once: clearskies-dump/<hash>.spv
// next to clearskies.ini, and a line in clearskies-dump/index.tsv. tools/dump_report.py ranks them by how much they
// look like a tone-mapping composite, which is how a new game's composite is found.

#define DUMP_MAX 4000
#define DUMP_SLOTS 8192  // (a power of two, at least twice DUMP_MAX)

static uint32_t fnv1a(const void *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ ((const unsigned char *)p)[i]) * 16777619u;
    return h;
}

static RwLock g_dump_lock = RWLOCK_INIT;
static uint32_t g_dumped[DUMP_SLOTS];
static int g_ndumped, g_dump_state;  // state: 0 not opened yet, 1 writing, -1 can't
static char g_dump_dir[PATH_LEN + 64];
static FILE *g_dump_index;

static void dump_shader(const uint32_t *code, size_t bytes, const ShaderInfo *si, int kind) {
    if (!si->fragment || !si->nbind || si->nbind > 8 || bytes > 256 * 1024) return;
    uint32_t h = fnv1a(code, bytes);
    if (!h) h = 1;
    lock_excl(&g_dump_lock);
    if (!g_dump_state) {
        ini_path(g_dump_dir, sizeof g_dump_dir);
        char *sl = strrchr(g_dump_dir, SEP);
        snprintf(sl ? sl + 1 : g_dump_dir, sizeof g_dump_dir - (size_t)(sl ? sl + 1 - g_dump_dir : 0), "clearskies-dump");
        make_dir(g_dump_dir);  // (fails harmlessly when it's already there)
        char p[PATH_LEN + 96];
        snprintf(p, sizeof p, "%s%cindex.tsv", g_dump_dir, SEP);
        g_dump_index = open_file(p, "w");
        g_dump_state = g_dump_index ? 1 : -1;
        if (g_dump_index) fprintf(g_dump_index, "hash\twords\tbindings\tpush\tclamp10000\tluma2989\tlog2e\tknown\n");
        LOG(g_dump_index ? "dump: writing small fragment shaders to %s\n" : "dump: can't write to %s\n", g_dump_dir);
    }
    if (g_dump_state > 0 && g_ndumped < DUMP_MAX) {
        unsigned i = h & (DUMP_SLOTS - 1);
        while (g_dumped[i] && g_dumped[i] != h) i = (i + 1) & (DUMP_SLOTS - 1);
        if (!g_dumped[i]) {
            g_dumped[i] = h;
            g_ndumped++;
            char p[PATH_LEN + 96];
            snprintf(p, sizeof p, "%s%c%08x.spv", g_dump_dir, SEP, h);
            FILE *f = open_file(p, "wb");
            if (f) { fwrite(code, 1, bytes, f); fclose(f); }
            fprintf(g_dump_index, "%08x\t%zu\t", h, bytes / 4);
            for (int b = 0; b < si->nbind; b++)
                fprintf(g_dump_index, "%s%u/%u", b ? "," : "", si->bind_set[b], si->bind_num[b]);
            fprintf(g_dump_index, "\t%d\t%d\t%d\t%d\t%d\n", si->push, si->c_clamp, si->c_luma, si->c_log2e, kind);
            fflush(g_dump_index);
            if (g_ndumped == DUMP_MAX) LOG("dump: %d shaders written; not writing more\n", DUMP_MAX);
        }
    }
    unlock_excl(&g_dump_lock);
}

// ------------------------------------------------------------------ swapping a shader

static int g_hdr_known, g_hdr_replaced;  // the game's HDR shader (kind 2): recognised; and Clarity is in its place

// The SPIR-V to give the driver for this shader: Clarity's when it is the game's composite (*kind: which, as the game
// profile's what[] counts from 1), else the game's own (*kind 0). Also feeds the dump.
static const uint32_t *swap_code(const uint32_t *code, size_t bytes, size_t *out_bytes, int *kind) {
    *kind = 0;
    *out_bytes = bytes;
    if (!code || bytes < 20 || (g_preset < 0 && !g_dump)) return code;
    ShaderInfo si;
    if (!scan_spirv(code, bytes / 4, &si)) return code;
    int k = tonemap_kind(&si);
    if (g_dump) dump_shader(code, bytes, &si, k);
    if (!k || g_preset < 0) return code;
    if (k == 2) __atomic_store_n(&g_hdr_known, 1, __ATOMIC_RELAXED);
    size_t nwords = 0;
    if (k == 2 && g_game->hdr) {
        long off = ubo_last_offset(code, bytes / 4, 1, 0);
        if (off > 0 && off % 16 == 0 && off != g_hdr_offset) {
            g_hdr_offset = off;
            LOG("the game's HDR settings: support buffer byte %ld\n", off);
        }
    }
    const uint32_t *spv = clarity_spirv(&si, k == 2 && g_game->hdr, &nwords);
    if (!spv) return code;
    *kind = k;
    *out_bytes = nwords * 4;
    return spv;
}

static void log_replaced(int kind, const uint32_t *spv, size_t bytes, const char *how) {
    if (kind == 2) __atomic_store_n(&g_hdr_replaced, 1, __ATOMIC_RELAXED);
#ifdef _WIN32
    static volatile LONG count;
    LONG c = InterlockedIncrement(&count);
#else
    static long count;
    long c = __atomic_add_fetch(&count, 1, __ATOMIC_SEQ_CST);
#endif
    if (c > 8) return;
    // (FNV-1a of the program handed to the driver: the same number is the same program)
    const char *what = kind >= 1 && kind <= 2 && g_game->what[kind - 1] ? g_game->what[kind - 1] : "the composite";
    LOG("Clarity replaces %s (shader %ld, program %08x%s)%s\n", what, (long)c, fnv1a(spv, bytes), how,
        c == 8 ? "; not logging further ones" : "");
}

// ------------------------------------------------------------------ dispatch

static void *key_of(const void *h) { return *(void *const *)h; }

typedef struct { void *key; VkInstance inst; PFN_vkGetInstanceProcAddr gipa; PFN_vkDestroyInstance destroy; } InstEntry;
typedef struct {
    void *key;
    PFN_vkGetDeviceProcAddr gdpa;
    PFN_vkCreateShaderModule create_shader;
    PFN_vkCreateGraphicsPipelines create_pipes;
    PFN_vkDestroyDevice destroy;
    PFN_vkCreateSwapchainKHR create_swapchain;  // (NULL: not enabled on this device)
    PFN_vkCmdPushConstants push_constants;
} DevEntry;

#define MAX_ENTRIES 16
static RwLock g_map_lock = RWLOCK_INIT;
static InstEntry g_inst[MAX_ENTRIES];
static DevEntry g_dev[MAX_ENTRIES];

static InstEntry *inst_find(void *key) {
    for (int i = 0; i < MAX_ENTRIES; i++)
        if (g_inst[i].key == key) return &g_inst[i];
    return NULL;
}
static DevEntry *dev_find(void *key) {
    for (int i = 0; i < MAX_ENTRIES; i++)
        if (g_dev[i].key == key) return &g_dev[i];
    return NULL;
}

static void first_instance(void) {
    char exe[PATH_LEN];
    exe_path(exe, sizeof exe);
    LOG("Clear Skies loaded into %s\n", exe);
#ifdef _WIN32
    if (getenv("CLEARSKIES_UNSAVED"))  // (from launcher.c, save_ini)
        LOG("Clear Skies can't save choices in its own folder: move it to a place where you can save files, or check that "
            "clearskies.ini isn't read-only\n");
    // Tells ClearSkies.exe, which is waiting to hear whether the game loads the layer (launcher.c, watch_game)
    const char *event = getenv("CLEARSKIES_LOADED_EVENT");
    HANDLE loaded = event && *event ? OpenEventA(EVENT_MODIFY_STATE, FALSE, event) : NULL;
    if (loaded) { SetEvent(loaded); CloseHandle(loaded); }
#endif
    pick_game(exe);
    load_settings();
    if (!g_game->kind && g_game->note) LOG("%s\n", g_game->note);
    if (g_dump) LOG("dump: on (clearskies-dump/ next to clearskies.ini)\n");
    if (g_game == &k_games[0]) {
        // (Savage Wind 0.6+: with HDR on, it draws with its own HDR version of the tone-mapping shader, which the layer
        // replaces with Clarity's HDR version. SAVAGEWIND_HDR_TONEMAP=0, set by hand, makes it keep the game's.)
        const char *hdr = getenv("SAVAGEWIND_HDR_TONEMAP");
        LOG("Savage Wind's HDR tone-mapping: %s\n", hdr && !atoi(hdr)
                ? "turned off by SAVAGEWIND_HDR_TONEMAP=0 (Clarity without HDR highlights)"
                : "on (with HDR on, Clarity replaces it and keeps the highlights above white)");
    }
}

static VkResult VKAPI_CALL layer_CreateInstance(const VkInstanceCreateInfo *ci, const VkAllocationCallbacks *a, VkInstance *out) {
    const VkBaseInStructure *p = ((const VkBaseInStructure *)ci)->pNext;
    VkLayerInstanceCreateInfo *link = NULL;
    for (; p; p = p->pNext)
        if (p->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO && ((VkLayerInstanceCreateInfo *)p)->function == VK_LAYER_LINK_INFO) {
            link = (VkLayerInstanceCreateInfo *)p;
            break;
        }
    if (!link || !link->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;
    PFN_vkGetInstanceProcAddr next = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)(void *)next(NULL, "vkCreateInstance");
    if (!create) return VK_ERROR_INITIALIZATION_FAILED;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;
    VkResult r = create(ci, a, out);
    if (r != VK_SUCCESS) return r;

#ifdef _WIN32
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    BOOL pending;
    if (InitOnceBeginInitialize(&once, 0, &pending, NULL) && pending) {
        first_instance();
        InitOnceComplete(&once, 0, NULL);
    }
#else
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, first_instance);
#endif
    lock_excl(&g_map_lock);
    InstEntry *e = inst_find(NULL);
    if (e) *e = (InstEntry){key_of(*out), *out, next, (PFN_vkDestroyInstance)(void *)next(*out, "vkDestroyInstance")};
    unlock_excl(&g_map_lock);
    if (!e) LOG("too many Vulkan instances: this one is not watched\n");
    return VK_SUCCESS;
}

static void VKAPI_CALL layer_DestroyInstance(VkInstance inst, const VkAllocationCallbacks *a) {
    if (!inst) return;
    lock_excl(&g_map_lock);
    InstEntry *e = inst_find(key_of(inst)), copy = e ? *e : (InstEntry){0};
    if (e) memset(e, 0, sizeof *e);
    unlock_excl(&g_map_lock);
    if (copy.destroy) copy.destroy(inst, a);
}

static VkResult VKAPI_CALL layer_CreateDevice(VkPhysicalDevice phys, const VkDeviceCreateInfo *ci, const VkAllocationCallbacks *a, VkDevice *out) {
    const VkBaseInStructure *p = ((const VkBaseInStructure *)ci)->pNext;
    VkLayerDeviceCreateInfo *link = NULL;
    for (; p; p = p->pNext)
        if (p->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO && ((VkLayerDeviceCreateInfo *)p)->function == VK_LAYER_LINK_INFO) {
            link = (VkLayerDeviceCreateInfo *)p;
            break;
        }
    if (!link || !link->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;
    PFN_vkGetInstanceProcAddr next_gipa = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr next_gdpa = link->u.pLayerInfo->pfnNextGetDeviceProcAddr;

    lock_shared(&g_map_lock);
    InstEntry *ie = inst_find(key_of(phys));
    VkInstance inst = ie ? ie->inst : NULL;
    if (!inst)  // (not found by key: the only / latest instance)
        for (int i = 0; i < MAX_ENTRIES; i++)
            if (g_inst[i].inst) inst = g_inst[i].inst;
    unlock_shared(&g_map_lock);

    PFN_vkCreateDevice create = (PFN_vkCreateDevice)(void *)next_gipa(inst, "vkCreateDevice");
    if (!create) return VK_ERROR_INITIALIZATION_FAILED;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;
    VkResult r = create(phys, ci, a, out);
    if (r != VK_SUCCESS) return r;

    DevEntry d = {key_of(*out), next_gdpa, (PFN_vkCreateShaderModule)(void *)next_gdpa(*out, "vkCreateShaderModule"),
                  (PFN_vkCreateGraphicsPipelines)(void *)next_gdpa(*out, "vkCreateGraphicsPipelines"),
                  (PFN_vkDestroyDevice)(void *)next_gdpa(*out, "vkDestroyDevice"),
                  (PFN_vkCreateSwapchainKHR)(void *)next_gdpa(*out, "vkCreateSwapchainKHR"),
                  (PFN_vkCmdPushConstants)(void *)next_gdpa(*out, "vkCmdPushConstants")};
    lock_excl(&g_map_lock);
    DevEntry *e = dev_find(NULL);
    if (e) *e = d;
    unlock_excl(&g_map_lock);
    if (!e) LOG("too many Vulkan devices: this one is not watched\n");
    else LOG("watching shaders on a new Vulkan device\n");
    return VK_SUCCESS;
}

static void VKAPI_CALL layer_DestroyDevice(VkDevice dev, const VkAllocationCallbacks *a) {
    if (!dev) return;
    lock_excl(&g_map_lock);
    DevEntry *e = dev_find(key_of(dev)), copy = e ? *e : (DevEntry){0};
    if (e) memset(e, 0, sizeof *e);
    unlock_excl(&g_map_lock);
    if (copy.destroy) copy.destroy(dev, a);
}

static VkResult VKAPI_CALL layer_CreateShaderModule(VkDevice dev, const VkShaderModuleCreateInfo *ci, const VkAllocationCallbacks *a, VkShaderModule *out) {
    lock_shared(&g_map_lock);
    DevEntry *e = dev_find(key_of(dev));
    PFN_vkCreateShaderModule next = e ? e->create_shader : NULL;
    unlock_shared(&g_map_lock);
    if (!next) return VK_ERROR_INITIALIZATION_FAILED;
    if (!ci || !ci->pCode) return next(dev, ci, a, out);
    int kind;
    size_t bytes;
    const uint32_t *spv = swap_code(ci->pCode, ci->codeSize, &bytes, &kind);
    if (!kind) return next(dev, ci, a, out);
    VkShaderModuleCreateInfo mine = *ci;
    mine.codeSize = bytes;
    mine.pCode = spv;
    VkResult r = next(dev, &mine, a, out);
    if (r != VK_SUCCESS) {
        LOG("the driver refused Clarity's shader (%d): using the game's own\n", r);
        return next(dev, ci, a, out);
    }
    log_replaced(kind, spv, bytes, "");
    return r;
}

// A pipeline whose fragment stage has no module carries the shader's SPIR-V inline, in a VkShaderModuleCreateInfo in
// the stage's pNext chain (VK_KHR_maintenance5 and graphics pipeline libraries). The same swap applies: the create
// infos and their stages are copied, and the copy's stage points at a copy of that VkShaderModuleCreateInfo with
// Clarity's code. Only a VkShaderModuleCreateInfo first in the chain is swapped (the rest of the chain is kept as is).
static VkResult VKAPI_CALL layer_CreateGraphicsPipelines(VkDevice dev, VkPipelineCache cache, uint32_t n,
                                                         const VkGraphicsPipelineCreateInfo *ci,
                                                         const VkAllocationCallbacks *a, VkPipeline *out) {
    lock_shared(&g_map_lock);
    DevEntry *e = dev_find(key_of(dev));
    PFN_vkCreateGraphicsPipelines next = e ? e->create_pipes : NULL;
    unlock_shared(&g_map_lock);
    if (!next) return VK_ERROR_INITIALIZATION_FAILED;
    if (!ci || !n || (g_preset < 0 && !g_dump)) return next(dev, cache, n, ci, a, out);

    VkGraphicsPipelineCreateInfo *infos = NULL;
    VkPipelineShaderStageCreateInfo *stages = NULL;
    VkShaderModuleCreateInfo *mods = NULL;
    int swapped = 0, kinds[8] = {0};
    const uint32_t *codes[8] = {0};
    size_t sizes[8] = {0};
    for (uint32_t i = 0; i < n; i++) {
        for (uint32_t j = 0; j < ci[i].stageCount && ci[i].pStages; j++) {
            const VkPipelineShaderStageCreateInfo *st = &ci[i].pStages[j];
            if (st->module || !(st->stage & VK_SHADER_STAGE_FRAGMENT_BIT)) continue;
            const VkBaseInStructure *p = (const VkBaseInStructure *)st->pNext;
            while (p && p->sType != VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO) p = p->pNext;
            if (!p) continue;
            const VkShaderModuleCreateInfo *m = (const VkShaderModuleCreateInfo *)p;
            int kind;
            size_t bytes;
            const uint32_t *spv = swap_code(m->pCode, m->codeSize, &bytes, &kind);
            if (!kind) continue;
            if ((const void *)m != st->pNext) {
                static int told;
                if (!told++) LOG("a pipeline's inline composite isn't first in its stage's chain: left as it is\n");
                continue;
            }
            if (!infos) {  // (the first swap: copy every create info and stage once)
                uint32_t total = 0;
                for (uint32_t k = 0; k < n; k++) total += ci[k].pStages ? ci[k].stageCount : 0;
                infos = malloc(n * sizeof *infos);
                stages = malloc((total ? total : 1) * sizeof *stages);
                mods = calloc(total ? total : 1, sizeof *mods);
                if (!infos || !stages || !mods) { free(infos); free(stages); free(mods); return next(dev, cache, n, ci, a, out); }
                memcpy(infos, ci, n * sizeof *infos);
                for (uint32_t k = 0, at = 0; k < n; k++) {
                    if (!ci[k].pStages) continue;
                    memcpy(stages + at, ci[k].pStages, ci[k].stageCount * sizeof *stages);
                    infos[k].pStages = stages + at;
                    at += ci[k].stageCount;
                }
            }
            size_t at = (size_t)(infos[i].pStages - stages) + j;
            mods[at] = *m;
            mods[at].pCode = spv;
            mods[at].codeSize = bytes;
            stages[at].pNext = &mods[at];
            if (swapped < 8) kinds[swapped] = kind, codes[swapped] = spv, sizes[swapped] = bytes;
            swapped++;
        }
    }
    if (!infos) return next(dev, cache, n, ci, a, out);
    VkResult r = next(dev, cache, n, infos, a, out);
    free(infos), free(stages), free(mods);
    if (r < 0) {  // (an error; a positive result, such as VK_PIPELINE_COMPILE_REQUIRED, goes back to the game as is)
        LOG("the driver refused a pipeline with Clarity (%d): using the game's own shader\n", r);
        return next(dev, cache, n, ci, a, out);
    }
    if (r != VK_SUCCESS) return r;
    for (int k = 0; k < swapped && k < 8; k++) log_replaced(kinds[k], codes[k], sizes[k], ", in a pipeline");
    return r;
}

// ------------------------------------------------------------------ Savage Wind: is its HDR shader drawing SDR?
//
// Savage Wind draws SDR with its HDR tone-mapping shader too: with its tone mapper off (0.7.1), and with Video > Bloom at
// anything but 0 or 100% (0.7.2). Clarity in its place must then draw as it does in the game's own composite. Which one
// it is can change while the game runs, without a new shader, so it is decided at each draw: the settings the game
// pushes for that shader say it (hdr.c, vk_hdr_params), except that "Vanilla" in HDR and any SDR push look the same,
// and then what the game shows decides: the swapchain's colour space, and in HDR10 which of its two ways of presenting
// it last used (with frame generation it shows its 8-bit SDR picture in HDR10).

enum { SHOWS_UNKNOWN, SHOWS_SDR, SHOWS_HDR, SHOWS_SDR_IN_HDR10 };
static int g_shows;

#define SW_HDR_FLOATS 20  // (VkHdrParams)

static int pushes_sdr(const float *v) {
    if (v[8] == -1.0f) return v[17] == 0.0f;  // tone mapper off: v[17] says whether highlights are kept (HDR)
    if (v[8] != 0.0f) return 0;               // RenoDX PsychoV: only in HDR
    int shows = __atomic_load_n(&g_shows, __ATOMIC_RELAXED);
    if (shows == SHOWS_SDR) return 1;
    // HDR10: an SDR push always has game white 1 and a bloom strength other than 1
    return shows == SHOWS_SDR_IN_HDR10 && v[0] == 1.0f && v[6] != 1.0f;
}

static VkResult VKAPI_CALL layer_CreateSwapchainKHR(VkDevice dev, const VkSwapchainCreateInfoKHR *ci,
                                                    const VkAllocationCallbacks *a, uint64_t *out) {
    lock_shared(&g_map_lock);
    DevEntry *e = dev_find(key_of(dev));
    PFN_vkCreateSwapchainKHR next = e ? e->create_swapchain : NULL;
    unlock_shared(&g_map_lock);
    if (!next) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult r = next(dev, ci, a, out);
    if (r != VK_SUCCESS || !ci) return r;
    int cs = ci->imageColorSpace;
    int hdr = cs == VK_COLOR_SPACE_HDR10_ST2084_EXT || cs == VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT ||
              cs == VK_COLOR_SPACE_HDR10_HLG_EXT;
    int was = __atomic_load_n(&g_shows, __ATOMIC_RELAXED), now = !hdr ? SHOWS_SDR : was > SHOWS_SDR ? was : SHOWS_HDR;
    __atomic_store_n(&g_shows, now, __ATOMIC_RELAXED);
    if ((was > SHOWS_SDR) != hdr || !was) LOG("the game's output: %s\n", hdr ? "HDR" : "SDR");
    return r;
}

// Called for every push of the game, many each frame: no lock (a device's entry is there before its first command
// buffer, and stays until the device is destroyed).
static void VKAPI_CALL layer_CmdPushConstants(VkCommandBuffer cb, uint64_t layout, VkFlags stages, uint32_t off,
                                              uint32_t size, const void *data) {
    DevEntry *e = dev_find(key_of(cb));
    if (!e || !e->push_constants) return;
    const float *v = data;
    if (stages == VK_SHADER_STAGE_FRAGMENT_BIT && !off && v) {
        if (size == SW_HDR_FLOATS * sizeof *v) {
            // (only Savage Wind's tone-mapping pushes 80 bytes to a fragment shader; its last two are unused and 0)
            if (v[18] == 0.0f && v[19] == 0.0f && !__atomic_load_n(&g_hdr_replaced, __ATOMIC_RELAXED)) {
                static int told;  // (recognised but not replaced: the log already says why)
                if (!__atomic_load_n(&g_hdr_known, __ATOMIC_RELAXED) && !__atomic_exchange_n(&told, 1, __ATOMIC_RELAXED))
                    LOG("Savage Wind draws with its HDR tone-mapping, which this Clear Skies doesn't recognise: the look "
                        "doesn't show there\n");
            } else if (v[18] == 0.0f && v[19] == 0.0f && pushes_sdr(v)) {
                float mine[SW_HDR_FLOATS];
                memcpy(mine, v, sizeof mine);
                mine[18] = 1.0f;  // (clarity_shader.h, hdr_sdr())
                static int told;
                if (!__atomic_exchange_n(&told, 1, __ATOMIC_RELAXED))
                    LOG("Savage Wind draws SDR with its HDR tone-mapping: Clarity draws its SDR picture there\n");
                e->push_constants(cb, layout, stages, off, size, mine);
                return;
            }
        } else if (__atomic_load_n(&g_shows, __ATOMIC_RELAXED) > SHOWS_SDR) {
            // device.c, HDR10 only: hdr_game_write pushes peak, game white, HUD white, peak (in nits) for the float
            // picture; hdr_write pushes its white and a 0 or 1 for the 8-bit one.
            if (size == 16 && v[0] >= 80.0f && v[1] >= 80.0f && v[2] >= 80.0f && v[3] == v[0])
                __atomic_store_n(&g_shows, SHOWS_HDR, __ATOMIC_RELAXED);
            else if (size == 8 && v[0] >= 80.0f && (v[1] == 0.0f || v[1] == 1.0f))
                __atomic_store_n(&g_shows, SHOWS_SDR_IN_HDR10, __ATOMIC_RELAXED);
        }
    }
    e->push_constants(cb, layout, stages, off, size, data);
}

// These two only where they are needed (Savage Wind with a preset), and only when the next layer or driver has them.
static PFN_vkVoidFunction sdr_function(const char *name, PFN_vkVoidFunction next) {
    if (!next || g_preset < 0 || g_game != &k_games[0]) return next;
    if (!strcmp(name, "vkCreateSwapchainKHR")) return (PFN_vkVoidFunction)layer_CreateSwapchainKHR;
    if (!strcmp(name, "vkCmdPushConstants")) return (PFN_vkVoidFunction)layer_CmdPushConstants;
    return next;
}

// ------------------------------------------------------------------ entry points
//
// The loader calls the exported functions; the layer hands out its own static copies, so that on Linux a call never
// resolves to the Vulkan loader's functions of the same name (already loaded into the game).

static PFN_vkVoidFunction own_function(const char *name);

static PFN_vkVoidFunction VKAPI_CALL layer_GetDeviceProcAddr(VkDevice dev, const char *name) {
    if (!name) return NULL;
    if (!strcmp(name, "vkGetDeviceProcAddr") || !strcmp(name, "vkCreateShaderModule") ||
        !strcmp(name, "vkCreateGraphicsPipelines") || !strcmp(name, "vkDestroyDevice"))
        return own_function(name);
    lock_shared(&g_map_lock);
    DevEntry *e = dev ? dev_find(key_of(dev)) : NULL;
    PFN_vkGetDeviceProcAddr next = e ? e->gdpa : NULL;
    unlock_shared(&g_map_lock);
    return next ? sdr_function(name, next(dev, name)) : NULL;
}

static PFN_vkVoidFunction VKAPI_CALL layer_GetInstanceProcAddr(VkInstance inst, const char *name) {
    if (!name) return NULL;
    PFN_vkVoidFunction own = own_function(name);
    if (own) return own;
    if (!inst) return NULL;
    lock_shared(&g_map_lock);
    InstEntry *e = inst_find(key_of(inst));
    PFN_vkGetInstanceProcAddr next = e ? e->gipa : NULL;
    unlock_shared(&g_map_lock);
    return next ? sdr_function(name, next(inst, name)) : NULL;
}

static PFN_vkVoidFunction own_function(const char *name) {
    if (!strcmp(name, "vkGetInstanceProcAddr")) return (PFN_vkVoidFunction)layer_GetInstanceProcAddr;
    if (!strcmp(name, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)layer_GetDeviceProcAddr;
    if (!strcmp(name, "vkCreateInstance")) return (PFN_vkVoidFunction)layer_CreateInstance;
    if (!strcmp(name, "vkDestroyInstance")) return (PFN_vkVoidFunction)layer_DestroyInstance;
    if (!strcmp(name, "vkCreateDevice")) return (PFN_vkVoidFunction)layer_CreateDevice;
    if (!strcmp(name, "vkDestroyDevice")) return (PFN_vkVoidFunction)layer_DestroyDevice;
    if (!strcmp(name, "vkCreateShaderModule")) return (PFN_vkVoidFunction)layer_CreateShaderModule;
    if (!strcmp(name, "vkCreateGraphicsPipelines")) return (PFN_vkVoidFunction)layer_CreateGraphicsPipelines;
    return NULL;
}

EXPORT PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice dev, const char *name) {
    return layer_GetDeviceProcAddr(dev, name);
}

EXPORT PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance inst, const char *name) {
    return layer_GetInstanceProcAddr(inst, name);
}

EXPORT VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface *v) {
    if (!v || v->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT) return VK_ERROR_INITIALIZATION_FAILED;
    if (v->loaderLayerInterfaceVersion > 2) v->loaderLayerInterfaceVersion = 2;
    v->pfnGetInstanceProcAddr = layer_GetInstanceProcAddr;
    v->pfnGetDeviceProcAddr = layer_GetDeviceProcAddr;
    v->pfnGetPhysicalDeviceProcAddr = NULL;
    return VK_SUCCESS;
}
