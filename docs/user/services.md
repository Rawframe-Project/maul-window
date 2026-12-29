# Services and system facts

The services around a program's windows are requests of a window, answered by a completion like every other: the platform may ask the user first or answer late, and a platform without the service answers `mwin_outcomeUnsupported`. The window is the one the platform places what it shows against.

## File dialogs

`mwinWindow_RequestFileDialog` opens the platform's dialog for one file, several files, a file to save, or a folder (`mwinDefaultFileDialogDef`), with a title, a starting folder, the name a save dialog offers, and filters. Frames go on while it shows.

- Filters are extensions without dots, separated by `;` (`"png;jpg"`), matched in any case, so they mean the same everywhere. Folder dialogs ignore them; no filters offers every file.
- After a done completion, `mwinRequest_GetDialogFiles` copies out the chosen paths under the request's id, absolute, UTF-8, each ended by a NUL. Closing the dialog completes the request cancelled; more than `dialogFiles` paths or `dialogBytes` bytes completes it too large.
- A chosen file the platform cannot hand over as a path is left out, and the getter's `truncatedOut` says so, as a drop's `truncated` does. That covers a path that is not UTF-8, a portal's choice that is no local file, an item with no file system path on Windows, and a document Android could not read or copy. When no chosen file is left, the dialog completes failed. The limits work differently: a choice past them completes too large as a whole, because a limit says nothing about which files to keep.

| Platform | The dialog |
|---|---|
| Windows | The common item dialog, owned by the window. |
| macOS | An open or save panel as a sheet on its window, with the filters as a menu under it. |
| Linux | The desktop portal's file chooser over the session bus, else zenity. |
| iOS | The document picker. Opened files are the application's copies; a save exports an empty file to the place chosen, which the program then writes. |
| Android | The document picker; documents are copied into the application's cache between frames, and one whose application sends nothing for five seconds is left out, the answer marked truncated. A later dialog, or destroying the window, stops a copy. No save and no folder. |
| The web | None: a page's file input gives contents, never paths. |

## Addresses, files and keeping awake

- `mwinWindow_RequestOpenUrl` opens an `http://`, `https://` or `mailto:` address in the user's program for it. Other schemes, spaces and control characters are refused at the call: the platform hands the address to another program, which could take another scheme as a command. A program that wants to open a local file reveals it instead.
- `mwinWindow_RequestRevealFile` shows a file, by its absolute path, in the file manager with the file selected. iOS, Android and the web have no file manager to show it in.
- `mwinWindow_RequestKeepAwake` keeps the display on while the window shows and is not minimized; `awake` in the window state says it holds. Over all windows it is one wish of the program, let go when no live, shown window asks.

## Message boxes

