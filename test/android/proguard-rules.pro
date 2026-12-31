# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Sirac Ozmen
#
# The tests' own Java, found by name from their native code: the
# accessibility client's static members, the trees' constructors and
# Tree's count of reads. PlainTree's virtualViewAt is left to the
# library's rules (java/proguard-rules.pro), which the test of a root
# without Explorer thereby checks.
-keep class maul.window.tests.Client { *; }
-keep class maul.window.tests.Tree { <init>(...); static int read; }
-keep class maul.window.tests.ExplorerTree { <init>(...); }
-keep class maul.window.tests.PlainTree { <init>(...); }
# The program's own window flag, for test_android_keyboard.
-keep class maul.window.tests.OwnFlag { static *** install(...); static *** kept(...); }
# The provider that stalls, which the manifest names.
-keep class maul.window.tests.Stalls { <init>(); }
# The stand-in for the gamepad helper's copies, which test_android_pad_ds4
# puts in place by name.
-keep class maul.window.StaleCopies { public static void install(); }
