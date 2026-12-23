// Clear Skies: the launcher. A mod for Savage Wind and the TOTK PC recomp that adds Cemu's Clarity presets.
//
// Shows a small window to pick the Clarity preset, the game (Savage Wind or TOTK) and where its .exe is, saves them
// to clearskies.ini, then
// starts the game with the Clear Skies layer turned on for that one process (through the Vulkan loader's environment
// variables: nothing is installed system-wide, and the game starts normally without the launcher).
//
//   ClearSkies.exe                    the window
//   ClearSkies.exe --play             start straight away with the saved settings
//   ClearSkies.exe --preset <name>    choose a preset (saved), e.g. --preset filmic --play
//   ClearSkies.exe --game <path>      choose the game's .exe (saved; one whose name has "totk" in it is TOTK)
//   ClearSkies.exe --as-admin         when run as administrator: carry on, without offering to restart
//   ClearSkies.exe ... -- <args>      everything after -- goes to the game (e.g. -- --config)
//
// Run as administrator, the game would be too, and the Vulkan loader ignores those variables in such a program, so the
// game would keep its own look. The launcher then offers to start itself again without administrator rights.
#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <uxtheme.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <wctype.h>

#include "cemu_presets.h"

#define LAYER_NAME L"VK_LAYER_CLEARSKIES_savage_wind"
#define APP_TITLE L"Clear Skies"
#define APP_VERSION L"0.3.1"

// The games: each has its own saved path ([launcher] game, totk_game); [launcher] play says which one Play starts.
enum { G_SW, G_TOTK, G_COUNT };
static const struct {
    const wchar_t *key, *id, *name, *where;
} k_games[G_COUNT] = {
    {L"game", L"savagewind", L"Savage Wind", L"Where is savagewind.exe?"},
    {L"totk_game", L"totk", L"TOTK", L"Where is the TOTK recomp's .exe?"},
};

static wchar_t g_dir[MAX_PATH];  // the launcher's folder (with the layer DLL, its manifest and its settings)
static wchar_t g_ini[MAX_PATH];      // the settings in use: g_own_ini, or a copy when that can't be saved (save_ini)
static wchar_t g_own_ini[MAX_PATH];  // clearskies.ini in g_dir
static wchar_t g_paths[G_COUNT][MAX_PATH];
static int g_which;               // the game Play starts
#define g_game g_paths[g_which]   // (its path)
static wchar_t g_preset[64] = L"serfrost";
static wchar_t g_game_args[32768];  // (a Windows command line has at most 32767 characters)

// ------------------------------------------------------------------ settings (clearskies.ini)

// The download has no clearskies.ini, only clearskies-default.ini: unzipped over an older Clear Skies it can't replace
// anyone's settings (up to 0.3.0 it did). The first start makes clearskies.ini from it.
static void first_ini(void) {
    wchar_t def[MAX_PATH];
    swprintf(def, MAX_PATH, L"%lsclearskies-default.ini", g_dir);
    if (CopyFileW(def, g_ini, TRUE /* never over an existing one */))
        SetFileAttributesW(g_ini, FILE_ATTRIBUTE_NORMAL);  // (a read-only default must not make read-only settings)
}

// A game's path in clearskies.ini. Windows writes the file in the PC's code page and puts ? for letters that one doesn't
// have (a Japanese folder on a Western Windows), so a path with such letters is saved with each as |XXXX, its number in
// hex. No file or folder name can have a | in it, so every other path means just what it says.
#define SAVED_PATH (MAX_PATH * 5)

static void save_path(const wchar_t *key, const wchar_t *path) {
    wchar_t v[SAVED_PATH];
    BOOL lost = FALSE;
    char ansi[MAX_PATH * 4];
    if (GetACP() != CP_UTF8) WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, path, -1, ansi, sizeof ansi, NULL, &lost);
    size_t n = 0;
    for (const wchar_t *c = path; *c && n + 6 < SAVED_PATH; c++) {
        if (lost && *c > 126) n += (size_t)swprintf(v + n, SAVED_PATH - n, L"|%04X", (unsigned)*c);
        else v[n++] = *c;
    }
    v[n] = 0;
    WritePrivateProfileStringW(L"launcher", key, v, g_ini);
}

static void load_path(const wchar_t *key, wchar_t *path) {  // (path: MAX_PATH; left alone when none is saved)
    wchar_t v[SAVED_PATH];
    GetPrivateProfileStringW(L"launcher", key, L"", v, SAVED_PATH, g_ini);
    if (!v[0]) return;
    size_t n = 0;
    for (const wchar_t *c = v; *c && n < MAX_PATH - 1; n++) {
        int hex = c[0] == L'|';
        for (int i = 1; hex && i < 5; i++) hex = c[i] < 127 && iswxdigit(c[i]);
        if (hex) {
            wchar_t digits[5] = {c[1], c[2], c[3], c[4], 0};
            path[n] = (wchar_t)wcstoul(digits, NULL, 16);
            c += 5;
        } else path[n] = *c++;
    }
    path[n] = 0;
}

static void load_preset(wchar_t *preset) {  // (preset: 64; left alone when the setting is empty)
    wchar_t v[MAX_PATH];
    GetPrivateProfileStringW(L"clarity", L"preset", L"serfrost", v, MAX_PATH, g_ini);
    wchar_t *c = wcspbrk(v, L";#");
    if (c) *c = 0;
    for (size_t n = wcslen(v); n && (v[n - 1] == L' ' || v[n - 1] == L'\t'); n--) v[n - 1] = 0;
    if (v[0]) wcsncpy(preset, v, 63);
}

static void load_ini(void) {
    wchar_t v[MAX_PATH];
    for (int i = 0; i < G_COUNT; i++) load_path(k_games[i].key, g_paths[i]);
    GetPrivateProfileStringW(L"launcher", L"play", L"", v, MAX_PATH, g_ini);
    g_which = !_wcsicmp(v, k_games[G_TOTK].id) ? G_TOTK : G_SW;
    load_preset(g_preset);
}

