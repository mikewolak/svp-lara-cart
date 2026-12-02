---
doccls: Data Sheet
pn: SVP-LC-1
rev: Rev.&nbsp;1.0
contact_right: Sega Mega Drive cartridge program &middot; SVP (SSP1601) &middot; image SHA-1 7a72f11f
title: SVP Lara Cartridge &mdash; Flat-Shaded Polygon Figure and Perspective Floor on the Sega Virtua Processor
subtitle: A Sega Mega Drive cartridge program in which the SSP1601 of the SVP renders a 15-part, 375-face figure in an 11-pose running cycle, rotating over an infinite treadmill floor, into a 256 x 192 frame buffer of 16 colours, while the 68000 copies each frame to VRAM by DMA at 15 frames per second. The figure data derives from Lara's running animation in the Tomb Raider (1996) PC level file LEVEL1.PHD. Values measured on the SoCKit reference platform running the UMDKv2 SVP cartridge path, in Genesis Plus GX and in the instruction-set simulator ssp16sim.
footer_left: Rev.&nbsp;1.0 &nbsp;|&nbsp; SVP-LC-1 SVP Lara Cartridge
footer_right: svp-lara-cart
legal: Program, tools and document by Mike Wolak, EPROM Foundry Inc., project svp-lara-cart, licensed under GPL-3.0; libretro.h is the RetroArch team's (MIT); the polygon scan conversion of polyfill.c is ported from Pillow 11.3.0 (MIT-CMU). The figure data derives from Tomb Raider (1996) PC level data of Core Design Ltd. and Eidos Interactive, altered and distributed for demonstration. Genesis Plus GX is the work of Charles MacDonald, Eke-Eke and Grazvydas Ignotas under its own licence. Sega, Mega Drive and Virtua Processor are names of Sega Corporation.
---
::: front
#### HIGHLIGHTS (MEASURED)
- 15.0 frames per second on the cartridge path and in Genesis Plus GX.
- Runs through the wrap of the 68000's 16-bit command counter at 15 commands a second (image with the counter from 0xFFF0).
- Worst SSP frame 404,675 cycles in ssp16sim: 15.07&nbsp;ms at 26.85&nbsp;MIPS against a 66.7&nbsp;ms frame period.
- SSP output bit-exact against the C reference model: 80 of 80 frames in ssp16sim, 37 of 37 screens in Genesis Plus GX.
- The image rebuilds byte for byte from the repository: SHA-1 7a72f11f75436ed07d734ba7c8479e12ae52698d.
::: col
#### DEVICE
| Item | Value |
|---|---|
| Cartridge image | `svp-lara.bin`, 262,144 bytes, SHA-1 `7a72f11f75436ed07d734ba7c8479e12ae52698d`, CRC-32 136B87E8 |
| SSP program | ROM words 0x0400-0xBFC9, tables included |
| Scene | 15 parts, 300 vertices, 375 faces a pose; 11 poses; 3 materials x 4 shades |
| Frame buffer | 256 x 192 pixels, 4 bits, two buffers in the SVP DRAM |
| Frame transfer | 24,576 bytes by VDP DMA, two 4&nbsp;KB bands a vertical blank |

#### CONDITIONS
| Platform | Conditions |
|---|---|
| Cartridge path | SoCKit reference platform, UMDKv2 SVP cartridge path with LX9 SDRAM timing, SSP 26.85&nbsp;MHz, NTSC |
| Emulator | Genesis Plus GX 4fd32ef libretro core, default options |
| Simulator | ssp16sim 1.0.0: instructions and two-cycle instructions, no wait states |
:::


## Requirements

The program runs only on a cartridge that provides the SVP: the Virtua Racing cartridge's Sega 315-5750 or an FPGA implementation of it, such as the UMDKv2 SVP cartridge image, or an emulator with SVP support (Genesis Plus GX). A flash cartridge without an SVP does not run it: the 68000 sets up the display, shows "FPS&nbsp;&nbsp;0.0" at the top right of a black screen and waits for the SSP's first answer. On the MiSTer Mega Drive core the program requires the SVP status bit fix merged as pull request 95.

## Description

For command k the SSP clears buffer k &amp; 1, draws the floor of frame k &amp; 63 (horizon, front-to-back lines one pixel a row by depth band, cross-lines one row each), then the 15 parts of pose (k &amp; 0x7FFF) mod 11 far to near by the depth of each part's centre. Per vertex: rotation about Y by 4k/256 turn, tilt of -14 degrees about X, perspective by a reciprocal table. Per face: area cull, light level 0-7 from the rotated normal, colour from a table, one or two triangles filled with the top-left rule through PM4 over-write. It writes k back to XST, which sets bit 0 of 0xA15004.

