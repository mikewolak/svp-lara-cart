# SVP Lara Cartridge for the Sega Mega Drive

Sega Mega Drive cartridge program for the Sega Virtua Processor (SVP, Samsung SSP1601 DSP). The SSP renders a 15-part, 375-face figure in an 11-pose running cycle, rotating about its vertical axis over an infinite perspective floor that scrolls along its heading, into a 256 x 192 frame buffer of 16 colours; the 68000 shows every frame at 15 frames per second. Measured on the SoCKit reference platform running the UMDKv2 SVP cartridge path with SSP clock 26.85 MHz: 15.0 frames per second, and through the wrap of the 16-bit frame counter at 15 commands a second. The SSP output is bit-exact against a C reference model in the instruction-set simulator (80 of 80 frames) and in Genesis Plus GX (37 of 37 captured screens). The figure data derives from Lara's running animation in the Tomb Raider (1996) PC level file LEVEL1.PHD. Project svp-lara-cart, Mike Wolak, EPROM Foundry Inc.

<p align="center"><img src="docs/img/board_sockit_lara.png" width="640" alt="The cartridge running on the SoCKit reference platform, FPS 15.0"></p>
<p align="center"><sub><b>Figure 1.</b> Capture of the cartridge running on the SoCKit reference platform (UMDKv2 SVP cartridge path, SSP clock 26.85 MHz): Lara on the treadmill floor, frame counter "FPS 15.0". Video output of the platform, 640 x 480.</sub></p>

<p align="center"><img src="docs/img/gpgx_0141.png" width="256" alt="Genesis Plus GX frame 141"> <img src="docs/img/gpgx_0173.png" width="256" alt="Genesis Plus GX frame 173"> <img src="docs/img/gpgx_0201.png" width="256" alt="Genesis Plus GX frame 201"> <img src="docs/img/gpgx_0233.png" width="256" alt="Genesis Plus GX frame 233"></p>
<p align="center"><sub><b>Figure 2.</b> Emulator frames 141, 173, 201 and 233 in Genesis Plus GX 4fd32ef through <code>tools/lrshot.c</code> (<code>make shots</code>), 256 x 224. Each screen equals a frame of the reference model (section 6.2).</sub></p>

---

## 1 Requirements

The program runs only on a cartridge that provides the SVP: the Virtua Racing cartridge's Sega 315-5750 or an FPGA
implementation of it, such as the UMDKv2 SVP cartridge image, or an emulator with SVP support (Genesis Plus GX).  A
flash cartridge without an SVP does not run it: the 68000 sets up the display, shows "FRAME 0000000000" and "FPS  0.0" in the top
corners of a black screen and waits for the SSP's first answer.  On the MiSTer Mega Drive core the program requires the status
bit fix merged as pull request 95 (`docs/upstream/`).

## 2 Features

| Item | Specification |
|---|---|
| Cartridge image | `rom/svp-lara.bin`, 262,144 bytes, SHA-1 `7a72f11f75436ed07d734ba7c8479e12ae52698d`, CRC-32 136B87E8; header serial `MK-1229 `, "SV" marker at 0x1C8 |
| Reproduction | `make` rebuilds the image byte for byte from `cart/` and the committed figure data `data/`; `make verify` compares it with `rom/` |
| SSP program | `cart/mesh.s`, executes from ROM, words 0x0400-0xBFC9 including the generated tables |
| Instruction subset | conditions always, z, n; `mod` shr, shl, neg, abs; ST = 0; external memory through PM4 only (the subset of the MiSTer SSP160x core) |
| Scene | 15 rigid parts, 300 vertices and 375 faces a pose; 11 poses of a running cycle; rotation 4/256 turn a frame; 3 materials x 4 shades; treadmill floor of 160-unit cells to the horizon |
| Renderer | clear, rotation about Y, tilt about X, perspective by reciprocal table, area cull, 8-level light, painter's order by part depth, triangle fill with the top-left rule through PM4 over-write |
| Frame buffer | 256 x 192 pixels, 4 bits a pixel, two buffers in the SVP DRAM |
| Display | H32, 256 x 224; viewport 256 x 192 at rows 16-207 on planes A and B, palette line 0 |
| Frame transfer | 24,576 bytes a frame by VDP DMA in six 4 KB transfers, two a vertical blank |
| Frame rate | 15 frames per second at 60 Hz (4 vertical blanks a frame) |
| On-screen figures | "FRAME dddddddddd" (frames shown, 32 bits) at the top left, "FPS dd.d" at the top right, background tiles of name table row 1 |
| Host tools | strict C99, `getopt()`, GNU command-line form: data generator, ROM finisher, reference model, comparator, instruction-set simulator, libretro capture tool |
| Licence | GPL-3.0 (`LICENSE`); `tools/include/libretro.h` MIT; the scan conversion of `tools/polyfill.c` MIT-CMU (Pillow); `data/` and `rom/` contain figure data derived from Tomb Raider (section 10) |

