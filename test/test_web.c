// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The web backend in headless Chrome (test/web_runner.cjs): a canvas
// the library makes and one of the page's, and one of the page's whose
// id has a lone surrogate, which no selector can name, refused; their
// CSS sizes and device
// pixels at the page's ratio and after it changes, two of the page's that
// no style sizes keeping their box through both, one opened hidden and
// shown later, one until the page sizes it, and at a ratio of 1 through
// fullscreen and back, their buffers given back, a size, a title, a
// canvas the page collapses to no width not resized, focus, fullscreen
// refused without a user's gesture and granted after a click, then
// left, a window made fullscreen after another click, hiding, the facts
// and locales, the screen's HDR facts, the chords Chrome and Linux
// keep, and closing: the page's canvas stays, the library's goes. With
// each canvas, the host of the program's accessibility elements: right
// after it, over it as it resizes and as the page's resizing moves it,
// letting the pointer through, hidden with it and gone with the window.

#include "test_harness.h"
#include "web_js.h"

#include "maul-window/event.h"
#include "maul-window/input.h"
#include "maul-window/monitor.h"
#include "maul-window/native.h"
#include "maul-window/system.h"

#include <string.h>

#define DEADLINE_MS 10000.0
#define MAX_RECORDS 128

typedef enum Phase
{
    phaseCreate,
    phaseScale,
    phaseResize,
    phaseTitle,
    phaseCollapsed,
    phaseFocus,
    phaseScheme,
    phaseHdr,
    phaseFullscreen,
    phaseClick,
    phaseGranted,
    phaseWindowed,
    phaseClickAgain,
    phaseMadeFullscreen,
    phaseLeft,
    phaseHide,
    phaseDestroy,
    phaseDone,
} Phase;

typedef struct Program
{
    Phase phase;
    double startMs;
    mwinWindowId made;
    mwinWindowId page;
    mwinWindowId plain;
    mwinWindowId hidden;
    mwinWindowId full;
    mwinRequestId odd;
    char madeSelector[128];
    char madeHost[160];
    mwinEvent records[MAX_RECORDS];
    int count;
    int frames;
    bool timedOut;
} Program;

static void Collect(Program* program, mwinContext* context)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success && program->count < MAX_RECORDS)
    {
        program->records[program->count++] = event;
    }
}

// The nth record of a type, of a window or of any (a null id).
static const mwinEvent* Find(const Program* program, mwinEventKind type, mwinWindowId window,
                             int nth)
{
    for (int i = 0; i < program->count; i++)
    {
        const mwinEvent* event = &program->records[i];
        bool mine = window.index1 == 0 || (event->window.index1 == window.index1 &&
                                           event->window.generation == window.generation);
        if (event->kind == type && mine && nth-- == 0)
        {
            return event;
        }
    }
    return nullptr;
}

static const mwinEvent* Last(const Program* program, mwinEventKind type, mwinWindowId window)
{
    const mwinEvent* found = nullptr;
    for (int nth = 0; Find(program, type, window, nth) != nullptr; nth++)
    {
        found = Find(program, type, window, nth);
    }
    return found;
}

static bool SizeIs(const Program* program, mwinWindowId window, float width, float height,
                   uint32_t pixelWidth, uint32_t pixelHeight)
{
    const mwinEvent* size = Last(program, mwin_eventResized, window);
    const mwinEvent* pixels = Last(program, mwin_eventPixelSizeChanged, window);
    return size != nullptr && pixels != nullptr && size->data.size.width == width &&
           size->data.size.height == height && pixels->data.pixelSize.width == pixelWidth &&
           pixels->data.pixelSize.height == pixelHeight;
}

static const mwinWindowId s_any = {0, 0};

EM_JS_DEPS(test_web, "$UTF8ToString");

// What the page shows.
// clang-format off
EM_JS(bool, Finds, (const char* selector), {
    return document.querySelector(UTF8ToString(selector)) !== null;
});

// Whether the host is the canvas's next element, over it, and lets the
// pointer through.
EM_JS(bool, HostOver, (const char* hostSelector, const char* canvasSelector), {
    const host = document.querySelector(UTF8ToString(hostSelector));
    const canvas = document.querySelector(UTF8ToString(canvasSelector));
    if (host === null || canvas === null || canvas.nextElementSibling !== host) {
        return false;
    }
    const a = host.getBoundingClientRect();
    const b = canvas.getBoundingClientRect();
    return getComputedStyle(host).pointerEvents === 'none' && Math.abs(a.left - b.left) < 1 &&
           Math.abs(a.top - b.top) < 1 && Math.abs(a.width - b.width) < 1 &&
           Math.abs(a.height - b.height) < 1;
});

