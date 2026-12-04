// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The Win32 backend's system facts: read at start as the user's
// registry and settings say, and read again when Windows announces a
// change: at start the theme, the motion and snap layouts as Windows
// has them. The test sets a theme, an accent and a text scale other
// than the user's (dark, or light where the user's is dark) and no
// animations, tells its window, checks the facts, the record and the
// title bar, and puts every setting back. The window it leaves open is
// destroyed at the program's end. The time zone at start is one that
// ICU maps back to Windows' own key for the zone; the zone is not
// changed, which would change the machine's clock for every program.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"
#include "maul-window/system.h"

#include <string.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
// After windows.h, whose types it uses.
#include <dwmapi.h>

#define DEADLINE_MS 10000u

// DWMWA_USE_IMMERSIVE_DARK_MODE, which older SDKs and mingw lack.
#define DARK_MODE_ATTRIBUTE 20

#define PERSONALIZE   L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"
#define DWM           L"Software\\Microsoft\\Windows\\DWM"
#define ACCESSIBILITY L"Software\\Microsoft\\Accessibility"

// A setting of the user's registry, and whether it was set before.
typedef struct Setting
{
    LPCWSTR key;
    LPCWSTR name;
    DWORD value;
    bool present;
} Setting;

typedef enum Phase
{
    phaseCreate,
    phaseChange,
    phaseRestore,
    phaseDone,
} Phase;

typedef struct Program
{
    Phase phase;
    ULONGLONG startMs;
    mwinWindowId window;
    HWND hwnd;
    Setting settings[3];
    // What the test sets, each other than the user's.
    DWORD light;
    DWORD accent;
    DWORD scale;
    BOOL animations;
    bool animationsSet;
    bool changed;
    bool timedOut;
} Program;

static void Save(Setting* setting)
{
    DWORD size = sizeof(setting->value);
    setting->present =
        RegGetValueW(HKEY_CURRENT_USER, setting->key, setting->name, RRF_RT_REG_DWORD, nullptr,
                     &setting->value, &size) == ERROR_SUCCESS;
}

static void Set(const Setting* setting, DWORD value)
{
    CHECK(RegSetKeyValueW(HKEY_CURRENT_USER, setting->key, setting->name, REG_DWORD, &value,
                          sizeof(value)) == ERROR_SUCCESS,
          "a setting of the user's");
}

static void Restore(const Setting* setting)
{
    if (setting->present)
    {
        Set(setting, setting->value);
    }
    else
    {
        (void)RegDeleteKeyValueW(HKEY_CURRENT_USER, setting->key, setting->name);
    }
}

static void Collect(Program* program, mwinContext* context)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        program->changed |= event.kind == mwin_eventThemeChanged;
        if (event.kind == mwin_eventShown && program->phase == phaseCreate)
        {
            program->changed = true;
        }
    }
}

// Whether Windows is 11, its build 22000 or later, as RtlGetVersion tells.
static bool SnapLayouts(void)
{
    LONG(WINAPI * get)(OSVERSIONINFOW*) = nullptr;
    FARPROC found = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    memcpy((void*)&get, (const void*)&found, sizeof(get));
    OSVERSIONINFOW version = {.dwOSVersionInfoSize = sizeof(version)};
    return get != nullptr && get(&version) == 0 && version.dwMajorVersion >= 10 &&
           version.dwBuildNumber >= 22000;
}

// ICU's ucal_getWindowsTimeZoneID, the map back from an IANA id.
typedef int32_t(__cdecl* WindowsIdOf)(const WCHAR* id, int32_t length, WCHAR* key, int32_t capacity,
                                      int* status);

static void CheckTimeZone(mwinContext* context)
{
    char zone[MWIN_TIME_ZONE_BYTES];
    size_t length = 0;
    CHECK(mwinContext_GetTimeZone(context, zone, sizeof(zone), &length) == mwin_success &&
              length > 0,
          "a time zone");
    HMODULE icu = LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    FARPROC found = icu != nullptr ? GetProcAddress(icu, "ucal_getWindowsTimeZoneID") : nullptr;
    WindowsIdOf back = nullptr;
    memcpy((void*)&back, (const void*)&found, sizeof(back));
    WCHAR id[MWIN_TIME_ZONE_BYTES + 1] = {0};
    for (size_t i = 0; i < length; i++)
    {
        id[i] = (WCHAR)(unsigned char)zone[i];
    }
    WCHAR key[128] = {0};
    int status = 0;
    DYNAMIC_TIME_ZONE_INFORMATION windows = {0};
    CHECK(back != nullptr && back(id, (int32_t)length, key, 128, &status) > 0 && status <= 0 &&
              GetDynamicTimeZoneInformation(&windows) != TIME_ZONE_ID_INVALID &&
              wcscmp(key, windows.TimeZoneKeyName) == 0,
          "the zone ICU maps back to Windows' key");
    if (icu != nullptr)
    {
        FreeLibrary(icu);
    }
}

