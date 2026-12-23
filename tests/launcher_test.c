// Clear Skies: a test of ClearSkies.exe on Windows (or Wine), without a game, Vulkan or a graphics card.
//
//   launcher_test.exe <folder with ClearSkies.exe and clearskies_layer.dll> <empty folder to work in>
//
// It copies Clear Skies into the work folder, and itself as savagewind.exe: a FAKE game, not Savage Wind, that writes
// down how it was started and then loads the layer the way the Vulkan loader does, or doesn't. Checked: what
// clearskies.log says either way, that the launcher ends once the layer is loaded, that it speaks up only after a game
// that never loaded it has ended, that settings survive an update and a first start makes them, that the game gets its
// arguments exactly as given, a folder name outside the PC's code page, and what it does when it runs as administrator
// (a different half of the checks runs then: "admin" below). It presses the launcher's own buttons, so it needs a desktop.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/vk_min.h"

enum { ID_GAME = 101, ID_PLAY = 103, ID_G_SW = 106, ID_G_TOTK };  // (src/launcher.c)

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
    wchar_t dir[MAX_PATH], dll[MAX_PATH + 32];
    if (!GetEnvironmentVariableW(L"VK_ADD_LAYER_PATH", dir, MAX_PATH)) return 0;
    swprintf(dll, MAX_PATH + 32, L"%ls\\clearskies_layer.dll", dir);
    HMODULE m = LoadLibraryW(dll);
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

static int fake_game(const wchar_t *self, int argc, wchar_t **argv) {  // savagewind.exe load|noload|again [ms] [more...]
    wchar_t path[MAX_PATH + 16];
    char layers[512] = "", event[128] = "";
    const wchar_t *what = argc > 1 ? argv[1] : L"noload";
    if (!wcscmp(what, L"again")) {  // as Savage Wind restarts itself: a new process, and this one ends
        wchar_t cmd[MAX_PATH + 32];
        swprintf(cmd, MAX_PATH + 32, L"\"%ls\" load 4000", self);
        STARTUPINFOW si = {.cb = sizeof si};
        PROCESS_INFORMATION pi;
        return CreateProcessW(self, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi) ? 0 : 1;
    }
    GetEnvironmentVariableA("VK_INSTANCE_LAYERS", layers, sizeof layers);
    GetEnvironmentVariableA("CLEARSKIES_LOADED_EVENT", event, sizeof event);
    int loaded = !wcscmp(what, L"load") && load_layer();
    swprintf(path, MAX_PATH + 16, L"%ls.txt", self);
    FILE *f = _wfopen(path, L"wb");
    if (f) {
        fprintf(f, "elevated=%d layer_on=%d event=%d loaded=%d\n", elevated(), strstr(layers, "CLEARSKIES") != NULL, event[0] != 0, loaded);
        for (int i = 3; i < argc && i < 12; i++) {
            char u[2048];
            WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, u, sizeof u, NULL, NULL);
            fprintf(f, "[%s]", u);
        }
        fprintf(f, "\n%d arguments, the last is %ls\n", argc - 1, argc > 1 ? argv[argc - 1] : L"");
        fclose(f);
    }
    Sleep(argc > 2 ? (DWORD)_wtoi(argv[2]) : 0);
    return 0;
}

// ------------------------------------------------------------------ the test

static wchar_t g_cs[MAX_PATH], g_log[MAX_PATH], g_ini[MAX_PATH], g_game[MAX_PATH], g_note[MAX_PATH + 8];
static char g_text[16384];
static int g_failed;

static const char *read_file(const wchar_t *path) {
    g_text[0] = 0;
    FILE *f = _wfopen(path, L"r");
    if (f) { g_text[fread(g_text, 1, sizeof g_text - 1, f)] = 0; fclose(f); }
    return g_text;
}

