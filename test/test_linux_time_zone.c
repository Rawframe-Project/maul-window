// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The time zone on Linux against a folder of the test's own in place of
// /etc, on the test backend's context:
// - localtime linking through zoneinfo names the zone, and the folder is
//   watched;
// - a new link renamed into place (as timedatectl does) is read again,
//   but not before half a second since the last look, and a "posix/"
//   before the name is the database's variant;
// - one removed and made again (as ln -sf does), through a second,
//   relative link, with a "right/" variant;
// - links that loop name no zone;
// - without localtime, timezone's first line; written again the same,
//   or another file of the folder written, nothing told;
// - a timezone line that climbs out of the database, or longer than an
//   id, names none; one without its end is read;
// - localtime linking to a file outside the database, neither localtime
//   nor timezone, or a timezone that is a folder, names none;
// - TZ: an id with or without ':', empty for UTC, a path through
//   zoneinfo, a POSIX rule that can be no id, and the folder's localtime
//   read as if TZ were not set; the folder is watched only then;
// - a path names the zone after its last "zoneinfo/", none without one.
// Not exercised: the watch's queue overflowing.

#include "linux_time_zone.h"
#include "test_program.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SECOND 1000000000ull

static char s_root[] = "/tmp/mwin-zone-XXXXXX";
static mwinLinuxTimeZone s_zone;

static void PathOf(char* out, size_t size, const char* name)
{
    (void)snprintf(out, size, "%s/%s", s_root, name);
}

// A link made under another name and renamed into place.
static void Link(const char* name, const char* target)
{
    char made[256];
    char place[256];
    PathOf(made, sizeof(made), "made-link");
    PathOf(place, sizeof(place), name);
    (void)unlink(made);
    CHECK(symlink(target, made) == 0 && rename(made, place) == 0, "a link renamed into place");
}

static void Remove(const char* name)
{
    char path[256];
    PathOf(path, sizeof(path), name);
    (void)unlink(path);
}

static void Write(const char* name, const char* text)
{
    char path[256];
    PathOf(path, sizeof(path), name);
    FILE* file = fopen(path, "w");
    if (file != nullptr)
    {
        (void)fputs(text, file);
        (void)fclose(file);
    }
}

static bool ZoneIs(const mwinContext* context, const char* id)
{
    char read[MWIN_TIME_ZONE_BYTES];
    size_t length = 99;
    return mwinContext_GetTimeZone(context, read, sizeof(read), &length) == mwin_success &&
           length == strlen(id) && memcmp(read, id, length) == 0;
}

static int Changes(const Program* program)
{
    int count = 0;
    for (int i = 0; i < program->eventCount; i++)
    {
        count += program->events[i].kind == mwin_eventTimeZoneChanged;
    }
    return count;
}

