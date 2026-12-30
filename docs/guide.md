# Violyx guide

All keys and details. The short version is in the [README](../README.md), and F1 in Violyx shows help too.

## Keyboard

| Key | Action |
|---|---|
| F1 | Help |
| F2 | Programs overview |
| F3 / F4 | Files / Console |
| F5 / F6 | Zoom / switch window (spindle view: open the spindle) |
| F7 | Browser |
| F9 | Calculator |
| F10 | Menu |
| Alt+S, P, W | Open a menu directly |
| Esc | Close the window |
| Ctrl+Arrows | Move the window |
| Print Screen | Screenshot |

**Print Screen** saves the whole screen as a PNG picture in `/home/Screenshots`, named after
the date and time (`Screenshot 2026-11-15 21-51-03.png`); the status line shows the name for a
moment. It works everywhere, also in menus, dialogs and full-screen programs, and the picture
has the size of the screen. The image viewer opens it from Files.

The keyboard help opens by itself only at the very first start (on the live ISO, which saves
nothing, at every start); after that F1 brings it back. New windows open in the centre. The **Windows** menu (Alt+W) can zoom the window or move
it to the centre or any corner.

### The spindle view

Under **System → Settings → Window view** you can switch from Normal to **Spindle**. The desktop
then shows only the window in front; it can still be zoomed and moved to the centre or a corner
as usual. **F6** opens the spindle: all open windows hang round a turning rod, each in its own
size. Only the chosen one hangs straight on the right; all others hang at an angle: the next
one in front on the left, the rest behind the rod. **Left** and
**Right** turn the rod, **Enter** brings the chosen window to the front, **Esc** or **F6** go
back to the window you came from. The menu bar shows the menus of the chosen window, and
**F10** or **Alt** with a letter opens them as usual. **F2** shows the programs overview over the
spindle; Esc goes back to the spindle. F1, F3 to F5, F7 and F9 work as on the desktop: the
spindle closes with the chosen window in front, and the key does its usual job. With more than eight windows there are several views of eight:
**1** to **9** switch between them (up to 72 windows can be open). The spindle takes the colours of the colour scheme. Normal is the
default; there F6 switches windows as always.

Most programs add their own menu after **Help**, named after the program, with an Info
window showing the name, the version and the copyright. Files offers copy, move, delete,
new file or folder, eject and format there, XZN its Info window, keys, colour scheme and
mini player, and the games music on/off and pause. An entry with `->` opens a submenu to its right
(Enter or Right; Left or Esc goes back), as in Write (File, Edit, Programming) and Paint (File,
Tools, Icon). Long menus scroll with the arrow keys, Home, End and Page Up/Down.

In Files: Enter opens, Backspace goes up, N creates a file, O creates a folder, C
copies, M moves, R renames, Del deletes, K opens a Console in the selected folder (or in the
folder shown). In `/drives`, E ejects a drive and F formats it. Shift with the arrow keys,
Home, End or Page Up/Down marks several entries, Ctrl+A marks all; C, M and Del then work on all
of them. Copy and Move only ask for the folder, for example `/home/Music/` or
`/drives/usb1/`; the names stay. Rename shows the whole path from `/` on, so a new folder in it
moves the entry as well. A box with a bar shows how far copying, moving or deleting has come;
Esc stops it, and a file copied only in part is removed again.

In Calendar: arrows pick a day, Page Up/Down change the month, T jumps to today, Enter
adds a note and Del removes it. Notes are saved in `/system/calendar`.

Clock is an analog clock with a ticking second hand, with the date and the digital time
below. **D** switches to the seven-segment clock of the screen saver, **A** back (also in the
Clock menu); Clock remembers the choice. Make the window bigger and the clock grows with it.

Write is a text and code editor. C, BASIC, Python, shell, Makefile, Markdown and similar files get
colours and line numbers (both by their name). Shift with the arrows selects, Ctrl+A selects
all, Ctrl+C/X/V copy, cut and paste, Ctrl+Z/Y undo and redo. Tab and Shift+Tab indent the
selected lines, Enter keeps the indent. Ctrl+F finds, Ctrl+G finds again, Ctrl+R replaces all,
Ctrl+L goes to a line, Ctrl+S saves, Ctrl+O opens and Ctrl+N opens a new window. F8 starts a C
or BASIC program (see below). F1 shows all
keys in a small window that scrolls with the arrows. Files with Windows line ends keep them.