## 3 General Description

### 3.1 SSP

At reset the SSP executes from program word 0x0400 of the cartridge ROM.  It sets up its mask tables in RAM1 and
waits for a command in XST (0xA15000, EXT0 bit 1).  Command k (1..0xFFFF) renders frame k into buffer k & 1 and
writes k back to XST, which sets bit 0 of 0xA15004.

| Step | Work |
|---|---|
| Pose | pose = (k & 0x7FFF) mod 11, the pose's part records from POSEBASE |
| Clear | buffer k & 1, 192 rows of 64 words, through PM4 at mode 0x0818 |
| Floor | TMTAB row k & 63: horizon, front-to-back lines one pixel a row coloured by depth band (FBAND), far cross-lines every second cell, near cross-lines every cell, each one row (XWT, CLT) |
| Angle | a = 4k & 255; c = SIN[a + 64], s = SIN[a] (Q15) |
| Order | the transformed centre depth of each part, selection of the smallest first (far first), ties by part index |
| Part | each vertex: rotation about Y, tilt about X, projection by RECIP[(4200 - zt) >> 4]; each face: area cull, light level from the transformed normal, colour from LUT, one or two triangles |
| Triangle | sorted by y, edges stepped with integer error terms, spans written as masked words through PM4 at mode 0x0C18 (over-write: zero nibbles leave the DRAM unchanged) |

### 3.2 68000

The 68000 initialises the VDP (H32, palette 0 from `data/palette.h`, two pattern sets, name tables, the frame-counter
font) and writes command 1.  Each loop: it writes command k + 1, so the SSP renders the next frame into the other
buffer, and copies frame k from the SVP DRAM to VRAM by DMA from the cell-arrange window at 0x390000, two 4 KB bands a
vertical blank; after the fourth vertical blank it switches the name table of planes A and B to the new pattern set
and waits for the SSP's answer (0xA15004 bit 0).  DMA from the SVP is one word late (svpdoc.txt section 4): the source
address is the intended address + 2 and the CPU writes the first word of each transfer again.  Vertical blanks are
counted by the level 6 interrupt (VDP register 1 bit 5), so none is missed; the waits compare against that count.
The frame rate: once at least one second of vertical blanks has passed at an SSP answer, fps = rate x frames /
blanks, rounded to one decimal; the frame count is the number of frames shown, 32 bits unsigned.

The command counter runs 1, 2, .. 0xFFFF, 1: a 68000 write of XST = 0 does not set the SSP's command flag in the
MiSTer SVP (`docs/upstream/README.md`, section 5).

### 3.3 Memory Map

| Space | Address | Content |
|---|---|---|
| SSP program memory | 0x0400-0xBFC9 | ROM: renderer, SIN (256 words, Q15), RECIP (1,024 words), LUT, floor tables, POSEBASE, PARTS, VERTS, FACES |
| SSP RAM0 | 0x10-0x5E, 0x60-0xFF | renderer variables; projected x, y of up to 80 vertices of the current part |
| SSP RAM1 | 0x00-0x05, 0x10-, 0x80-0x8B | cos, sin of the angle and the tilt; part depth keys; span masks |
| SVP DRAM | 0x180000-0x185FFF (68000 0x300000) | frame area, rows 0-191 of 128 words; buffer 0 at word offset 0, buffer 1 at 64; 4 bits a pixel, left pixel in bits 15-12 |
| 68000 | 0x390000 + band x 0x2000 + b x 0x1000 | cell-arrange window: a 32-row band of buffer b as 128 patterns, column-major in 4-pattern columns |
| VRAM | 0x0000, 0x6000 | pattern sets of frame parity 0 and 1, 768 patterns each |
| VRAM | 0xC000, 0xE000 | name tables by parity (planes A and B) |
| VRAM | 0xC800, 0xCC00, 0xD000, 0xF000 | sprite table (unused), H scroll table, 5 x 7 font (19 patterns), blank pattern |