// Moves the canvas, as a page laid out by its width would when the
// browser's window resizes, and tells the page of the resize.
EM_JS(void, ShiftAndResize, (const char* selector, int pixels), {
    document.querySelector(UTF8ToString(selector)).style.marginLeft = pixels + 'px';
    window.dispatchEvent(new Event('resize'));
});

EM_JS(void, SetWidth, (const char* selector, const char* width), {
    document.querySelector(UTF8ToString(selector)).style.width = UTF8ToString(width);
});

EM_JS(bool, IsHidden, (const char* selector), {
    return document.querySelector(UTF8ToString(selector)).style.display === 'none';
});

EM_JS(bool, BackgroundIs, (const char* selector, const char* color), {
    return document.querySelector(UTF8ToString(selector)).style.backgroundColor ===
           UTF8ToString(color);
});

// Sees the canvas's drawing buffer as the browser tells of its new box,
// after the library's observer: what is painted until the next frame.
EM_JS(void, WatchBuffer, (const char* selector), {
    const canvas = document.querySelector(UTF8ToString(selector));
    const seen = Module.testBuffer = {canvas, widths: []};
    seen.observer = new ResizeObserver(() => seen.widths.push(canvas.width));
    seen.observer.observe(canvas);
});

// Whether the buffer first had one width as the box changed, and has
// another now.
EM_JS(bool, BufferWaited, (int before, int now), {
    const seen = Module.testBuffer;
    seen.observer.disconnect();
    console.log('buffer ' + seen.widths.join(' ') + ', now ' + seen.canvas.width);
    return seen.widths.length > 0 && seen.widths.every(width => width === before) &&
           seen.canvas.width === now;
});

EM_JS(bool, LanguagesAre, (const char* text, size_t length), {
    return navigator.languages.join(',') === UTF8ToString(text, length);
});

// A canvas of the page's, of the class "mwin-odd", whose id is "odd"
// and a lone U+D800.
EM_JS(void, AddOddCanvas, (void), {
    const canvas = document.createElement('canvas');
    canvas.className = 'mwin-odd';
    canvas.id = 'odd' + String.fromCharCode(0xD800);
    document.body.appendChild(canvas);
});

// A canvas of the page's that no style sizes: 300 by 150, as its buffer.
EM_JS(void, AddPlainCanvas, (const char* id), {
    const canvas = document.createElement('canvas');
    canvas.id = UTF8ToString(id);
    document.body.appendChild(canvas);
});

// Whether its box is of a width, and its buffer of another, each half as
// high.
EM_JS(bool, PlainIs, (const char* id, int box, int buffer), {
    const canvas = document.getElementById(UTF8ToString(id));
    console.log(canvas.id + ' ' + canvas.clientWidth + ' by ' + canvas.clientHeight + ', buffer ' +
                canvas.width + ' by ' + canvas.height);
    return canvas.clientWidth === box && canvas.clientHeight === box / 2 &&
           canvas.width === buffer && canvas.height === buffer / 2;
});

// The page gives the plain canvas a class, of a layer of its own: "wide"
// for a width alone, "high" for a height alone, or none.
EM_JS(void, SizePlain, (const char* name), {
    if (!document.getElementById('page-layer')) {
        const style = document.createElement('style');
        style.id = 'page-layer';
        style.textContent = '@layer page { .wide { width: 120px; } .high { height: 45px; } }';
        document.head.append(style);
    }
    document.getElementById('plain-canvas').className = UTF8ToString(name);
});

EM_JS(bool, TitleIs, (const char* title), {
    return document.title === UTF8ToString(title);
});
// clang-format on

