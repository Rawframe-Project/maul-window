// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The system facts contract against the test backend: the look and the
// power each notify only when they change, the preferred locales and
// the leading tags kept of a list past the limit, the time zone and
// the ids taken as none, the keyboard layout's change, a window's safe area, and the on-screen
// keyboard's request and the part of the window it covers, and the record the test platform keeps
// of it.

#include "test_program.h"

#include <string.h>

// A list past the limit, 256 bytes, keeps its leading tags that fit:
// of 50 "ab-CD," the first 42 tags, 251 bytes; of a tag of 256 bytes
// and another, the first; of a tag past the limit alone, none.
static bool LongLocales(mwinContext* context)
{
    static char list[300];
    static char read[300];
    size_t length = 0;
    for (size_t i = 0; i < sizeof(list); i += 6)
    {
        memcpy(list + i, "ab-CD,", 6);
    }
    bool tags =
        mwinContext_SetTestLocales(context, list, sizeof(list)) == mwin_success &&
        mwinContext_GetPreferredLocales(context, read, sizeof(read), &length) == mwin_success &&
        length == 251 && memcmp(read, list, 251) == 0;
    memset(list, 'x', sizeof(list));
    list[256] = ',';
    bool whole =
        mwinContext_SetTestLocales(context, list, sizeof(list)) == mwin_success &&
        mwinContext_GetPreferredLocales(context, read, sizeof(read), &length) == mwin_success &&
        length == 256 && memcmp(read, list, 256) == 0;
    list[256] = 'x';
    bool none =
        mwinContext_SetTestLocales(context, list, sizeof(list)) == mwin_success &&
        mwinContext_GetPreferredLocales(context, read, sizeof(read), &length) == mwin_success &&
        length == 0;
    return tags && whole && none;
}

static void FactsStep(Program* program, mwinContext* context, int step)
{
    mwinSystemFacts facts;
    if (step == 0)
    {
        CHECK(mwinContext_GetSystemFacts(context, &facts) == mwin_success &&
                  facts.theme == mwin_themeUnknown && facts.textScale == 1.0f &&
                  facts.onBattery == mwin_unknown,
              "nothing known at first");
        CHECK(mwinContext_SetTestLocales(context, "tr-TR,en-GB", 11) == mwin_success, "locales");
        facts.theme = mwin_themeDark;
        facts.hasAccent = true;
        facts.accent = 0x3D7EFFFFu;
        CHECK(mwinContext_SetTestSystemFacts(context, &facts) == mwin_success, "dark");
        facts.textScale = 1.25f;
        CHECK(mwinContext_SetTestSystemFacts(context, &facts) == mwin_success, "and larger text");
        facts.onBattery = mwin_yes;
        CHECK(mwinContext_SetTestSystemFacts(context, &facts) == mwin_success, "on battery");
        CHECK(mwinContext_SetTestSystemFacts(context, &facts) == mwin_success, "the same again");
        // The same again after the facts: a record would move behind them.
        CHECK(mwinContext_SetTestLocales(context, "tr-TR,en-GB", 11) == mwin_success,
              "the same locales again");
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        static const mwinEventKind expected[] = {mwin_eventLocaleChanged, mwin_eventThemeChanged,
                                                 mwin_eventPowerChanged};
        CHECK(Types(program, expected, 3), "one record per change, merged, none for no change");
        mwinEvent layout = {.kind = mwin_eventKeyboardLayoutChanged};
        CHECK(mwinContext_PostTestEvent(context, &layout) == mwin_success, "the layout changes");
        return;
    }
    CHECK(program->eventCount == 1 && program->events[0].kind == mwin_eventKeyboardLayoutChanged,
          "the layout's change comes at the pump");
    CHECK(mwinContext_GetSystemFacts(context, &facts) == mwin_success && facts.textScale == 1.25f &&
              facts.accent == 0x3D7EFFFFu && facts.onBattery == mwin_yes,
          "the facts read back");
    char locales[16];
    size_t length = 0;
    CHECK(mwinContext_GetPreferredLocales(context, locales, sizeof(locales), &length) ==
                  mwin_success &&
              length == 11 && memcmp(locales, "tr-TR,en-GB", 11) == 0,
          "the locales read back");
    CHECK(mwinContext_GetPreferredLocales(context, locales, 3, &length) == mwin_errorCapacity &&
              length == 11,
          "a short buffer");
    CHECK(mwinContext_GetPreferredLocales(context, locales, 11, &length) == mwin_success &&
              length == 11 &&
              mwinContext_GetPreferredLocales(context, nullptr, 0, &length) == mwin_errorCapacity &&
              length == 11,
          "a buffer of the length exactly, and none to measure with");
    CHECK(mwinContext_SetTestLocales(context, "en-GB,tr-TR", 11) == mwin_success &&
              mwinContext_GetPreferredLocales(context, locales, sizeof(locales), &length) ==
                  mwin_success &&
              length == 11 && memcmp(locales, "en-GB,tr-TR", 11) == 0,
          "another order of the same length");
    CHECK(mwinContext_SetTestLocales(context, nullptr, 0) == mwin_success &&
              mwinContext_GetPreferredLocales(context, locales, sizeof(locales), &length) ==
                  mwin_success &&
              length == 0,
          "no locales");
    CHECK(LongLocales(context), "locales past the limit");
    CHECK(mwinContext_SetTestLocales(context, "\xFF", 1) == mwin_errorInvalid, "locales not UTF-8");
    mwinEvent theme = {.kind = mwin_eventThemeChanged};
    CHECK(mwinContext_PostTestEvent(context, &theme) == mwin_errorInvalid,
          "facts are set, not reported");
    program->done = true;
}