### 3.4 Figure Data

`tools/mkmesh.c` derives the data from Lara (moveable 0), animation 0, frames 0, 2, .. 20 of LEVEL1.PHD:

| Step | Rule |
|---|---|
| Pose | meshes posed through the mesh tree with each frame's Y-X-Z joint rotations (1,024 a turn) |
| Normalisation | centred on the bounding box of pose 0, scaled to 640 units tall, pose 0's lowest point at y = 315 |
| Parts | one part a mesh (15), vertices rounded to integers, at most 80 a part; faces wound so that the Newell normal points out of the closed mesh |
| Face colour | the mean of the non-zero texels inside the face's texture polygon, through the level palette, or the face's palette colour |
| Materials | weighted k-means of the face colours of pose 0 into 3 materials (30 iterations); each material in 4 shades, 0.30 ambient |
| Palette | 0 black, 1-12 materials, 13 floor green (0, 7, 2), 14 horizon (0, 3, 1), 15 (0, 2, 1) |
| Floor | camera at z = 4200, focal length 900 pixels, tilt -14 degrees; floor plane y = 330; horizon where cross-lines one cell apart are less than 2 pixels apart; line widths 1.6 pixels (front-to-back) and 1.2 rows (cross-lines) |

Output: `data/tables.inc` (ssp16as source, 44,220 data words of parts, vertices and faces) and `data/palette.h`.

## 4 Fixed-Point Arithmetic

P = 2 X Y (signed 16 x 16, 32-bit); hi(v) is bits 31-16 of the 32-bit accumulator.

| Step | Formula |
|---|---|
| Rotation about Y | xv = hi(2 x c + 2 z s), z2 = hi(-2 x s + 2 z c) |
| Tilt about X | yt = hi(2 y ct - 2 z2 st), zt = hi(2 y st + 2 z2 ct); ct, st = cos, sin of -14 degrees in Q15 |
| Projection | r = RECIP[(4200 - zt) >> 4], RECIP[i] = min(32767, round(900 x 32768 / (16 i + 8))); sx = 128 - hi(2 xv r), sy = 100 + hi(2 yt r) |
| Cull | front when (x2 - x0)(y3 - y1) - (x3 - x1)(y2 - y0) < 0 (a triangle repeats vertex 2) |
| Light | d = hi(2 nxv Lx + 2 nyt Ly + 2 nzt Lz), L = (-0.45, -0.55, 0.70) normalised, Q15; level = max(0, d >> 12) |
| Colour | LUT[material x 8 + level] & 15 |
| Fill | pixel centres (2x + 1, 2y + 1) against the doubled edge functions; top-left rule; rows clipped to 0-191 |

## 5 Measured Results

### 5.1 Cartridge Path

SoCKit reference platform running the UMDKv2 SVP cartridge path with the LX9 cartridge's SDRAM timing, SSP clock
26.85 MHz, cartridge image `7a72f11f`.

| Figure | Value |
|---|---|
| Frame rate ("FPS dd.d") | 15.0 frames per second (Figure 1) |
| Frame counter wrap | image of `make wrap` (counter from 0xFFF0): runs through 0xFFFF and continues at 15 commands a second |

### 5.2 Genesis Plus GX

Genesis Plus GX 4fd32ef (libretro), `make shots`.

| Figure | Value |
|---|---|
| Frame rate ("FPS dd.d") | 15.0 frames per second (Figure 2) |
| Captured screens equal to a reference frame | 37 of 37 (video frames 121-265, every fourth) |
| Displayed frame advance | 1 frame every 4 video frames |

### 5.3 Instruction-Set Simulator

ssp16sim counts instructions and two-cycle instructions (extension word or program-memory operand) from word 0x0400;
it models no wait states.  Cycles = instructions + two-cycle instructions.

| Figure | Value |
|---|---|
| Frames 1-64 | 293,458 to 342,018 instructions (mean 314,532); cycles mean 371,529, maximum 404,675 |
| Worst frame at 26.85 MIPS | 15.07 ms against 66.7 ms a frame at 15 frames per second |
| Frames 65520-65535 | 305,942 to 340,638 instructions |
| DRAM reads | 0 (the SSP reads only its ROM and internal RAM) |

## 6 Checks

### 6.1 make check