static bool Ready(Program* program)
{
    switch (program->phase)
    {
    case phaseCreate:
        return Find(program, mwin_eventRequestCompleted, s_any, 4) != nullptr;
    case phaseScale:
    {
        const mwinEvent* pixels = Last(program, mwin_eventPixelSizeChanged, program->made);
        return Find(program, mwin_eventScaleChanged, program->made, 0) != nullptr &&
               pixels != nullptr && pixels->data.pixelSize.width == 960 &&
               pixels->data.pixelSize.height == 600;
    }
    case phaseResize:
        return SizeIs(program, program->made, 400.0f, 200.0f, 1200, 600);
    case phaseCollapsed:
        // Nothing comes: a few frames show it.
        return ++program->frames > 10;
    case phaseFocus:
        return Find(program, mwin_eventFocusGained, program->made, 0) != nullptr &&
               SizeIs(program, program->plain, 120.0f, 60.0f, 360, 180);
    case phaseScheme:
        return Find(program, mwin_eventThemeChanged, s_any, 0) != nullptr;
    case phaseHdr:
        return Find(program, mwin_eventMonitorChanged, s_any, 0) != nullptr;
    case phaseClick:
    case phaseClickAgain:
        return Find(program, mwin_eventButtonUp, program->made, 0) != nullptr;
    case phaseMadeFullscreen:
    {
        const mwinEvent* mode = Last(program, mwin_eventModeChanged, program->full);
        return mode != nullptr && mode->data.mode == mwin_modeBorderlessFullscreen;
    }
    case phaseLeft:
    {
        // A few frames for a box that would grow.
        const mwinEvent* mode = Last(program, mwin_eventModeChanged, program->full);
        return mode != nullptr && mode->data.mode == mwin_modeWindowed && ++program->frames > 10;
    }
    case phaseHide:
        return Find(program, mwin_eventHidden, program->made, 0) != nullptr;
    case phaseDestroy:
        return Find(program, mwin_eventWindowDestroyed, s_any, 1) != nullptr;
    default:
        return Find(program, mwin_eventRequestCompleted, s_any, 0) != nullptr;
    }
}

// The outcome of a request's completion among the records, or -1.
static int OutcomeOf(const Program* program, mwinRequestId request)
{
    for (int i = 0; i < program->count; i++)
    {
        const mwinEvent* event = &program->records[i];
        if (event->kind == mwin_eventRequestCompleted &&
            event->data.completion.request.index1 == request.index1 &&
            event->data.completion.request.generation == request.generation)
        {
            return (int)event->data.completion.outcome;
        }
    }
    return -1;
}

