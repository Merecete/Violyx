# Violyx

**A computer that belongs to you again: a keyboard-only 64-bit operating system for x86 PCs,
written from scratch.**

Violyx has its own kernel, drivers, file system, boot loader and programs, with no Linux
underneath. It boots on UEFI with its own boot loader Boot-Cat, goes online, plays music and
internet radio, shows pictures and runs games, all without a mouse. You write a program, press
F8, and it runs.

This project was created with the help of AI. It is written in C and x86-64 assembly. Violyx
builds itself from its source code; on Linux, Python is used for the build tools.

![Violyx boot logo](docs/logo.png)

| | |
|---|---|
| ![programs](docs/programs.png) | ![Browser](docs/browser.png) |
| ![Spindle view](docs/spindle.png) | ![Games](docs/games.png) |

| | | |
|---|---|---|
| ![Dark](docs/violyx-dark.png) | ![Light](docs/violyx-light.png) | ![Green](docs/violyx-green.png) |

## Why Violyx?

Remember when a computer was yours the moment you switched it on? When you could type a few lines
and watch them come alive, and nothing stood between you and the machine? Violyx brings that
feeling to the PC you already own.

- **Keyboard first:** every action has a clear key, and the keys that work are always shown on
  screen. Not because a mouse would not work, but because you will not miss it.
- **Write it, run it:** open a C or BASIC file in Write and press F8. Violyx builds a real
  program, with the icon you painted next to it, and puts it in the program overview.
- **Nothing behind your back:** no user accounts, no passwords to remember. A program asks once
  before it goes online, uses the microphone or opens a drive, and to erase a partition you type
  the word DELETE.
- **No door from outside:** Violyx opens no network ports and runs no servers. It only goes out,
  and only when a program you allowed asks to.
- **Carry it or install it:** a USB stick with Violyx is a complete system, not a live system:
  what you save stays on it. Or install it on the PC's own drive, next to Windows or on its own.
- **Small, but complete:** 256 colours on a grid of 8x16-pixel characters in its own font VX-16,
  enlarged to fit the screen (640x400 or more). No GPU needed, always fast.

## What's inside

- Windowed text desktop, controlled entirely by keyboard, with seven colour schemes, screen savers
  and icons that keep their colours in every scheme
- Spindle view, to switch on in the settings: the desktop shows one window at a time, and F6 opens a turning spindle with all open windows in their own size,
  up to 72 windows in nine views of eight; a see-through wire frame in the colour of the colour scheme
- Web browser with HTTPS, images, tabs, bookmarks and downloads
- Write, Files, Console, Calculator, Calendar, Clock, Image viewer, Voice notes and Paint, with a
  pipette and an icon editor for program icons; Files opens a Console in any folder
- XZN music player for MP3, OGG, FLAC, WAV, AIFF, WavPack, DSD, AC3 and more, with internet radio
  (MP3 and Ogg Vorbis stations), plays audio CDs, finds their track names online and rips them to
  FLAC, OGG or WAV, edits tags
- Games in pixel graphics: Pong (also for two players), Invaders, Byte-Runner, Mines, Snake, Bricks
  and Laser-Defence
- Screenshots with the Print Screen key, saved as PNG in the home folder
- Sound, wired network (up to four programs online at once), USB sticks and SD cards (FAT32 and
  exFAT), CDs and DVDs, English and German
- Boot-Cat, its own boot loader with a boot manager: Windows, Linux and other systems are listed,
  also on USB sticks and SD cards; the one started last starts after 5 seconds
- Installer for the entire disk or next to Windows or another system
- Partitions: see every disk, delete, make, format (VioFS, FAT32, exFAT), reduce and expand
  partitions, Windows (NTFS) included, so Violyx can be installed next to it without starting
  Windows first; writes images such as `violyx.img` onto USB sticks and SD cards and checks them
- Updates over the internet or from a `.vup` file, signed and checked, the previous version stays
  and can be started again

### Security

- Every program runs in its own protected memory, so a crash only ends that program
- Installed programs only reach `/home`, `/downloads` and the drives in `/drives`, never the
  system files; each drive is opened only after you allow it once