static int setting(const wchar_t *section, const wchar_t *key, const wchar_t *wanted) {  // in clearskies.ini
    wchar_t v[512];
    GetPrivateProfileStringW(section, key, L"", v, 512, g_ini);
    return !wcscmp(v, wanted);
}

static void check(const char *what, int ok) {
    printf("%-78s %s\n", what, ok ? "ok" : "FAIL");
    fflush(stdout);
    if (!ok) { g_failed++; printf("  the log:\n%s\n", read_file(g_log)); printf("  the game: %s\n", read_file(g_note)); }
}

static void write_file(const wchar_t *path, const char *text) {
    FILE *f = _wfopen(path, L"wb");
    if (f) { fputs(text, f); fclose(f); }
}

static HANDLE start(const wchar_t *args) {  // ClearSkies.exe, with an older run's log already there
    write_file(g_log, "an older run: Clear Skies loaded into something\n");
    DeleteFileW(g_note);
    wchar_t exe[MAX_PATH + 32];
    static wchar_t cmd[32768];
    swprintf(exe, MAX_PATH + 32, L"%ls\\ClearSkies.exe", g_cs);
    swprintf(cmd, 32768, L"\"%ls\" %ls", exe, args);
    STARTUPINFOW si = {.cb = sizeof si};
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { printf("can't start ClearSkies.exe (%lu)\n", GetLastError()); exit(1); }
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

static HANDLE run(const wchar_t *args) {  // ... told where the game is
    static wchar_t all[32000];
    swprintf(all, 32000, L"--game \"%ls\" %ls", g_game, args);
    return start(all);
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

static int gone(HWND box, int ms) {
    for (int t = 0; t < ms && IsWindow(box); t += 100) Sleep(100);
    return !IsWindow(box);
}

// Presses a message's button: "No" when it asks something, else its only one. That one has to be looked up: on Windows
// it has Cancel's number, and IDOK does nothing. IDOK is sent first there and what it did printed, as the proof.
static int answer(HWND box) {
    HWND button = GetDlgItem(box, IDNO);
    int asks = button != NULL;
    if (!button) button = FindWindowExA(box, NULL, "Button", NULL);
    int id = button ? GetDlgCtrlID(button) : 0;
    char t[64] = "";
    if (button) GetWindowTextA(button, t, sizeof t);
    printf("  its button: \"%s\", number %d (IDOK is %d, IDCANCEL %d, IDNO %d)\n", t, id, IDOK, IDCANCEL, IDNO);
    if (!asks) {
        PostMessageA(box, WM_COMMAND, IDOK, 0);
        int closed = gone(box, 3000);
        printf("  after IDOK: %s\n", closed ? "closed" : "still open after 3 seconds");
        if (closed) return 1;
    }
    PostMessageA(box, WM_COMMAND, (WPARAM)id, (LPARAM)button);
    int closed = gone(box, 10000);
    printf("  after its own number: %s\n", closed ? "closed" : "still open after 10 seconds");
    return closed;
}

static int press_play(void) {
    HWND w = find("ClearSkiesLauncher", 10000);
    if (w) PostMessageA(w, WM_COMMAND, ID_PLAY, 0);
    return w != NULL;
}

static void game_box(HWND w, int game, const wchar_t *path) {  // chooses the game and types a path (NULL: leaves it)
    SendMessageA(w, WM_COMMAND, (WPARAM)game, 0);
    if (path) SendMessageW(GetDlgItem(w, ID_GAME), WM_SETTEXT, 0, (LPARAM)path);
}

// Play, where no message may come up; one that does is closed, so that the launcher ends
static int plays_quietly(HANDLE h) {
    press_play();
    for (int t = 0; t < 15000 && !ended(h, 100); t += 100) {
        HWND box = message(0);
        if (!box) continue;
        says(box, "(none was expected)");
        answer(box);
        TerminateProcess(h, 1);
        return 0;
    }
    return ended(h, 0);
}

// Every file of the download, whatever is in it: as an update unzipped over the old folder
static int copy_download(const wchar_t *from) {
    wchar_t a[MAX_PATH * 2], b[MAX_PATH * 2];
    WIN32_FIND_DATAW d;
    swprintf(a, MAX_PATH * 2, L"%ls\\*", from);
    HANDLE f = FindFirstFileW(a, &d);
    int ok = f != INVALID_HANDLE_VALUE;
    while (ok) {
        swprintf(a, MAX_PATH * 2, L"%ls\\%ls", from, d.cFileName);
        swprintf(b, MAX_PATH * 2, L"%ls\\%ls", g_cs, d.cFileName);
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !CopyFileW(a, b, FALSE)) ok = 0;
        if (ok && !FindNextFileW(f, &d)) break;
    }
    if (f != INVALID_HANDLE_VALUE) FindClose(f);
    return ok;
}

// Clear Skies as the download has it, and the fake game, in this folder
static int set_up(const wchar_t *from, const wchar_t *self, const wchar_t *work) {
    wchar_t p[MAX_PATH + 64];
    CreateDirectoryW(work, NULL);
    swprintf(g_cs, MAX_PATH, L"%.200ls\\cs", work);
    CreateDirectoryW(g_cs, NULL);
    swprintf(g_log, MAX_PATH, L"%.220ls\\clearskies.log", g_cs);
    swprintf(g_ini, MAX_PATH, L"%.220ls\\clearskies.ini", g_cs);
    swprintf(g_game, MAX_PATH, L"%.200ls\\savagewind.exe", work);
    swprintf(g_note, MAX_PATH + 8, L"%ls.txt", g_game);
    if (!copy_download(from) || !CopyFileW(self, g_game, FALSE)) {
        printf("can't copy Clear Skies\n");
        return 0;
    }
    swprintf(p, MAX_PATH + 64, L"%ls\\libshaderc_shared.dll", g_cs);  // (only its being there is looked at)
    if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) write_file(p, "");
    SetEnvironmentVariableW(L"SAVAGEWIND_DATA_ROOT", work);  // (no question about a game that isn't set up)
    return 1;
}

