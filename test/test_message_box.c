// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The message box on Linux against stand-ins for zenity and kdialog on
// PATH, scripts that write their arguments down and exit as told: the
// text as arguments, never through a shell; OK, Yes, No and Cancel, and
// OK alone closed, each as its answer; an error
// of zenity's own; kdialog where zenity is missing, the longest title
// whole; none where both are and no X server answers (the library's own
// box, test_x11_message_box.c); none, with nothing run, where no display
// is named; and defs refused before anything runs,
// with text past its named bound as mwin_errorLimit. A failure leaves
// the answer as it was.

#include "test_harness.h"

#include "maul-window/services.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char s_directory[] = "/tmp/mwin-message-XXXXXX";

// A stand-in for a program: its arguments one a line into a file, then
// the exit status MWIN_EXIT says.
static void StandIn(const char* name)
{
    char path[128];
    (void)snprintf(path, sizeof(path), "%s/%s", s_directory, name);
    FILE* file = fopen(path, "w");
    (void)fprintf(file,
                  "#!/bin/sh\nprintf '%%s\\n' \"$0\" \"$@\" > \"%s/arguments\"\n"
                  "exit \"${MWIN_EXIT:-0}\"\n",
                  s_directory);
    (void)fclose(file);
    (void)chmod(path, 0700);
}

// Whether the stand-in was run with these arguments, one a line.
static bool Ran(const char* expected)
{
    char path[128];
    char text[1024] = {0};
    (void)snprintf(path, sizeof(path), "%s/arguments", s_directory);
    FILE* file = fopen(path, "r");
    size_t length = file != nullptr ? fread(text, 1, sizeof(text) - 1, file) : 0;
    if (file != nullptr)
    {
        (void)fclose(file);
    }
    (void)remove(path);
    const char* name = strrchr(text, '/');
    return length > 0 && name != nullptr && strcmp(name + 1, expected) == 0;
}

static mwinMessageBoxDef Def(mwinMessageKind kind, mwinMessageChoice buttons)
{
    mwinMessageBoxDef def = mwinDefaultMessageBoxDef();
    def.title = "Maul";
    def.titleLength = 4;
    def.message = "It's $HOME; \xC3\xA9";
    def.messageLength = 14;
    def.kind = kind;
    def.choice = buttons;
    return def;
}

static void CheckZenity(void)
{
    mwinMessageAnswer answer = mwin_answerClosed;
    mwinMessageBoxDef info = Def(mwin_messageWarning, mwin_choiceOk);
    CHECK(mwinShowMessageBox(&info, &answer) == mwin_success && answer == mwin_answerOk &&
              Ran("zenity\n--warning\n--title=Maul\n--text=It's $HOME; \xC3\xA9\n--no-markup\n"),
          "zenity with the text as it is, and OK");
    mwinMessageBoxDef question = Def(mwin_messageInfo, mwin_choiceYesNo);
    CHECK(mwinShowMessageBox(&question, &answer) == mwin_success && answer == mwin_answerYes &&
              Ran("zenity\n--question\n--title=Maul\n--text=It's $HOME; \xC3\xA9\n--no-markup\n"
                  "--ok-label=Yes\n--cancel-label=No\n"),
          "a question answered Yes");
    setenv("MWIN_EXIT", "1", 1);
    CHECK(mwinShowMessageBox(&question, &answer) == mwin_success && answer == mwin_answerNo,
          "a question answered No");
    CHECK(mwinShowMessageBox(&info, &answer) == mwin_success && answer == mwin_answerClosed,
          "OK alone closed");
    setenv("MWIN_EXIT", "5", 1);
    answer = mwin_answerYes;
    CHECK(mwinShowMessageBox(&question, &answer) == mwin_errorPlatform && answer == mwin_answerYes,
          "an error of zenity's, the answer left as it was");
    unsetenv("MWIN_EXIT");
}

// zenity exits 1 when GTK opens no display, as a refused box does: where
// no display is named it is not run, and the program hears unsupported.
static void CheckNoDisplay(void)
{
    (void)unsetenv("WAYLAND_DISPLAY");
    mwinMessageAnswer answer = mwin_answerYes;
    mwinMessageBoxDef question = Def(mwin_messageError, mwin_choiceYesNo);
    CHECK(mwinShowMessageBox(&question, &answer) == mwin_errorUnsupported &&
              answer == mwin_answerYes && !Ran(""),
          "no display named: nothing run, unsupported, the answer left as it was");
    setenv("WAYLAND_DISPLAY", "", 1);
    CHECK(mwinShowMessageBox(&question, &answer) == mwin_errorUnsupported && !Ran(""),
          "an empty name is none");
    // A name no compositor has: the stand-ins open nothing.
    setenv("WAYLAND_DISPLAY", "mwin-no-compositor", 1);
}