static void CheckStart(mwinContext* context, const Program* program)
{
    mwinSystemFacts facts;
    CHECK(mwinContext_GetSystemFacts(context, &facts) == mwin_success, "the facts");
    const Setting* theme = &program->settings[0];
    CHECK(facts.theme == (!theme->present     ? mwin_themeUnknown
                          : theme->value != 0 ? mwin_themeLight
                                              : mwin_themeDark),
          "the theme as the registry has it");
    CHECK(facts.onBattery <= mwin_yes && facts.lowPower <= mwin_yes, "power facts");
    CHECK(facts.reducedMotion == !program->animations, "motion as the animation setting has it");
    CHECK(facts.snapLayouts == SnapLayouts(), "snap layouts on Windows 11 alone");
    WCHAR first[LOCALE_NAME_MAX_LENGTH * 4] = {0};
    ULONG count = 0;
    ULONG units = sizeof(first) / sizeof(first[0]);
    char locales[256];
    size_t length = 0;
    CHECK(GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, first, &units) &&
              mwinContext_GetPreferredLocales(context, locales, sizeof(locales), &length) ==
                  mwin_success,
          "the preferred locales");
    char expected[LOCALE_NAME_MAX_LENGTH] = {0};
    int bytes =
        WideCharToMultiByte(CP_UTF8, 0, first, -1, expected, sizeof(expected), nullptr, nullptr);
    CHECK(bytes > 1 && length >= (size_t)bytes - 1 &&
              memcmp(locales, expected, (size_t)bytes - 1) == 0,
          "the first locale is Windows' first language");
    CheckTimeZone(context);
}

static void CheckChanged(mwinContext* context, const Program* program)
{
    mwinSystemFacts facts;
    mwinTheme theme = program->light != 0 ? mwin_themeLight : mwin_themeDark;
    // The accent as 0xAABBGGRR, from Windows' 0xAARRGGBB.
    uint32_t accent = (program->accent & 0xFFu) << 24 | ((program->accent >> 8) & 0xFFu) << 16 |
                      ((program->accent >> 16) & 0xFFu) << 8 | 0xFFu;
    CHECK(mwinContext_GetSystemFacts(context, &facts) == mwin_success && facts.theme == theme &&
              facts.hasAccent && facts.accent == accent &&
              facts.textScale == (float)program->scale / 100.0f,
          "the theme, the accent and the text scale set");
    CHECK(!program->animationsSet || facts.reducedMotion, "no animations: less motion");
    // Where Windows reports the attribute, the frame follows the theme.
    BOOL dark = FALSE;
    CHECK(DwmGetWindowAttribute(program->hwnd, DARK_MODE_ATTRIBUTE, &dark, sizeof(dark)) != S_OK ||
              (dark != FALSE) == (theme == mwin_themeDark),
          "the title bar as dark as the theme");
}

static void Advance(Program* program, mwinContext* context)
{
    switch (program->phase)
    {
    case phaseCreate:
    {
        mwinNativeHandles handles;
        CHECK(mwinWindow_GetNativeHandles(context, program->window, &handles) == mwin_success,
              "the window's HWND");
        program->hwnd = handles.handles.win32.hwnd;
        CheckStart(context, program);
        Set(&program->settings[0], program->light);
        Set(&program->settings[1], program->accent);
        Set(&program->settings[2], program->scale);
        program->animationsSet =
            SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)(UINT_PTR)FALSE, 0);
        SendMessageW(program->hwnd, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
        break;
    }
    case phaseChange:
        CheckChanged(context, program);
        for (int i = 0; i < 3; i++)
        {
            Restore(&program->settings[i]);
        }
        if (program->animationsSet)
        {
            (void)SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0,
                                        (PVOID)(UINT_PTR)program->animations, 0);
        }
        SendMessageW(program->hwnd, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
        break;
    default:
        CheckStart(context, program);
        break;
    }
    program->phase += 1;
    program->changed = false;
    program->startMs = GetTickCount64();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    program->startMs = GetTickCount64();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    Collect(program, context);
    if (program->changed)
    {
        Advance(program, context);
    }
    else if (GetTickCount64() - program->startMs > DEADLINE_MS)
    {
        (void)printf("timed out in phase %d\n", (int)program->phase);
        program->timedOut = true;
        return mwin_frameStop;
    }
    else
    {
        // hygiene: yields between frames; the wait ends on a report, within the deadline
        Sleep(1);
    }
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    Program program = {
        .settings = {{PERSONALIZE, L"AppsUseLightTheme", 0, false},
                     {DWM, L"AccentColor", 0, false},
                     {ACCESSIBILITY, L"TextScaleFactor", 0, false}},
    };
    for (int i = 0; i < 3; i++)
    {
        Save(&program.settings[i]);
    }
    // Each other than the user's, so Windows' announcement changes them.
    const Setting* saved = program.settings;
    program.light = saved[0].present && saved[0].value == 0 ? 1 : 0;
    program.accent = saved[1].present && saved[1].value == 0xFF332211u ? 0xFF665544u : 0xFF332211u;
    program.scale = saved[2].present && saved[2].value == 150 ? 175 : 150;
    program.animations = TRUE;
    (void)SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &program.animations, 0);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs on Windows");
    CHECK(!program.timedOut, "every phase completes in time");
    CHECK(program.phase == phaseDone, "every phase ran");
    CHECK(program.hwnd != nullptr && !IsWindow(program.hwnd),
          "the window left open destroyed at the program's end");
    return s_failures == 0 ? 0 : 1;
}