static int write_ini(void) {  // 0: they aren't in the file afterwards (it, or its folder, can't be written)
    WritePrivateProfileStringW(L"clarity", L"preset", g_preset, g_ini);
    for (int i = 0; i < G_COUNT; i++) {
        wchar_t saved[MAX_PATH] = L"";
        load_path(k_games[i].key, saved);
        if (i == G_SW || g_paths[i][0] || saved[0]) save_path(k_games[i].key, g_paths[i]);  // (an emptied one too)
    }
    WritePrivateProfileStringW(L"launcher", L"play", k_games[g_which].id, g_ini);

    wchar_t preset[64] = L"", play[64];
    load_preset(preset);
    GetPrivateProfileStringW(L"launcher", L"play", L"", play, 64, g_ini);
    int same = !wcscmp(preset, g_preset) && !wcscmp(play, k_games[g_which].id);
    for (int i = 0; i < G_COUNT; i++) {
        wchar_t path[MAX_PATH] = L"";
        load_path(k_games[i].key, path);
        same = same && !wcscmp(path, g_paths[i]);
    }
    return same;
}

// Saves the choices. Where that isn't possible (Program Files, a read-only clearskies.ini), a copy of the settings in the
// temp folder has them for as long as this Clear Skies is open, so that the game still starts with the look that was
// chosen, and a message says so once. quiet (--play) shows none: the log says it (start_log, and then the layer).
static int g_unsaved;

static void save_ini(HWND owner, int quiet) {
    static int told;
    wchar_t temp[MAX_PATH], def[MAX_PATH];
    int kept = 0, had_copy = _wcsicmp(g_ini, g_own_ini) != 0;
    wcscpy(temp, g_ini);
    wcscpy(g_ini, g_own_ini);  // (each time: the file may only have been in use for a moment)
    g_unsaved = !write_ini();
    if (!g_unsaved) return;
    if (!had_copy) {
        DWORD n = GetTempPathW(MAX_PATH, temp);
        if (n && n < MAX_PATH - 32) {
            wcscat(temp, L"ClearSkies");
            CreateDirectoryW(temp, NULL);
            wcscat(temp, L"\\clearskies.ini");
            swprintf(def, MAX_PATH, L"%lsclearskies-default.ini", g_dir);
            SetFileAttributesW(temp, FILE_ATTRIBUTE_NORMAL);
            if (!CopyFileW(g_own_ini, temp, FALSE) && !CopyFileW(def, temp, FALSE)) DeleteFileW(temp);  // (not an older run's)
            SetFileAttributesW(temp, FILE_ATTRIBUTE_NORMAL);
            had_copy = 1;
        }
    }
    if (had_copy) {
        wcscpy(g_ini, temp);
        kept = write_ini();
        if (!kept) wcscpy(g_ini, g_own_ini);
    }
    if (quiet || told) return;
    told = 1;
    wchar_t msg[1024];
    swprintf(msg, 1024, L"Clear Skies can't save your choices in its folder:\n%ls\n\n%ls\n\nTo keep them, close Clear Skies "
                        L"and move its whole folder to a place where you can save files, like Documents (Program Files "
                        L"isn't one). If it's there already, check that clearskies.ini isn't read-only.",
             g_dir, kept ? L"They count until you close Clear Skies, and are gone after that."
                         : L"The game will start with what was saved before.");
    MessageBoxW(owner, msg, APP_TITLE, MB_ICONWARNING | MB_SETFOREGROUND);
}

// Which game a program is, from its file name: TOTK's has "totk" in it; anything else is taken for Savage Wind.
static int game_of(const wchar_t *path) {
    const wchar_t *b = wcsrchr(path, L'\\'), *f = wcsrchr(path, L'/');
    if (f > b) b = f;
    for (b = b ? b + 1 : path; *b; b++)
        if (!_wcsnicmp(b, L"totk", 4)) return G_TOTK;
    return G_SW;
}

static int file_exists(const wchar_t *p) {
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// savagewind.exe next to the launcher, or one folder up, when none is saved yet
static void guess_game(void) {
    if (g_paths[G_SW][0] && file_exists(g_paths[G_SW])) return;
    wchar_t p[MAX_PATH], full[MAX_PATH];
    swprintf(p, MAX_PATH, L"%lssavagewind.exe", g_dir);
    if (file_exists(p)) { wcscpy(g_paths[G_SW], p); return; }
    swprintf(p, MAX_PATH, L"%ls..\\savagewind.exe", g_dir);
    if (GetFullPathNameW(p, MAX_PATH, full, NULL) && file_exists(full)) wcscpy(g_paths[G_SW], full);
}

// ------------------------------------------------------------------ run as administrator

static int g_elevated;            // this process runs as administrator, and so will the game
static wchar_t g_elevated_why[768];  // ... and why it couldn't be restarted without

// Whether the Vulkan loader would ignore VK_ADD_LAYER_PATH and VK_LAYER_PATH in a process with this token: the loader's
// own test (is_high_integrity in its loader_environment.c), not "is the user an administrator".
static int high_integrity(HANDLE token) {
    union { TOKEN_MANDATORY_LABEL label; BYTE room[SECURITY_MAX_SID_SIZE + sizeof(TOKEN_MANDATORY_LABEL)]; } b;
    DWORD n;
    if (!GetTokenInformation(token, TokenIntegrityLevel, &b, sizeof b, &n)) return 0;
    return *GetSidSubAuthority(b.label.Label.Sid, *GetSidSubAuthorityCount(b.label.Label.Sid) - 1u) >= SECURITY_MANDATORY_HIGH_RID;
}

static int same_user(HANDLE a, HANDLE b) {
    union { TOKEN_USER user; BYTE room[SECURITY_MAX_SID_SIZE + sizeof(TOKEN_USER)]; } ua, ub;
    DWORD n;
    return GetTokenInformation(a, TokenUser, &ua, sizeof ua, &n) && GetTokenInformation(b, TokenUser, &ub, sizeof ub, &n) &&
           EqualSid(ua.user.User.Sid, ub.user.User.Sid);
}

// The desktop's (Explorer's) token: what a program opened with a normal double-click gets. NULL without a desktop, or
// when that is an administrator's too (the built-in Administrator account, User Account Control turned off).
static HANDLE desktop_token(void) {
    HWND shell = GetShellWindow();
    DWORD pid = 0;
    HANDLE process, token = NULL;
    if (shell) GetWindowThreadProcessId(shell, &pid);
    if (!pid || !(process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid))) return NULL;
    if (!OpenProcessToken(process, TOKEN_QUERY | TOKEN_DUPLICATE, &token)) token = NULL;
    CloseHandle(process);
    if (token && high_integrity(token)) { CloseHandle(token); token = NULL; }
    return token;
}