static void CheckKdialog(void)
{
    char path[128];
    (void)snprintf(path, sizeof(path), "%s/zenity", s_directory);
    (void)remove(path);
    StandIn("kdialog");
    mwinMessageAnswer answer = mwin_answerClosed;
    mwinMessageBoxDef error = Def(mwin_messageError, mwin_choiceOk);
    CHECK(mwinShowMessageBox(&error, &answer) == mwin_success && answer == mwin_answerOk &&
              Ran("kdialog\n--title\nMaul\n--error\nIt's $HOME; \xC3\xA9\n"),
          "kdialog where zenity is missing");
    static char longest[MWIN_MAX_MESSAGE_TITLE_BYTES + 1];
    memset(longest, 'T', MWIN_MAX_MESSAGE_TITLE_BYTES);
    error.title = longest;
    error.titleLength = MWIN_MAX_MESSAGE_TITLE_BYTES;
    char expected[MWIN_MAX_MESSAGE_TITLE_BYTES + 64];
    (void)snprintf(expected, sizeof(expected),
                   "kdialog\n--title\n%s\n--error\nIt's $HOME; \xC3\xA9\n", longest);
    CHECK(mwinShowMessageBox(&error, &answer) == mwin_success && Ran(expected),
          "the longest title whole");
    mwinMessageBoxDef question = Def(mwin_messageInfo, mwin_choiceOkCancel);
    setenv("MWIN_EXIT", "1", 1);
    CHECK(mwinShowMessageBox(&question, &answer) == mwin_success && answer == mwin_answerCancel &&
              Ran("kdialog\n--title\nMaul\n--yesno\nIt's $HOME; \xC3\xA9\n--yes-label\nOK\n"
                  "--no-label\nCancel\n"),
          "a question cancelled");
    setenv("MWIN_EXIT", "2", 1);
    CHECK(mwinShowMessageBox(&question, &answer) == mwin_success && answer == mwin_answerClosed,
          "a question closed");
    unsetenv("MWIN_EXIT");
    (void)snprintf(path, sizeof(path), "%s/kdialog", s_directory);
    (void)remove(path);
    answer = mwin_answerYes;
    CHECK(mwinShowMessageBox(&question, &answer) == mwin_errorUnsupported &&
              answer == mwin_answerYes,
          "no message box without either, nor an X server, the answer left as it was");
}

static void CheckRefused(void)
{
    mwinMessageBoxDef def = Def(mwin_messageInfo, mwin_choiceOk);
    mwinMessageBoxDef wrong = def;
    wrong.cookie = 0;
    mwinMessageBoxDef kind = def;
    kind.kind = 3;
    mwinMessageBoxDef text = def;
    text.message = "a\xC3";
    text.messageLength = 2;
    mwinMessageBoxDef nul = def;
    nul.message = "a\0b";
    nul.messageLength = 3;
    CHECK(mwinShowMessageBox(nullptr, nullptr) == mwin_errorInvalid &&
              mwinShowMessageBox(&wrong, nullptr) == mwin_errorInvalid &&
              mwinShowMessageBox(&kind, nullptr) == mwin_errorInvalid &&
              mwinShowMessageBox(&text, nullptr) == mwin_errorInvalid &&
              mwinShowMessageBox(&nul, nullptr) == mwin_errorInvalid && !Ran(""),
          "defs refused before anything runs");
    mwinMessageAnswer answer = mwin_answerYes;
    CHECK(mwinShowMessageBox(&wrong, &answer) == mwin_errorInvalid && answer == mwin_answerYes,
          "a refused def leaves the answer as it was");
    static char s_long[MWIN_MAX_MESSAGE_BYTES + 1];
    memset(s_long, 'a', sizeof(s_long));
    mwinMessageBoxDef title = def;
    title.title = s_long;
    title.titleLength = MWIN_MAX_MESSAGE_TITLE_BYTES + 1;
    mwinMessageBoxDef message = def;
    message.message = s_long;
    message.messageLength = MWIN_MAX_MESSAGE_BYTES + 1;
    CHECK(mwinShowMessageBox(&title, nullptr) == mwin_errorLimit &&
              mwinShowMessageBox(&message, nullptr) == mwin_errorLimit && !Ran(""),
          "a title or message past its named bound refused before anything runs");
}

int main(void)
{
    if (mkdtemp(s_directory) == nullptr)
    {
        perror("FAIL: mkdtemp");
        return 1;
    }
    setenv("PATH", s_directory, 1);
    // The stand-ins open no display, but the library runs them only where
    // one is named: a name no compositor has, and no X server.
    setenv("WAYLAND_DISPLAY", "mwin-no-compositor", 1);
    (void)unsetenv("DISPLAY");
    StandIn("zenity");
    CheckRefused();
    CheckNoDisplay();
    CheckZenity();
    CheckKdialog();
    (void)rmdir(s_directory);
    return s_failures == 0 ? 0 : 1;
}