int wmain(int argc, wchar_t **argv) {
    wchar_t self[MAX_PATH], work[MAX_PATH], p[MAX_PATH + 64];
    GetModuleFileNameW(NULL, self, MAX_PATH);
    if (wcsstr(self, L"savagewind.exe")) return fake_game(self, argc, argv);
    if (argc < 3) { printf("usage: launcher_test <Clear Skies' folder> <work folder>\n"); return 2; }
    GetFullPathNameW(argv[2], MAX_PATH, work, NULL);
    if (!set_up(argv[1], self, work)) return 1;
    DeleteFileW(g_ini);

    int admin = elevated();
    HANDLE h;
    HWND box;
    printf("this test runs %s\n", admin ? "as administrator" : "without administrator rights");

    // Settings: made on the first start, and kept by an update (the download's files copied over the old folder)
    h = run(L"--as-admin --play -- noload");
    check("first start: makes clearskies.ini with the list of settings", ended(h, 20000) && strstr(read_file(g_ini), "bloomFactor") &&
          setting(L"clarity", L"preset", L"serfrost") && setting(L"launcher", L"game", g_game));
    game_note();
    write_file(g_ini, "[clarity]\r\npreset = filmic\r\nbloomFactor = 0.25\r\n");  // (somebody's settings)
    if (!set_up(argv[1], self, work)) return 1;
    h = run(L"--as-admin --play -- noload");
    check("an update keeps the settings", ended(h, 20000) && setting(L"clarity", L"preset", L"filmic") && setting(L"clarity", L"bloomFactor", L"0.25"));
    game_note();
    h = start(L"--as-admin --play -- noload");
    check("... and the game's place", ended(h, 20000) && strstr(game_note(), "layer_on=1"));

    // The game's arguments, as Windows programs read them
    h = run(L"--as-admin --play -- noload 0 \"a b\" \"C:\\my dir\\\\\" \"say \\\"hi\\\"\" \"\" C:\\x\\ \"q\\\\\\\"\" last");
    check("the game's arguments arrive as they were given",
          ended(h, 20000) && strstr(game_note(), "[a b][C:\\my dir\\][say \"hi\"][][C:\\x\\][q\\\"][last]"));
    static wchar_t many[12000];
    wcscpy(many, L"--as-admin --play -- noload 0");
    int count = 3;  // (noload, 0 and end)
    for (size_t n = wcslen(many); n < 11000; n += 11, count++) wcscpy(many + n, L" 0123456789");
    wcscat(many, L" end");
    char all[64];
    snprintf(all, sizeof all, "\n%d arguments, the last is end\n", count);
    h = run(many);
    check("... many of them too, to the last one", ended(h, 20000) && strstr(game_note(), all));

    // A folder with a name no single code page has: Russian and Japanese
    wchar_t home[MAX_PATH];
    wcscpy(home, work);
    swprintf(p, MAX_PATH, L"%.200ls\\\x0418\x0433\x0440\x044b \x65e5\x672c", work);
    if (!set_up(argv[1], self, p)) return 1;
    DeleteFileW(g_ini);
    wcscat(p, L"\\\x0433");  // (the game in a folder of its own there, where Clear Skies doesn't look by itself)
    CreateDirectoryW(p, NULL);
    swprintf(g_game, MAX_PATH, L"%.200ls\\savagewind.exe", p);
    swprintf(g_note, MAX_PATH + 8, L"%ls.txt", g_game);
    CopyFileW(self, g_game, FALSE);
    h = run(L"--as-admin --preset filmic --play -- load");
    check("a folder outside the code page: the layer loads", ended(h, 20000) && strstr(game_note(), "loaded=1"));
    check("... and reads its settings and writes its log there", strstr(read_file(g_log), "preset: filmic") &&
          strstr(g_text, "\xd0\x98\xd0\xb3\xd1\x80\xd1\x8b \xe6\x97\xa5\xe6\x9c\xac\\\xd0\xb3\\savagewind.exe"));
    h = start(L"--as-admin --play -- load");
    check("... and the game's place is remembered", ended(h, 20000) && strstr(game_note(), "loaded=1"));
    if (!set_up(argv[1], self, home)) return 1;

    // A folder name that looks like an escaped letter (the game in it, and only there where this checks)
    swprintf(p, MAX_PATH, L"%.200ls\\100%%u0041bc", home);
    CreateDirectoryW(p, NULL);
    swprintf(g_game, MAX_PATH, L"%.200ls\\savagewind.exe", p);
    swprintf(g_note, MAX_PATH + 8, L"%ls.txt", g_game);
    CopyFileW(self, g_game, FALSE);
    h = run(L"--as-admin --play -- noload");
    ended(h, 20000);
    game_note();
    h = start(L"--as-admin --play -- noload");
    check("a folder with %u0041 in its name: the game's place is remembered", ended(h, 20000) && strstr(game_note(), "layer_on=1"));
    DeleteFileW(g_ini);
    WritePrivateProfileStringW(L"launcher", L"game", g_game, g_ini);  // (as 0.3.0 saved it)
    h = start(L"--as-admin --play -- noload");
    check("... and read from an older version's settings", ended(h, 20000) && strstr(game_note(), "layer_on=1"));
    if (!set_up(argv[1], self, home)) return 1;

    // clearskies.ini saved as UTF-16
    const wchar_t *text = L"\xfeff[clarity]\r\npreset = cobalt\r\nbloomFactor = 0.25\r\n";
    FILE *u = _wfopen(g_ini, L"wb");
    if (u) { fwrite(text, 2, wcslen(text), u); fclose(u); }
    h = run(L"--as-admin --play -- load");
    check("clearskies.ini saved as UTF-16: the layer reads it too", ended(h, 20000) && strstr(game_note(), "loaded=1") &&
          strstr(read_file(g_log), "preset: cobalt") && strstr(g_text, "with settings changed"));

    // Settings that can't be saved: the choice counts for this start, and only the window says something
    wchar_t kept[MAX_PATH + 32], temp[MAX_PATH];
    wcscpy(kept, g_log);
    GetTempPathW(MAX_PATH, temp);
    swprintf(temp + wcslen(temp), 32, L"ClearSkies\\clearskies.log");
    write_file(g_ini, "[clarity]\r\npreset = filmic\r\nbloomFactor = 0.25\r\n");
    SetFileAttributesW(g_ini, FILE_ATTRIBUTE_READONLY);
    h = run(L"--as-admin --preset bruz --play -- load");
    check("settings can't be saved, --play: starts without asking", ended(h, 20000) && strstr(game_note(), "loaded=1"));
    wcscpy(g_log, temp);
    check("... with the chosen look and the other settings", strstr(read_file(g_log), "preset: bruz") && strstr(g_text, "with settings changed"));
    check("... and the finished log says that it couldn't save", strstr(g_text, "loaded into") && strstr(g_text, "can't save choices"));
    wcscpy(g_log, kept);
    h = run(L"--as-admin --preset cobalt -- load 1000");
    int pressed = press_play();
    box = message(10000);
    check("settings can't be saved, the window: says so after Play", pressed && box && says(box, "can't save your choices") && answer(box));
    check("... and starts the game", ended(h, 15000) && strstr(game_note(), "loaded=1"));
    wcscpy(g_log, temp);
    check("... with the chosen look", strstr(read_file(g_log), "preset: cobalt") != NULL);
    wcscpy(g_log, kept);
    check("... and the saved settings are as they were", setting(L"clarity", L"preset", L"filmic"));
    SetFileAttributesW(g_ini, FILE_ATTRIBUTE_NORMAL);

    // clearskies.ini only in use for a moment: the next choice goes into it again
    h = run(L"--as-admin --preset bruz -- load 1000");
    HWND w = find("ClearSkiesLauncher", 10000);
    HANDLE busy = CreateFileW(g_ini, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    game_box(w, ID_G_TOTK, L"");
    press_play();  // (no path: it says so and stays open)
    box = message(10000);
    int told = box && says(box, "can't save your choices") && answer(box);
    box = message(10000);
    check("settings in use by another program: says so", busy != INVALID_HANDLE_VALUE && told && box && says(box, "Choose it first") && answer(box));
    if (busy != INVALID_HANDLE_VALUE) CloseHandle(busy);
    game_box(w, ID_G_SW, NULL);
    check("... and once they're free again, Play saves without a message", plays_quietly(h) && strstr(game_note(), "loaded=1") &&
          setting(L"clarity", L"preset", L"bruz") && setting(L"clarity", L"bloomFactor", L"0.25"));
    check("... with the log in its own place, and nothing about saving", strstr(read_file(g_log), "preset: bruz") && !strstr(g_text, "can't save"));

    // Paths as people paste them
    wchar_t typed[MAX_PATH + 16];
    h = start(L"--as-admin -- load 1000");
    w = find("ClearSkiesLauncher", 10000);
    swprintf(typed, MAX_PATH + 16, L"\"%ls\"", g_game);
    game_box(w, ID_G_SW, typed);
    check("a path pasted with quotes: starts the game, no message", plays_quietly(h) && strstr(game_note(), "loaded=1") && setting(L"launcher", L"game", g_game));
    h = start(L"--as-admin -- load 1000");
    w = find("ClearSkiesLauncher", 10000);
    swprintf(typed, MAX_PATH + 16, L" %ls  ", g_game);
    game_box(w, ID_G_SW, typed);
    check("a path with spaces around it: the same", plays_quietly(h) && strstr(game_note(), "loaded=1") && setting(L"launcher", L"game", g_game));
    WritePrivateProfileStringW(L"launcher", L"totk_game", L"C:\\old\\totk.exe", g_ini);
    h = start(L"--as-admin -- load 1000");
    w = find("ClearSkiesLauncher", 10000);
    game_box(w, ID_G_TOTK, L"");
    game_box(w, ID_G_SW, NULL);
    check("TOTK's path emptied: no message, and it stays empty", plays_quietly(h) && strstr(game_note(), "loaded=1") && setting(L"launcher", L"totk_game", L""));

    h = run(L"--as-admin --play -- load");
    check("--play: ends by itself", ended(h, 20000));
    check("--play: the game got the layer and loaded it", strstr(game_note(), "layer_on=1 event=0 loaded=1") != NULL);
    check("--play: the log is the layer's", strstr(read_file(g_log), "Clear Skies loaded into") && !strstr(g_text, "hasn't loaded") && !strstr(g_text, "older run"));

    h = run(L"--as-admin --play -- noload");
    check("--play, layer not loaded: ends by itself", ended(h, 20000));
    game_note();
    check("--play, layer not loaded: the log says so", strstr(read_file(g_log), "hasn't loaded Clear Skies yet") && !strstr(g_text, "older run"));
    check(admin ? "... and that administrator rights are why" : "... and nothing about administrator rights",
          (strstr(g_text, "run as administrator") != NULL) == admin);

    if (!admin) {
        h = run(L"-- load 8000");
        check("window: opens, and Play works", press_play());
        check("window: ends once the layer is loaded, with the game still running", ended(h, 6000));
        check("window: the game was told where to report", strstr(game_note(), "event=1 loaded=1") != NULL);
        Sleep(6000);

        h = run(L"-- again");
        press_play();
        check("the game restarts itself: the launcher still hears of the layer", ended(h, 15000) && !message(0));
        check("... from the second start", strstr(game_note(), "loaded=1") != NULL);
        Sleep(4000);

        h = run(L"-- noload 1000");
        press_play();
        check("the game closes at once: no message", ended(h, 15000));

        h = run(L"-- noload 33000");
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
        h = run(L"--play -- load");
        check("as administrator, --play: ends without asking anything", ended(h, 20000));
        int normal = strstr(game_note(), "elevated=0") != NULL;
        if (normal) check("... the game runs without administrator rights and loads the layer", strstr(g_text, "loaded=1") != NULL);
        else {
            h = run(L"--play -- noload");
            ended(h, 20000);
            game_note();
            check("... it couldn't be avoided, and the log says why", strstr(read_file(g_log), "desktop itself seems to run as administrator") ||
                                                                          strstr(g_text, "didn't work (error"));
        }
        if (pid) {  // (Windows takes 1023 characters to restart it)
            wcscpy(many, L"--play -- noload 0");
            for (size_t n = wcslen(many); n < 1100; n += 11) wcscpy(many + n, L" 0123456789");
            h = run(many);
            check("as administrator, with a very long command line: the game starts, and the log says why",
                  ended(h, 20000) && strstr(game_note(), "layer_on=1") &&
                  (strstr(read_file(g_log), "at most 1023 characters") || strstr(g_text, "desktop itself seems")));
        }
        h = run(L"-- load");
        box = message(10000);
        check("as administrator, the window: says so first", box && says(box, "running as administrator"));
        check("... goes away when it's answered", box && answer(box));
        check("... and opens after that", press_play());
        check("... and ends after Play", ended(h, 15000));
        if (!ended(h, 0)) { TerminateProcess(h, 1); ended(h, 5000); }  // (its message must not pass for the next one's)
        h = run(L"--as-admin -- load");
        check("--as-admin: the window opens without a message", press_play() && !message(0));
        check("... and ends after Play", ended(h, 15000));
    }
    printf(g_failed ? "%d check(s) failed\n" : "all launcher checks ok\n", g_failed);
    return g_failed != 0;
}