The 68000 writes command k + 1 and, while the SSP renders it, copies frame k from the SVP cell-arrange window at 0x390000 to the other VRAM pattern set (six 4&nbsp;KB DMA transfers, two a vertical blank), switches the name table after the fourth vertical blank and polls 0xA15004 for the answer. The command counter runs 1 to 0xFFFF and continues at 1: a 68000 write of XST = 0 does not set the SSP's command flag in the MiSTer SVP, a condition Virtua Racing requires.

{{img ../img/board_sockit_lara.png Capture of the cartridge running on the SoCKit reference platform (UMDKv2 SVP cartridge path, SSP 26.85 MHz): frame counter FPS 15.0.}}

## Measured Results

| Figure | Cartridge path | Genesis Plus GX | ssp16sim |
|---|---|---|---|
| Frame rate | 15.0 frames per second | 15.0 frames per second; 1 frame every 4 video frames | &mdash; |
| Command counter wrap (from 0xFFF0) | runs through, 15 commands a second | &mdash; | frames 65520-65535 bit-exact |
| SSP frame, frames 1-64 | &mdash; | &mdash; | 293,458-342,018 instructions, mean 314,532 |
| SSP cycles, frames 1-64 | &mdash; | &mdash; | mean 371,529, maximum 404,675 (15.07&nbsp;ms at 26.85&nbsp;MIPS) |
| Bit-exact against the reference model | &mdash; | 37 of 37 screens; both DRAM buffers of each capture | 80 of 80 frames (1-64, 65520-65535) |

{{img ../img/gpgx_0201.png Emulator frame 201 in Genesis Plus GX 4fd32ef through lrshot (make shots), 256 x 224; the screen equals a frame of the reference model.}}

## Memory Map

| Space | Address | Content |
|---|---|---|
| SSP program memory | 0x0400-0xBFC9 | ROM: renderer; SIN (256, Q15), RECIP (1,024), LUT, floor tables, POSEBASE, PARTS, VERTS, FACES |
| SVP DRAM | 0x180000-0x185FFF (68000 0x300000) | frame area, rows 0-191 of 128 words; buffers at word offsets 0 and 64; left pixel in bits 15-12 |
| 68000 | 0x390000 + band x 0x2000 + b x 0x1000 | cell-arrange window: band of 32 rows of buffer b as 128 patterns |
| VRAM | 0x0000, 0x6000 | pattern sets by frame parity, 768 patterns each |
| VRAM | 0xC000, 0xE000 | name tables by parity, planes A and B |
| VRAM | 0xC800, 0xCC00, 0xD000, 0xF000 | sprite table, H scroll table, font, blank pattern |

## Palette

| Colour | Use | RGB, 3 bits a channel | CRAM |
|---|---|---|---|
| 0 | background | 0, 0, 0 | 0x0000 |
| 1-4 | material 0, shades 1-4 | (1,1,0) (2,1,1) (2,2,1) (3,2,1) | 0x0022 0x0224 0x0244 0x0246 |
| 5-8 | material 1, shades 1-4 | (2,2,1) (3,3,2) (4,3,2) (5,4,3) | 0x0244 0x0466 0x0468 0x068A |
| 9-12 | material 2, shades 1-4 | (3,2,1) (5,3,2) (6,4,2) (7,5,3) | 0x0246 0x046A 0x048C 0x06AE |
| 13, 14, 15 | floor, horizon, unused | (0,7,2) (0,3,1) (0,2,1) | 0x04E0 0x0260 0x0240 |

## Build and Checks

1. `make` with the external tools SSP16AS (ssp16as from github.com/mikewolak/ssp16as, 65ba3b7 or later, MIT) and M68K (m68k-elf-gcc 16.2.0) builds `gen/svp-lara.bin` from `cart/` and the committed figure data `data/`; `make verify` compares it with the release image `rom/svp-lara.bin`: equal.
2. `make check`: ssp16sim against the reference model meshref for frames 1-64 and 65520-65535, buffer k &amp; 1 compared pixel by pixel and the other buffer against zero: 80 of 80 equal.
3. `make shots CORE=...`: 37 Genesis Plus GX captures matched against the 704 reference frames of the full cycle: 37 of 37 screens equal.
4. `make extract LARA_PHD=...`: mkmesh regenerates `data/` from Tomb Raider (PC) `DATA/LEVEL1.PHD` (2,533,634 bytes, SHA-1 80615675d774f027f97f5248fda25671e652294f): both files equal byte for byte.