// Starts Clear Skies again with the desktop's token and the same command line. 0, or Windows' error: ERROR_BAD_LENGTH for
// a command line longer than CreateProcessWithTokenW takes (1024 characters with the ending 0).
#define RESTART_MAX 1024
static DWORD restart_as_desktop(HANDLE desktop) {
    const DWORD rights = TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT | TOKEN_ADJUST_SESSIONID;
    HANDLE token, own = NULL;
    if (!DuplicateTokenEx(desktop, rights, NULL, SecurityImpersonation, TokenPrimary, &token)) return GetLastError();
    wchar_t exe[MAX_PATH], cmd[RESTART_MAX];
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    const wchar_t *rest = GetCommandLineW();  // (after the program's own name: quoted, or up to a space)
    int quoted = 0;
    for (; *rest && (quoted || (*rest != L' ' && *rest != L'\t')); rest++)
        if (*rest == L'"') quoted = !quoted;
    if (wcslen(exe) + wcslen(rest) + 3 > RESTART_MAX) { CloseHandle(token); return ERROR_BAD_LENGTH; }
    swprintf(cmd, RESTART_MAX, L"\"%ls\"%ls", exe, rest);
    // This process's environment (Steam's variables, SAVAGEWIND_DATA_ROOT) goes along, unless administrator rights came
    // from another account's password: then the desktop's user gets their own.
    SetEnvironmentVariableW(L"__COMPAT_LAYER", NULL);  // (Windows' own mark of "run as administrator")
    wchar_t *env = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &own) && same_user(own, desktop) ? GetEnvironmentStringsW() : NULL;
    STARTUPINFOW si = {.cb = sizeof si};
    PROCESS_INFORMATION pi;
    DWORD err = 0;
    if (CreateProcessWithTokenW(token, 0, exe, cmd, CREATE_UNICODE_ENVIRONMENT, env, NULL, &si, &pi)) {
        AllowSetForegroundWindow(pi.dwProcessId);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else err = GetLastError();
    if (env) FreeEnvironmentStringsW(env);
    if (own) CloseHandle(own);
    CloseHandle(token);
    return err;
}

// Run as administrator: gets a Clear Skies without administrator rights started instead of this one. 1: it was, so
// this one ends. 0: this one carries on. quiet (--play: a shortcut, Steam, another program) never waits for an answer:
// it restarts without asking, and what went wrong only goes to the log.
static int leave_elevated(int quiet) {
    HANDLE desktop = desktop_token();
    if (!desktop) {
        wcscpy(g_elevated_why, L"Windows' desktop itself seems to run as administrator here (the built-in Administrator "
                               L"account, or User Account Control turned off), so it can't be restarted without. Clear Skies "
                               L"works from a normal account, or with User Account Control on.");
    } else {
        DWORD err = ERROR_CANCELLED;
        if (quiet || MessageBoxW(NULL, L"Clear Skies is running as administrator.\n\n"
                                       L"The game would run as administrator too, and Vulkan ignores Clear Skies in such a "
                                       L"game: it would keep its own look.\n\n"
                                       L"Restart Clear Skies without administrator rights?",
                                 APP_TITLE, MB_ICONWARNING | MB_YESNO | MB_SETFOREGROUND) == IDYES)
            err = restart_as_desktop(desktop);
        CloseHandle(desktop);
        if (!err) return 1;
        if (err == ERROR_CANCELLED) return 0;  // (they said no, knowing what happens)
        if (err == ERROR_BAD_LENGTH)
            wcscpy(g_elevated_why, L"Clear Skies can't restart itself without administrator rights with this many game "
                                   L"arguments: Windows takes at most 1023 characters there. Start Clear Skies without "
                                   L"administrator rights, or give the game fewer arguments.");
        else swprintf(g_elevated_why, sizeof g_elevated_why / sizeof g_elevated_why[0],
                 L"Restarting without administrator rights didn't work (error %lu). Close Clear Skies and open it with a "
                 L"normal double-click, not with \"Run as administrator\".\n\n"
                 L"If it always opens as administrator: right-click ClearSkies.exe, choose Properties, then "
                 L"Compatibility, and untick \"Run this program as an administrator\".", err);
    }
    if (!quiet) {
        wchar_t msg[1024];
        swprintf(msg, 1024, L"Clear Skies is running as administrator, so the game will be too. Vulkan ignores Clear Skies "
                            L"in such a game: it will keep its own look.\n\n%ls", g_elevated_why);
        MessageBoxW(NULL, msg, APP_TITLE, MB_ICONWARNING | MB_SETFOREGROUND);
    }
    return 0;
}

// ------------------------------------------------------------------ did the game load Clear Skies?

// clearskies.log, until the layer replaces it with its own (which it does as soon as the game loads it): so a game that
// never loads the layer leaves a log that says so, not an older run's.
static void start_log(void) {
    wchar_t path[MAX_PATH];
    wcscpy(path, g_ini);  // (next to the settings, as the layer does it)
    wchar_t *s = wcsrchr(path, L'\\');
    swprintf(s ? s + 1 : path, 16, L"clearskies.log");
    FILE *f = _wfopen(path, L"w");
    if (!f) return;
    fprintf(f, "Clear Skies %ls is starting the game, and the game hasn't loaded Clear Skies yet.\n"
               "This text is replaced as soon as it does. If it's still here with the game running, Clear Skies is not on "
               "and the game has its own look: see Troubleshooting in README.md.\n", APP_VERSION);
    if (g_elevated)
        fprintf(f, "\nThe reason: Clear Skies was run as administrator, so the game was too, and Vulkan ignores Clear Skies "
                   "in such a game.\n%ls\n", g_elevated_why);
    if (g_unsaved)
        fprintf(f, "\nClear Skies can't save choices in its own folder: move it to a place where you can save files, or check "
                   "that clearskies.ini isn't read-only.\n");
    fclose(f);
}

static HANDLE g_loaded;   // set by the layer when the game loads it (its name is in CLEARSKIES_LOADED_EVENT)
static HANDLE g_process;  // the game

// A running program with the game's file name: the game starts itself again for some of its settings.
static HANDLE game_again(void) {
    const wchar_t *name = wcsrchr(g_game, L'\\');
    name = name ? name + 1 : g_game;
    HANDLE found = NULL, all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return NULL;
    PROCESSENTRY32W e = {.dwSize = sizeof e};
    for (BOOL ok = Process32FirstW(all, &e); ok && !found; ok = Process32NextW(all, &e))
        if (!_wcsicmp(e.szExeFile, name)) found = OpenProcess(SYNCHRONIZE, FALSE, e.th32ProcessID);
    CloseHandle(all);
    return found;
}

