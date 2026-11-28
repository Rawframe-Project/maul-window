// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Input methods on iOS, in the simulator (tools/run_ios_app.sh). The
// test works the view as an input method would, through its text input
// client, one composition a frame, as preedit records coalesce: marked
// text reported, its selection and caret in bytes, the candidate window
// placed at the program's caret; accepted as it is; accepted as other
// text; a lone surrogate composed as U+FFFD; shortened by a deletion; part of it replaced, as a
// correction does, with the caret after the new text; a selection within it set; a selection whose
// end wraps past the text taken as the caret at its end; a range past its end replaced, which
// accepts the text in its place; dropped when the program stops taking text;
// and, while it does not, composed without a record, only the text accepted posted. With a limit
// of 256 bytes of text a window, a commit and then a composition of 257 bytes come as a reset each,
// with no text, and nothing is allocated for them.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"

#import <UIKit/UIKit.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DEADLINE_NS 20000000000ull
#define LAST_PHASE  19
// The test's limit of text a window, and a text one byte past it.
#define TEXT_BYTES 256
// A text one unit, and so one byte, past the limit.
#define TOO_LONG [@"" stringByPaddingToLength:TEXT_BYTES + 1 withString:@"a" startingAtIndex:0]

// Blocks asked of the allocator while counting.
static bool s_counting;
static int s_allocations;

static void* Allocate(size_t size, size_t alignment, void* user)
{
    (void)user;
    s_allocations += s_counting;
    // aligned_alloc takes no alignment under a pointer's.
    return alignment <= alignof(max_align_t)
               ? malloc(size)
               : aligned_alloc(alignment, (size + alignment - 1) / alignment * alignment);
}

static void Release(void* memory, size_t size, size_t alignment, void* user)
{
    (void)size;
    (void)alignment;
    (void)user;
    free(memory);
}

typedef struct Program
{
    int phase;
    uint64_t startNs;
    mwinWindowId window;
    bool shown;
    int completions;
    int preedits;
    char preedit[32];
    mwinPreeditEvent last;
    mwinPreeditSegment segment;
    int texts;
    char text[32];
    int resets;
} Program;

// The range kept from a longer composition.
static UITextRange* s_stale;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}

static void Copy(char* to, const char* from, size_t length)
{
    length = length < 31 ? length : 31;
    memcpy(to, from, length);
    to[length] = '\0';
}

static void Collect(Program* program, mwinContext* context)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        program->shown |= event.kind == mwin_eventShown;
        program->resets += event.kind == mwin_eventInputStateReset;
        program->completions += event.kind == mwin_eventRequestCompleted &&
                                event.data.completion.outcome == mwin_outcomeDone;
        if (event.kind == mwin_eventImePreedit)
        {
            program->preedits += 1;
            program->last = event.data.preedit;
            Copy(program->preedit, event.data.preedit.text, event.data.preedit.length);
            program->segment = event.data.preedit.segmentCount > 0 ? event.data.preedit.segments[0]
                                                                   : (mwinPreeditSegment){0};
        }
        if (event.kind == mwin_eventTextInput)
        {
            program->texts += 1;
            Copy(program->text, event.data.text.text, event.data.text.length);
        }
    }
}

static UIView<UITextInput>* ViewOf(mwinContext* context, mwinWindowId window)
{
    mwinNativeHandles handles;
    return mwinWindow_GetNativeHandles(context, window, &handles) == mwin_success
               ? (UIView<UITextInput>*)handles.handles.apple.view
               : nil;
}

static bool Composing(mwinContext* context, mwinWindowId window)
{
    mwinWindowState state = {0};
    return mwinWindow_GetState(context, window, &state) == mwin_success && state.composing;
}

static bool Ended(const Program* program)
{
    return program->last.caret == -1 && program->last.length == 0;
}

static void Mark(UIView<UITextInput>* view, NSString* text, NSUInteger at, NSUInteger length)
{
    [view setMarkedText:text selectedRange:NSMakeRange(at, length)];
}

