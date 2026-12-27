// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Window chrome on macOS, read back from AppKit (a CI runner's
// session): a new window in the def's color before the program's first
// picture, as the window server shows it, under the system's title bar;
// custom chrome, its content the whole frame, the title bar clear and
// its buttons hidden; opacity; another background; an aspect ratio set and lifted; size
// limits, the window brought into them; the hit regions: a press on the
// client and on a close button the program's, a press on an edge
// resizing the window and not reported, a double click on a caption
// zooming it; then undecorated and always on top. A single press on a
// caption moves the window through the window server, which the test
// leaves alone.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"

#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#include <dlfcn.h>
#include <time.h>

#define DEADLINE_NS 10000000000ull

typedef struct Program
{
    int phase;
    uint64_t startNs;
    mwinWindowId window;
    NSWindow* host;
    bool shown;
    int completions;
    mwinOutcome outcomes[4];
    int downs;
    int ups;
    mwinSize size;
    mwinWindowMode mode;
    bool timedOut;
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}

static void Collect(Program* program, mwinContext* context)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        program->shown |= event.kind == mwin_eventShown;
        program->downs += event.kind == mwin_eventButtonDown;
        program->ups += event.kind == mwin_eventButtonUp;
        program->size = event.kind == mwin_eventResized ? event.data.size : program->size;
        program->mode = event.kind == mwin_eventModeChanged ? event.data.mode : program->mode;
        if (event.kind == mwin_eventRequestCompleted && program->completions < 4)
        {
            program->outcomes[program->completions++] = event.data.completion.outcome;
        }
    }
}

// A mouse event at a place of the content, from its top left.
static void Mouse(NSWindow* window, NSEventType type, CGFloat x, CGFloat y, NSInteger clicks)
{
    NSView* view = window.contentView;
    [window sendEvent:[NSEvent mouseEventWithType:type
                                         location:[view convertPoint:NSMakePoint(x, y) toView:nil]
                                    modifierFlags:0
                                        timestamp:0.0
                                     windowNumber:window.windowNumber
                                          context:nil
                                      eventNumber:0
                                       clickCount:clicks
                                         pressure:1.0f]];
}

static bool Done(const Program* program, int count)
{
    for (int i = 0; i < count; i++)
    {
        if (program->outcomes[i] != mwin_outcomeDone)
        {
            return false;
        }
    }
    return program->completions == count;
}

static void CheckCustom(const Program* program)
{
    NSWindow* window = program->host;
    NSSize frame = window.frame.size;
    CHECK(Done(program, 4), "custom chrome, opacity, a background and a ratio done");
    CHECK((window.styleMask & NSWindowStyleMaskFullSizeContentView) != 0 &&
              window.titlebarAppearsTransparent &&
              [window standardWindowButton:NSWindowCloseButton].hidden,
          "custom chrome: the content fills the frame, the title bar clear, its buttons hidden");
    CHECK(program->size.width == (float)frame.width && program->size.height == (float)frame.height,
          "the content reported as the whole frame");
    CHECK(window.alphaValue == 0.5, "half opaque");
    NSColor* black = [NSColor colorWithSRGBRed:0.0 green:0.0 blue:0.0 alpha:1.0];
    CHECK([window.backgroundColor isEqual:black], "black again, as with no background");
    CHECK(NSEqualSizes(window.contentAspectRatio, NSMakeSize(16.0, 9.0)), "a ratio of 16 to 9");
}

static void CheckLimits(const Program* program)
{
    NSWindow* window = program->host;
    CHECK(Done(program, 2), "the ratio lifted and limits set");
    CHECK(window.contentAspectRatio.width == 0.0, "no ratio");
    CHECK(NSEqualSizes(window.contentMinSize, NSMakeSize(200.0, 150.0)) &&
              NSEqualSizes(window.contentMaxSize, NSMakeSize(250.0, 200.0)),
          "the limits");
    CHECK(program->size.width == 250.0f && program->size.height == 200.0f,
          "the window brought into them");
}

static void Press(NSWindow* window)
{
    Mouse(window, NSEventTypeLeftMouseDown, 100.0, 100.0, 1);
    Mouse(window, NSEventTypeLeftMouseUp, 100.0, 100.0, 1);
    Mouse(window, NSEventTypeLeftMouseDown, 230.0, 15.0, 1);
    Mouse(window, NSEventTypeLeftMouseUp, 230.0, 15.0, 1);
    // A bottom right corner region, dragged 30 right and 20 down. It lies
    // inside the content: near the frame's own corner AppKit resizes the
    // window itself.
    Mouse(window, NSEventTypeLeftMouseDown, 190.0, 140.0, 1);
    Mouse(window, NSEventTypeLeftMouseDragged, 220.0, 160.0, 1);
    Mouse(window, NSEventTypeLeftMouseUp, 220.0, 160.0, 1);
}

static bool Ready(const Program* program)
{
    static const int answers[] = {0, 4, 2, 2, 0, 0, 1};
    if (program->phase == 5)
    {
        return program->mode == mwin_modeMaximized;
    }
    return program->phase == 0 ? program->shown
                               : program->completions >= answers[program->phase % 7];
}

