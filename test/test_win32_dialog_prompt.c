// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The Win32 backend's file dialogs while Windows asks something over
// them, which nobody answers: whether to replace a file, and that a file
// is not there. A later dialog, the window's end and the program's stop
// each close the question and the dialog at once, the request never
// answered as done, the file as it was and the window enabled again. A
// question of another's with a Cancel is cancelled, never answered No, and
// any other window over the dialog is told nothing.

#include "test_harness.h"

#include "maul-window/dialog.h"
#include "maul-window/event.h"
#include "maul-window/native.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
// After it.
#include <commctrl.h>

#define DEADLINE_MS 40000u
// What the end of a dialog and its question may take.
#define AT_ONCE_MS 5000u

// What is over the dialog: Windows' own question, another's with Yes, No
// and Cancel, or another's window that is no question.
typedef enum Over
{
    overWindows,
    overOther,
    overForeign,
} Over;

typedef enum End
{
    endReplace,
    endDestroy,
    endStop,
} End;

// A dialog with a question over it, and what ends both.
typedef struct Step
{
    mwinDialogKind kind;
    Over over;
    End end;
    const char* what;
} Step;

static const Step s_steps[] = {
    {mwin_dialogSave, overWindows, endReplace,
     "a save asking to replace a file, replaced by another dialog"},
    {mwin_dialogOpen, overOther, endReplace,
     "an open under another's question, replaced by another dialog"},
    {mwin_dialogOpen, overForeign, endReplace,
     "an open under another's window, replaced by another dialog"},
    {mwin_dialogOpen, overWindows, endReplace,
     "an open telling of an absent file, replaced by another dialog"},
    {mwin_dialogSave, overWindows, endDestroy,
     "a save asking to replace a file as its window goes"},
    {mwin_dialogSave, overWindows, endStop, "a save asking to replace a file as the program stops"},
};
#define STEP_COUNT (sizeof(s_steps) / sizeof(s_steps[0]))

typedef enum Phase
{
    phaseCreate,
    phaseDialog,
    phaseQuestion,
    phaseEnding,
    phaseSecond,
    phaseSecondEnding,
} Phase;

typedef struct Program
{
    ULONGLONG startMs;
    // When the step's dialog was made to end.
    ULONGLONG endMs;
    size_t step;
    Phase phase;
    mwinWindowId window;
    mwinRequestId create;
    mwinRequestId request;
    mwinRequestId second;
    int outcome;
    int secondOutcome;
    HWND owner;
    HWND dialog;
    HWND question;
    char folder[MAX_PATH * 3];
} Program;

typedef struct Found
{
    HWND owner;
    HWND hwnd;
} Found;

static BOOL CALLBACK FindOwned(HWND hwnd, LPARAM data)
{
    Found* found = (Found*)data;
    if (IsWindowVisible(hwnd) && GetWindow(hwnd, GW_OWNER) == found->owner)
    {
        found->hwnd = hwnd;
        return FALSE;
    }
    return TRUE;
}

// The visible window the other owns, while that one waits for it.
static HWND ModalOver(HWND owner)
{
    Found found = {owner, nullptr};
    if (!IsWindowEnabled(owner))
    {
        EnumThreadWindows(GetCurrentThreadId(), FindOwned, (LPARAM)&found);
    }
    return found.hwnd;
}

// How often another's window was told to press a button or to close.
static int s_told;

static LRESULT CALLBACK ForeignProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    s_told += message == TDM_CLICK_BUTTON || message == WM_COMMAND || message == WM_CLOSE;
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

// Another's window over the dialog, of the class every dialog has, the
// dialog waiting for it.
static HWND PutForeign(HWND dialog)
{
    HWND hwnd = CreateWindowExW(0, L"#32770", L"Another's", WS_POPUP | WS_CAPTION, 40, 40, 200, 100,
                                dialog, nullptr, nullptr, nullptr);
    CHECK(hwnd != nullptr, "another's window");
    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)ForeignProc);
    ShowWindow(hwnd, SW_SHOWNA);
    EnableWindow(dialog, FALSE);
    return hwnd;
}

typedef HRESULT(WINAPI* TaskDialogFunction)(const TASKDIALOGCONFIG*, int*, int*, BOOL*);

// The dialog another's question goes over, and the button that ended it.
static HWND s_under;
static int s_pressed;

