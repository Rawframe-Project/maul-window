// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The text and symbol a key types (xkb_keyboard.h), against
// libxkbcommon's own answer from xkb_state_key_get_utf8 and
// xkb_state_key_get_one_sym, for every key code: in layouts with dead
// keys, a third level, letters Caps Lock does and does not change and a
// second group; with every set of Shift, Caps Lock, Control, Alt, Num
// Lock and the third level's modifier; and in rooms too small for the
// text, as large as it and larger. Compose sequences are not exercised:
// they are libxkbcommon's, fed the same symbol.
// Skipped (exit status 77) without libxkbcommon or its keymap data.

#include "test_harness.h"
#include "xkb_keyboard.h"

#include <string.h>

// Evdev codes are xkb key codes less 8.
#define XKB_OFFSET 8

// The modifiers whose every set is tried, by name; the third level's is
// Mod5 in these layouts.
static const char* const s_modifiers[] = {
    XKB_MOD_NAME_SHIFT, XKB_MOD_NAME_CAPS, XKB_MOD_NAME_CTRL,
    XKB_MOD_NAME_ALT,   XKB_MOD_NAME_NUM,  "Mod5",
};
#define MODIFIERS (sizeof(s_modifiers) / sizeof(s_modifiers[0]))

static const uint32_t s_rooms[] = {1, 2, 3, 4, 5, 64};
#define ROOMS (sizeof(s_rooms) / sizeof(s_rooms[0]))

// What mwinXkbType returns for the bytes xkb_state_key_get_utf8 wrote:
// none for control characters, -1 for text the room does not hold.
static int32_t Expected(const char* text, int length, uint32_t room)
{
    if (length > 0 && (uint32_t)length >= room)
    {
        return -1;
    }
    return length > 0 && (unsigned char)text[0] >= 0x20u && text[0] != 0x7F ? (int32_t)length : 0;
}

// Every key of a keyboard in its state, in every room; false at the
// first that differs.
static bool KeysAgree(mwinXkbKeyboard* keyboard)
{
    for (xkb_keycode_t key = XKB_OFFSET; key < 256; key++)
    {
        for (size_t r = 0; r < ROOMS; r++)
        {
            char want[64] = {0};
            char got[64] = {0};
            int length = xkb_state_key_get_utf8(keyboard->state, key, want, s_rooms[r]);
            int32_t expected = Expected(want, length, s_rooms[r]);
            uint32_t symbol = 0;
            int32_t typed =
                mwinXkbType(keyboard, key - XKB_OFFSET, false, got, s_rooms[r], &symbol);
            if (typed != expected || symbol != xkb_state_key_get_one_sym(keyboard->state, key) ||
                (typed > 0 && memcmp(got, want, (size_t)typed + 1u) != 0))
            {
                printf("key %u, room %u: typed %d, expected %d\n", key, s_rooms[r], (int)typed,
                       (int)expected);
                return false;
            }
        }
    }
    return true;
}

// Every key in every set of the modifiers, in a layout group; false
// when one differs.
static bool LayoutAgrees(mwinXkbKeyboard* keyboard, struct xkb_keymap* keymap, uint32_t group)
{
    for (uint32_t set = 0; set < (1u << MODIFIERS); set++)
    {
        uint32_t depressed = 0;
        uint32_t locked = 0;
        for (size_t m = 0; m < MODIFIERS; m++)
        {
            xkb_mod_index_t index = xkb_keymap_mod_get_index(keymap, s_modifiers[m]);
            bool lock = strcmp(s_modifiers[m], XKB_MOD_NAME_CAPS) == 0 ||
                        strcmp(s_modifiers[m], XKB_MOD_NAME_NUM) == 0;
            uint32_t bit = (set >> m) & 1u && index != XKB_MOD_INVALID ? 1u << index : 0u;
            depressed |= lock ? 0u : bit;
            locked |= lock ? bit : 0u;
        }
        bool changed = mwinXkbUpdateState(keyboard, depressed, 0, locked, 0, 0, group);
        (void)changed;
        if (!KeysAgree(keyboard))
        {
            printf("modifiers %#x locked %#x, group %u\n", depressed, locked, group);
            return false;
        }
    }
    return true;
}

int main(void)
{
    static const struct
    {
        const char* layout;
        const char* variant;
        uint32_t groups;
    } layouts[] = {
        {"us", "", 1}, {"de", "", 1},     {"fr", "", 1}, {"us", "intl", 1},
        {"tr", "", 1}, {"us,ru", ",", 2}, {"gr", "", 1},
    };
    mwinXkbApi api = {0};
    struct xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (mwinLoadXkb(&api) != mwin_success || context == nullptr)
    {
        // hygiene: no libxkbcommon here is a skip, and CI requires it
        return 77;
    }
    for (size_t i = 0; i < sizeof(layouts) / sizeof(layouts[0]); i++)
    {
        struct xkb_rule_names names = {"evdev", "pc105", layouts[i].layout, layouts[i].variant,
                                       nullptr};
        struct xkb_keymap* keymap = xkb_keymap_new_from_names(context, &names, 0);
        if (keymap == nullptr)
        {
            // hygiene: no keymap data here is a skip, and CI requires it
            return 77;
        }
        mwinXkbKeyboard keyboard = {.api = &api};
        mwinXkbSetKeymap(&keyboard, xkb_keymap_ref(keymap), xkb_state_new(keymap));
        for (uint32_t group = 0; group < layouts[i].groups; group++)
        {
            CHECK(LayoutAgrees(&keyboard, keymap, group),
                  "every key's text and symbol are libxkbcommon's, in every state and room");
        }
        mwinXkbSetKeymap(&keyboard, nullptr, nullptr);
        xkb_keymap_unref(keymap);
    }
    xkb_context_unref(context);
    mwinUnloadXkb(&api);
    return s_failures == 0 ? 0 : 1;
}