// After Play in the window: waits, with no window, until the game has loaded the layer (seconds: Savage Wind draws its
// start screen with Vulkan too). Only when the game has ended without ever loading it does it say so: until then it
// might still, and a message would come up over the game.
static void watch_game(void) {
    ULONGLONG start = GetTickCount64();
    while (g_process) {
        HANDLE either[2] = {g_loaded, g_process};
        if (WaitForMultipleObjects(2, either, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) return;  // (loaded)
        CloseHandle(g_process);
        if (WaitForSingleObject(g_loaded, 3000) == WAIT_OBJECT_0) return;
        g_process = game_again();
    }
    if (GetTickCount64() - start < 30000) return;  // (closed or crashed at once: that's not what this is about)
    MessageBoxW(NULL, L"The game never loaded Clear Skies, so it had its own look.\n\n"
                      L"What to check:\n"
                      L"\x2022  All of Clear Skies' files are together in one folder.\n"
                      L"\x2022  Your antivirus hasn't blocked or removed clearskies_layer.dll.\n\n"
                      L"If it keeps happening, please report it: README.md says how.",
                APP_TITLE, MB_ICONWARNING | MB_SETFOREGROUND);
}

// ------------------------------------------------------------------ starting the game

static void prepend_env(const wchar_t *name, const wchar_t *value, const wchar_t *sep) {
    wchar_t old[8192] = L"", buf[8192 + MAX_PATH];
    DWORD n = GetEnvironmentVariableW(name, old, 8192);
    if (n && n < 8192 && wcsstr(old, value)) return;  // (already there)
    if (n && n < 8192) swprintf(buf, sizeof buf / sizeof buf[0], L"%ls%ls%ls", value, sep, old);
    else wcscpy(buf, value);
    SetEnvironmentVariableW(name, buf);
}

static int args_too_long(HWND owner) {
    MessageBoxW(owner, L"The arguments for the game (after --) are too long for Windows.", APP_TITLE, MB_ICONERROR);
    return 0;
}

static int start_game(HWND owner, int watch) {
    if (!file_exists(g_game)) {
        wchar_t msg[160];
        swprintf(msg, 160, L"%ls Choose it first (Browse).", k_games[g_which].where);
        MessageBoxW(owner, msg, APP_TITLE, MB_ICONWARNING);
        return 0;
    }
    wchar_t layer[MAX_PATH], manifest[MAX_PATH];
    swprintf(layer, MAX_PATH, L"%lsclearskies_layer.dll", g_dir);
    swprintf(manifest, MAX_PATH, L"%lsVkLayer_clearskies.json", g_dir);
    if (!file_exists(layer) || !file_exists(manifest)) {
        MessageBoxW(owner, L"clearskies_layer.dll or VkLayer_clearskies.json is missing from Clear Skies' folder. "
                           L"Keep all of Clear Skies' files together.", APP_TITLE, MB_ICONERROR);
        return 0;
    }
    wchar_t gamedir[MAX_PATH], shaderc[MAX_PATH];
    wcscpy(gamedir, g_game);
    wchar_t *s = wcsrchr(gamedir, L'\\');
    if (s) s[1] = 0;
    // Clear Skies builds its shader with shaderc: its own copy (in the download since 0.3.0), or the game's
    wchar_t own[MAX_PATH];
    swprintf(own, MAX_PATH, L"%lslibshaderc_shared.dll", g_dir);
    swprintf(shaderc, MAX_PATH, L"%lslibshaderc_shared.dll", gamedir);
    if (!file_exists(own) && !file_exists(shaderc) &&
        MessageBoxW(owner, L"libshaderc_shared.dll is missing from Clear Skies' folder, and Clear Skies uses it to "
                           L"build its shader. The game will start with its own look.\n\nStart anyway?",
                    APP_TITLE, MB_ICONWARNING | MB_YESNO) != IDYES)
        return 0;

    // Savage Wind opens its own setup screen until the game files are copied and the game code built (extracted\
    // romfs and extracted\swgame.dll in its data folder: the game's folder unless SAVAGEWIND_DATA_ROOT moves it).
    wchar_t game_code[MAX_PATH], romfs[MAX_PATH];
    swprintf(game_code, MAX_PATH, L"%lsextracted\\swgame.dll", gamedir);
    swprintf(romfs, MAX_PATH, L"%lsextracted\\romfs", gamedir);
    DWORD ra = GetFileAttributesW(romfs);
    if (g_which == G_SW && !GetEnvironmentVariableW(L"SAVAGEWIND_DATA_ROOT", NULL, 0) &&
        (!file_exists(game_code) || ra == INVALID_FILE_ATTRIBUTES || !(ra & FILE_ATTRIBUTE_DIRECTORY)) &&
        MessageBoxW(owner, L"This copy of Savage Wind hasn't finished setting up its game files yet, so it will open "
                           L"its own setup screen first. Clarity applies once the game itself is running.\n\n"
                           L"Start anyway?", APP_TITLE, MB_ICONINFORMATION | MB_YESNO) != IDYES)
        return 0;

    // The Vulkan loader finds the layer's manifest in g_dir and turns the layer on, for this game process only.
    wchar_t dir[MAX_PATH];
    wcscpy(dir, g_dir);
    size_t n = wcslen(dir);
    if (n > 3 && dir[n - 1] == L'\\') dir[n - 1] = 0;
    prepend_env(L"VK_ADD_LAYER_PATH", dir, L";");  // (Vulkan loader 1.3.234 and newer)
    prepend_env(L"VK_LAYER_PATH", dir, L";");      // (older loaders)
    prepend_env(L"VK_INSTANCE_LAYERS", LAYER_NAME, L";");
    SetEnvironmentVariableW(L"CLEARSKIES_INI", g_ini);
    // (Savage Wind's HDR tone-mapping is left on: with HDR on, the layer puts Clarity in it with its HDR highlights.
    // Up to 0.2.x this turned it off, which capped the picture at white.)
    SetEnvironmentVariableW(L"SAVAGEWIND_HDR_TONEMAP", NULL);

    // (as administrator they already know, and --play starts the game and ends, as always)
    wchar_t event[64];
    swprintf(event, 64, L"Local\\ClearSkiesLoaded-%lu", GetCurrentProcessId());
    if (watch && !g_elevated && !g_loaded) g_loaded = CreateEventW(NULL, TRUE, FALSE, event);
    SetEnvironmentVariableW(L"CLEARSKIES_LOADED_EVENT", g_loaded ? event : NULL);
    SetEnvironmentVariableW(L"CLEARSKIES_UNSAVED", g_unsaved ? L"1" : NULL);  // (the layer says it in its log)
    start_log();

    static wchar_t cmd[32768];
    if (wcslen(g_game) + wcslen(g_game_args) + 4 > sizeof cmd / sizeof cmd[0]) return args_too_long(owner);
    swprintf(cmd, sizeof cmd / sizeof cmd[0], L"\"%ls\"%ls%ls", g_game, g_game_args[0] ? L" " : L"", g_game_args);
    STARTUPINFOW si = {.cb = sizeof si};
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(g_game, cmd, NULL, NULL, FALSE, 0, NULL, gamedir, &si, &pi)) {
        wchar_t msg[1024];
        DWORD err = GetLastError();
        if (err == ERROR_ELEVATION_REQUIRED)
            swprintf(msg, 1024, L"This game is set to always run as administrator, and Vulkan ignores Clear Skies in such a "
                                L"game:\n%ls\n\nRight-click it, choose Properties, then Compatibility, and untick \"Run this "
                                L"program as an administrator\" (look under \"Change settings for all users\" too). Then "
                                L"press Play again.", g_game);
        else swprintf(msg, 1024, L"Couldn't start %ls (error %lu).", g_game, err);
        MessageBoxW(owner, msg, APP_TITLE, MB_ICONERROR);
        return 0;
    }
    CloseHandle(pi.hThread);
    if (g_loaded) g_process = pi.hProcess;
    else CloseHandle(pi.hProcess);
    return 1;
}

