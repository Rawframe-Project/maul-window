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
// Keys whose symbols are surrogates (U+D800 to U+DFFF), which name no
// character, type nothing, as xkb_state_key_get_utf8 says, whether or
// not Control is in effect: with the libxkbcommon installed, and with
// a stand-in xkb_keysym_to_utf8 that encodes them, as a libxkbcommon
// that does not check them would.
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

// A keymap of keys whose symbols are the first and last surrogates of
// each half and the code points around them.
static const char s_surrogates[] =
    "xkb_keymap {\n"
    "  xkb_keycodes { minimum = 8; maximum = 255;\n"
    "    <K1> = 10; <K2> = 11; <K3> = 12; <K4> = 13; <K5> = 14; <K6> = 15; };\n"
    "  xkb_types { include \"complete\" };\n"
    "  xkb_compat { include \"complete\" };\n"
    "  xkb_symbols {\n"
    "    key <K1> { [ 0x100d800 ] }; key <K2> { [ 0x100dbff ] };\n"
    "    key <K3> { [ 0x100dc00 ] }; key <K4> { [ 0x100dfff ] };\n"
    "    key <K5> { [ 0x100d7ff ] }; key <K6> { [ 0x100e000 ] };\n"
    "  };\n"
    "};\n";

// xkb_keysym_to_utf8 as a libxkbcommon that does not check surrogates
// would write it: any Unicode symbol's code point as UTF-8, a NUL after.
static int EncodeUnchecked(xkb_keysym_t symbol, char* buffer, size_t size)
{
    if (symbol < 0x01000100u || symbol > 0x0110FFFFu || size < 5)
    {
        return xkb_keysym_to_utf8(symbol, buffer, size);
    }
    uint32_t point = symbol - 0x01000000u;
    int length = point < 0x800u ? 2 : (point < 0x10000u ? 3 : 4);
    static const unsigned char lead[] = {0, 0, 0xC0u, 0xE0u, 0xF0u};
    for (int i = length - 1; i > 0; i--)
    {
        buffer[i] = (char)(0x80u | (point & 0x3Fu));
        point >>= 6;
    }
    buffer[0] = (char)(lead[length] | point);
    buffer[length] = '\0';
    return length + 1;
}

// The surrogate keys type nothing, and every key of the keymap agrees
// with libxkbcommon in every state and room, through a table.
static bool SurrogatesAgree(const mwinXkbApi* api, struct xkb_keymap* keymap)
{
    mwinXkbKeyboard keyboard = {.api = api};
    mwinXkbSetKeymap(&keyboard, xkb_keymap_ref(keymap), xkb_state_new(keymap));
    bool agree = LayoutAgrees(&keyboard, keymap, 0);
    bool changed = mwinXkbUpdateState(&keyboard, 0, 0, 0, 0, 0, 0);
    (void)changed;
    for (uint32_t evdev = 10 - XKB_OFFSET; evdev <= 13 - XKB_OFFSET; evdev++)
    {
        char text[16] = {0};
        agree = agree && mwinXkbType(&keyboard, evdev, false, text, sizeof(text), nullptr) == 0;
    }
    mwinXkbSetKeymap(&keyboard, nullptr, nullptr);
    return agree;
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
    struct xkb_keymap* surrogates =
        xkb_keymap_new_from_string(context, s_surrogates, XKB_KEYMAP_FORMAT_TEXT_V1, 0);
    CHECK(surrogates != nullptr, "the keymap of surrogates compiles");
    if (surrogates != nullptr)
    {
        struct xkb_state* state = xkb_state_new(surrogates);
        CHECK(xkb_state_key_get_one_sym(state, 10) == 0x100d800u, "a key's symbol is a surrogate");
        xkb_state_unref(state);
        CHECK(SurrogatesAgree(&api, surrogates),
              "surrogates type nothing, as libxkbcommon says, with its own UTF-8");
        mwinXkbApi unchecked = api;
        unchecked.keysymToUtf8 = EncodeUnchecked;
        CHECK(SurrogatesAgree(&unchecked, surrogates),
              "surrogates type nothing with a libxkbcommon that would encode them");
        xkb_keymap_unref(surrogates);
    }
    xkb_context_unref(context);
    mwinUnloadXkb(&api);
    return s_failures == 0 ? 0 : 1;
}