// One step a frame; the checks read what the previous frame's did.
static void Advance(Program* program, mwinContext* context, UIView<UITextInput>* view)
{
    mwinWindowId window = program->window;
    switch (program->phase)
    {
    case 0:
        CHECK([view conformsToProtocol:@protocol(UITextInput)], "a text input client");
        CHECK(mwinWindow_RequestTextInputCaret(context, window,
                                               (mwinRect){10.0f, 20.0f, 1.0f, 16.0f},
                                               nullptr) == mwin_success &&
                  mwinWindow_RequestTextInput(context, window, true, nullptr) == mwin_success,
              "text taken");
        return;
    case 1:
        Mark(view, @"か", 1, 0);
        CHECK(view.markedTextRange != nil &&
                  [[view textInRange:view.markedTextRange] isEqual:@"か"],
              "the marked text read back");
        CHECK(CGRectEqualToRect([view firstRectForRange:view.markedTextRange],
                                CGRectMake(10.0, 20.0, 1.0, 16.0)),
              "the candidate window at the program's caret");
        break;
    case 2:
        CHECK(strcmp(program->preedit, "\xE3\x81\x8B") == 0 && program->last.caret == 3 &&
                  program->last.segmentCount == 1 && program->segment.start == 0 &&
                  program->segment.length == 3 && program->segment.style == mwin_preeditUnderline,
              "a composition, its caret after it, one clause");
        Mark(view, @"かな", 0, 2);
        break;
    case 3:
        CHECK(strcmp(program->preedit, "\xE3\x81\x8B\xE3\x81\xAA") == 0 &&
                  program->last.selectionStart == 0 && program->last.selectionEnd == 6 &&
                  program->last.caret == 6,
              "its selection in bytes");
        [view unmarkText];
        break;
    case 4:
        CHECK(strcmp(program->text, "\xE3\x81\x8B\xE3\x81\xAA") == 0 && Ended(program) &&
                  view.markedTextRange == nil,
              "accepted as it is");
        Mark(view, @"に", 1, 0);
        [view insertText:@"日"];
        break;
    case 5:
        CHECK(strcmp(program->text, "\xE6\x97\xA5") == 0 && !Composing(context, window) &&
                  view.markedTextRange == nil,
              "accepted as other text");
        Mark(view, [NSString stringWithCharacters:(const unichar[]){'a', 0xD800, 'b'} length:3], 3,
             0);
        break;
    case 6:
        CHECK(program->last.length == 5 &&
                  memcmp(program->preedit,
                         "a\xEF\xBF\xBD"
                         "b",
                         5) == 0 &&
                  program->last.caret == 5,
              "a lone surrogate composed as U+FFFD, the caret after it");
        Mark(view, @"ab", 2, 0);
        break;
    case 7:
        CHECK(strcmp(program->preedit, "ab") == 0, "composing again");
        [view deleteBackward];
        break;
    case 8:
        CHECK(strcmp(program->preedit, "a") == 0 && program->last.caret == 1,
              "a deletion shortens the composition");
        Mark(view, @"abc", 3, 0);
        break;
    case 9:
    {
        // A correction replaces part of the composition.
        UITextPosition* start = view.beginningOfDocument;
        CHECK(strcmp(program->preedit, "abc") == 0, "a longer composition");
        [view replaceRange:[view textRangeFromPosition:[view positionFromPosition:start offset:1]
                                            toPosition:[view positionFromPosition:start offset:2]]
                  withText:@"XY"];
        break;
    }
    case 10:
    {
        CHECK(strcmp(program->preedit, "aXYc") == 0 && program->last.caret == 3,
              "part of it replaced, the caret after the new text");
        UITextPosition* start = view.beginningOfDocument;
        // A range that will lie past the composition's end once it is
        // shorter.
        s_stale = [[view textRangeFromPosition:[view positionFromPosition:start offset:3]
                                    toPosition:view.endOfDocument] retain];
        view.selectedTextRange =
            [view textRangeFromPosition:[view positionFromPosition:start offset:1]
                             toPosition:[view positionFromPosition:start offset:3]];
        break;
    }
    case 11:
        CHECK(strcmp(program->preedit, "aXYc") == 0 && program->last.selectionStart == 1 &&
                  program->last.selectionEnd == 3,
              "a selection within it, in bytes");
        // A selection whose end wraps past the text: from the top of the
        // range, three units long.
        Mark(view, @"ab", NSUIntegerMax - 1, 3);
        break;
    case 12:
    {
        UITextRange* selection = view.selectedTextRange;
        CHECK(strcmp(program->preedit, "ab") == 0, "a shorter composition");
        CHECK(program->last.caret == 2 && program->last.selectionStart == 2 &&
                  program->last.selectionEnd == 2 &&
                  [view offsetFromPosition:view.beginningOfDocument
                                toPosition:selection.start] == 2 &&
                  [view offsetFromPosition:view.beginningOfDocument toPosition:selection.end] == 2,
              "a selection that wraps past the text: the caret at its end, as UIKit reads it");
        program->texts = 0;
        [view replaceRange:s_stale withText:@"Z"];
        [s_stale release];
        s_stale = nil;
        break;
    }
    case 13:
        CHECK(strcmp(program->text, "Z") == 0 && program->texts == 1 && Ended(program) &&
                  view.markedTextRange == nil,
              "a range past its end: the text accepted in its place");
        program->texts = 0;
        CHECK(mwinWindow_RequestTextInput(context, window, false, nullptr) == mwin_success,
              "text no longer taken");
        return;
    case 14:
        CHECK(Ended(program) && !Composing(context, window) && view.markedTextRange == nil &&
                  program->texts == 0,
              "the composition dropped, not accepted");
        program->preedits = 0;
        Mark(view, @"x", 1, 0);
        CHECK(view.markedTextRange != nil, "a method still composes");
        [view insertText:@"x"];
        break;
    case 15:
        CHECK(program->preedits == 0 && strcmp(program->text, "x") == 0 && program->texts == 1,
              "no record of it; the text accepted posted");
        // A commit past the limit.
        program->texts = 0;
        program->resets = 0;
        s_allocations = 0;
        s_counting = true;
        [view insertText:TOO_LONG];
        s_counting = false;
        break;
    case 16:
        CHECK(program->texts == 0 && program->resets == 1 && s_allocations == 0,
              "a commit past the limit: a reset, no text, nothing allocated");
        CHECK(mwinWindow_RequestTextInput(context, window, true, nullptr) == mwin_success,
              "text taken again");
        return;
    case 17:
        // A composition past the limit.
        program->preedits = 0;
        program->resets = 0;
        s_allocations = 0;
        s_counting = true;
        Mark(view, TOO_LONG, TEXT_BYTES + 1, 0);
        s_counting = false;
        break;
    default:
        CHECK(program->preedits == 0 && program->resets == 1 && s_allocations == 0,
              "a composition past the limit: a reset, no composition, nothing allocated");
        break;
    }
    program->phase += 1;
}