// ------------------------------------------------------------------ presets

// Combo box row -> preset id: row 0 is Off, then Cemu's presets in Cemu's order.
static const wchar_t *row_id(int row, wchar_t *buf) {
    if (row <= 0) return L"off";
    MultiByteToWideChar(CP_UTF8, 0, k_presets[row - 1].id, -1, buf, 64);
    return buf;
}

static int preset_row(const wchar_t *id) {
    if (!_wcsicmp(id, L"off")) return 0;
    if (!_wcsicmp(id, L"recommended")) id = L"serfrost";
    if (!_wcsicmp(id, L"dim")) id = L"serfrost_dim";
    if (!_wcsicmp(id, L"bright")) id = L"serfrost_bright";
    wchar_t buf[64];
    for (int i = 0; i < CLARITY_NPRESETS; i++)
        if (!_wcsicmp(id, row_id(i + 1, buf))) return i + 1;
    return -1;
}

// ------------------------------------------------------------------ look

// Colours: a clear sky over a dusky slate body.
#define C_SKY_TOP RGB(0x2b, 0x7f, 0xd4)
#define C_SKY_LOW RGB(0xa8, 0xd8, 0xf6)
#define C_SUN RGB(0xff, 0xf1, 0xc2)
#define C_SUN_GLOW RGB(0xd8, 0xec, 0xf6)
#define C_CLOUD RGB(0xf7, 0xfb, 0xff)
#define C_BG RGB(0x10, 0x16, 0x1e)
#define C_PANEL RGB(0x19, 0x22, 0x2d)
#define C_BORDER RGB(0x2c, 0x3a, 0x48)
#define C_TEXT RGB(0xe6, 0xee, 0xf5)
#define C_MUTED RGB(0x8a, 0x9d, 0xb0)
#define C_FAINT RGB(0x5f, 0x72, 0x85)
#define C_ACCENT RGB(0x4f, 0xb0, 0xf0)
#define C_ACCENT_HOT RGB(0x74, 0xc4, 0xf7)
#define C_ACCENT_TEXT RGB(0x05, 0x16, 0x26)

enum { ID_PRESET = 100, ID_GAME, ID_BROWSE, ID_PLAY, ID_EDIT, ID_LICENSES, ID_G_SW, ID_G_TOTK };
static HWND g_wnd, g_combo, g_edit, g_hot;
static HFONT g_f_title, g_f_sub, g_f_body, g_f_small, g_f_label, g_f_button;
static HBRUSH g_b_bg, g_b_panel;
static int g_dpi = 96;
#define S(x) MulDiv((x), g_dpi, 96)

// Layout (in 96-dpi units)
#define W_CLIENT 560
#define H_CLIENT 470
#define H_HEADER 132
#define PAD 28

static HFONT font(int pt, int weight, const wchar_t *face) {
    return CreateFontW(-MulDiv(pt, g_dpi, 72), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
}

static void fill(HDC dc, int x, int y, int w, int h, COLORREF c) {
    RECT r = {x, y, x + w, y + h};
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

static void round_rect(HDC dc, RECT r, int radius, COLORREF fillc, COLORREF edge) {
    HBRUSH b = CreateSolidBrush(fillc);
    HPEN p = CreatePen(PS_SOLID, 1, edge);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(p);
}

static void ellipse(HDC dc, int cx, int cy, int rx, int ry, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    HPEN p = CreatePen(PS_SOLID, 1, c);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
    Ellipse(dc, cx - rx, cy - ry, cx + rx, cy + ry);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(p);
}

static COLORREF mix(COLORREF a, COLORREF b, int t, int n) {
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t / n, GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t / n,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t / n);
}

static void text(HDC dc, const wchar_t *s, int x, int y, int w, int h, HFONT f, COLORREF c, UINT flags) {
    RECT r = {x, y, x + w, y + h};
    SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s, -1, &r, flags | DT_NOPREFIX);
}

static void cloud(HDC dc, int x, int y, int s, COLORREF c) {  // a soft little cumulus, s = its size
    ellipse(dc, x, y, s, s * 6 / 10, c);
    ellipse(dc, x + s * 9 / 10, y - s * 3 / 10, s * 9 / 10, s * 8 / 10, c);
    ellipse(dc, x + s * 19 / 10, y, s * 9 / 10, s * 6 / 10, c);
    fill(dc, x, y, s * 19 / 10, s * 6 / 10, c);
}