`mwinShowMessageBox` shows a modal box with a title, a message, a kind (information, warning, error) and a choice of buttons (OK, OK and Cancel, Yes and No), waits for the user, and gives the button chosen as an `mwinMessageAnswer` (OK, Cancel, Yes or No), or `mwin_answerClosed` for a box closed without one. Not every platform can tell a closed box apart: Win32 and macOS offer no way out but a button, and zenity, kdialog and the web answer a closed question with its second button (the function's comment lists each). It needs no context: a program reports with it the error that stops it from starting. So its def, like the application def, carries the version of the headers the program was built with, and a def built against another release is refused with `mwin_errorVersion`.

On Linux it runs zenity or kdialog; where neither is there it draws a plain box of its own on the X server `DISPLAY` names, in the core "fixed" font, so text beyond Latin-1 shows as "?". Without any of them, or where neither `WAYLAND_DISPLAY` nor `DISPLAY` names a display (an SSH session without X forwarding, a service), it answers `mwin_errorUnsupported`, and the program falls back to its standard error. Android has no message box: it forbids waiting on its main thread.

## System facts, locales and the time zone

`mwinContext_GetSystemFacts` gives the user's preferences and the power state:

- the theme (light, dark or unknown), the accent color, reduced motion and the text scale;
- whether the device runs on battery and whether it saves power, each true, false or unknown;
- whether Windows shows snap layouts over a maximize region.

Changes arrive as `mwin_eventThemeChanged` and `mwin_eventPowerChanged`. `mwinContext_GetPreferredLocales` gives the user's languages in order as BCP 47 tags separated by commas (`de-DE,en-GB`), and `mwin_eventLocaleChanged` says they changed. On every platform, a list longer than the `localeBytes` limit keeps the longest beginning of it that fits: the first tag that does not fit is left out with every tag after it, so a less preferred language never appears without the ones before it. Windows hands over its list only whole, so there a list past the limit keeps just its first language, the one Windows shows, where it fits.

Not every platform knows every fact. On Linux they come from the desktop portal, UPower and the environment, so they are unknown for the first frames and then arrive as change records. The locales on Linux start from the program's own environment, which is normally what the desktop set at login (`LANGUAGE=fr ./game` puts `fr` first). After that they follow the desktop: a language changed in GNOME's settings (AccountsService) or KDE Plasma's (`plasma-localerc`) while the program runs replaces the list, and `mwin_eventLocaleChanged` says so. Only a change counts: what the desktop says at the start leaves the environment's list in place, and a list that names no language the library knows goes back to the starting one. A list whose first language does not fit the `localeBytes` limit is empty, as on every platform. Without a system bus or a configuration folder the starting list simply stays. A page knows no accent, text scale or power saving. A fact a platform does not tell stays unknown, never guessed.

### The time zone

`mwinContext_GetTimeZone` gives the system's time zone as its id in the IANA time zone database (`Europe/Istanbul`), and `mwin_eventTimeZoneChanged` says it changed. The library gives only the id. The rules behind it, the zone's offset and when that changes, come from the time zone database, which the program brings (Maul Locale's `zone.h` has it). That is why the C library is no substitute: `localtime` gives an offset but no id, and wasm32-wasi's has no local zone at all.

The id is empty where the platform does not say, and an id that cannot be one is taken as empty too: a byte other than ASCII letters, digits and `/_+-`, a part that is empty or does not begin with a letter, or more than `MWIN_TIME_ZONE_BYTES` (64) bytes. A buffer of `MWIN_TIME_ZONE_BYTES` holds every id.

| Platform | The zone |
|---|---|
| Windows | The dynamic time zone's key, mapped to its id by the ICU that Windows carries from 10 1903, for the user's region; none on older Windows. A change comes with `WM_TIMECHANGE`. |
| macOS and iOS | The system's time zone, read afresh, never a default the program set. |
| Linux | `TZ` when it is set (`TZ=Asia/Tokyo ./game`, empty for UTC), as the C library reads it; else the zone `/etc/localtime` links to, else Debian's `/etc/timezone`. Without `TZ`, `/etc` is watched, and a change is noticed within half a second. |
| Android | The `persist.sys.timezone` property, read with the other facts and every two seconds. |
| The web | The zone `Intl` resolves, read with the facts and when the page shows again: a browser announces no new zone. |

## Accessibility hooks

The accessibility tree belongs to the program (Maul UI builds one); the window only hands its root to the platform:

- `mwinWindow_RequestAccessibilityRoot` gives the platform the program's root: UI Automation's provider on Windows, an NSAccessibility object on macOS, a UIAccessibility object on iOS, an `AccessibilityNodeProvider` on Android. A root that also implements `maul.window.Explorer`, or has a public `int virtualViewAt(float x, float y)`, is explored by touch on Android.
- `mwin_eventAccessibilityRequested` comes the first time a client asks a window for its tree, so a program can build its tree only once someone needs it.
- On Windows, give the root before the window shows: create the window with `visible` false, give its root once it is made, then ask for it to be shown (`mwinWindow_RequestVisible`). Wayland answers that request unsupported and shows the window with its first picture all the same. The NVDA screen reader asks a window for its tree as the window gets the focus, and may miss a root that comes in the first half second after that, one built on `mwin_eventAccessibilityRequested` included. It then reads the window's title alone until the program's focus moves or the user comes back to the window. A root that comes later is read as it comes.
- On the web each window has a host element over its canvas for the program's ARIA elements; its selector is in the native handles. While a screen reader moves the focus among the elements there, the window keeps its focus and its keys, and a field there keeps its own typed text.
- On Linux an AT-SPI adapter is a service of the application on the accessibility bus; it needs nothing from the window but its state and events, so the root request is unsupported there.
