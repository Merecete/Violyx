# Violyx SDK

Write your own Violyx programs in C. A program is a single `.vpk` package that you can copy to a
FAT32 stick, share with others and install in Violyx: open it in Files and confirm.

On Violyx itself the built-in C compiler does it: F8 in Write, or `cc snake.c -s 60x19` in the Console, then
`install snake.vpk` (see the guide, "Writing C programs in Violyx"). From Violyx 0.4.2 on it also
takes the icon: `-i icon.png`, or by itself from `icons/` like here. On a PC you need Linux or WSL with `gcc`, `binutils`,
`make` and `python3`:

```sh
make APP=examples/snake NAME=snake TITLE=Snake VPKFLAGS='--cols 60 --rows 19 --icon " ~~~~ |  ~~@ |      "'
```

The package ends up in `build/snake.vpk`. Copy it to a stick, open `/drives/usb1` in Files and
press Enter on it. The program then appears in the Programs overview (F2). Delete it there with Del.

From 0.5.1 on a source can name its settings itself, for `cc` in Violyx and for `make` alike:
`#pragma vpk title "Snake"`, `size 60x19`, `version "1.1"`, `author "You"`, `icon "snake.png"`
(next to the source), `text "line1|line2|line3"` (the text icon), `saver`, and
`source "lib/x.c" ...` for more C files of the program. Then `make APP=/path/to/snake` is enough;
options given to make still win. Headers of libraries by others can sit in `lib/` next to the
source, both compilers look there.

The icon in the Programs overview: `--icon` gives it in text, three lines of six characters. From
Violyx 0.3.5 on, `--icon-png icon.png` adds a picture of 24x24 pixels; transparent pixels let the
tile show through, all others take the nearest screen colour. Older versions of Violyx show the
text icon instead, so give both. The icons of the examples are in `icons/`.

`make apps` builds every example. The source of all examples is in `examples/` under the BSD
3-Clause License, XZN included, so you can read, change
and share it:

| App | Source |
|---|---|
| Hello | `examples/hello.c` |
| Snake | `examples/snake.c` |
| Bricks | `examples/bricks.c` |
| Laser-Defence | `examples/novastrike.c` |
| Gemfall | `examples/gemfall.c` |
| Vio-Island | `examples/vioisland.c` (3D world in pixel cells, music made while it plays) |
| Fetch | `examples/fetch.c` (network) |
| XZN | `examples/xzn.c` (music player) |
| Vio-Audio | `examples/vioaudio.c` (sound editor: recording, editing, effects, saving WAV, FLAC and OGG) |
| BASIC | `examples/basic.c` (the BASIC interpreter; its help and examples in `examples/basic/`, the read-me and C examples for `/home/Examples` in `examples/home/`) |

The window can change size at any time (F5 zooms it). `vx_cols` and `vx_rows` always return the
current size, so read them once per frame as Bricks and Laser-Defence do.

`vx_paint` and `vx_rgb` give programs all 256 colours, not only the Violyx palette.

`png2vwp.py` converts a picture on your PC into an 80x50 picture for Paint (.vwp).

## What a program can do

- It runs in its own protected memory. A crash closes only that program.
- It draws into a text grid (`vx_put`, `vx_text`, `vx_show`) and reads keys (`vx_wait`, `vx_key`).
- Relative file names live in its private data folder. It can also use `/home`, `/downloads`
  and `/drives`, but never `/system` or other programs. Violyx asks before a drive is opened.
- Esc and function keys belong to Violyx. Esc always closes the program window.
- Large files: `vx_read_at(name, buffer, offset, size)` reads up to 512 KB from any offset.
  Reading a big file in such parts keeps the rest of the system running smoothly, as XZN does
  when it loads a track.
- Writing large files: `vx_write` the first part, then `vx_append(name, buffer, size)` adds up to
  1 MB at a time to the end. XZN writes its CD rips this way.

The whole API is in `violyx.h`. Installed programs are not sandboxed from your personal files in
`/home`, so only install programs you trust.

The programs that come with Violyx run the same way: Write, Files, Console, the browser, the
calculator, calendar, clock, image viewer, Paint and the games are all ring 3 programs inside the
kernel image (their source is in `system/` next to the kernel). They use the same system calls,
plus a few system services that only they get.

## Dialogs

The program can use the dialogs of Violyx. They wait for the user, the program stops meanwhile.