Image viewer opens PNG, JPEG, GIF, BMP and WebP files when you press Enter on them in Files
(or with `view FILE` in the Console). Started on its own it opens empty; **O** (or Open in its
menu) chooses a picture, also later for the next one. Pictures look the same as in the browser: large ones are
scaled down to the window, small ones keep their size. Photos from a camera or phone can be as
large as they come: big JPEGs are decoded at a smaller size right away, which needs little memory.
Other formats can have up to about 12 megapixels. JPEGs saved as "progressive" (rare for photos)
need more memory: with 512 MB, about 40 megapixels work. F fits the picture to the window,
Enter makes the window as big as the screen. H (or B) uses the picture as background.

The Programs menu lists the overview and all open windows, so you can jump to any of them.

In the Console: `dir`, `cd`, `pwd`, `mkdir`, `del`, `mv`, `cp`, `type`, `edit`, `view`, `clock`,
`df`, `grow`, `eject`, `format`, `usb`, `sound`, `devices`, `netdiag`, `info`, `install`, `run`,
`uninstall`, `cc`, `unzip`, `build` and more. `help` lists them by topic and `help cp` explains
one. `info` shows the system at a glance: processor, memory, disk, screen, sound and the colours
of the scheme. `unzip FILE.zip` unpacks a ZIP archive into a new folder next to it with its name
(`unzip FILE.zip FOLDER` into another one). Up and Down scroll the output line by line,
Shift+Up and Shift+Down recall earlier inputs, Left/Right, Home/End and Del edit the line, and
Tab completes commands, folders and file names. Names with spaces go in quotes:
`cp "My song.mp3" /drives/usb1`.

Written to a USB stick, the image has only 32 MB for your files. At the first start Violyx offers
to grow this data area to the whole stick; your files are kept. Later the command `grow` does the
same.

## Browser

| Key | Action |
|---|---|
| Up / Down | Previous / next link, field or button; between links far apart they scroll a bit |
| Page Up / Page Down, Space | Scroll a page, for reading |
| Tab / Shift+Tab | Next / previous link, wraps around at the end of the page |
| Enter | Open the link |
| Backspace | Back one page |
| Ctrl+L | Address bar |
| N | Show link numbers, then type a number and Enter |
| R | Reader mode on or off: only the main part of the page (`<main>` or `<article>`) |
| Ctrl+F / Ctrl+G | Search on the page / next hit |
| Ctrl+D / Ctrl+B / Ctrl+H | Add bookmark / bookmarks / history |
| Ctrl+T / Ctrl+Enter | New tab / open the link in a new tab |
| Ctrl+Page Up/Down | Switch tabs |
| Ctrl+I | Images off or on for this site |
| Ctrl+R / Ctrl+S | Reload / save the page to `/downloads` |
| Ctrl+P | Save the image on the screen to `/downloads` |
| Esc | End the search, then close the tab, then the window |

Images load after the text and are shown in 256 colours. Files the browser cannot show are
offered as a download, and a downloaded `.vpk` can be installed right away, so a simple web
page with links to `.vpk` files works as a program store. Ctrl+P saves the image on the screen
(or the first one of the page) unchanged, as the original PNG or JPEG. The whole browser runs
as a protected program, images and compressed pages included, so a broken page or image
cannot harm the system. The history page also clears history and cookies.

There is no JavaScript and no page layout from style sheets. What a page hides is left out
(`hidden`, `display:none` in a `style` attribute or in a `<style>` block, common classes such
as `d-none`). Drop-down lists open with Enter; arrows, Page Up/Down or the first letter choose
and Enter takes the choice. Pictures can be PNG, JPEG, GIF, BMP or WebP.

## Sound

Violyx plays sound through Intel HD Audio, AC'97 and USB audio devices such as headsets,
USB sound adapters and mainboard chips like the Realtek ALC4080, which is connected
over USB on many current mainboards. USB devices with separate front and rear outputs
play on both.

When the desktop appears, Violyx plays its startup sound. **System → Settings → Startup
sound** switches it off and on, Enter on that row plays it. It is quiet when the volume is 0.

Every program plays on a sound channel of its own, and Violyx mixes them together: music in
XZN, the sounds of a game and the startup sound can all be heard at the same time.

Volume and output (Automatic, Speakers or HDMI) are in **System → Settings**. Sound over HDMI
works with Intel graphics of the Haswell and Broadwell generations (for example an Intel NUC of
the 5th generation), also through a KVM switch and above Full HD. The
`sound` command lists all sound chips and recording devices with their state and plays a short
test. Above that it shows what it measured since the last time: how much music was delivered,
whether a program's music ran out, and whether the mixer came too late.

### Voice notes