1. `make verify`: the rebuilt image is compared with `rom/svp-lara.bin` by `cmp` and its SHA-1 with `rom/SHA1SUMS`.
2. `meshref` renders reference frames 0-64 and 65520-65535 from `data/tables.inc`.
3. For frames 1-64 and 65520-65535, `ssp16sim` runs the command from an all-zero DRAM and `fbcmp` compares buffer k & 1 with the reference frame and the other buffer with zero.
4. The summary goes to `gen/check.log`.

| Check | Result |
|---|---|
| Image against `rom/` | equal, SHA-1 `7a72f11f75436ed07d734ba7c8479e12ae52698d` |
| Frames 1-64 | 64 of 64 equal |
| Frames 65520-65535 (counter wrap) | 16 of 16 equal |

### 6.2 make shots

1. `lrshot` runs the cartridge in Genesis Plus GX for 266 video frames and writes the screen and the SVP DRAM at 37 frames (121, 125, .. 265).
2. `meshref` renders the full cycle of 704 reference frames (11 poses x 64 angles).
3. `fbcmp -g` matches each screen (palette 0, 3 bits a channel) and both DRAM buffers against the reference frames.
4. Screens are converted to PNG by `sips`; the summary goes to `gen/shots.log`.

| Check | Result |
|---|---|
| Screens equal to a reference frame | 37 of 37 |
| DRAM buffers | 37 of 37 captures: with frame n on the screen, the buffers hold frames n + 1 (copied to the other pattern set) and n + 2 (rendered) |

### 6.3 make extract

1. `mkmesh` reads the level file named by `LARA_PHD` and writes `gen/extract/tables.inc` and `gen/extract/palette.h`.
2. Both are compared with `data/` by `cmp`.

| Input | Result |
|---|---|
| Tomb Raider (1996) PC `DATA/LEVEL1.PHD`, 2,533,634 bytes, SHA-1 `80615675d774f027f97f5248fda25671e652294f` | both files equal to `data/` byte for byte |

## 7 Building

1. Install the external tools of section 8.  The assembler builds from its repository with a C99 compiler, next to this repository:
   `git clone https://github.com/mikewolak/ssp16as.git ../ssp16as && make -C ../ssp16as`.
   The Makefile uses `../ssp16as/ssp16as` when that file exists, otherwise `ssp16as` on the path; `make SSP16AS=/path/to/ssp16as` names another.
2. `make` (or `make M68K=/path/to/m68k-elf-`) builds the host tools in `gen/`, compiles and links the 68000 program with `data/palette.h`, assembles `cart/mesh.s` with `data/tables.inc` over the 68000 binary and writes `gen/svp-lara.bin`.
3. `make verify` compares `gen/svp-lara.bin` with `rom/svp-lara.bin`.
4. `make check` runs the checks of section 6.1.
5. `make shots CORE=/path/to/genesis_plus_gx_libretro.dylib` runs the checks of section 6.2.
6. `make extract LARA_PHD=/path/to/DATA/LEVEL1.PHD` regenerates the figure data from a copy of Tomb Raider (PC) and compares it with `data/` (section 6.3); the default build does not read the level file.
7. `make wrap` writes `gen/svp-lara-fff0.bin`, the image with the frame counter starting at 0xFFF0.
8. `make clean` removes `gen/`.

A fresh clone of this repository and of `github.com/mikewolak/ssp16as` (65ba3b7) rebuilds `rom/svp-lara.bin` byte for
byte with `make verify`.

## 8 External Tools

| Tool | Origin | Revision | Licence | Needed for |
|---|---|---|---|---|
| ssp16as, SSP1601 assembler (`SSP16AS`) | Mike Wolak, EPROM Foundry Inc., https://github.com/mikewolak/ssp16as | 65ba3b7 or later | MIT | make, verify, check, shots, wrap |
| m68k-elf-gcc, GNU Binutils (`M68K` prefix) | GNU project | GCC 16.2.0, Binutils 2.47 | GPL-3.0 with the GCC runtime exception | make, verify, check, shots, wrap |
| C99 compiler with libm (`CC`) | any; tested with Apple clang 21.0.0 | | Apache-2.0 with LLVM exception (clang) | host tools |
| Genesis Plus GX libretro core (`CORE`) | Charles MacDonald, Eke-Eke; SVP emulation Grazvydas Ignotas; repository libretro/Genesis-Plus-GX | 4fd32ef | non-commercial (its LICENSE.txt) | shots |
| sips, shasum, cmp | Apple, part of macOS | | macOS licence | shots (PNG), verify |
| svpdoc.txt (in Genesis Plus GX `core/cart_hw/svp/`) | Grazvydas Ignotas | 4fd32ef | as Genesis Plus GX | SVP register and memory reference |

