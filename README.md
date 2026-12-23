# Violyx

**A keyboard-optimised 64-bit operating system for x86 PCs, built on a 256-colour grid of 8x16-pixel characters (640x400 or more, enlarged to fit the screen).**

Violyx is written from scratch, with its own kernel, drivers, file system, boot loader and
programs. There is no Linux underneath. It boots on UEFI with its own boot loader Boot-Cat, goes
online, plays music and games, all without a mouse.

This project was created with the help of AI. It is written in C and x86-64 assembly, Python is
used for the build tools.

![Violyx boot logo](docs/logo.png)

| | |
|---|---|
| ![Programs](docs/programs.png) | ![Browser](docs/browser.png) |
| ![XZN](docs/XZN-Violyx.png) | ![Games](docs/games.png) |

| | | |
|---|---|---|
| ![Dark](docs/violyx-dark.png) | ![Light](docs/violyx-light.png) | ![Blue](docs/violyx-green.png) |

> Violyx keeps programs apart and checks its own start, updates and HTTPS connections, but it has
> no user login or encryption yet and has not been independently audited. Keep sensitive data
> elsewhere.

## What's inside

- Windowed text desktop, controlled entirely by keyboard, with seven colour schemes and screen
  savers
- Screenshots with the Print Screen key, saved as PNG in the home folder
- Voice notes from a microphone, on the mainboard or over USB
- Web browser with HTTPS, images, tabs, bookmarks and downloads
- Write, Files, Console, Calculator, Calendar, Clock, Image viewer and Paint (also for program
  icons)
- XZN music player for MP3, OGG, FLAC, WAV, AIFF, WavPack, DSD, AC3 and more, plays audio CDs,
  finds their track names online and rips them to FLAC, OGG or WAV, edits tags
- Games in pixel graphics: Pong (also for two players), Invaders, Byte-Runner, Mines, Snake, Bricks
  and Laser-Defence
- Sound, wired network, USB sticks and SD cards (FAT32 and exFAT), CDs and DVDs, English and German
- Boot-Cat, its own boot loader with a boot manager: Windows, Linux and other systems are listed,
  also on USB sticks and SD cards; the one started last starts after 5 seconds
- Installer for the entire disk or next to Windows or another system
- Partitions: see every disk, delete, make, format (VioFS, FAT32, exFAT), reduce and expand
  partitions, Windows (NTFS) included, so Violyx can be installed next to it without starting
  Windows first
- Updates over the internet or from a `.vup` file, signed and checked, the previous version stays
  and can be started again

### Security

- Every program runs in its own protected memory, so a crash only ends that program
- Installed programs only reach `/home`, `/downloads` and the drives in `/drives`, never the
  system files
- A program goes online or uses the microphone only after you allow it, and only that program
- HTTPS checks the certificate of every site and refuses forged or invalid ones
- Updates are signed and checked before they are installed, the boot files cannot be changed by
  any program
- Boot-Cat starts only a kernel signed by Violyx: a changed or damaged one is not started
  without asking
- Memory with data cannot run as code, the kernel never runs code of a program and only touches
  program memory when the program asks it to
- Stack and heap of each program lie at a new random place on every start, and a stack guard
  stops a program at once when it writes past the end of an array

### Programming

- Built-in C compiler and Violyx BASIC (commands in English and German): write a program in
  Write and start it with F8, or build it in the Console with `cc`, right on Violyx
- Examples for BASIC and C in `/home/Examples`
- [SDK](sdk/README.md) in C with one header, `violyx.h`: text grid with 256 colours, pictures,
  keyboard, files, dialogs, network and HTTPS, sound, recording and screen savers
- Programs are shared as `.vpk` packages and installed with one key press in Files
- Apps and screen savers are in the [Violyx App Store](https://merecete.org/violyx/store.html),
  linked on the start page of the browser. Their source packages build into the finished app
  with one `cc` in the Console
- The examples, including Snake, Laser-Defence and the XZN player, come with full source code

## Try it

Download `Violyx_v0.5.2.iso` from the [Releases](../../releases) page. Violyx needs UEFI.

**VirtualBox:** create a VM with type *Other/Unknown (64-bit)* and 512 MB memory, turn on
*Enable EFI* under System, and start it from the ISO. For internet, choose the network adapter
*Intel PRO/1000 MT Desktop*. For sound, enable the *Intel HD Audio* controller.

**QEMU:**

```sh
qemu-system-x86_64 -bios OVMF.fd -cdrom Violyx_v0.5.1.iso -m 512 -nic user,model=e1000 -device intel-hda -device hda-output
```

On a Mac with Homebrew, use `-bios "$(brew --prefix qemu)/share/qemu/edk2-x86_64-code.fd"`.

**Real PC:** write `Violyx_v0.5.2.img` to a USB stick (for example with Rufus in DD mode, this
erases the stick), turn off Secure Boot and start from the stick.

Once it runs, **F1** shows the help and **F2** all programs. All keys are in the
[guide](docs/guide.md).

## Build it yourself

On Linux:

You need git, gcc, make, nasm, binutils, clang, lld and python3

```sh
git clone https://github.com/Merecete/Violyx.git
cd Violyx
make
```

The finished images are in the `build` folder.

## Limitations

- UEFI only, no start on old BIOS computers
- The browser has no JavaScript and no style sheets, many modern sites will not work
- Network cards: Intel E1000, I217/I218/I219 and Realtek RTL8125B/RTL8126 only, no Wi-Fi
- One monitor, no sound over HDMI
- Installing next to another system needs a GPT disk
- Windows (NTFS) is only reduced to the end of its last data, nothing is moved
- No user login and no encryption yet: whoever has the PC or its disk can read the files

## License

BSD-3-Clause, see [LICENSE](LICENSE), XZN included. Bundled components keep their own licenses,
listed in [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt). In Violyx, System > About Violyx
shows all of them (L).

![How Violyx is built](docs/architecture.png)