static void WatchStep(Program* program, mwinContext* context, int step)
{
    Drain(program, context);
    uint64_t now = (uint64_t)step * SECOND;
    // Two looks a step, each past the half second since the last.
    uint64_t later = 2 * now;
    switch (step)
    {
    case 0:
        CHECK(unsetenv("TZ") == 0, "no TZ");
        Link("localtime", "../usr/share/zoneinfo/Europe/Istanbul");
        mwinTimeZoneStart(&s_zone, context, s_root, now);
        CHECK(s_zone.watch >= 0 && ZoneIs(context, "Europe/Istanbul"),
              "localtime names the zone, and the folder is watched");
        break;
    case 1:
        CHECK(Changes(program) == 1, "told once");
        Link("localtime", "/usr/share/zoneinfo/posix/America/New_York");
        mwinTimeZonePump(&s_zone, now - SECOND / 2 - 1);
        CHECK(ZoneIs(context, "Europe/Istanbul"), "not read before half a second");
        mwinTimeZonePump(&s_zone, now);
        CHECK(ZoneIs(context, "America/New_York"), "a link renamed into place read again");
        break;
    case 2:
    {
        CHECK(Changes(program) == 1, "told once");
        char path[256];
        Remove("chain");
        Remove("localtime");
        PathOf(path, sizeof(path), "localtime");
        CHECK(symlink("chain", path) == 0, "a link made again");
        Link("chain", "/usr/share/zoneinfo/right/Asia/Tokyo");
        mwinTimeZonePump(&s_zone, now);
        CHECK(ZoneIs(context, "Asia/Tokyo"), "through a second, relative link");
        break;
    }
    case 3:
        CHECK(Changes(program) == 1, "told once");
        Link("chain", "localtime");
        Link("localtime", "chain");
        mwinTimeZonePump(&s_zone, now);
        CHECK(ZoneIs(context, ""), "links that loop name none");
        break;
    case 4:
        CHECK(Changes(program) == 1, "told once");
        Remove("localtime");
        Remove("chain");
        Write("timezone", "Europe/Berlin\n");
        mwinTimeZonePump(&s_zone, now);
        CHECK(ZoneIs(context, "Europe/Berlin"), "timezone's first line");
        break;
    case 5:
        CHECK(Changes(program) == 1, "told once");
        Write("timezone", "Europe/Berlin\n");
        Write("hosts", "127.0.0.1 localhost\n");
        mwinTimeZonePump(&s_zone, now);
        CHECK(ZoneIs(context, "Europe/Berlin"), "the same");
        break;
    case 6:
        CHECK(Changes(program) == 0, "the same line, or another file, tells nothing");
        Write("timezone", "../../etc/passwd\n");
        mwinTimeZonePump(&s_zone, now);
        CHECK(ZoneIs(context, ""), "a line out of the database names none");
        break;
    case 7:
    {
        Write("timezone", "Europe/Rome");
        mwinTimeZonePump(&s_zone, now);
        CHECK(ZoneIs(context, "Europe/Rome"), "a line without its end");
        char line[MWIN_TIME_ZONE_BYTES + 8];
        memset(line, 'A', sizeof(line) - 1);
        line[sizeof(line) - 1] = '\0';
        Write("timezone", line);
        mwinTimeZonePump(&s_zone, now + SECOND);
        CHECK(ZoneIs(context, ""), "a line longer than an id names none");
        break;
    }
    case 8:
        Write("timezone", "Europe/Rome\n");
        mwinTimeZonePump(&s_zone, later);
        // A known zone first, so the none below is localtime's own.
        CHECK(ZoneIs(context, "Europe/Rome"), "timezone before localtime is linked");
        Write("plain", "x");
        Link("localtime", "plain");
        mwinTimeZonePump(&s_zone, later + SECOND);
        CHECK(ZoneIs(context, ""), "localtime linking to a file outside the database names none");
        break;
    case 9:
        Remove("localtime");
        mwinTimeZonePump(&s_zone, later);
        CHECK(ZoneIs(context, "Europe/Rome"), "timezone once localtime is gone");
        Remove("timezone");
        mwinTimeZonePump(&s_zone, later + SECOND);
        CHECK(ZoneIs(context, ""), "neither localtime nor timezone names none");
        break;
    case 10:
    {
        Write("timezone", "Europe/Rome\n");
        mwinTimeZonePump(&s_zone, later);
        CHECK(ZoneIs(context, "Europe/Rome"), "timezone again");
        char path[256];
        Remove("timezone");
        PathOf(path, sizeof(path), "timezone");
        CHECK(mkdir(path, 0700) == 0, "a folder named timezone");
        mwinTimeZonePump(&s_zone, later + SECOND);
        CHECK(ZoneIs(context, ""), "a timezone that is a folder names none");
        (void)rmdir(path);
        mwinTimeZoneStop(&s_zone);
        program->done = true;
        break;
    }
    default:
        break;
    }
}

// The zone TZ gives, and whether the folder was watched.
static bool TzGives(mwinContext* context, const char* tz, const char* id, bool watched)
{
    CHECK(setenv("TZ", tz, 1) == 0, "TZ set");
    mwinTimeZoneStart(&s_zone, context, s_root, 0);
    bool gives = ZoneIs(context, id) && (s_zone.watch >= 0) == watched;
    mwinTimeZoneStop(&s_zone);
    return gives;
}

static void TzStep(Program* program, mwinContext* context, int step)
{
    (void)step;
    Write("timezone", "Europe/Berlin\n");
    CHECK(TzGives(context, "Europe/Paris", "Europe/Paris", false) &&
              TzGives(context, ":Asia/Kolkata", "Asia/Kolkata", false),
          "an id, with or without ':', and no watch");
    CHECK(TzGives(context, "", "UTC", false), "empty for UTC");
    CHECK(TzGives(context, ":/usr/share/zoneinfo/Pacific/Auckland", "Pacific/Auckland", false),
          "a path through zoneinfo");
    CHECK(TzGives(context, "<+03>-3", "", false), "a POSIX rule names none");
    char local[300];
    (void)snprintf(local, sizeof(local), ":%s/localtime", s_root);
    CHECK(TzGives(context, local, "Europe/Berlin", true),
          "the folder's localtime as if TZ were not set, watched");
    CHECK(unsetenv("TZ") == 0, "TZ unset");
    program->done = true;
}

int main(void)
{
    if (mkdtemp(s_root) == nullptr)
    {
        perror("FAIL: mkdtemp");
        return 1;
    }
    Program watch = {.step = WatchStep};
    CHECK(Run(&watch) == mwin_success && watch.done, "the watch runs");
    Program tz = {.step = TzStep};
    CHECK(Run(&tz) == mwin_success && tz.done, "TZ runs");
    const char* id = nullptr;
    CHECK(mwinLinuxZoneOfPath("/a/zoneinfo/b/zoneinfo/Europe/Rome", &id) == 11 &&
              memcmp(id, "Europe/Rome", 11) == 0,
          "a path's zone after its last zoneinfo");
    CHECK(mwinLinuxZoneOfPath("/usr/share/zoneinfo", &id) == 0 && id == nullptr,
          "none without zoneinfo/");
    static const char* const made[] = {"localtime", "chain", "made-link",
                                       "timezone",  "hosts", "plain"};
    for (size_t i = 0; i < sizeof(made) / sizeof(made[0]); i++)
    {
        Remove(made[i]);
    }
    (void)rmdir(s_root);
    return s_failures == 0 ? 0 : 1;
}