static bool ZoneIs(const mwinContext* context, const char* id)
{
    char read[MWIN_TIME_ZONE_BYTES];
    size_t length = 99;
    return mwinContext_GetTimeZone(context, read, sizeof(read), &length) == mwin_success &&
           length == strlen(id) && memcmp(read, id, length) == 0;
}

static int ZoneChanges(const Program* program)
{
    int count = 0;
    for (int i = 0; i < program->eventCount; i++)
    {
        count += program->events[i].kind == mwin_eventTimeZoneChanged;
    }
    return count;
}

// Each an id that cannot be one, taken as none from Europe/Rome.
static bool Refused(mwinContext* context, const char* id, size_t length)
{
    return mwinContext_SetTestTimeZone(context, "Europe/Rome", 11) == mwin_success &&
           mwinContext_SetTestTimeZone(context, id, length) == mwin_success && ZoneIs(context, "");
}

static void ZoneStep(Program* program, mwinContext* context, int step)
{
    Drain(program, context);
    if (step == 0)
    {
        CHECK(ZoneIs(context, ""), "no zone at first");
        CHECK(mwinContext_SetTestTimeZone(context, "Europe/Istanbul", 15) == mwin_success &&
                  mwinContext_SetTestTimeZone(context, "Europe/Istanbul", 15) == mwin_success,
              "a zone, and the same again");
        return;
    }
    if (step == 1)
    {
        CHECK(ZoneChanges(program) == 1 && ZoneIs(context, "Europe/Istanbul"),
              "told once, and read back");
        char zone[MWIN_TIME_ZONE_BYTES];
        size_t length = 0;
        CHECK(mwinContext_GetTimeZone(context, zone, 3, &length) == mwin_errorCapacity &&
                  length == 15 &&
                  mwinContext_GetTimeZone(context, nullptr, 0, &length) == mwin_errorCapacity &&
                  length == 15,
              "a short buffer, and none to measure with");
        CHECK(mwinContext_GetTimeZone(context, nullptr, 4, &length) == mwin_errorInvalid &&
                  length == 0 &&
                  mwinContext_GetTimeZone(nullptr, zone, 4, &length) == mwin_errorInvalid,
              "a NULL buffer with room, or no context");
        CHECK(mwinContext_SetTestTimeZone(context, "America/Argentina/ComodRivadavia", 32) ==
                      mwin_success &&
                  ZoneIs(context, "America/Argentina/ComodRivadavia") &&
                  mwinContext_SetTestTimeZone(context, "Etc/GMT+3", 9) == mwin_success &&
                  ZoneIs(context, "Etc/GMT+3") &&
                  mwinContext_SetTestTimeZone(context, "UTC", 3) == mwin_success &&
                  ZoneIs(context, "UTC"),
              "the database's longest, a sign, a single part");
        static char longest[MWIN_TIME_ZONE_BYTES + 1];
        memset(longest, 'A', sizeof(longest));
        CHECK(mwinContext_SetTestTimeZone(context, longest, MWIN_TIME_ZONE_BYTES) == mwin_success &&
                  mwinContext_GetTimeZone(context, zone, sizeof(zone), &length) == mwin_success &&
                  length == MWIN_TIME_ZONE_BYTES,
              "an id of the room exactly");
        CHECK(Refused(context, longest, sizeof(longest)), "one past it");
        CHECK(Refused(context, "../etc/passwd", 13) && Refused(context, "/Europe/Rome", 12) &&
                  Refused(context, "Europe/", 7) && Refused(context, "Europe//Rome", 12) &&
                  Refused(context, "Etc/+3", 6) && Refused(context, "<+03>-3", 7) &&
                  Refused(context, "Europe/K\xC3\xB6ln", 12) &&
                  Refused(context, "Europe/Rome\n", 12) && Refused(context, "Eur\0pe", 6),
              "a climb, a leading or trailing or doubled slash, a part not begun by a letter, "
              "a POSIX rule, a byte past ASCII, a line's end, a NUL");
        CHECK(mwinContext_SetTestTimeZone(context, nullptr, 0) == mwin_success &&
                  ZoneIs(context, "") &&
                  mwinContext_SetTestTimeZone(context, nullptr, 3) == mwin_errorInvalid,
              "none, and a NULL id with a length");
        return;
    }
    CHECK(ZoneChanges(program) == 1, "the changes of a pump told once");
    program->done = true;
}

