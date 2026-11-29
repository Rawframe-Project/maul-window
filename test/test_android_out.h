// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Where an Android test application writes its output: a file of the
// application's own, which the runner reads with run-as.

#ifndef MAUL_WINDOW_TEST_ANDROID_OUT_H
#define MAUL_WINDOW_TEST_ANDROID_OUT_H

#include <stdio.h>

// Points stdout at a new stream on the file at path, unbuffered, so a
// test that ends early has written all it printed. The stream's
// descriptor is a new one: fd 1 is never reopened, because the zygote
// closes it when it sends System.out to the log, and by the time a test
// starts the number is often another file's, which freopen would write
// over (and fdsan, where the file has an owner, abort on). Output
// stays where it was when the file cannot be made.
static inline void SendOutputTo(const char* path)
{
    FILE* file = fopen(path, "w");
    if (file != nullptr)
    {
        setvbuf(file, nullptr, _IONBF, 0);
        stdout = file;
    }
}

#endif
