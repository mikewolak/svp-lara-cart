# MiSTer Mega Drive Core: SVP Status Bit Fix (Pull Request 95)

Record of the change to the SVP of the MiSTer Mega Drive core that this cartridge depends on, submitted by Mike Wolak,
EPROM Foundry Inc., and merged by MiSTer-devel/MegaDrive_MiSTer as pull request 95.  Project svp-lara-cart.

## 1 Record

| Item | Value |
|---|---|
| Repository | MiSTer-devel/MegaDrive_MiSTer |
| Pull request | 95, https://github.com/MiSTer-devel/MegaDrive_MiSTer/pull/95 |
| Title | SVP: keep SA when the 68000 reads 0xA15004 on the clock the SSP writes XST |
| Merged | 2026-11-24 06:05:17 UTC, merge commit `1b3f21f4dc958a3e133c40e1828ba531b87a56f9` |
| Files | `rtl/SVP/SVP.vhd` (one condition), `sim/svp_race/run.sh`, `sim/svp_race/sim_ram.vhd`, `sim/svp_race/tb_svp_race.vhd` (directed GHDL test) |
| This folder | `pr95.diff` (the change as merged), `pr95.txt` (title, URL, merge record and the description submitted with it) |

## 2 Defect

| Item | Description |
|---|---|
| Register | SA, bit 0 of the status register at 0xA15004: set when the SSP writes XST (its "answer ready"), cleared when the 68000 reads 0xA15004 |
| Cause | One clocked process in `rtl/SVP/SVP.vhd` drives SA.  Its SSP section sets SA on an SSP write of XST; its 68000 bus section, later in the process, clears SA on a 68000 read of 0xA15004.  On a clock where both occur the later assignment wins: SA stays 0 and the SSP's answer is lost |
| Effect | The 68000 polls 0xA15004 bit 0 for the answer, the SSP waits on EXT0 bit 1 for the next command: both sides wait and the picture stops.  The race depends on the cycle alignment of the two polling loops, so a program runs for an unpredictable number of frames before it stops |
| Opposite pair | A 68000 write of XST sets CA and an SSP read of EXT0 clears it; the bus section comes later in the process, so that pair already resolves in the 68000's favour |

## 3 Fix

On a 68000 read of 0xA15004 the clear yields to an SSP write of XST on the same clock:

```vhdl
BUS_DO <= "00000000000000" & CA & SA;
if not (SSP_ESB = '1' and EN = '1' and SSP_R_NW = '0' and SSP_EA = "011" and SSP_ST56(1) = '0') then
    SA <= '0';
end if;
```

The value the 68000 reads on that clock is unchanged (SA before the write); its next read returns SA = 1 and clears
it.  The directed test of the pull request reads 0xA15004 back to back from 24 clock offsets against an SSP program
that writes XST once: 8 of 24 offsets lose the answer with the previous line, 0 of 24 with the change (GHDL 6.0.0).

## 4 How the Defect Was Found

This cartridge's 68000 program writes a command to XST for every frame and polls 0xA15004 bit 0 for the answer
(`cart/main.c`, `svp_wait`).  On an FPGA port of the MiSTer core the cartridge stopped after about one rotation of the
figure, with the SSP in its command wait (`cart/mesh.s`, `wait_cmd`) and the 68000 in its status poll.  A
full-system simulation of the core reproduced the stop with the same two loops; with the change the cartridge runs
without stopping at 15 frames per second.

## 5 XST Write of 0

| Item | Description |
|---|---|
| Behaviour | A 68000 write of XST sets CA (the SSP's "command waiting" flag, EXT0 bit 1) only for a value other than 0 (`if BUS_DI /= x"0000" then CA <= '1';`) |
| Status | Upstream behaviour; pull request 95 leaves it unchanged.  A copy of the core that set CA on every write stopped Virtua Racing (USA): the SSP held with CA set while the 68000 waited.  The condition is required by Virtua Racing |
| Consequence for this cartridge | The 68000 numbers its commands with a 16-bit counter.  An earlier build wrote 0 as its 65,536th command, the SSP never saw it and both sides waited.  The counter now runs 1, 2, .. 0xFFFF, 1 (`cart/main.c`: `if (k == 0xFFFFu) k = 1;`, 1 having the parity of 0xFFFF for the double buffer), so 0 is never written |
| Test | `make wrap` builds the image with the counter starting at 0xFFF0 (`SVP_K_START`); on the reference platform of the main README it runs through the wrap at 15 commands a second |

## 6 Provenance

| Component | Origin | Licence |
|---|---|---|
| `pr95.diff`, added lines | Mike Wolak, EPROM Foundry Inc. | contributed to MiSTer-devel/MegaDrive_MiSTer |
| `pr95.diff`, context lines | MiSTer-devel/MegaDrive_MiSTer, `rtl/SVP/SVP.vhd` | that repository's terms |
| `pr95.txt` | Mike Wolak, EPROM Foundry Inc.; merge record from GitHub | GPL-3.0 (this repository) |
| This file | Mike Wolak, EPROM Foundry Inc. | GPL-3.0 (this repository) |