// Asks another's question, from the dialog's own loop as a shell
// extension would, until it is answered.
static void CALLBACK AskOther(HWND hwnd, UINT message, UINT_PTR timer, DWORD time)
{
    (void)hwnd;
    (void)message;
    (void)time;
    KillTimer(nullptr, timer);
    // Task dialogs are in the common controls' version 6 only, which the
    // shell's own manifest names.
    WCHAR shell[MAX_PATH];
    UINT length = GetSystemDirectoryW(shell, MAX_PATH);
    (void)swprintf(shell + length, MAX_PATH - length, L"\\shell32.dll");
    ACTCTXW def = {.cbSize = sizeof(def),
                   .dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID,
                   .lpSource = shell,
                   .lpResourceName = MAKEINTRESOURCEW(124)};
    HANDLE context = CreateActCtxW(&def);
    ULONG_PTR cookie = 0;
    CHECK(context != INVALID_HANDLE_VALUE && ActivateActCtx(context, &cookie), "version 6");
    HMODULE controls = LoadLibraryW(L"comctl32.dll");
    TaskDialogFunction ask =
        (TaskDialogFunction)(void*)GetProcAddress(controls, "TaskDialogIndirect");
    TASKDIALOGCONFIG config = {.cbSize = sizeof(config),
                               .hwndParent = s_under,
                               .dwCommonButtons =
                                   TDCBF_YES_BUTTON | TDCBF_NO_BUTTON | TDCBF_CANCEL_BUTTON,
                               .pszMainInstruction = L"Keep the changes?"};
    CHECK(ask != nullptr && ask(&config, &s_pressed, nullptr, nullptr) == S_OK,
          "another's question");
    (void)DeactivateActCtx(0, cookie);
    ReleaseActCtx(context);
}

// A window above the question that the dialog owns too, as a tooltip is.
static void PutTip(HWND dialog)
{
    CHECK(CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"Static", L"Tip",
                          WS_POPUP | WS_VISIBLE, 10, 10, 60, 20, dialog, nullptr, nullptr,
                          nullptr) != nullptr,
          "a tip");
}

static BOOL CALLBACK TypeAbsent(HWND hwnd, LPARAM data)
{
    WCHAR name[16];
    if (GetClassNameW(hwnd, name, 16) > 0 && wcscmp(name, L"Edit") == 0 && IsWindowVisible(hwnd))
    {
        *(bool*)data = SetWindowTextW(hwnd, L"mwin-absent.txt");
        return FALSE;
    }
    return TRUE;
}

static void Ask(mwinContext* context, Program* program, mwinDialogKind kind, mwinRequestId* request)
{
    mwinFileDialogDef def = mwinDefaultFileDialogDef();
    def.kind = kind;
    def.folder = program->folder;
    def.folderLength = strlen(program->folder);
    def.name = "mwin-kept.txt";
    def.nameLength = strlen(def.name);
    CHECK(mwinWindow_RequestFileDialog(context, program->window, &def, request) == mwin_success,
          "a dialog asked for");
}

static void Create(mwinContext* context, Program* program)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){320.0f, 200.0f};
    program->phase = phaseCreate;
    CHECK(mwinCreateWindow(context, &def, &program->window, &program->create) == mwin_success,
          "a window");
}

static void Begin(mwinContext* context, Program* program)
{
    program->outcome = -1;
    program->secondOutcome = -1;
    program->phase = phaseDialog;
    Ask(context, program, s_steps[program->step].kind, &program->request);
}

static bool Same(mwinRequestId a, mwinRequestId b)
{
    return a.index1 == b.index1 && a.generation == b.generation;
}

static void Drain(mwinContext* context, Program* program)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        const mwinCompletion* completion = &event.data.completion;
        if (event.kind != mwin_eventRequestCompleted)
        {
            continue;
        }
        if (Same(completion->request, program->create))
        {
            mwinNativeHandles handles;
            program->create = (mwinRequestId){0};
            CHECK(mwinWindow_GetNativeHandles(context, program->window, &handles) == mwin_success,
                  "the window's handle");
            program->owner = (HWND)handles.handles.win32.hwnd;
            Begin(context, program);
        }
        else if (Same(completion->request, program->request))
        {
            program->outcome = completion->outcome;
        }
        else if (Same(completion->request, program->second))
        {
            program->secondOutcome = completion->outcome;
        }
    }
}

// Makes the step's dialog end, its question open.
static mwinFrameResult EndDialogs(mwinContext* context, Program* program)
{
    program->phase = phaseEnding;
    program->endMs = GetTickCount64();
    switch (s_steps[program->step].end)
    {
    case endReplace:
        Ask(context, program, mwin_dialogOpen, &program->second);
        return mwin_frameContinue;
    case endDestroy:
        CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "destroy");
        return mwin_frameContinue;
    default:
        return mwin_frameStop;
    }
}