**Voice notes** (F2 → Voice notes) records from a microphone: the mic jack or line-in of the
mainboard, or a USB microphone or audio interface. **R** or **Space** starts and stops a
recording, **M** switches between the inputs, **Enter** plays the selected note, **S** stops it
and **Del** deletes it. The level meter shows right away whether the microphone gets a signal.
While recording, the status line shows **REC**, also when another program is in front.

Notes are saved as mono WAV files in `/home/Recordings`, so XZN plays them too. If
Violyx is switched off during a recording, the note is rescued the next time Voice notes starts.

## XZN

XZN is the Violyx edition of the [Xenon-Zones](https://github.com/Merecete/XZN) music player.
It plays MP3, MP2, OGG Vorbis, FLAC, WAV, AIFF, CAF (PCM and Apple Lossless), WavPack,
True Audio, DSD (`.dsf`/`.dff`), Matroska audio (`.mka`) and AC3 from your disk, a USB stick or
a CD, and the tracks of audio CDs. Files up to 200 MB; DSD files, big WAV files and audio CDs are
read while playing, so they can be larger. With a
10-band equalizer, spectrum, playlist, mini player and five colour schemes. Music keeps
playing behind other windows, even while you play a game. Enter on a music file in Files plays it in XZN; if
XZN is already running, the file goes into its playlist and plays right away.

| Key | Action |
|---|---|
| Space | Play / pause |
| Left / Right | Seek 5 seconds |
| Page Up / Down | Seek 1 minute |
| Up / Down | Volume |
| N / P | Next / previous track |
| S / M | Stop / mute |
| R / Z | Repeat / shuffle |
| B / V | Balance left / right |
| E / C / W / I | Equalizer / colour scheme / mini player / file info |
| A | Add files, F adds a whole folder |
| D | CD window: play and rip audio CDs |
| O | Radio window: internet radio |
| Tab | Use the playlist: Enter plays, Del removes, X clears the list, / searches |
| Shift+Up / Down | In the playlist: move the selected track up or down |
| T, Shift+F10 | Edit tags of the selected track (Shift+F10 or the menu key opens its context menu) |
| F1 or H | All keys |

The XZN menu in the menu bar opens the Info window, the key list, the next colour scheme,
the mini player and Edit tags.

**Edit tags:** like a right click in the original, Shift+F10 (or the menu key of the keyboard)
opens the context menu of the selected track, Enter on *Edit tags...* the window; T opens it
right away. Title, artist, album, genre, year and track can be changed in MP3, FLAC, OGG and WAV
files in `/home`, `/downloads` or on USB drives. Tab or Up/Down go to the next field, Enter
saves, Esc cancels. Only the fields you changed are written; cover pictures and everything else
in the tags stay. XZN writes a new copy of the file next to it while the music goes on and only
then puts it in place of the old one, so a power cut never leaves a broken file. The playlist shows
artist and title from the tags, like the original; files without tags keep their file name. Tracks load in parts, so other programs keep running while a large file
loads. The mini player looks like the original: the title runs as a ticker, the volume slider sits next
to the time (Up/Down), and the buttons and the seek bar are at the bottom.

**The CD window:** press **D** (the CD button next to REP). XZN finds the audio CD in the
drive by itself and shows the album, the artist and all tracks with their length. Enter plays
the selected track straight from the CD, without putting it into the playlist; N and P, repeat
and shuffle then work on the tracks of the CD. While the CD plays, Violyx reads about ten seconds
ahead whenever the PC has nothing else to do, so the music does not stop while the drive works.

To rip, mark tracks with Space, or mark none to rip the whole CD, and press **R**. **F**
switches between FLAC (lossless, about half the size), OGG (Vorbis at about 190 kbit/s, a
seventh of the size) and WAV (exactly as on the CD), **Z**
chooses where to save: your home folder or a USB stick. **A** opens the tray when the rip is done,
**E** right away. Every track is saved under `Music/Artist - Album` (`Musik` in German), FLAC
and OGG files with title, artist, album and track number. The rip goes on when you close the window
with Esc; **X** cancels it (the half-done track is removed), **O** at the end puts the ripped
tracks into the playlist. **L** looks for a CD again right away.

A music file opened from Files plays right away without going into the playlist; only A in
XZN adds tracks to it. When such a file ends, XZN stops; N and P go on with the playlist.

**Internet radio:** press **O** (the RADIO button next to CD). The window lists radio stations;
Enter plays the selected one, S stops, A adds a station (a name and the address of its stream),
E changes it, Del removes it and Shift+Up/Down moves it. N and P switch to the next or previous
station. XZN plays MP3 and Ogg Vorbis streams over `http://` and `https://`, follows redirects, opens `.pls` and
`.m3u` playlists and shows the song the station is playing. It buffers a few seconds before the
sound starts and again when the network falls behind. A few stations are in the list to begin
with; your list is kept. While the radio plays, the browser and other programs can still go
online at the same time.

**Names from the internet:** most CDs have no CD-Text, so they only know "Track 01" and so on.
Then XZN asks musicbrainz.org, an open music database, for the album, the artist and the titles
of the tracks (the first time Violyx asks whether XZN may go online). Only the table of contents
of the CD is sent, that is the number and the lengths of the tracks. The names then appear in
the window with "(MusicBrainz)", are used for playing and ripping, and are kept, so the CD is
known at once the next time, also offline. **N** asks again, for example when the CD was unknown
or there was no connection.

## Updates

**System → Update** (or `update` in the Console) brings Violyx to a new version. Enter asks
merecete.org whether there is one and shows what is new; Enter again downloads and installs it.
Without internet, an update file (`Violyx_vX.vup`, offered with every release) does the same:
Enter on it in Files, **O** in Update, or `update FILE.vup`. Your files, settings and installed
programs stay as they are; only the system itself is replaced.

Every update is signed. Without the right signature nothing is installed. The previous version is
kept: at the next start a menu shows both for five seconds and the new one starts by itself. If it
does not start, choose the previous one there; Violyx then asks whether to stay with it. Later,
**Z** in Update goes back to the previous version as well. Started from CD, nothing can be
updated.

## Screen savers

Under **System → Settings → Screen saver** choose one of five screen savers and under **Wait**
how long Violyx waits without a key press (1 to 30 minutes). It also starts while the programs
overview, a menu, a dialog or the spindle is open. Enter on the screen saver row shows a
preview. Any key ends the screen saver; the key itself is not passed on. Music in XZN keeps
playing. A new Violyx starts with the Violyx logo as screen saver.

More screen savers are in the Violyx App Store under Screen savers. They are installed like
programs: Enter on a `.vpk` screen saver in Files or in the browser, or `install NAME.vpk` in
the Console. Violyx asks whether to use it right away; it then appears in the
settings after the built-in ones. `uninstall NAME` removes it again. Screen savers of your own
are made with the SDK (see sdk/README.md).

- **Violyx logo:** the big logo, the stars around it glow up and fade, each in its own rhythm.
- **Wire frames:** cube, octahedron, icosahedron, tetrahedron, pyramid and a cube in a cube,
  turning in 3D, a new one every 12 seconds.
- **Digital clock:** seven-segment digits with blinking colon, seconds and date. It moves a
  little every minute so nothing burns in.
- **Analog clock:** the clock with its second hand across the whole screen.
- **Synthwave:** the sun rises over the mountains, the road with palms and the grid floor run
  towards you.

## Colour schemes, Paint and backgrounds

Under **System → Settings → Colour scheme** you can switch the whole desktop from Default
(violet) to:

| Scheme | Windows and bars | Key letters | Text and frames |
|---|---|---|---|
| Dark | black windows, white bars, white shadow | pink | white (black in the bars) |
| Light | white windows, black bars | pink | black (white in the bars) |
| Yellow | black windows, yellow bars, yellow shadow | blue | yellow (black in the bars) |
| Blue | blue | pink | white |
| Red | red | violet (deep violet in the bars) | white |
| Green | green | light blue | white |

The change is immediate and saved. Paint follows the scheme too, only its picture keeps its
own colours. Games, installed programs such as XZN, the boot logo and picture backgrounds keep
their own violet colours inside; their window frames follow the scheme.

Choose a background under **System → Settings**: six patterns, plain white, plain
black or the Violyx logo, which a new Violyx starts with. Any picture becomes the background in
the Image viewer (see below).

Paint (Malen) draws pictures of 80x50 pixels in 256 colours and saves them as PNG; when you
close it with changes, it asks whether to save and where. Paint opens PNG, JPEG, GIF, BMP and
WebP pictures too (**O**, or Enter in Files): its own PNGs exactly as they were, other pictures
cut to the shape of the screen and turned into 80x50 pixels, as a start to paint over. Old
`.vwp` pictures still open.

Paint opens as a large window, the bars stay visible. Every pixel of the picture has the same
size; in a small window the picture scrolls with the pen.

| Key | In Paint |
|---|---|
| Arrows | Move the pen |
| Space | Paint; held down, it paints while the pen moves |
| D | Pen down or up (paints while moving) |
| Tab | Colour: a small window lists the colours by name, Enter chooses, the last line opens all 256 |
| W | Line width: thin (1 pixel), medium (2 x 2) or wide (3 x 3) |
| P | Pipette: move to a colour of the picture, Space or Enter takes it, Esc cancels (also the last line of the colour list) |
| F / U | Fill an area / undo (a stroke with Space held is one step) |
| N / I | New image / new icon (24x24) |
| O / S | Open / save as PNG |
| F1 | All keys |

The same is in the Paint menu in the menu bar (F10), together with Info.

**Icons.** **I** (or New icon in the menu) starts an icon of 24x24 pixels, the size of the
icons in the Programs overview, with big pixels to paint; the first colour of the list is
transparent (shown as a chequer), so the tile shows through there. **S** saves it as a PNG of
24x24 pixels: as `game.png` next to `game.bas` or `game.c` it becomes the icon of that program
when it is installed or compiled. Small pictures up to 64x64 open as icons. In the menu:

- **Change the icon of a program** lists every program of the overview with its icon; Enter
  opens the icon to paint, and **S** gives it to the program right away.
- **Give the icon to a program** puts the icon you are painting on a program of the overview.
- **Back to the original icon** lists the programs with an icon of yours and gives them their
  own back.
- **Save as a PNG file** saves the icon as a file wherever you like, also the icon of a
  program, which stays the icon being changed.
- **Save all icons as PNG** puts the icons of all programs into `/home/Icons`, to look at,
  change and use again.

**Save as** always makes a file, also of the icon of a program, without giving it to one; **O**
opens an icon again. Your icons for programs are kept as PNG files in `/system/icons` and stay
when a program is updated.

Any picture can become the background in the Image viewer with **H** (or **B**, or in its
menu). It fills the whole screen. Violyx remembers where the picture came from: while the
file is missing, for example because its USB stick is not plugged in, the background from
the settings is shown, and the picture comes back as soon as the stick is there again. To
go back to a background from the settings, press Left or Right on Background in Settings.

## USB drives

Plug in a FAT32 or exFAT stick and it appears in the `/drives` folder as `usb1`, `usb2` and so on.
Violyx reads nothing from a stick until you allow it: the first time you open a drive it
asks for confirmation. Answer `Y` or `J` to read and save files there. Use **E** in Files or
`eject` in the Console before unplugging. Sticks with a VioFS partition (made in Partitions) open
the same way.

Further partitions of internal disks appear in `/drives` as `disk1`, `disk2` and so on: VioFS
partitions right away, FAT32 and exFAT partitions after the same question as a stick, as they may
belong to another system. The partition Violyx runs from is not listed (it is `/` itself), and
NTFS, Linux and EFI partitions stay untouched.

SD and other memory cards work in a USB card reader. Every slot of the reader is its own
drive, and a card appears about a second after you put it in, even if the reader was
plugged in before. Card readers built into the PC that are not connected over USB are not
supported.

Sticks can be plugged in while Violyx is running, and the live ISO can save to them too.
Files use long names and are compatible with Windows, macOS and Linux. exFAT also holds
files over 4 GB, as most sticks of 64 GB and more come formatted. NTFS is not supported.

**Formatting:** select a drive in `/drives` and press **F** (or `format usb1` in the Console).
Choose FAT32 (works everywhere, also in car radios and TVs) or exFAT (for files over 4 GB),
give the drive a name, confirm the warning and type `FORMAT` (`FORMATIEREN` in German).
Violyx writes a new partition table with one partition at 1 MiB. Only USB drives can be
formatted, never the drive Violyx is running from. FAT32 works on sticks of any size up to
2 TB, also above the 32 GB that Windows allows.

## CDs and DVDs

CD and DVD drives work on IDE, SATA and USB. Put in a data disc and after about two seconds it
appears in `/drives` as `cd1` (`cd2` and so on for more drives). As with sticks, Violyx asks
before it reads anything. Discs are read only: you can open, play and copy their files, for
example `cp /drives/cd1/Musik /home/Musik`, but not change them. Long names from Windows
(Joliet) and Linux (Rock Ridge) are shown, otherwise the short ISO 9660 names. `eject cd1` or
**E** in Files opens the tray. DVDs with only UDF (most video DVDs and Blu-rays) are not
supported yet.

**Audio CDs** appear in `cd1` as one WAV file per track, for example `01 Title.wav`, or
`Track 01.wav` when the CD has no CD-Text with the titles. Play them in XZN, or copy them like
any other file: that already rips a track as WAV. The CD window of XZN (**D**) plays and rips
the whole CD. Most store-bought CDs have no CD-Text, then
the tracks are named by number here; the CD window of XZN looks up their names online. A scratch the drive cannot read even on the third
try becomes a short silence instead of stopping the track. `cdtoc.txt` holds the table of
contents of the disc.

Big files are copied in parts of 1 MB, so files of any size can be copied, however little
memory the PC has.

## Games

Open them from the Programs overview (F2) or the Programs menu. Esc closes a game. All
games resize with their window and have sound.

| Game | Goal | Keys |
|---|---|---|
| Pong | Beat the computer, or play against a friend (key 2) | Alone: Up and Down or W and S; two players: left W and S, right Up and Down |
| Invaders | Stop the alien waves | Arrows move, Space fires, P pauses |
| Byte-Runner | Collect all bytes in five mazes and avoid the viruses | Arrows or WASD move, P pauses, M music |
| Mines | Uncover every safe field | Arrows move, Space opens, F flags, 1 to 3 size, N new game |
| Snake | Eat and grow without crashing | Arrows move, Enter restarts |
| Bricks | Clear the wall of bricks | Arrows or A and D move, Space launches, P pauses, M music |
| Laser-Defence | Free all ten worlds | Arrows or WASD fly, Space fires, X shield, C nova, P pauses, M music |

Byte-Runner, Bricks and Laser-Defence play chiptune music. M or the game's own menu in the menu bar
turns it off and on again, and Bricks and Laser-Defence remember the choice.

In Bricks, hitting the ball with the edge of the paddle makes it faster, and a fast ball
smashes through several bricks. Its 16 levels bring tough bricks that need two hits and solid
ones that never break. After the last level the walls come back faster. Laser-Defence has ten worlds, drawn in pixels, with their own colours, music
and boss, and you win once all ten are free.

All games run as protected programs. Snake, Bricks, Laser-Defence and XZN are SDK programs with
their source in `sdk/examples/`, the other games are in `system/`.

## Installing programs

Programs are single `.vpk` files that you can share, for example on a FAT32 stick. Open one in
Files and confirm to install it. It then appears in the Programs overview (F2). Select it
there and press Del to uninstall it together with its data. The Console offers `install`, `run`
and `uninstall`. `run FILE.vpk` starts a package directly without installing it, and the live
ISO offers the same when you open one in Files. The built-in programs are part of Violyx and
cannot be uninstalled.

Each program runs in its own protected memory, so a crash closes only that program. A program
can use its private data folder, `/home`, `/downloads` and `/drives`, but not `/system` or other
programs. It can still read and change your files in `/home`, so only install programs you trust.
A file the user picks in a program's file dialog may be used too, wherever it is. The first time
a program wants to go online or to use the microphone, Violyx asks whether it may; the answer
holds until Violyx is shut down (Voice notes, a part of Violyx, need not ask). Stack and heap of a
program lie at a different place on every start, and a program that writes past the end of an
array on its stack is stopped at once ("stack damaged") instead of running on.

**Start:** a release of Violyx signs its kernel. Boot-Cat checks the signature before it starts
the kernel; if the kernel was changed or is damaged, it takes the previous version when that one
is right, and otherwise says so and starts the kernel only when you type START (Esc restarts the
computer). A Violyx you build yourself without the key starts as before.

To write your own program in C, see [sdk/README.md](sdk/README.md). Programs can play sounds
and music, show pictures, use the Violyx dialogs and the network.

## Programming in BASIC

Violyx BASIC is the easy way into programming. A program is a text file ending in `.bas`; its
commands exist in English and German and can be mixed (`PRINT` or `DRUCKE`, `FOR` or `FUER`),
without line numbers, with `IF ... END IF`, loops, `SUB` and `FUNCTION`. Programs can use
colours, boxes, the keys (also keys held down, for games), tones, chance and files in `/home`.

Examples lie in `/home/Examples`: in `BASIC` a guessing game, Snake, a clock and the colours,
in `C` a first program and Worm, with a short read-me. Violyx puts them there once, in the
language it is set to, and swaps unchanged ones when the language changes; deleted, they stay
deleted. Open one in Write and press **F8**: it is saved and started in its own window, Esc
closes it again. If the program has an error, Write jumps to its line and names it. The menu of
Write (F10) makes a new BASIC or C program from a short template in `/home/BASIC` or `/home/C`,
**BASIC commands** shows all commands, and **Install as program** puts a BASIC program into the
Programs overview with its own title (`TITLE "Name"`) and window size (`SCREEN 60, 18`). In the
Console, `basic FILE.bas` starts a program, `basic` alone shows the commands and
`install FILE.bas` installs it.

**An icon of its own**, for BASIC and C: a PNG picture with the name of the program next to it
(`game.bas` and `game.png`, `game.c` and `game.png`), or in a folder `icons` beside it. 24x24
pixels fit exactly, other sizes are scaled, transparent parts stay transparent. In BASIC,
`ICON "picture.png"` (`SYMBOL`) at the start of the program names another picture. A BASIC
program without a picture gets the icon of BASIC; a C program is compiled again with F8 after
its picture changed.

## Writing C programs in Violyx

Violyx has its own C compiler, so you can write programs on Violyx itself. The quickest way is
Write: **F8** saves, compiles and starts the program, and an error takes you to its line. In the
menu of Write, **New C program** starts with a template and **Install as program** puts the
compiled program into the Programs overview. In the Console it works like this:

    cc spiel.c

This makes `spiel.vpk` next to the source and offers to start it with Enter. Starting it does
not install it: `install spiel.vpk` (or Enter on it in Files) puts it into the Programs overview
(F2). Errors are shown with the line and a marker under the place. Options: `-o NAME.vpk` for
another output file, `-s 60x18` for the window size in columns and rows (20-76 x 5-20, default
76x20), `-t Title` for the window title, `-i icon.png` for the icon, `-D NAME` defines a macro,
`-I folder` adds a folder for `#include`, `-v 1.0` and `-a Name` set version and author for the
Info window, `-saver` makes a screen saver and `-S` also keeps the assembly as `.s`. The code is
always optimized (see below).

The icon in the Programs overview is a PNG of 24x24 pixels (other sizes are scaled down);
transparent pixels let the tile show through. Without `-i`, cc finds it by itself as `spiel.png`
next to the source, in an `icons` folder beside it or in `../icons`. That is the layout of the
SDK, so the examples from the source code of Violyx get their icons as they are:

    cc snake.c -s 60x19        (in sdk/examples, the icon comes from sdk/icons/snake.png)

A source can also say itself what the program becomes, so that a plain `cc spiel.c` (and F8)
makes the whole program. Lines like these at the top:

    #pragma vpk title "My Game"
    #pragma vpk size 60x18
    #pragma vpk version "1.2"
    #pragma vpk author "You"
    #pragma vpk icon "pictures/game.png"
    #pragma vpk source "lib/part.c" "lib/other.c"

`source` names more C files of the program (each is compiled on its own, then all are put
together); `saver` makes a screen saver, and Enter after building shows it once. An option on
the command line wins over a `#pragma`. Headers of libraries by others go into a folder `lib`
next to the source; cc looks there by itself. The source packages in the store are made like
this: unpack one with the Archiver, then in the Console `cd` into its folder and type `cc` with
the name of its `.c` file.

The compiler understands C11 (without threads) and brings
its own headers: `stdio.h`, `stdlib.h`, `string.h`, `math.h`, `ctype.h`, `time.h`, `stdint.h`,
`stdbool.h`, `limits.h`, `assert.h` and the others of the standard, plus `violyx.h` and
`chip.h` from the SDK. A program with `main(int argc, char **argv)` writes with `printf` into
its window and reads lines with `scanf` or `fgets`; PgUp/PgDn scroll back, and after the end
Esc closes the window. A program with the SDK's `vx_` functions draws itself, like the games in
`sdk/examples`, which compile unchanged (`cc snake.c -s 60x19`). Files are opened relative to
the folder of the source. The finished `.vpk` is an ordinary package: `run`, `install` or share
it like any other.

The compiler is Violyx's own, from the front end to the assembler, and writes the program
directly. It optimizes: local variables stay in registers, constants and repeated expressions are
worked out once, calculations are moved out of loops, and small functions are built into the
places that call them. Programs built in Violyx run about as fast as those built with gcc and the
SDK. What a program does not use of the C library is left out, so small programs stay small.
Variable-length arrays, `alloca` and inline assembly in the form of gcc (`__asm__` with
operands) work; labels as values do not, and `long double` is the same as `double`. It runs like
a normal program: it can read and write the folder of the source, `/home`, `/downloads` and
`/drives`, but not `/system`.

## Building Violyx in Violyx

Violyx builds itself from its source code, with nothing but its own compiler: the kernel, the
boot loader Boot-Cat, all programs and the images. Put the source package
(`Violyx_vX_Quellcode.zip`) into `/home`, a stick or a card, and type in the Console:

    unzip Violyx_v0.6.0_Quellcode.zip
    build Violyx_v0.6.0_Quellcode

`build` without a folder takes the current one. The C compiler opens and shows every file as it
is compiled, then the images are made. They are in the folder `build` inside the source:
`violyx.img` (for a USB stick or SD card), `violyx.iso` (for a CD or a virtual machine) and
`violyx.vdi` (VirtualBox). They are byte for byte the same as those built on Linux. The build
needs about 250 MB of free space and, depending on the PC, a few minutes up to about 20
minutes.

With the secret update key, `build FOLDER -k KEYFILE` signs the kernel as a release does, and
`build/update` gets the update (`Violyx_vX.vup` and `update.txt`); `-n NOTES` adds the "What's
new" part of a release notes file. Whoever has the key can make updates that every Violyx
accepts, so keep it on a stick of its own and plug it in only for the build. Without the key the
images are unsigned, like a Violyx built on Linux without it.

An image goes onto a stick or card with **System → Partitions** (see Partitions).

## Language and keyboard layout

Violyx starts in English with a US keyboard layout. Change both under
**System → Settings**. The choice takes effect immediately, is saved, and carries over
into an installation.

## Starting: Boot-Cat

Violyx starts with its own boot loader, Boot-Cat, and needs UEFI (every PC of the last ten
years or so; in VirtualBox turn on *Enable EFI* under System). When there are other systems on
the computer, such as Windows or Linux, Boot-Cat lists them on black, each in its own colour,
Violyx in violet. The system started last is chosen and starts after 5 seconds; an arrow key
stops the countdown, Enter starts the chosen one. Boot-Cat also looks at every other disk, USB
stick and SD card: Linux, FreeBSD, rEFInd and any bootable stick or card show up by their name
(or as *USB / SD*). A stick or card is never chosen by itself, so it is not started by accident
the next time. After an update Boot-Cat shows a small Violyx
window with the new and the previous version.

On an installed Violyx the system files are in its own file system VioFS (in `/system/boot`,
which no program can change); on the small FAT boot partition are Boot-Cat, as UEFI requires
it, and a copy of the system, which Boot-Cat starts if the one in VioFS is missing.

## Installing

Start Violyx from the ISO or a USB stick and open **System → Install**.

There are two ways. The default answer is always No, and before anything is erased you
must type `DELETE`. Please check the disk model carefully.

- **Entire disk:** Violyx erases everything on the disk and uses all of it.
- **Next to another system** (the disk needs a GPT partition table): choose one partition
  or a free, unallocated area of at least 128 MB. Only that area is used. Violyx creates a
  small boot partition of its own ("Violyx Boot") and its data partition there, and adds the
  start entry "Violyx" to the firmware, at the first place. The other system and its EFI
  partition stay untouched. At every start the boot loader Boot-Cat lists the systems (see
  below) and starts the one chosen last.
  To make room, reduce a partition first with **System → Partitions** (see below). If
  BitLocker is on, keep the recovery key at hand.

## Partitions

**System → Partitions** (also in the Programs overview) shows every disk with its partitions:
size, file system, how much is used and the name. ← and → switch between the disks, Enter shows
what can be done with the chosen partition or free area:

- **Format:** VioFS, FAT32 or exFAT. Type `FORMAT` to confirm.
- **Reduce:** FAT32, exFAT and VioFS move their data to the front; Windows (NTFS) is only
  reduced to the end of its last data, nothing is moved there. Type `REDUCE`.
- **Expand:** into free space right behind the partition: VioFS, and FAT32 and exFAT as far as
  their tables reach. Type `EXPAND`. NTFS is expanded in Windows (Disk Management).
- **Delete:** type `DELETE`.
- **New partition** in a free area, and a **new partition table** (GPT) for a whole disk, which
  deletes all partitions on it (type `DELETE`).
- **Write an image onto the whole disk:** choose a disk image such as `violyx.img`, type `WRITE`.
  Everything on the disk is overwritten; afterwards every sector is read back and checked. The
  copy of the partition table moves to the end of the disk, so the rest of a big stick can be
  used for partitions. Not possible onto the disk Violyx runs from, a CD, a disk too small for the
  image, or the stick the image lies on.

In German the words are `FORMATIEREN`, `VERKLEINERN`, `VERGRÖSSERN`, `LÖSCHEN` and
`SCHREIBEN` (`OE` works for `Ö`). Nothing is written before the word is typed. The partitions Violyx is running
from are protected; its own data partition can only be expanded.

A new VioFS, FAT32 or exFAT partition is ready in `/drives` as soon as Partitions is closed (see
USB drives).

Ext4, Btrfs, XFS, ReiserFS, Linux swap, BitLocker, macOS and other file systems are
recognised and shown, they can be deleted or formatted, not resized.

Before reducing Windows: back up important data and shut Windows down completely (turn off
fast startup). Violyx refuses when Windows was hibernated or not shut down cleanly. After
reducing, Windows checks the disk once at its next start, that is intended.