static void paint(HWND w, HDC dc) {
    RECT rc;
    GetClientRect(w, &rc);
    int cw = rc.right, hh = S(H_HEADER);

    // Sky, drawn at 3x and scaled down so the sun and clouds have smooth edges (GDI shapes aren't anti-aliased)
    {
        const int k = 3, sw = cw * k, sh = hh * k;
        HDC sky = CreateCompatibleDC(dc);
        BITMAPINFO bi = {.bmiHeader = {.biSize = sizeof bi.bmiHeader, .biWidth = sw, .biHeight = -sh, .biPlanes = 1,
                                       .biBitCount = 32, .biCompression = BI_RGB}};
        uint32_t *px = NULL;
        HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0);
        HGDIOBJ old = SelectObject(sky, bmp);
        int sx = (cw - S(92)) * k, sy = S(50) * k, sun = S(26) * k, glow = S(80) * k;
        COLORREF warm = mix(C_SUN, C_SUN_GLOW, 1, 2);
        for (int y = 0; px && y < sh; y++) {  // the sky's gradient, and the sun's glow fading smoothly into it
            COLORREF base = mix(C_SKY_TOP, C_SKY_LOW, y, sh);
            for (int x = 0; x < sw; x++) {
                int dx = x - sx, dy = y - sy;
                int d2 = dx * dx + dy * dy, t = 0;  // t: glow strength 0..1024
                if (d2 < glow * glow) {
                    int f = 1024 - (int)((long long)d2 * 1024 / ((long long)glow * glow));  // 1 at the sun .. 0
                    t = f * f / 1024 * 7 / 10;
                }
                COLORREF c = mix(base, warm, t, 1024);
                px[y * sw + x] = (GetRValue(c) << 16) | (GetGValue(c) << 8) | GetBValue(c);
            }
        }
        GdiFlush();
        ellipse(sky, sx, sy, sun, sun, C_SUN);
        cloud(sky, (cw - S(190)) * k, S(96) * k, S(22) * k, mix(C_CLOUD, C_SKY_LOW, 1, 4));
        cloud(sky, (cw - S(120)) * k, S(110) * k, S(30) * k, C_CLOUD);
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, NULL);
        StretchBlt(dc, 0, 0, cw, hh, sky, 0, 0, sw, sh, SRCCOPY);
        SelectObject(sky, old);
        DeleteObject(bmp);
        DeleteDC(sky);
    }
    text(dc, APP_TITLE, S(PAD), S(26), S(320), S(48), g_f_title, RGB(255, 255, 255), DT_LEFT | DT_SINGLELINE);
    text(dc, L"Cemu's Clarity presets for Savage Wind and TOTK", S(PAD + 2), S(76), S(400), S(24), g_f_sub,
         RGB(0xf2, 0xf8, 0xfd), DT_LEFT | DT_SINGLELINE);
    fill(dc, 0, hh, cw, 1, C_BORDER);

    // Labels
    int y = hh + S(22);
    text(dc, L"LOOK", S(PAD), y, S(200), S(18), g_f_label, C_MUTED, DT_LEFT | DT_SINGLELINE);
    int row = g_combo ? (int)SendMessageW(g_combo, CB_GETCURSEL, 0, 0) : -1;
    wchar_t desc[256], id[64];
    if (row <= 0) wcscpy(desc, L"The game's own tone mapping, unchanged.");
    else swprintf(desc, 256, L"Cemu preset %d  \x00B7  clearskies.ini: preset = %ls", k_presets[row - 1].cemu_number, row_id(row, id));
    text(dc, desc, S(PAD), y + S(62), cw - S(2 * PAD), S(20), g_f_small, C_FAINT, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    y += S(98);
    text(dc, L"GAME", S(PAD), y, S(200), S(18), g_f_label, C_MUTED, DT_LEFT | DT_SINGLELINE);
    // the path box's frame
    RECT er = {S(PAD), y + S(24), cw - S(PAD) - S(108), y + S(24) + S(36)};
    round_rect(dc, er, S(8), C_PANEL, C_BORDER);

    // Footer
    int fy = rc.bottom - S(62);
    fill(dc, 0, fy, cw, 1, C_BORDER);
    text(dc, L"A mod for Savage Wind and the TOTK PC recomp. Not made by or affiliated with their teams, Cemu or Nintendo.",
         S(PAD), fy + S(12), cw - S(2 * PAD) - S(140), S(40), g_f_small, C_FAINT, DT_LEFT | DT_WORDBREAK);
}

static void draw_button(const DRAWITEMSTRUCT *d) {
    int primary = d->CtlID == ID_PLAY || (int)d->CtlID == ID_G_SW + g_which, link = d->CtlID == ID_LICENSES;
    int pressed = d->itemState & ODS_SELECTED, hot = d->hwndItem == g_hot;
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    fill(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, C_BG);
    wchar_t t[64];
    GetWindowTextW(d->hwndItem, t, 64);
    if (link) {
        text(dc, t, r.left, r.top, r.right - r.left, r.bottom - r.top, g_f_small, hot ? C_ACCENT_HOT : C_ACCENT,
             DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    } else {
        COLORREF f = primary ? (pressed ? C_ACCENT : hot ? C_ACCENT_HOT : C_ACCENT) : (pressed ? C_BG : hot ? RGB(0x23, 0x2e, 0x3b) : C_PANEL);
        round_rect(dc, r, S(10), f, primary ? f : (hot ? C_ACCENT : C_BORDER));
        text(dc, t, r.left, r.top + (pressed ? 1 : 0), r.right - r.left, r.bottom - r.top, g_f_button,
             primary ? C_ACCENT_TEXT : C_TEXT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    if ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) {
        RECT fr = r;
        InflateRect(&fr, -S(3), -S(3));
        DrawFocusRect(dc, &fr);
    }
}

// Hover for the owner-drawn buttons
static LRESULT CALLBACK button_proc(HWND b, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    (void)id; (void)data;
    if (msg == WM_MOUSEMOVE && g_hot != b) {
        HWND old = g_hot;
        g_hot = b;
        if (old) InvalidateRect(old, NULL, FALSE);
        InvalidateRect(b, NULL, FALSE);
        TRACKMOUSEEVENT t = {.cbSize = sizeof t, .dwFlags = TME_LEAVE, .hwndTrack = b};
        TrackMouseEvent(&t);
    } else if (msg == WM_MOUSELEAVE && g_hot == b) {
        g_hot = NULL;
        InvalidateRect(b, NULL, FALSE);
    } else if (msg == WM_SETCURSOR) {
        SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_HAND));
        return TRUE;
    }
    return DefSubclassProc(b, msg, wp, lp);
}

