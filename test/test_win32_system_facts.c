// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The Win32 backend's reading of what Windows reports, without Windows'
// settings: the power source from each AC line state and battery flag
// (no battery, the flag unknown, a battery charging), battery saver; the
// text scale at the ends of its range and past them; the preferred UI
// languages joined with commas, one language, and none; a Windows zone's
// key mapped to its IANA id through stand-ins for ICU's map, with the
// region handed on, and none where the map fails, has none, gives an id
// past the room or one that is not ASCII. ICU's own map is exercised by
// test_win32_system.

#include "test_harness.h"
#include "win32_system.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

static mwinSystemFacts Power(BYTE line, BYTE battery, BYTE saver)
{
    SYSTEM_POWER_STATUS power = {.ACLineStatus = line, .BatteryFlag = battery};
    power.SystemStatusFlag = saver;
    mwinSystemFacts facts = {0};
    mwinWin32PowerFacts(&power, &facts);
    return facts;
}

static void TestPower(void)
{
    CHECK(Power(0, 1, 0).onBattery == mwin_yes && Power(0, 1, 0).lowPower == mwin_no,
          "off the line: on the battery, no saver");
    CHECK(Power(1, 8, 0).onBattery == mwin_no, "on the line, the battery charging: not on it");
    CHECK(Power(255, 1, 0).onBattery == mwin_unknown, "the line unknown: unknown");
    CHECK(Power(0, 128, 0).onBattery == mwin_no, "no battery: never on one");
    CHECK(Power(0, 255, 0).onBattery == mwin_yes, "the battery flag unknown: the line tells");
    CHECK(Power(0, 1, 1).lowPower == mwin_yes, "battery saver on");
}

static void TestTextScale(void)
{
    CHECK(mwinWin32TextScaleOf(100) == 1.0f && mwinWin32TextScaleOf(225) == 2.25f &&
              mwinWin32TextScaleOf(500) == 5.0f,
          "the setting's percent, to 500");
    CHECK(mwinWin32TextScaleOf(99) == 1.0f && mwinWin32TextScaleOf(501) == 1.0f &&
              mwinWin32TextScaleOf(0) == 1.0f,
          "past the range: no setting");
}

static void TestLocales(void)
{
    WCHAR two[] = L"en-US\0tr-TR\0";
    uint32_t length = mwinWin32JoinLocales(two, (ULONG)(sizeof(two) / sizeof(two[0])));
    CHECK(length == 11 && wmemcmp(two, L"en-US,tr-TR", 11) == 0 && two[11] == 0,
          "two languages joined with a comma");
    WCHAR one[] = L"de-DE\0";
    length = mwinWin32JoinLocales(one, (ULONG)(sizeof(one) / sizeof(one[0])));
    CHECK(length == 5 && wmemcmp(one, L"de-DE", 5) == 0 && one[5] == 0, "one language");
    WCHAR none[] = L"\0";
    CHECK(mwinWin32JoinLocales(none, 2) == 0 && mwinWin32JoinLocales(none, 1) == 0 &&
              mwinWin32JoinLocales(none, 0) == 0,
          "none");
}

// ICU's map as Windows' tables have it for two zones; the region it was
// handed.
static char s_region[3];

static int32_t __cdecl MapZone(const WCHAR* key, int32_t length, const char* region, WCHAR* id,
                               int32_t capacity, int* status)
{
    (void)length;
    (void)snprintf(s_region, sizeof(s_region), "%s", region != nullptr ? region : "");
    const WCHAR* found = wcscmp(key, L"Turkey Standard Time") == 0 ? L"Europe/Istanbul"
                         : wcscmp(key, L"W. Europe Standard Time") == 0 && region != nullptr &&
                                 strcmp(region, "NL") == 0
                             ? L"Europe/Amsterdam"
                             : nullptr;
    if (found == nullptr)
    {
        return 0;
    }
    int32_t units = (int32_t)wcslen(found);
    if (units > capacity)
    {
        *status = 15; // U_BUFFER_OVERFLOW_ERROR
        return units;
    }
    wmemcpy(id, found, (size_t)units);
    return units;
}

static int32_t __cdecl FailZone(const WCHAR* key, int32_t length, const char* region, WCHAR* id,
                                int32_t capacity, int* status)
{
    (void)key;
    (void)length;
    (void)region;
    (void)id;
    (void)capacity;
    *status = 1; // U_ILLEGAL_ARGUMENT_ERROR
    return 0;
}

static int32_t __cdecl LongZone(const WCHAR* key, int32_t length, const char* region, WCHAR* id,
                                int32_t capacity, int* status)
{
    (void)key;
    (void)length;
    (void)region;
    (void)status;
    for (int32_t i = 0; i < capacity; i++)
    {
        id[i] = L'A';
    }
    return capacity;
}

static int32_t __cdecl WideZone(const WCHAR* key, int32_t length, const char* region, WCHAR* id,
                                int32_t capacity, int* status)
{
    (void)key;
    (void)length;
    (void)region;
    (void)capacity;
    (void)status;
    wmemcpy(id, L"Europe/K\u00F6ln", 11);
    return 11;
}

static void TestZones(void)
{
    char id[MWIN_TIME_ZONE_BYTES];
    uint32_t length = mwinWin32ZoneOf(MapZone, L"Turkey Standard Time", nullptr, id);
    CHECK(length == 15 && memcmp(id, "Europe/Istanbul", 15) == 0 && s_region[0] == '\0',
          "a key mapped to its zone's own city");
    length = mwinWin32ZoneOf(MapZone, L"W. Europe Standard Time", "NL", id);
    CHECK(length == 16 && memcmp(id, "Europe/Amsterdam", 16) == 0 && strcmp(s_region, "NL") == 0,
          "the region handed on");
    CHECK(mwinWin32ZoneOf(MapZone, L"Nowhere Standard Time", nullptr, id) == 0,
          "a key the map has no zone for");
    CHECK(mwinWin32ZoneOf(MapZone, L"", nullptr, id) == 0 &&
              mwinWin32ZoneOf(nullptr, L"Turkey Standard Time", nullptr, id) == 0,
          "no key, or no map (Windows before 10 1903)");
    CHECK(mwinWin32ZoneOf(FailZone, L"Turkey Standard Time", nullptr, id) == 0, "the map failing");
    CHECK(mwinWin32ZoneOf(LongZone, L"Turkey Standard Time", nullptr, id) == 0,
          "an id past the room");
    CHECK(mwinWin32ZoneOf(WideZone, L"Turkey Standard Time", nullptr, id) == 0,
          "an id that is not ASCII");
}

int main(void)
{
    TestPower();
    TestTextScale();
    TestLocales();
    TestZones();
    return s_failures == 0 ? 0 : 1;
}