static void Advance(Program* program, mwinContext* context)
{
    mwinWindowId window = program->window;
    switch (program->phase)
    {
    case 0:
        CHECK(mwinWindow_RequestStyle(context, window,
                                      mwin_styleDecorated | mwin_styleResizable |
                                          mwin_styleCustomChrome,
                                      nullptr) == mwin_success &&
                  mwinWindow_RequestOpacity(context, window, 0.5f, nullptr) == mwin_success &&
                  mwinWindow_RequestBackground(context, window, 0, nullptr) == mwin_success &&
                  mwinWindow_RequestAspectRatio(context, window, 16, 9, nullptr) == mwin_success,
              "custom chrome, half opaque, no background, 16 to 9");
        break;
    case 1:
        CheckCustom(program);
        CHECK(mwinWindow_RequestAspectRatio(context, window, 0, 0, nullptr) == mwin_success &&
                  mwinWindow_RequestSizeLimits(context, window, (mwinSize){200.0f, 150.0f},
                                               (mwinSize){250.0f, 200.0f}, nullptr) == mwin_success,
              "no ratio, limits");
        break;
    case 2:
    {
        CheckLimits(program);
        static const mwinHitRegion regions[] = {
            {{0.0f, 0.0f, 250.0f, 30.0f}, mwin_hitCaption},
            {{220.0f, 5.0f, 20.0f, 20.0f}, mwin_hitClose},
            {{180.0f, 130.0f, 20.0f, 20.0f}, mwin_hitBottomRight}};
        CHECK(
            mwinWindow_RequestSizeLimits(context, window, (mwinSize){0}, (mwinSize){0}, nullptr) ==
                    mwin_success &&
                mwinWindow_RequestHitRegions(context, window, regions, 3, nullptr) == mwin_success,
            "free again, hit regions");
        break;
    }
    case 3:
        Press(program->host);
        break;
    case 4:
        CHECK(program->downs == 2 && program->ups == 2,
              "presses on the client and a close button the program's, the edge's not");
        CHECK(program->size.width == 280.0f && program->size.height == 220.0f,
              "the edge resizes the window");
        Mouse(program->host, NSEventTypeLeftMouseDown, 100.0, 15.0, 2);
        break;
    case 5:
        CHECK(program->downs == 2, "a double click on a caption zooms, and is not reported");
        CHECK(mwinWindow_RequestStyle(context, window, mwin_styleResizable | mwin_styleAlwaysOnTop,
                                      nullptr) == mwin_success,
              "undecorated, always on top");
        break;
    default:
        CHECK(Done(program, 1) && (program->host.styleMask & NSWindowStyleMaskTitled) == 0 &&
                  program->host.level == NSFloatingWindowLevel,
              "borderless and floating");
        break;
    }
    program->phase += 1;
    program->completions = 0;
    program->startNs = NowNs();
}

static CGFloat Brightness(NSBitmapImageRep* pixels, NSInteger x, NSInteger y)
{
    NSColor* color = [[pixels colorAtX:x y:y] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    return (color.redComponent + color.greenComponent + color.blueComponent) / 3.0;
}

// The window server's picture of the window, before the program's first:
// the def's color, under a title bar of the system's. The SDK no longer
// declares the function, which macOS still has.
static void CheckEmpty(NSWindow* window)
{
    typedef CGImageRef (*Create)(CGRect, uint32_t, uint32_t, uint32_t);
    Create create = (Create)dlsym(RTLD_DEFAULT, "CGWindowListCreateImage");
    window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    [window display];
    [CATransaction flush];
    CGImageRef image = create == nullptr
                           ? nil
                           : create(CGRectNull, 1u << 3, (uint32_t)window.windowNumber, 1u << 0);
    CHECK(image != nil, "the window server's picture of the window");
    if (image == nil)
    {
        return;
    }
    NSBitmapImageRep* pixels = [[NSBitmapImageRep alloc] initWithCGImage:image];
    NSInteger middle = pixels.pixelsWide / 2;
    NSInteger points = pixels.pixelsWide / (NSInteger)window.frame.size.width;
    CGFloat bar = Brightness(pixels, middle, 4 * points);
    NSColor* inside = [[pixels colorAtX:middle y:pixels.pixelsHigh / 2]
        colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    printf("title bar %.2f, inside %.2f %.2f %.2f\n", bar, inside.redComponent,
           inside.greenComponent, inside.blueComponent);
    // The picture is in the screen's colors, which need not be sRGB's.
    CHECK(inside.redComponent < 0.3 && inside.greenComponent < 0.4 && inside.blueComponent > 0.9,
          "a window in its background before its first picture");
    NSColor* wanted = [NSColor colorWithSRGBRed:0.0 green:51.0 / 255.0 blue:1.0 alpha:1.0];
    CHECK([window.backgroundColor isEqual:wanted], "the def's color to the bit");
    CHECK(bar > 0.5, "its title bar the system's light one");
    [pixels release];
    CGImageRelease(image);
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    def.title = "Maul macOS chrome";
    def.titleLength = 17;
    def.size = (mwinSize){320.0f, 240.0f};
    def.background = 0x0033FFFFu;
    program->startNs = NowNs();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    Collect(program, context);
    mwinNativeHandles handles;
    if (program->host == nil &&
        mwinWindow_GetNativeHandles(context, program->window, &handles) == mwin_success)
    {
        program->host = ((NSView*)handles.handles.apple.view).window;
        CheckEmpty(program->host);
    }
    if (Ready(program))
    {
        @autoreleasepool
        {
            Advance(program, context);
        }
    }
    else if (NowNs() - program->startNs > DEADLINE_NS)
    {
        program->timedOut = true;
        printf("timed out in phase %d\n", program->phase);
        return mwin_frameStop;
    }
    return program->phase == 7 ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    Program program = {0};
    setvbuf(stdout, nullptr, _IONBF, 0);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs on macOS");
    CHECK(!program.timedOut, "every phase comes in time");
    CHECK(program.phase == 7, "every phase ran");
    return s_failures == 0 ? 0 : 1;
}