static HWND make(const wchar_t *cls, const wchar_t *t, DWORD style, int x, int y, int w, int h, int id, HFONT f) {
    HWND c = CreateWindowExW(0, cls, t, WS_CHILD | WS_VISIBLE | style, x, y, w, h, g_wnd, (HMENU)(INT_PTR)id,
                             GetModuleHandleW(NULL), NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)f, TRUE);
    if (style & BS_OWNERDRAW) SetWindowSubclass(c, button_proc, 1, 0);
    return c;
}

// The path in the box, without the quotes that "Copy as path" puts around it and without spaces around it
static void read_box(wchar_t *path) {  // (path: MAX_PATH)
    GetWindowTextW(g_edit, path, MAX_PATH);
    size_t from = 0, n = wcslen(path);
    while (from < n && wcschr(L" \t\"", path[from])) from++;
    while (n > from && wcschr(L" \t\"", path[n - 1])) n--;
    memmove(path, path + from, (n - from) * sizeof *path);
    path[n - from] = 0;
}

static void read_controls(void) {
    read_box(g_game);
    int row = (int)SendMessageW(g_combo, CB_GETCURSEL, 0, 0);
    wchar_t id[64];
    wcsncpy(g_preset, row_id(row, id), 63);
}

static void show_licenses(HWND w) {
    wchar_t p[MAX_PATH];
    swprintf(p, MAX_PATH, L"%lsLICENSES.txt", g_dir);
    if (file_exists(p)) { ShellExecuteW(w, L"open", p, NULL, NULL, SW_SHOWNORMAL); return; }
    MessageBoxW(w,
        L"Clear Skies " APP_VERSION L", a mod for Savage Wind and the TOTK PC recomp.\n\n"
        L"Clear Skies' code: MIT License.\n"
        L"Clarity shader and presets: from Cemu's graphic packs (cemu-project/cemu_graphic_packs), CC0 1.0. "
        L"Clarity GFX by Jamie and Kiri with Crementif; presets by Serfrost, Bruz, t3nka, CellHunter, The Complaining "
        L"Gamer, Visk, Silentverge, Godot, Hexaae, MaranBr, YeMaoWuXin and Cobalt.\n"
        L"shaderc (Apache-2.0), with glslang and SPIRV-Tools, is included to build Clarity's shader.\n"
        L"Savage Wind Recomp (MIT) and the TOTK PC recomp are not included: Clear Skies works with your own copy.\n\n"
        L"Not made by or affiliated with the Savage Wind team, the TOTK recomp's team, the Cemu team or Nintendo. The "
        L"Legend of Zelda: Breath of the Wild and Tears of the Kingdom are \x00A9 Nintendo.",
        L"Licenses & credits", MB_ICONINFORMATION);
}

static LRESULT CALLBACK wndproc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_wnd = w;
        BOOL dark = TRUE;
        DwmSetWindowAttribute(w, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
        COLORREF cap = C_SKY_TOP;
        DwmSetWindowAttribute(w, 35 /* DWMWA_CAPTION_COLOR (Windows 11) */, &cap, sizeof cap);
        g_f_title = font(28, FW_SEMIBOLD, L"Segoe UI Variable Display");
        g_f_sub = font(11, FW_NORMAL, L"Segoe UI");
        g_f_body = font(10, FW_NORMAL, L"Segoe UI");
        g_f_small = font(9, FW_NORMAL, L"Segoe UI");
        g_f_label = font(8, FW_BOLD, L"Segoe UI");
        g_f_button = font(10, FW_SEMIBOLD, L"Segoe UI");
        g_b_bg = CreateSolidBrush(C_BG);
        g_b_panel = CreateSolidBrush(C_PANEL);

        int cw = S(W_CLIENT), y = S(H_HEADER) + S(22);
        g_combo = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, S(PAD), y + S(22), cw - S(2 * PAD), S(400), ID_PRESET, g_f_body);
        SetWindowTheme(g_combo, L"DarkMode_CFD", NULL);
        SendMessageW(g_combo, CB_SETITEMHEIGHT, (WPARAM)-1, S(26));
        SendMessageW(g_combo, CB_ADDSTRING, 0, (LPARAM)L"Off (the game's own look)");
        for (int i = 0; i < CLARITY_NPRESETS; i++) {
            wchar_t t[160];
            MultiByteToWideChar(CP_UTF8, 0, k_presets[i].title, -1, t, 160);
            SendMessageW(g_combo, CB_ADDSTRING, 0, (LPARAM)t);
        }
        int row = preset_row(g_preset);
        SendMessageW(g_combo, CB_SETCURSEL, row < 0 ? preset_row(L"serfrost") : row, 0);

        y += S(98);
        g_edit = make(L"EDIT", g_game, ES_AUTOHSCROLL | WS_TABSTOP, S(PAD) + S(12), y + S(24) + S(9), cw - S(2 * PAD) - S(108) - S(24), S(20), ID_GAME, g_f_body);
        SendMessageW(g_edit, EM_SETCUEBANNER, TRUE, (LPARAM)k_games[g_which].where);
        make(L"BUTTON", L"Savage Wind", BS_OWNERDRAW | WS_TABSTOP, cw - S(PAD) - S(220), y - S(10), S(120), S(28), ID_G_SW, g_f_button);
        make(L"BUTTON", L"TOTK", BS_OWNERDRAW | WS_TABSTOP, cw - S(PAD) - S(100), y - S(10), S(100), S(28), ID_G_TOTK, g_f_button);
        make(L"BUTTON", L"Browse", BS_OWNERDRAW | WS_TABSTOP, cw - S(PAD) - S(96), y + S(24), S(96), S(36), ID_BROWSE, g_f_button);

        y += S(84);
        make(L"BUTTON", L"Edit settings", BS_OWNERDRAW | WS_TABSTOP, S(PAD), y, S(140), S(44), ID_EDIT, g_f_button);
        make(L"BUTTON", L"Play", BS_OWNERDRAW | WS_TABSTOP, cw - S(PAD) - S(160), y, S(160), S(44), ID_PLAY, g_f_button);

        RECT rc;
        GetClientRect(w, &rc);
        make(L"BUTTON", L"Licenses & credits", BS_OWNERDRAW | WS_TABSTOP, cw - S(PAD) - S(140), rc.bottom - S(62) + S(10), S(140), S(24), ID_LICENSES, g_f_small);
        SetFocus(GetDlgItem(w, ID_PLAY));
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT rc;
        GetClientRect(w, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        FillRect(mem, &rc, g_b_bg);
        paint(w, mem);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp, C_TEXT);
        SetBkColor((HDC)wp, C_PANEL);
        return (LRESULT)g_b_panel;
    case WM_CTLCOLORLISTBOX:
        SetTextColor((HDC)wp, C_TEXT);
        SetBkColor((HDC)wp, C_PANEL);
        return (LRESULT)g_b_panel;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        SetBkColor((HDC)wp, C_BG);
        return (LRESULT)g_b_bg;
    case WM_DRAWITEM:
        draw_button((const DRAWITEMSTRUCT *)lp);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_PRESET:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                RECT r;
                GetClientRect(w, &r);
                r.top = S(H_HEADER) + S(80), r.bottom = S(H_HEADER) + S(110);
                InvalidateRect(w, &r, FALSE);
            }
            return 0;
        case ID_G_SW:
        case ID_G_TOTK:
            read_box(g_game);  // (keeps what was typed for the game being left)
            g_which = LOWORD(wp) - ID_G_SW;
            SetWindowTextW(g_edit, g_game);
            SendMessageW(g_edit, EM_SETCUEBANNER, TRUE, (LPARAM)k_games[g_which].where);
            InvalidateRect(GetDlgItem(w, ID_G_SW), NULL, FALSE);
            InvalidateRect(GetDlgItem(w, ID_G_TOTK), NULL, FALSE);
            return 0;
        case ID_BROWSE: {
            wchar_t file[MAX_PATH];
            read_box(file);
            OPENFILENAMEW of = {.lStructSize = sizeof of, .hwndOwner = w, .lpstrFile = file, .nMaxFile = MAX_PATH,
                                .lpstrFilter = g_which == G_SW ? L"Savage Wind (savagewind.exe)\0savagewind.exe\0Programs (*.exe)\0*.exe\0"
                                                               : L"Programs (*.exe)\0*.exe\0",
                                .lpstrTitle = k_games[g_which].where,
                                .Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR};
            if (GetOpenFileNameW(&of)) SetWindowTextW(g_edit, file);
            return 0;
        }
        case ID_EDIT:
            read_controls();
            save_ini(w, 0);
            ShellExecuteW(w, L"open", L"notepad.exe", g_ini, NULL, SW_SHOWNORMAL);
            return 0;
        case ID_LICENSES:
            show_licenses(w);
            return 0;
        case ID_PLAY:
        case IDOK:
            read_controls();
            save_ini(w, 0);
            if (start_game(w, 1)) DestroyWindow(w);
            return 0;
        }
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

