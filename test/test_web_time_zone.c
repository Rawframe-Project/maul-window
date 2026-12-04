// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The web backend's time zone in headless Chrome, as the zone Intl
// resolves changes: read with the facts when the languages change, and
// when the page shows again; a zone with a lone surrogate, which a
// page's script can give, and one that climbs out of the database are
// none; a zone named again after them is read; Intl throwing is none.

#include "test_harness.h"
#include "web_js.h"

#include "maul-window/event.h"
#include "maul-window/system.h"

#include <string.h>

#define DEADLINE_MS 10000.0
#define MAX_RECORDS 32

typedef enum Phase
{
    phaseFirst,
    phaseShown,
    phaseLone,
    phaseClimbs,
    phaseAgain,
    phaseThrows,
    phaseDone,
} Phase;

typedef struct Program
{
    Phase phase;
    double startMs;
    mwinEvent records[MAX_RECORDS];
    int count;
    bool timedOut;
} Program;

// clang-format off
// Makes Intl resolve a zone, as a system whose zone changed would, and
// tells the page: by a change of the languages, or by showing it again.
EM_JS(void, SetZone, (const char* zone, int shown), {
    const given = UTF8ToString(zone);
    Intl.DateTimeFormat.prototype.resolvedOptions = () => ({timeZone: given});
    if (shown) {
        document.dispatchEvent(new Event('visibilitychange'));
    } else {
        window.dispatchEvent(new Event('languagechange'));
    }
});

// Makes Intl resolve "Europe/X" with a lone U+D800 after it.
EM_JS(void, SetLoneZone, (void), {
    const given = 'Europe/X' + String.fromCharCode(0xD800);
    Intl.DateTimeFormat.prototype.resolvedOptions = () => ({timeZone: given});
    window.dispatchEvent(new Event('languagechange'));
});

// Makes Intl throw.
EM_JS(void, SetThrowingZone, (void), {
    Intl.DateTimeFormat.prototype.resolvedOptions = () => { throw new Error('no zone'); };
    window.dispatchEvent(new Event('languagechange'));
});
// clang-format on

static bool Changed(const Program* program)
{
    for (int i = 0; i < program->count; i++)
    {
        if (program->records[i].kind == mwin_eventTimeZoneChanged)
        {
            return true;
        }
    }
    return false;
}

static bool ZoneIs(const mwinContext* context, const char* id)
{
    char zone[MWIN_TIME_ZONE_BYTES];
    size_t length = 99;
    return mwinContext_GetTimeZone(context, zone, sizeof(zone), &length) == mwin_success &&
           length == strlen(id) && memcmp(zone, id, length) == 0;
}

static void Advance(Program* program, mwinContext* context)
{
    switch (program->phase)
    {
    case phaseFirst:
        CHECK(ZoneIs(context, "Europe/Istanbul"), "read with the facts");
        SetZone("America/Sao_Paulo", 1);
        break;
    case phaseShown:
        CHECK(ZoneIs(context, "America/Sao_Paulo"), "read when the page shows again");
        SetLoneZone();
        break;
    case phaseLone:
        CHECK(ZoneIs(context, ""), "a lone surrogate is none");
        SetZone("Asia/Kolkata", 0);
        break;
    case phaseClimbs:
        CHECK(ZoneIs(context, "Asia/Kolkata"), "named again");
        SetZone("../etc/passwd", 0);
        break;
    case phaseAgain:
        CHECK(ZoneIs(context, ""), "one out of the database is none");
        SetZone("Pacific/Auckland", 0);
        break;
    case phaseThrows:
        CHECK(ZoneIs(context, "Pacific/Auckland"), "and again");
        SetThrowingZone();
        break;
    default:
        CHECK(ZoneIs(context, ""), "Intl throwing is none");
        break;
    }
    program->phase += 1;
    program->count = 0;
    program->startMs = mwinWebNow();
}

static mwinResult Init(mwinContext* context, void* user)
{
    (void)context;
    Program* program = user;
    program->startMs = mwinWebNow();
    SetZone("Europe/Istanbul", 0);
    return mwin_success;
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success && program->count < MAX_RECORDS)
    {
        program->records[program->count++] = event;
    }
    if (Changed(program))
    {
        Advance(program, context);
    }
    if (program->phase == phaseDone)
    {
        return mwin_frameStop;
    }
    if (mwinWebNow() - program->startMs > DEADLINE_MS)
    {
        (void)printf("timed out in phase %d\n", (int)program->phase);
        program->timedOut = true;
        return mwin_frameStop;
    }
    return mwin_frameContinue;
}

static void Quit(mwinContext* context, mwinResult status, void* user)
{
    (void)context;
    const Program* program = user;
    CHECK(status == mwin_success && !program->timedOut && program->phase == phaseDone,
          "every phase ran in time");
    (void)printf("mwin-test: exit %d\n", s_failures == 0 ? 0 : 1);
}

int main(void)
{
    static Program program;
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.quit = Quit;
    def.user = &program;
    // With Emscripten mwinRun returns only when init failed; without it,
    // it returns once init succeeded and the page's frames run the program
    // on. Either way quit reports.
    if (mwinRun(&def) == mwin_success)
    {
        return 0;
    }
    (void)printf("mwin-test: exit 1\n");
    return 1;
}