static void CheckCreated(Program* program, mwinContext* context)
{
    CHECK(OutcomeOf(program, program->odd) == mwin_outcomeFailed,
          "a page canvas whose id no selector can name refused");
    CHECK(SizeIs(program, program->made, 320.0f, 200.0f, 640, 400) &&
              SizeIs(program, program->page, 200.0f, 100.0f, 400, 200),
          "CSS sizes, and device pixels at a ratio of 2");
    CHECK(SizeIs(program, program->plain, 300.0f, 150.0f, 600, 300) &&
              PlainIs("plain-canvas", 300, 600) &&
              SizeIs(program, program->hidden, 300.0f, 150.0f, 600, 300),
          "a canvas no style sizes keeps its box, and one opened hidden");
    CHECK(mwinWindow_RequestVisible(context, program->hidden, true, nullptr) == mwin_success,
          "the hidden one shown");
    CHECK(Find(program, mwin_eventScaleChanged, program->made, 0)->data.scale.scale == 2.0f,
          "the scale");
    const mwinEvent* display = Find(program, mwin_eventDisplayChanged, program->made, 0);
    mwinMonitorId screens[2];
    size_t screenCount = 0;
    CHECK(display != nullptr &&
              mwinContext_GetMonitors(context, screens, 2, &screenCount) == mwin_success &&
              screenCount == 1 && display->data.monitor.index1 == screens[0].index1,
          "the window on the screen");
    mwinNativeHandles handles;
    CHECK(mwinWindow_GetNativeHandles(context, program->page, &handles) == mwin_success &&
              handles.platform == mwin_platformWeb && handles.handles.web.selectorLength == 12 &&
              memcmp(handles.handles.web.selector, "#page-canvas", 12) == 0,
          "the page's canvas by its selector");
    CHECK(mwinWindow_GetNativeHandles(context, program->made, &handles) == mwin_success &&
              handles.handles.web.selectorLength < sizeof(program->madeSelector),
          "the made canvas's selector");
    memcpy(program->madeSelector, handles.handles.web.selector, handles.handles.web.selectorLength);
    program->madeSelector[handles.handles.web.selectorLength] = '\0';
    CHECK(Finds(program->madeSelector), "the selector finds the canvas");
    CHECK(BackgroundIs(program->madeSelector, "rgb(169, 162, 163)") &&
              BackgroundIs("#page-canvas", ""),
          "the def's background, and none where it gives none");
    CHECK(mwinWindow_GetNativeHandles(context, program->page, &handles) == mwin_success &&
              handles.handles.web.accessibilityLength == 26 &&
              memcmp(handles.handles.web.accessibility, "#page-canvas-accessibility", 26) == 0 &&
              HostOver("#page-canvas-accessibility", "#page-canvas"),
          "the page canvas's accessibility host, over it");
    CHECK(mwinWindow_GetNativeHandles(context, program->made, &handles) == mwin_success &&
              handles.handles.web.accessibilityLength < sizeof(program->madeHost),
          "the made canvas's accessibility host");
    memcpy(program->madeHost, handles.handles.web.accessibility,
           handles.handles.web.accessibilityLength);
    program->madeHost[handles.handles.web.accessibilityLength] = '\0';
    CHECK(HostOver(program->madeHost, program->madeSelector), "over the made canvas");
    mwinSystemFacts facts;
    CHECK(mwinContext_GetSystemFacts(context, &facts) == mwin_success && facts.reducedMotion &&
              facts.theme == mwin_themeLight,
          "reduced motion and a light scheme, as the runner set them");
    char locales[64];
    size_t length = 0;
    CHECK(mwinContext_GetPreferredLocales(context, locales, sizeof(locales), &length) ==
                  mwin_success &&
              length > 0 && LanguagesAre(locales, length),
          "the preferred languages");
    mwinKeyReach closeTab = 0;
    mwinKeyReach copy = 0;
    mwinKeyReach super = 0;
    mwinKeyReach plain = 0;
    CHECK(mwinContext_GetKeyReach(context, mwin_codeKeyW, mwin_modControl, &closeTab) ==
                  mwin_success &&
              mwinContext_GetKeyReach(context, mwin_codeKeyC, mwin_modControl, &copy) ==
                  mwin_success &&
              mwinContext_GetKeyReach(context, mwin_codeKeyA, mwin_modMeta, &super) ==
                  mwin_success &&
              mwinContext_GetKeyReach(context, mwin_codeKeyA, 0, &plain) == mwin_success &&
              closeTab == mwin_keyReachNever && copy == mwin_keyReachShared &&
              super == mwin_keyReachUncertain && plain == mwin_keyReachDelivered,
          "Chrome on Linux: its own chords never, shortcuts shared, the desktop's uncertain");
}

// The screen, the one monitor.
static bool Screen(const mwinContext* context, mwinMonitorInfo* infoOut)
{
    mwinMonitorId monitors[2];
    size_t count = 0;
    return mwinContext_GetMonitors(context, monitors, 2, &count) == mwin_success && count == 1 &&
           mwinMonitor_GetInfo(context, monitors[0], infoOut) == mwin_success;
}

