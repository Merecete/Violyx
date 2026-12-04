# Publishing an update

Violyx updates itself from `https://merecete.org/violyx/update/`. The folder needs two files:

- `update.txt`: the newest version, the size and checksum of the update file and what is new,
  signed
- `Violyx_vX.vup`: the new system (`/boot/violyx.elf`, and the installer image for sticks),
  signed

Both come from one command, after `make all`:

    make update KEY=/safe/place/violyx-update.key NOTES=release-notes-X.txt

They land in `build/update/`. Upload both to the folder on the server (the old `.vup` may stay or
go). Offer the `.vup` with the release as well, for computers without internet.

`NOTES` is the release notes file; its "What's new" part is shown before updating.

## The key

The secret key (`violyx-update.key`) signs every update. Keep it safe, with a backup, and never
put it into the source or on the server: whoever has it can give every Violyx computer a new
system. The public half is in `system/update_key.h`. If the key is ever lost, a new one
(`python3 tools/vupsign.py keygen FILE`) works only for systems built with its new public key,
which means one more reinstall.

`python3 tools/vupsign.py check FILE` checks the signature of a `.vup` or `update.txt`.

## What happens on the computer

The kernel (kernel/update.c) copies the running system to `/boot/violyx-alt.elf`, writes a boot
menu with both versions into `limine.conf`, then the new installer image and the new
`/boot/violyx.elf`. FAT replaces a file in one step at the end, so after a power failure at any
point there is a system that starts. The new version removes the menu at its first start. Whoever
picks the previous version in the menu is asked whether to stay with it.
