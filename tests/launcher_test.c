// Clear Skies: a test of ClearSkies.exe on Windows (or Wine), without a game, Vulkan or a graphics card.
//
//   launcher_test.exe <folder with ClearSkies.exe and clearskies_layer.dll> <empty folder to work in>
//
// It copies Clear Skies into the work folder, and itself as savagewind.exe: a FAKE game, not Savage Wind, that writes
// down how it was started and then loads the layer the way the Vulkan loader does, or doesn't. Checked: what
// clearskies.log says either way, that the launcher ends once the layer is loaded, that it speaks up only after a game
// that never loaded it has ended, and what it does when it runs as administrator (a different half of the checks runs
// then: "elevated" below). It presses the launcher's own buttons, so it needs a desktop.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/vk_min.h"

#define ID_PLAY 103  // (src/launcher.c)

static int elevated(void) {  // as the Vulkan loader sees it: high integrity
    HANDLE t;
    union { TOKEN_MANDATORY_LABEL label; BYTE room[128]; } b;
    DWORD n;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) return 0;
    int high = GetTokenInformation(t, TokenIntegrityLevel, &b, sizeof b, &n) &&
               *GetSidSubAuthority(b.label.Label.Sid, *GetSidSubAuthorityCount(b.label.Label.Sid) - 1u) >= SECURITY_MANDATORY_HIGH_RID;
    CloseHandle(t);
    return high;
}

// ------------------------------------------------------------------ the fake game

static void *k_dispatch;  // (what a Vulkan handle points at)
static void *g_instance = &k_dispatch;

static VkResult VKAPI_CALL fake_create_instance(const VkInstanceCreateInfo *ci, const VkAllocationCallbacks *a, VkInstance *out) {
    (void)ci; (void)a;
    *out = (VkInstance)&g_instance;
    return VK_SUCCESS;
}
static PFN_vkVoidFunction VKAPI_CALL fake_gipa(VkInstance i, const char *name) {
    (void)i;
    return strcmp(name, "vkCreateInstance") ? NULL : (PFN_vkVoidFunction)fake_create_instance;
}

static int load_layer(void) {  // the Vulkan loader's part: find the DLL in VK_ADD_LAYER_PATH and call through it
    char dir[MAX_PATH], dll[MAX_PATH + 32];
    if (!GetEnvironmentVariableA("VK_ADD_LAYER_PATH", dir, sizeof dir)) return 0;
    snprintf(dll, sizeof dll, "%s\\clearskies_layer.dll", dir);
    HMODULE m = LoadLibraryA(dll);
    typedef VkResult (VKAPI_PTR *PFN_negotiate)(VkNegotiateLayerInterface *);
    PFN_negotiate negotiate = m ? (PFN_negotiate)(void *)GetProcAddress(m, "vkNegotiateLoaderLayerInterfaceVersion") : NULL;
    VkNegotiateLayerInterface v = {.sType = LAYER_NEGOTIATE_INTERFACE_STRUCT, .loaderLayerInterfaceVersion = 2};
    if (!negotiate || negotiate(&v)) return 0;
    VkLayerInstanceLink next = {.pfnNextGetInstanceProcAddr = fake_gipa};
    VkLayerInstanceCreateInfo link = {.sType = VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO, .function = VK_LAYER_LINK_INFO};
    link.u.pLayerInfo = &next;
    struct { VkStructureType sType; const void *pNext; void *rest[8]; } ci = {.sType = 1, .pNext = &link};
    VkInstance inst = NULL;
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)(void *)v.pfnGetInstanceProcAddr(NULL, "vkCreateInstance");
    return create && !create((const VkInstanceCreateInfo *)&ci, NULL, &inst);
}

static int fake_game(const char *self, int argc, char **argv) {  // savagewind.exe load|noload|again [ms]
    char path[MAX_PATH + 16], layers[512] = "", event[128] = "";
    const char *what = argc > 1 ? argv[1] : "noload";
    if (!strcmp(what, "again")) {  // as Savage Wind restarts itself: a new process, and this one ends
        char cmd[MAX_PATH + 32];
        snprintf(cmd, sizeof cmd, "\"%s\" load 4000", self);
        STARTUPINFOA si = {.cb = sizeof si};
        PROCESS_INFORMATION pi;
        return CreateProcessA(self, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi) ? 0 : 1;
    }
    GetEnvironmentVariableA("VK_INSTANCE_LAYERS", layers, sizeof layers);
    GetEnvironmentVariableA("CLEARSKIES_LOADED_EVENT", event, sizeof event);
    int loaded = !strcmp(what, "load") && load_layer();
    snprintf(path, sizeof path, "%s.txt", self);
    FILE *f = fopen(path, "w");
    if (f) {
        fprintf(f, "elevated=%d layer_on=%d event=%d loaded=%d\n", elevated(), strstr(layers, "CLEARSKIES") != NULL, event[0] != 0, loaded);
        fclose(f);
    }
    Sleep(argc > 2 ? (DWORD)atoi(argv[2]) : 0);
    return 0;
}