- `vx_message(title, text)` shows a message.
- `vx_ask(title, text)` asks a yes/no question, 1 means yes.
- `vx_input(title, prompt, buf, size)` asks for a line of text. `buf` holds the suggestion.
- `vx_choose_file(title, path, size)` lets the user pick a file anywhere, also on a stick. The
  program may then read and write exactly this file, even outside its usual folders.
- `vx_open("write", path)` opens a file in a system program: `write` for text, `view` for
  pictures, `web` for an address.

## Network

The kernel offers name lookups and TCP connections. Everything above is up to the program: plain
HTTP is a few lines (see `examples/fetch.c`). For HTTPS there is `helpers/vxhttps.c`: one call,
`vxh_get(host, path, headers, buf, max, &res)`, fetches a page over TLS (Mbed TLS, the
certificate checked against the root certificates of Violyx). Build with `HTTPS=1` and link
`helpers/vxogg.c` for its memory, like XZN does for its CD lookups (see `apps` in the Makefile).

- The first time a program goes online, Violyx asks the user once whether it may.
- `vx_resolve(name, &ip)` and `vx_connect(ip, port)` wait until they are done (at most 6 and 15
  seconds) while the rest of the system keeps running.
- `vx_send` returns how much it took (0: wait a little and try again), `vx_recv` returns the
  bytes, `VX_AGAIN` when nothing has arrived yet and 0 when the other side has closed.
- `vx_disconnect()` frees the network for others. There is one connection at a time; while
  another program uses it, the calls return `VX_BUSY`.

## Pictures

`vx_image` uploads a picture, `vx_pixcell` shows its 4x8 pixel blocks in text cells. With
`vx_image_slot(slot, ...)` and `vx_pixcell_slot` a program can keep up to 31 more pictures at once
(together up to 24 MB).

## Screen savers

A package built with `--saver` (in `VPKFLAGS`) is a screen saver: after installing it, it appears in
the settings under **Screen saver** instead of under F2 (Violyx 0.3.7 and later). Violyx starts it
in full screen when nobody types and ends it at the first key. `vx_saver_size()` gives the size of
the picture (`width << 16 | height`, below 0 when it runs as a normal program); depending on the
screen it can be as small as 320 x 200, so draw everything relative to it.
`vx_saver_show(px, w, h)` shows a picture of `w x h` pixels in the 256 colours, stretched to the
whole screen; a half or a quarter of the size is faster and often looks just as good. Wait between
pictures with `vx_wait(30)` or so. Dialogs are not possible in a screen saver. If it ends or fails,
the Violyx logo takes over. Build it like any program, with the flag:

    make APP=examples/mysaver NAME=mysaver TITLE='My saver' VPKFLAGS='--saver --author You'

Ready-made screen savers, with their source code, are in the
[Violyx App Store](https://merecete.org/violyx/store.html#savers).

## Sound

`vx_tone(hz, ms, volume, wave, delay)` plays a tone without blocking. The volume runs from 1 to 100, the wave is `VX_SQUARE`, `VX_TRIANGLE`, `VX_SAW` or `VX_NOISE`, and the delay in milliseconds lets you queue short melodies. Without a sound card the call does nothing.

`vx_rec_start(&info, input)` starts recording from input number `input` (0 is the first one, `vx_rec_input(n, name)` gives the names) and fills in the sample rate and device name. `vx_rec_read(buf, frames)` then takes 16-bit stereo frames, `vx_rec_stop()` ends it. Only one program can record at a time, the others get `VX_BUSY`. The first recording of a program asks the user whether it may use the microphone; without a yes, `vx_rec_start` returns `VX_DENIED`. The Voice notes program shows how it works.

`chip.h` adds a small chiptune player: write up to three parts as text, call `chip_play()` once and `chip_tick()` in your game loop. Laser-Defence and Bricks show how it works.

## Program menu

`vx_menu("Info|Music on/off")` adds a menu after **Help** in the menu bar, named after your window title. Choosing item n sends the key `VK_MENU + n` to your program. An item that starts with `*`, such as `*Info`, is handled by Violyx: `*Info` shows an Info window with the window title, the system version and the copyright. Call it again to change the items. Submenus: an item with `>` in front belongs to a submenu of the item above it, which shows `->` and opens it with Enter or Right: `vx_menu("Game|>New|>Pause|Sound on/off|*Info")`. `n` counts only the items that can be chosen (here New 0, Pause 1, Sound 2), so a menu without submenus numbers as always. Long menus scroll with the arrow keys.