static void AdvanceLate(Program* program, mwinContext* context)
{
    const mwinEvent* completed = Find(program, mwin_eventRequestCompleted, s_any, 0);
    switch (program->phase)
    {
    case phaseScheme:
    {
        mwinSystemFacts facts;
        CHECK(mwinContext_GetSystemFacts(context, &facts) == mwin_success &&
                  facts.theme == mwin_themeDark,
              "a dark scheme");
        mwinMonitorInfo info;
        CHECK(Screen(context, &info) && info.hdr.known && !info.hdr.active &&
                  info.hdr.headroom == 1.0f &&
                  Find(program, mwin_eventMonitorChanged, s_any, 0) == nullptr,
              "no HDR, and the monitor unchanged by the scheme");
        (void)printf("mwin-test: hdr high\n");
        break;
    }
    case phaseHdr:
    {
        mwinMonitorInfo info;
        CHECK(Screen(context, &info) && info.hdr.known && info.hdr.active &&
                  info.hdr.headroom == 0.0f && info.hdr.peakNits == 0.0f,
              "HDR on, told as a change, with no luminance");
        CHECK(mwinWindow_RequestMode(context, program->made, mwin_modeBorderlessFullscreen,
                                     nullptr) == mwin_success,
              "fullscreen");
        break;
    }
    case phaseFullscreen:
        CHECK(completed->data.completion.outcome == mwin_outcomeDenied &&
                  Find(program, mwin_eventModeChanged, program->made, 0) == nullptr,
              "fullscreen needs a user's gesture");
        // A click is one, for a while after it.
        (void)printf("mwin-test: click %s 10 10\n", program->madeSelector);
        break;
    case phaseClick:
        CHECK(mwinWindow_RequestMode(context, program->made, mwin_modeBorderlessFullscreen,
                                     nullptr) == mwin_success,
              "fullscreen after a click");
        break;
    case phaseGranted:
    {
        const mwinEvent* mode = Last(program, mwin_eventModeChanged, program->made);
        mwinWindowState state;
        CHECK(completed->data.completion.outcome == mwin_outcomeDone && mode != nullptr &&
                  mode->data.mode == mwin_modeBorderlessFullscreen &&
                  mwinWindow_GetState(context, program->made, &state) == mwin_success &&
                  state.mode == mwin_modeBorderlessFullscreen,
              "granted: fullscreen, told as a change");
        CHECK(mwinWindow_RequestMode(context, program->made, mwin_modeWindowed, nullptr) ==
                  mwin_success,
              "windowed again");
        break;
    }
    case phaseWindowed:
    {
        const mwinEvent* mode = Last(program, mwin_eventModeChanged, program->made);
        mwinWindowState state;
        CHECK(completed->data.completion.outcome == mwin_outcomeDone && mode != nullptr &&
                  mode->data.mode == mwin_modeWindowed &&
                  mwinWindow_GetState(context, program->made, &state) == mwin_success &&
                  state.mode == mwin_modeWindowed,
              "left: windowed, told as a change");
        (void)printf("mwin-test: scale 1\n");
        (void)printf("mwin-test: click %s 10 10\n", program->madeSelector);
        break;
    }
    case phaseClickAgain:
    {
        mwinWindowDef def = mwinDefaultWindowDef();
        def.canvas = "#plain-canvas";
        def.canvasLength = 13;
        def.mode = mwin_modeBorderlessFullscreen;
        CHECK(mwinCreateWindow(context, &def, &program->full, nullptr) == mwin_success,
              "a window made fullscreen after a click");
        break;
    }
    case phaseMadeFullscreen:
        program->frames = 0;
        CHECK(mwinWindow_RequestMode(context, program->full, mwin_modeWindowed, nullptr) ==
                  mwin_success,
              "windowed again");
        break;
    case phaseLeft:
        CHECK(PlainIs("plain-canvas", 300, 300),
              "the canvas no style sizes has its box again after fullscreen");
        CHECK(mwinDestroyWindow(context, program->full) == mwin_success &&
                  mwinWindow_RequestVisible(context, program->made, false, nullptr) == mwin_success,
              "destroyed, and the first hidden");
        break;
    case phaseHide:
        CHECK(IsHidden(program->madeSelector) && IsHidden(program->madeHost),
              "hidden, with its accessibility host");
        CHECK(mwinDestroyWindow(context, program->page) == mwin_success &&
                  mwinDestroyWindow(context, program->made) == mwin_success,
              "destroy both");
        break;
    default:
        CHECK(Finds("#page-canvas") && !Finds(program->madeSelector),
              "the page's canvas stays, the made one goes");
        CHECK(!Finds("#page-canvas-accessibility") && !Finds(program->madeHost),
              "both accessibility hosts go");
        break;
    }
}