## 9 Host Tools

| Tool | Function |
|---|---|
| `mkmesh` | reads LEVEL1.PHD and writes `tables.inc` and `palette.h` (section 3.4) |
| `mkrom` | pads the image to a power of two of at least 256 KB, writes the ROM end at 0x1A4 and the header checksum at 0x18E |
| `meshref` | bit-exact reference model of the SSP renderer, driven by `tables.inc`; writes packed frames |
| `fbcmp` | compares an SVP DRAM image with a reference frame, or lrshot captures (screen and both buffers) with all reference frames |
| `ssp16sim` | SSP1601 instruction-set simulator of the subset; DRAM image in and out |
| `lrshot` | headless libretro front end: screen (PPM), SVP DRAM and 68000 work RAM at chosen frames |

Each tool accepts `--help` and `--version`, writes diagnostics as `PROG: message` on standard error and documents its
exit status in `--help`.

## 10 Provenance and Licences

| Component | Origin | Licence |
|---|---|---|
| `cart/`, `tools/` except `tools/include/` and the scan conversion of `tools/polyfill.c`, `Makefile`, `docs/` | Mike Wolak, EPROM Foundry Inc.; `ssp16sim.c`, `lrshot.c`, `cli.c` and `mkrom.c` shared with the author's other SVP cartridges | GPL-3.0 (`LICENSE`) |
| `tools/polyfill.c`, scan conversion | Pillow 11.3.0, `src/libImaging/Draw.c` (Secret Labs AB, Fredrik Lundh, Jeffrey A. Clark and contributors), ported to C99 | MIT-CMU (notice in the file) |
| `tools/include/libretro.h` | The RetroArch team, libretro API | MIT (notice in the file) |
| `data/tables.inc`, `data/palette.h` | figure geometry, animation poses and colours derived from Tomb Raider (1996) PC level data (`DATA/LEVEL1.PHD`, Core Design Ltd., Eidos Interactive), altered: posed, rescaled, rounded, recoloured to 3 materials; distributed for demonstration.  Floor, tables and palette layout: Mike Wolak, EPROM Foundry Inc. | Tomb Raider data: its owners; the rest GPL-3.0 |
| `rom/svp-lara.bin` | the build output of this repository; contains `data/` | as its parts |
| Figure 1 | capture of the cartridge running on the SoCKit reference platform | as `rom/` |
| Figure 2 | Genesis Plus GX 4fd32ef captures from `make shots` | as `rom/` |
| `docs/upstream/` | the MiSTer Mega Drive core pull request 95 (section 1 of that folder's README) | as stated there |

## 11 Files

| Path | Content |
|---|---|
| `cart/mesh.s` | SSP program: command loop, floor, part transform, cull, light, triangle fill |
| `cart/main.c`, `cart/crt0.s`, `cart/cart.ld` | 68000 program, vectors and header, link map |
| `data/tables.inc`, `data/palette.h` | figure, floor and table data, palette 0 (generated by `mkmesh`, committed) |
| `rom/svp-lara.bin`, `rom/SHA1SUMS` | release image and its SHA-1 |
| `tools/mkmesh.c`, `tools/phd.c`, `tools/phd.h`, `tools/polyfill.c`, `tools/polyfill.h` | data generator, level file reader, polygon scan conversion |
| `tools/model.c`, `tools/model.h`, `tools/meshref.c`, `tools/fbcmp.c` | reference model, reference frames, comparator |
| `tools/mkrom.c`, `tools/ssp16sim.c`, `tools/lrshot.c` | ROM finisher, simulator, libretro capture tool |
| `tools/cli.c`, `tools/cli.h` | command-line conventions of the host tools |
| `tools/include/libretro.h` | libretro API header |
| `docs/img/` | figures |
| `docs/datasheet/` | data sheet SVP-LC-1 (Markdown source, HTML, PDF) |
| `docs/upstream/` | MiSTer Mega Drive core pull request 95: diff, record, description |
| `LICENSE` | GNU General Public License version 3 |
| `Makefile` | build, verify, check, extract, wrap, shots |