static void TestZone(void)
{
    Program program = {.step = ZoneStep};
    CHECK(Run(&program) == mwin_success && program.done, "the program runs");
}

static void TestFacts(void)
{
    Program program = {.step = FactsStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

static void WindowFactsStep(Program* program, mwinContext* context, int step)
{
    mwinWindowId window = program->windows[0];
    mwinWindowState state;
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        mwinEvent safe = {.kind = mwin_eventSafeAreaChanged, .window = window};
        safe.data.insets = (mwinInsets){44.0f, 0.0f, 34.0f, 0.0f};
        CHECK(mwinContext_PostTestEvent(context, &safe) == mwin_success, "a notch");
        CHECK(mwinWindow_RequestVirtualKeyboard(context, window, true, mwin_purposeEmail,
                                                &program->requests[0]) == mwin_success,
              "show the keyboard for an email address");
        CHECK(mwinWindow_RequestVirtualKeyboard(context, window, true, 9, nullptr) ==
                  mwin_errorInvalid,
              "an unknown purpose");
        return;
    }
    if (step == 2)
    {
        static const mwinEventKind expected[] = {mwin_eventSafeAreaChanged,
                                                 mwin_eventVirtualKeyboardChanged,
                                                 mwin_eventRequestCompleted};
        CHECK(Types(program, expected, 3) &&
                  program->events[2].data.completion.kind == mwin_requestVirtualKeyboard,
              "the safe area, then the keyboard and its completion");
        CHECK(mwinWindow_GetState(context, window, &state) == mwin_success &&
                  state.safeArea.top == 44.0f && state.virtualKeyboard.height == 192.0f,
              "the state has both");
        bool visible = false;
        mwinInputPurpose purpose = mwin_purposeText;
        CHECK(mwinWindow_GetTestVirtualKeyboard(context, window, &visible, &purpose) ==
                      mwin_success &&
                  visible && purpose == mwin_purposeEmail,
              "the test platform tells the keyboard shown for an email address");
        CHECK(mwinWindow_GetTestVirtualKeyboard(context, window, nullptr, &purpose) ==
                      mwin_errorInvalid &&
                  mwinWindow_GetTestVirtualKeyboard(context, (mwinWindowId){0}, &visible,
                                                    &purpose) == mwin_errorStale,
              "its reader refuses a NULL out and a window not there");
        CHECK(mwinContext_SetTestAnswer(context, mwin_requestVirtualKeyboard,
                                        mwin_outcomeUnsupported) == mwin_success &&
                  mwinWindow_RequestVirtualKeyboard(context, window, false, mwin_purposeUrl,
                                                    nullptr) == mwin_success,
              "a platform without one");
        return;
    }
    CHECK(program->eventCount == 1 &&
              program->events[0].data.completion.outcome == mwin_outcomeUnsupported,
          "answers unsupported");
    bool visible = false;
    mwinInputPurpose purpose = mwin_purposeText;
    CHECK(mwinWindow_GetTestVirtualKeyboard(context, window, &visible, &purpose) == mwin_success &&
              visible && purpose == mwin_purposeEmail,
          "a request not carried out leaves what it read");
    program->done = true;
}

static void TestWindowFacts(void)
{
    Program program = {.step = WindowFactsStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

// The test platform's record of the keyboard and text input: hiding
// the keyboard reads hidden, and a window made in a destroyed one's slot
// (free once its destroyed record is drained) starts with no keyboard,
// no text input and no caret.
static void KeyboardRecordStep(Program* program, mwinContext* context, int step)
{
    mwinWindowId window = program->windows[0];
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        CHECK(mwinWindow_RequestVirtualKeyboard(context, program->windows[0], true,
                                                mwin_purposeNumber, nullptr) == mwin_success &&
                  mwinWindow_RequestTextInput(context, program->windows[0], true, nullptr) ==
                      mwin_success &&
                  mwinWindow_RequestTextInputCaret(context, program->windows[0],
                                                   (mwinRect){1.0f, 2.0f, 3.0f, 4.0f},
                                                   nullptr) == mwin_success,
              "the keyboard and text input asked for");
        return;
    }
    Drain(program, context);
    bool flag = true;
    mwinInputPurpose purpose = mwin_purposeText;
    if (step == 1)
    {
        CHECK(mwinWindow_GetTestVirtualKeyboard(context, window, &flag, &purpose) == mwin_success &&
                  flag && purpose == mwin_purposeNumber,
              "shown for a number");
        CHECK(mwinWindow_RequestVirtualKeyboard(context, window, false, mwin_purposeUrl, nullptr) ==
                  mwin_success,
              "hidden again");
        return;
    }
    if (step == 2)
    {
        CHECK(mwinWindow_GetTestVirtualKeyboard(context, window, &flag, &purpose) == mwin_success &&
                  !flag && purpose == mwin_purposeUrl,
              "a hidden keyboard reads hidden");
        CHECK(mwinWindow_RequestVirtualKeyboard(context, window, true, mwin_purposeEmail,
                                                nullptr) == mwin_success &&
                  mwinDestroyWindow(context, window) == mwin_success,
              "shown again, then the window destroyed");
        return;
    }
    mwinWindowId next = Create(context, nullptr);
    mwinRect caret = {1.0f, 1.0f, 1.0f, 1.0f};
    flag = true;
    purpose = mwin_purposeEmail;
    CHECK(next.index1 == window.index1 &&
              mwinWindow_GetTestVirtualKeyboard(context, next, &flag, &purpose) == mwin_success &&
              !flag && purpose == mwin_purposeText,
          "a window in the same slot starts with the keyboard hidden");
    flag = true;
    CHECK(mwinWindow_GetTestTextInput(context, next, &flag, &caret) == mwin_success && !flag &&
              caret.x == 0.0f && caret.width == 0.0f && caret.height == 0.0f,
          "and without text input or a caret");
    program->done = true;
}

static void TestKeyboardRecord(void)
{
    Program program = {.step = KeyboardRecordStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

int main(void)
{
    TestFacts();
    TestZone();
    TestWindowFacts();
    TestKeyboardRecord();
    return s_failures == 0 ? 0 : 1;
}