// ------------------------------------------------------------------ main

// Adds an argument to a command line so that the game's own argv has it exactly as it came (the rules
// CommandLineToArgvW and the C runtime read by): quotes around it when it has spaces, tabs or quotes or is empty, a \ in
// front of each quote in it, and backslashes doubled where a quote follows them, the closing one too. 0: no room.
static int append_arg(wchar_t *dst, size_t cap, const wchar_t *a) {
    size_t n = wcslen(dst);
    if (n + 2 * wcslen(a) + 4 > cap) return 0;  // (at worst every character needs a \)
    int quote = !a[0] || wcspbrk(a, L" \t\n\v\"") != NULL;
    if (n) dst[n++] = L' ';
    if (quote) dst[n++] = L'"';
    size_t slashes = 0;
    for (; *a; a++) {
        if (*a == L'"')
            for (slashes++; slashes; slashes--) dst[n++] = L'\\';
        slashes = *a == L'\\' ? slashes + 1 : 0;
        dst[n++] = *a;
    }
    if (quote) {
        while (slashes--) dst[n++] = L'\\';
        dst[n++] = L'"';
    }
    dst[n] = 0;
    return 1;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmdline, int show) {
    (void)prev; (void)cmdline;
    SetProcessDPIAware();
    DWORD n = GetModuleFileNameW(NULL, g_dir, MAX_PATH);
    if (!n || n >= MAX_PATH) return 1;
    wchar_t *s = wcsrchr(g_dir, L'\\');
    if (s) s[1] = 0;
    swprintf(g_ini, MAX_PATH, L"%lsclearskies.ini", g_dir);
    wcscpy(g_own_ini, g_ini);
    first_ini();
    load_ini();

    int argc, play = 0, as_admin = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc && wcscmp(argv[i], L"--"); i++) {
        if (!wcscmp(argv[i], L"--play")) play = 1;
        else if (!wcscmp(argv[i], L"--as-admin")) as_admin = 1;
    }
    HANDLE token;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        g_elevated = high_integrity(token);
        CloseHandle(token);
    }
    if (g_elevated && !as_admin && leave_elevated(play)) return 0;
    for (int i = 1; argv && i < argc; i++) {
        if (!wcscmp(argv[i], L"--")) {
            for (i++; i < argc; i++)
                if (!append_arg(g_game_args, sizeof g_game_args / sizeof g_game_args[0], argv[i])) {
                    args_too_long(NULL);
                    return 1;
                }
            break;
        } else if (!wcscmp(argv[i], L"--preset") && i + 1 < argc) {
            if (preset_row(argv[++i]) < 0) {
                wchar_t msg[256];
                swprintf(msg, 256, L"Unknown preset \"%ls\". The names are listed in clearskies.ini.", argv[i]);
                MessageBoxW(NULL, msg, APP_TITLE, MB_ICONWARNING);
            } else wcsncpy(g_preset, argv[i], 63);
        } else if (!wcscmp(argv[i], L"--game") && i + 1 < argc) {
            g_which = game_of(argv[i + 1]);
            GetFullPathNameW(argv[++i], MAX_PATH, g_game, NULL);
        }
    }
    if (argv) LocalFree(argv);
    guess_game();

    if (play) {
        save_ini(NULL, 1);
        return start_game(NULL, 0) ? 0 : 1;
    }

    HDC sdc = GetDC(NULL);
    g_dpi = GetDeviceCaps(sdc, LOGPIXELSY);
    ReleaseDC(NULL, sdc);
    WNDCLASSW wc = {.lpfnWndProc = wndproc, .hInstance = inst, .lpszClassName = L"ClearSkiesLauncher",
                    .hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW), .hbrBackground = NULL,
                    .hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1))};
    if (!wc.hIcon) wc.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    RegisterClassW(&wc);
    RECT r = {0, 0, S(W_CLIENT), S(H_CLIENT)};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&r, style, FALSE);
    HWND w = CreateWindowExW(0, wc.lpszClassName, APP_TITLE, style, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left,
                             r.bottom - r.top, NULL, NULL, inst, NULL);
    ShowWindow(w, show);
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(w, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    watch_game();
    return 0;
}