static void CheckEnded(const Program* program)
{
    const Step* step = &s_steps[program->step];
    (void)printf("%s: outcome %d after %llu ms\n", step->what, program->outcome,
                 GetTickCount64() - program->endMs);
    CHECK(program->outcome ==
              (int)(step->end == endReplace ? mwin_outcomeSuperseded : mwin_outcomeCancelled),
          step->what);
    CHECK(GetTickCount64() - program->endMs < AT_ONCE_MS, "ended at once");
    CHECK(s_told == 0, "another's window told nothing");
    CHECK(step->over != overOther || s_pressed == IDCANCEL, "another's question cancelled");
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    Drain(context, program);
    if (GetTickCount64() - program->startMs > DEADLINE_MS)
    {
        // A question left open would keep the stop from ending the test.
        (void)printf("FAIL: step %u, phase %d after %u ms\n", (unsigned)program->step,
                     (int)program->phase, DEADLINE_MS);
        ExitProcess(1);
    }
    HWND second = nullptr;
    switch (program->phase)
    {
    case phaseDialog:
        program->dialog = ModalOver(program->owner);
        if (program->dialog != nullptr && s_steps[program->step].over == overOther)
        {
            s_under = program->dialog;
            CHECK(SetTimer(nullptr, 0, USER_TIMER_MINIMUM, AskOther) != 0, "a timer");
            program->phase = phaseQuestion;
        }
        else if (program->dialog != nullptr && s_steps[program->step].over == overForeign)
        {
            (void)PutForeign(program->dialog);
            program->phase = phaseQuestion;
        }
        else if (program->dialog != nullptr)
        {
            bool ready = s_steps[program->step].kind == mwin_dialogSave;
            if (!ready)
            {
                EnumChildWindows(program->dialog, TypeAbsent, (LPARAM)&ready);
            }
            if (ready)
            {
                PostMessageW(program->dialog, WM_COMMAND, IDOK, 0);
                program->phase = phaseQuestion;
            }
        }
        break;
    case phaseQuestion:
        program->question = ModalOver(program->dialog);
        if (program->question == nullptr)
        {
            break;
        }
        PutTip(program->dialog);
        return EndDialogs(context, program);
    case phaseEnding:
        if (program->outcome < 0 || IsWindow(program->dialog) || IsWindow(program->question))
        {
            break;
        }
        CheckEnded(program);
        if (s_steps[program->step].end == endReplace)
        {
            program->phase = phaseSecond;
            break;
        }
        program->step += 1;
        Create(context, program);
        break;
    case phaseSecond:
        second = ModalOver(program->owner);
        if (second != nullptr)
        {
            PostMessageW(second, WM_COMMAND, IDCANCEL, 0);
            program->phase = phaseSecondEnding;
        }
        break;
    case phaseSecondEnding:
        if (program->secondOutcome >= 0)
        {
            CHECK(program->secondOutcome == mwin_outcomeCancelled, "the later dialog cancelled");
            CHECK(IsWindowEnabled(program->owner), "the window enabled again");
            program->step += 1;
            Begin(context, program);
        }
        break;
    default:
        break;
    }
    return mwin_frameContinue;
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    program->startMs = GetTickCount64();
    Create(context, program);
    return mwin_success;
}

// Writes the file the save dialogs name, or reads whether it is as written.
static bool Kept(const WCHAR* path, bool write)
{
    static const char text[] = "kept";
    char read[sizeof(text)] = {0};
    DWORD count = 0;
    HANDLE file =
        CreateFileW(path, write ? GENERIC_WRITE : GENERIC_READ, 0, nullptr,
                    write ? CREATE_ALWAYS : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    bool done = write ? WriteFile(file, text, sizeof(text), &count, nullptr)
                      : ReadFile(file, read, sizeof(read), &count, nullptr);
    CloseHandle(file);
    return done && count == sizeof(text) && (write || memcmp(read, text, sizeof(text)) == 0);
}

int main(void)
{
    static Program program;
    WCHAR temporary[MAX_PATH];
    WCHAR path[MAX_PATH * 2];
    (void)GetTempPathW(MAX_PATH, temporary);
    DWORD units = GetLongPathNameW(temporary, path, MAX_PATH);
    int bytes = WideCharToMultiByte(CP_UTF8, 0, path, (int)units, program.folder,
                                    sizeof(program.folder) - 1, nullptr, nullptr);
    program.folder[bytes] = '\0';
    (void)swprintf(path + units, MAX_PATH, L"mwin-kept.txt");
    CHECK(Kept(path, true), "a file to ask about");
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs");
    ULONGLONG took = GetTickCount64() - program.endMs;
    (void)printf("the program ended %llu ms after its stop\n", took);
    CHECK(program.step == STEP_COUNT - 1 && program.phase == phaseEnding, "every step ran");
    CHECK(took < AT_ONCE_MS && !IsWindow(program.dialog) && !IsWindow(program.question),
          "a stop ends the question and the dialog at once");
    CHECK(Kept(path, false), "the file as it was");
    (void)DeleteFileW(path);
    return s_failures == 0 ? 0 : 1;
}
