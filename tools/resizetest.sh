#!/bin/sh
# Changes the size of FAT32, exFAT, NTFS and VioFS file systems with kernel/resize.c and checks
# the result with the checkers of Linux (fsck.fat, fsck.exfat, ntfsresize --check from ntfs-3g)
# and by comparing every file. Needs mtools, dosfstools, exfatprogs and ntfs-3g.
#   tools/resizetest.sh [WORKDIR]
set -e
W=${1:-/tmp/resizetest}
T=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$W"
cd "$W"
gcc -g -fsanitize=address,undefined -DHOST -I"$T/build" -I"$T/kernel" "$T/tools/resizetest.c" \
    "$T/kernel/resize.c" "$T/kernel/format.c" "$T/kernel/exfat.c" "$T/kernel/viofs.c" \
    "$T/kernel/vfsname.c" -o rzt
export MTOOLS_SKIP_CHECK=1
fail() { echo "FAIL: $*"; exit 1; }
min() { ./rzt info "$1" | sed 's/.*min=\([0-9]*\).*/\1/'; }
# test data
rm -rf src && mkdir -p src/a/b src/big
i=0
while [ $i -lt 120 ]; do
    head -c $((i * 7919 % 300000)) /dev/urandom > src/a/f$i.bin
    head -c $((i * 104729 % 3000000)) /dev/urandom > src/a/b/g$i.bin
    i=$((i + 1))
done
head -c 20000000 /dev/urandom > src/big/one.bin

echo "== FAT32: data behind a filler, reduced to the smallest size, expanded again"
rm -f fat.img && truncate -s 1G fat.img && mkfs.fat -F32 -s 8 fat.img >/dev/null
head -c 600M /dev/zero > filler && mcopy -i fat.img filler ::/ && mcopy -s -i fat.img src/* ::/
mdel -i fat.img ::/filler
N=$(min fat.img); ./rzt resize fat.img fat32 $N >/dev/null || fail fat32 reduce
truncate -s $((N * 512)) fat.img && fsck.fat -n fat.img >/dev/null || fail fsck.fat
rm -rf out && mkdir out && mcopy -s -i fat.img ::/* out/ && diff -r src out || fail fat32 data
truncate -s 1G fat.img && ./rzt resize fat.img fat32 2097152 >/dev/null || fail fat32 expand
fsck.fat -n fat.img >/dev/null || fail fsck.fat after expand

echo "== exFAT: the same, files written by the exFAT driver of Violyx"
rm -f ex.img && truncate -s 1G ex.img && mkfs.exfat ex.img >/dev/null
FILLER=600 ./rzt fill exfat ex.img 7 300 >/dev/null && ./rzt list exfat ex.img > ex1.txt
N=$(min ex.img); MULTI=1 ./rzt resize ex.img exfat $N >/dev/null || fail exfat reduce
truncate -s $((N * 512)) ex.img && fsck.exfat -n ex.img >/dev/null || fail fsck.exfat
./rzt list exfat ex.img > ex2.txt && cmp -s ex1.txt ex2.txt || fail exfat data
truncate -s 1G ex.img && ./rzt resize ex.img exfat 2097152 >/dev/null || fail exfat expand
fsck.exfat -n ex.img >/dev/null || fail fsck.exfat after expand

echo "== NTFS: reduced behind its last data, for several cluster sizes"
for c in 512 4096 65536; do
    rm -f nt.img && truncate -s 1G nt.img && mkntfs -F -Q -c $c nt.img >/dev/null 2>&1
    for f in src/a/b/g1*.bin; do ntfscp -f nt.img $f $(basename $f) >/dev/null 2>&1; done
    for f in src/a/b/g1*.bin; do ntfscat nt.img $(basename $f) | md5sum; done > n1.txt
    N=$(min nt.img); ./rzt resize nt.img ntfs $((N + 4096)) >/dev/null || fail ntfs reduce $c
    truncate -s $(((N + 4096) * 512)) nt.img
    ntfsresize --check -f nt.img >/dev/null 2>&1 || fail ntfsresize check $c
    ntfsfix -d nt.img >/dev/null 2>&1 # the check Windows does at its next start
    for f in src/a/b/g1*.bin; do ntfscat nt.img $(basename $f) | md5sum; done > n2.txt
    cmp -s n1.txt n2.txt || fail ntfs data $c
done

echo "== VioFS: formatted, filled, reduced, filled again"
rm -f v.img && truncate -s 1G v.img && ./rzt fmt v.img viofs >/dev/null
FILLER=600 ./rzt fill viofs v.img 5 400 >/dev/null && ./rzt list viofs v.img > v1.txt
./rzt resize v.img viofs 819200 >/dev/null || fail viofs reduce
truncate -s $((819200 * 512)) v.img && FILLER=280 ./rzt fill viofs v.img 1 0 >/dev/null
./rzt list viofs v.img > v2.txt && cmp -s v1.txt v2.txt || fail viofs data
echo "all passed"