// ------------------------------------------------------------------ the test

static char g_cs[MAX_PATH], g_log[MAX_PATH], g_game[MAX_PATH], g_note[MAX_PATH + 8], g_text[8192];
static int g_failed;

static const char *read_file(const char *path) {
    g_text[0] = 0;
    FILE *f = fopen(path, "r");
    if (f) { g_text[fread(g_text, 1, sizeof g_text - 1, f)] = 0; fclose(f); }
    return g_text;
}

static void check(const char *what, int ok) {
    printf("%-78s %s\n", what, ok ? "ok" : "FAIL");
    fflush(stdout);
    if (!ok) { g_failed++; printf("  the log:\n%s\n", read_file(g_log)); printf("  the game: %s\n", read_file(g_note)); }
}

static HANDLE run(const char *args) {  // ClearSkies.exe, with an older run's log already there
    FILE *f = fopen(g_log, "w");
    if (f) { fputs("an older run: Clear Skies loaded into something\n", f); fclose(f); }
    DeleteFileA(g_note);
    char exe[MAX_PATH + 32], cmd[1024];
    snprintf(exe, sizeof exe, "%s\\ClearSkies.exe", g_cs);
    snprintf(cmd, sizeof cmd, "\"%s\" --game \"%s\" %s", exe, g_game, args);
    STARTUPINFOA si = {.cb = sizeof si};
    PROCESS_INFORMATION pi;
    if (!CreateProcessA(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { printf("can't start %s (%lu)\n", exe, GetLastError()); exit(1); }
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

static int ended(HANDLE p, DWORD ms) { return WaitForSingleObject(p, ms) == WAIT_OBJECT_0; }

static const char *game_note(void) {  // what the fake game wrote, once it has
    for (int i = 0; i < 100 && !read_file(g_note)[0]; i++) Sleep(100);
    return g_text;
}

static HWND find(const char *cls, int ms) {
    HWND w = NULL;
    for (int t = 0; t <= ms && !(w = FindWindowA(cls, "Clear Skies")); t += 100) Sleep(100);
    return w;
}
static HWND message(int ms) { return find("#32770", ms); }  // a message box

static int says(HWND box, const char *text) {
    char t[2048] = "";
    for (HWND c = NULL; (c = FindWindowExA(box, c, "Static", NULL));) {
        SendMessageA(c, WM_GETTEXT, sizeof t, (LPARAM)t);
        if (strstr(t, text)) return 1;
    }
    printf("  the message: %s\n", t);
    return 0;
}

static int press_play(void) {
    HWND w = find("ClearSkiesLauncher", 10000);
    if (w) PostMessageA(w, WM_COMMAND, ID_PLAY, 0);
    return w != NULL;
}

static int copy(const char *from, const char *name, const char *to) {
    char a[MAX_PATH * 2], b[MAX_PATH * 2];
    snprintf(a, sizeof a, "%s\\%s", from, name);
    snprintf(b, sizeof b, "%s\\%s", to, name);
    return CopyFileA(a, b, FALSE);
}

int main(int argc, char **argv) {
    char self[MAX_PATH];
    GetModuleFileNameA(NULL, self, sizeof self);
    if (strstr(self, "savagewind.exe")) return fake_game(self, argc, argv);
    if (argc < 3) { printf("usage: launcher_test <Clear Skies' folder> <work folder>\n"); return 2; }

    char work[MAX_PATH], p[MAX_PATH + 64];
    GetFullPathNameA(argv[2], sizeof work, work, NULL);
    CreateDirectoryA(work, NULL);
    snprintf(g_cs, sizeof g_cs, "%.200s\\cs", work);
    CreateDirectoryA(g_cs, NULL);
    snprintf(g_log, sizeof g_log, "%.220s\\clearskies.log", g_cs);
    snprintf(g_game, sizeof g_game, "%.200s\\savagewind.exe", work);
    snprintf(g_note, sizeof g_note, "%s.txt", g_game);
    if (!copy(argv[1], "ClearSkies.exe", g_cs) || !copy(argv[1], "clearskies_layer.dll", g_cs) ||
        !copy(argv[1], "VkLayer_clearskies.json", g_cs) || !copy(argv[1], "clearskies.ini", g_cs) || !CopyFileA(self, g_game, FALSE)) {
        printf("can't copy Clear Skies to %s\n", work);
        return 1;
    }
    snprintf(p, sizeof p, "%s\\libshaderc_shared.dll", g_cs);  // (only its being there is looked at)
    FILE *f = fopen(p, "w");
    if (f) fclose(f);
    SetEnvironmentVariableA("SAVAGEWIND_DATA_ROOT", work);  // (no question about a game that isn't set up)

    int admin = elevated();
    HANDLE h;
    HWND box;
    printf("this test runs %s\n", admin ? "as administrator" : "without administrator rights");

    h = run("--as-admin --play -- load");
    check("--play: ends by itself", ended(h, 20000));
    check("--play: the game got the layer and loaded it", strstr(game_note(), "layer_on=1 event=0 loaded=1") != NULL);
    check("--play: the log is the layer's", strstr(read_file(g_log), "Clear Skies loaded into") && !strstr(g_text, "hasn't loaded") && !strstr(g_text, "older run"));

    h = run("--as-admin --play -- noload");
    check("--play, layer not loaded: ends by itself", ended(h, 20000));
    game_note();
    check("--play, layer not loaded: the log says so", strstr(read_file(g_log), "hasn't loaded Clear Skies yet") && !strstr(g_text, "older run"));
    check(admin ? "... and that administrator rights are why" : "... and nothing about administrator rights",
          (strstr(g_text, "run as administrator") != NULL) == admin);

    if (!admin) {
        h = run("-- load 8000");
        check("window: opens, and Play works", press_play());
        check("window: ends once the layer is loaded, with the game still running", ended(h, 6000));
        check("window: the game was told where to report", strstr(game_note(), "event=1 loaded=1") != NULL);
        Sleep(6000);

        h = run("-- again");
        press_play();
        check("the game restarts itself: the launcher still hears of the layer", ended(h, 15000) && !message(0));
        check("... from the second start", strstr(game_note(), "loaded=1") != NULL);
        Sleep(4000);

        h = run("-- noload 1000");
        press_play();
        check("the game closes at once: no message", ended(h, 15000));

        h = run("-- noload 33000");
        press_play();
        check("layer never loaded: no message while the game runs", !message(28000) && !ended(h, 0));
        box = message(20000);
        check("layer never loaded: says so after the game", box && says(box, "never loaded Clear Skies"));
        if (box) PostMessageA(box, WM_CLOSE, 0, 0);
        check("... and ends", ended(h, 10000));
    } else {
        // Whether the desktop itself has normal rights decides what can be done about it
        DWORD pid = 0;
        if (GetShellWindow()) GetWindowThreadProcessId(GetShellWindow(), &pid);
        printf("desktop: %s\n", pid ? "there" : "none");
        h = run("--play -- load");
        check("as administrator, --play: ends without asking anything", ended(h, 20000));
        int normal = strstr(game_note(), "elevated=0") != NULL;
        if (normal) check("... the game runs without administrator rights and loads the layer", strstr(g_text, "loaded=1") != NULL);
        else {
            h = run("--play -- noload");
            ended(h, 20000);
            game_note();
            check("... it couldn't be avoided, and the log says why", strstr(read_file(g_log), "desktop itself seems to run as administrator") ||
                                                                          strstr(g_text, "didn't work (error"));
        }
        h = run("-- load");
        box = message(10000);
        check("as administrator, the window: says so first", box && says(box, "running as administrator"));
        if (box) PostMessageA(box, WM_COMMAND, normal ? IDNO : IDOK, 0);
        check("... and opens after that", press_play());
        check("... and ends after Play", ended(h, 15000));
        h = run("--as-admin -- load");
        check("--as-admin: the window opens without a message", press_play() && !message(0));
        check("... and ends after Play", ended(h, 15000));
    }
    printf(g_failed ? "%d check(s) failed\n" : "all launcher checks ok\n", g_failed);
    return g_failed != 0;
}