- A program goes online or uses the microphone only after you allow it, and only that program
- Violyx accepts no connections from outside: no open ports, no servers
- HTTPS checks the certificate of every site and refuses forged or invalid ones
- Updates are signed and checked before they are installed, the boot files cannot be changed by
  any program
- Boot-Cat starts only a kernel signed by Violyx: a changed or damaged one is not started
  without asking
- Memory with data cannot run as code, the kernel never runs code of a program and only touches
  program memory when the program asks it to
- Stack and heap of each program lie at a new random place on every start, and a stack guard
  stops a program at once when it writes past the end of an array

> Violyx deliberately has no user accounts or passwords, and it has no encryption: whoever has
> the PC or its disk can read the files. It has not been independently audited. Keep sensitive
> data elsewhere.

### Programming

- Built-in C compiler and Violyx BASIC (commands in English and German): write a program in
  Write and start it with F8, or build it in the Console with `cc`, right on Violyx
- The compiler is all Violyx's own: front end, optimizing backend and assembler. Programs built
  in Violyx run about as fast as those built with gcc and the SDK
- **Violyx builds itself:** `build` in the Console turns the source code of Violyx into
  `violyx.img`, `.iso` and `.vdi`, kernel, boot loader and all programs included, byte for byte
  the same as the build on Linux. `unzip` unpacks the source package
- Examples for BASIC and C in `/home/Examples`
- [SDK](sdk/README.md) in C with one header, `violyx.h`: text grid with 256 colours, pictures,
  keyboard, files, dialogs, network and HTTPS, sound, recording and screen savers
- Programs are shared as `.vpk` packages and installed with one key press in Files
- Apps and screen savers are in the [Violyx App Store](https://merecete.org/violyx/store.html),
  linked on the start page of the browser. Their source packages build into the finished app
  with one `cc` in the Console
- The examples, including Snake, Laser-Defence and the XZN player, come with full source code

## Try it

Download `Violyx_v0.6.0.iso` from the [Releases](../../releases) page. Violyx needs UEFI.

**VirtualBox:** create a VM with type *Other/Unknown (64-bit)* and 512 MB memory, turn on
*Enable EFI* under System, and start it from the ISO. For internet, choose the network adapter
*Intel PRO/1000 MT Desktop*. For sound, enable the *Intel HD Audio* controller.

**QEMU:**

```sh
qemu-system-x86_64 -bios OVMF.fd -cdrom Violyx_v0.6.0.iso -m 512 -nic user,model=e1000 -device intel-hda -device hda-output
```

On a Mac with Homebrew, use `-bios "$(brew --prefix qemu)/share/qemu/edk2-x86_64-code.fd"`.

**Real PC:** write `Violyx_v0.6.0.img` to a USB stick (for example with Rufus in DD mode, or in
Violyx with System > Partitions; this erases the stick), turn off Secure Boot and start from the
stick. To install Violyx on the internal drive, choose System > Install.

Once it runs, **F1** shows the help and **F2** all programs. All keys are in the
[guide](docs/guide.md).

## Build it yourself

On Linux, you need git, gcc, make, binutils, clang, lld and python3:

```sh
git clone https://github.com/Merecete/Violyx.git
cd Violyx
make
```

The finished images are in the `build` folder.

In Violyx, nothing else is needed: put the source package (`Violyx_v0.6.0_Quellcode.zip`) into
`/home` and type in the Console:

```
unzip Violyx_v0.6.0_Quellcode.zip
build Violyx_v0.6.0_Quellcode
```

The images are then in `Violyx_v0.6.0_Quellcode/build`.

## Limitations

- UEFI only, no start on old BIOS computers
- The browser has no JavaScript and no style sheets, many modern sites will not work
- Network cards: Intel E1000, I217/I218/I219 and Realtek RTL8125B/RTL8126 only, no Wi-Fi
- Internet radio plays MP3 and Ogg Vorbis, not AAC or Opus
- One monitor; sound over HDMI only with Intel graphics of the Haswell and Broadwell generations
- Installing next to another system needs a GPT disk
- Windows (NTFS) is only reduced to the end of its last data, nothing is moved

## License

BSD-3-Clause, see [LICENSE](LICENSE), XZN included. Bundled components keep their own licenses,
listed in [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt). In Violyx, System > About Violyx
shows all of them (L).

![How Violyx is built](docs/architecture.png)