static void Advance(Program* program, mwinContext* context)
{
    switch (program->phase)
    {
    case phaseCreate:
        CheckCreated(program, context);
        (void)printf("mwin-test: scale 3\n");
        break;
    case phaseScale:
        CHECK(Last(program, mwin_eventScaleChanged, program->made)->data.scale.scale == 3.0f &&
                  Find(program, mwin_eventResized, program->made, 0) == nullptr,
              "a new ratio: a new scale and pixels, the same size");
        // A new width alone: the device pixels change across only.
        WatchBuffer(program->madeSelector);
        CHECK(mwinWindow_RequestSize(context, program->made, (mwinSize){400.0f, 200.0f}, nullptr) ==
                  mwin_success,
              "a size");
        break;
    case phaseResize:
        CHECK(BufferWaited(960, 1200),
              "the canvas keeps its picture until the frame that hears of the size");
        CHECK(mwinWindow_RequestBackground(context, program->made, 0, nullptr) == mwin_success,
              "no background");
        CHECK(mwinWindow_RequestTitle(context, program->made, "Retitled", 8, nullptr) ==
                  mwin_success,
              "a title");
        break;
    case phaseTitle:
        CHECK(TitleIs("Retitled"), "the page's title");
        CHECK(BackgroundIs(program->madeSelector, ""), "the canvas's own background");
        CHECK(HostOver(program->madeHost, program->madeSelector),
              "the accessibility host over the resized canvas");
        ShiftAndResize(program->madeSelector, 30);
        CHECK(HostOver(program->madeHost, program->madeSelector),
              "and over it as the page's resizing moves it");
        ShiftAndResize(program->madeSelector, 0);
        SetWidth("#page-canvas", "0px");
        break;
    case phaseCollapsed:
        CHECK(Find(program, mwin_eventResized, program->page, 0) == nullptr &&
                  Find(program, mwin_eventPixelSizeChanged, program->page, 0) == nullptr,
              "a canvas collapsed to no width keeps its size");
        CHECK(PlainIs("plain-canvas", 300, 900) && PlainIs("hidden-canvas", 300, 900) &&
                  Find(program, mwin_eventResized, program->plain, 0) == nullptr &&
                  Find(program, mwin_eventResized, program->hidden, 0) == nullptr,
              "canvases no style sizes keep their box at a new ratio and frames later");
        SizePlain("wide");
        SetWidth("#page-canvas", "200px");
        CHECK(mwinWindow_RequestFocus(context, program->made, nullptr) == mwin_success, "focus");
        break;
    case phaseFocus:
        CHECK(PlainIs("plain-canvas", 120, 360),
              "a width the page gives later is the canvas's, its height with it");
        SizePlain("high");
        CHECK(PlainIs("plain-canvas", 90, 360), "and a height alone, its width with it");
        SizePlain("");
        CHECK(mwinDestroyWindow(context, program->plain) == mwin_success &&
                  mwinDestroyWindow(context, program->hidden) == mwin_success &&
                  PlainIs("plain-canvas", 300, 300) && PlainIs("hidden-canvas", 300, 300),
              "closed, the canvases as the page gave them");
        (void)printf("mwin-test: scheme dark\n");
        break;
    default:
        AdvanceLate(program, context);
        break;
    }
    program->phase += 1;
    program->count = 0;
    program->startMs = mwinWebNow();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){320.0f, 200.0f};
    def.background = 0xA9A2A3FFu;
    CHECK(mwinCreateWindow(context, &def, &program->made, nullptr) == mwin_success, "a canvas");
    def.background = 0;
    def.canvas = "#page-canvas";
    def.canvasLength = 12;
    program->startMs = mwinWebNow();
    mwinResult page = mwinCreateWindow(context, &def, &program->page, nullptr);
    AddOddCanvas();
    AddPlainCanvas("plain-canvas");
    def.canvas = "#plain-canvas";
    def.canvasLength = 13;
    CHECK(mwinCreateWindow(context, &def, &program->plain, nullptr) == mwin_success,
          "a canvas no style sizes");
    AddPlainCanvas("hidden-canvas");
    def.canvas = "#hidden-canvas";
    def.canvasLength = 14;
    def.visible = false;
    CHECK(mwinCreateWindow(context, &def, &program->hidden, nullptr) == mwin_success,
          "another, opened hidden");
    def.visible = true;
    mwinWindowId odd = {0};
    def.canvas = ".mwin-odd";
    def.canvasLength = 9;
    CHECK(mwinCreateWindow(context, &def, &odd, &program->odd) == mwin_success,
          "a canvas whose id has a lone surrogate asked for");
    return page;
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    Collect(program, context);
    if (Ready(program))
    {
        Advance(program, context);
    }
    else if (mwinWebNow() - program->startMs > DEADLINE_MS)
    {
        (void)printf("timed out in phase %d\n", (int)program->phase);
        for (int i = 0; i < program->count; i++)
        {
            (void)printf("  record %d of window %u\n", (int)program->records[i].kind,
                         program->records[i].window.index1);
        }
        program->timedOut = true;
        return mwin_frameStop;
    }
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

static void Quit(mwinContext* context, mwinResult status, void* user)
{
    (void)context;
    const Program* program = user;
    CHECK(status == mwin_success, "init succeeded");
    CHECK(!program->timedOut && program->phase == phaseDone, "every phase ran in time");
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
