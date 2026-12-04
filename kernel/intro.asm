; The startup sound of Violyx: 48 kHz, 16 bit, stereo, raw (made from system/sounds/Violyx_Intro.flac
; with: ffmpeg -i Violyx_Intro.flac -ar 48000 -ac 2 -c:a pcm_s16le -f s16le intro.raw)
; SPDX-License-Identifier: BSD-3-Clause
section .rodata
align 16
global intro_pcm, intro_pcm_end
intro_pcm:
    incbin "system/sounds/intro.raw"
intro_pcm_end:
section .note.GNU-stack noalloc noexec nowrite progbits