static bool Ready(const Program* program, UIView* view)
{
    switch (program->phase)
    {
    case 0:
        return program->shown && view != nil && view.isFirstResponder;
    case 1:
    case 14:
    case 17:
        return program->completions >= 1;
    default:
        return true;
    }
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    program->startNs = NowNs();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    Collect(program, context);
    UIView<UITextInput>* view = ViewOf(context, program->window);
    if (Ready(program, view))
    {
        printf("phase %d\n", program->phase);
        int phase = program->phase;
        @autoreleasepool
        {
            Advance(program, context, view);
        }
        // A request's step waits for its answer.
        if (phase == 0 || phase == 13 || phase == 16)
        {
            program->phase += 1;
            program->completions = 0;
        }
        program->startNs = NowNs();
    }
    else if (NowNs() - program->startNs > DEADLINE_NS)
    {
        printf("timed out in phase %d\n", program->phase);
        s_failures += 1;
        return mwin_frameStop;
    }
    return program->phase == LAST_PHASE ? mwin_frameStop : mwin_frameContinue;
}

static void Quit(mwinContext* context, mwinResult status, void* user)
{
    (void)context;
    Program* program = user;
    CHECK(status == mwin_success, "init succeeded");
    CHECK(program->phase == LAST_PHASE, "every phase ran");
    printf("result: %d failures\n", s_failures);
}

int main(void)
{
    static Program program;
    // The runner names the file to write to (tools/run_ios_app.sh).
    const char* out = getenv("MWIN_TEST_OUT");
    if (out != nullptr && freopen(out, "w", stdout) == nullptr)
    {
        return 1;
    }
    setvbuf(stdout, nullptr, _IONBF, 0);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.quit = Quit;
    def.user = &program;
    def.context.allocator = (mwinAllocator){Allocate, Release, nullptr};
    def.context.limits.textBytesPerWindow = TEXT_BYTES;
    // UIKit keeps the thread: this returns only if the program never ran.
    mwinResult result = mwinRun(&def);
    printf("result: mwinRun returned %d\n", (int)result);
    return 1;
}
