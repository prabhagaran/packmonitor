# ADBMS2950B — Arduino Read Interface (Packmonitor board)

## Hardware constraint (Certain — confirmed from BMSpackmonitor.NET netlist)

This board's ISOMD pin (U1-25) is hard-wired into the VREG net (logic high), and SDO/SDI
(U1-21, U1-24) are tied into the GND net. Per the datasheet, ISOMD high selects **isoSPI**
mode on Port A/B and grounds SDO/SDI (they're unused in this mode). The board also has
isoSPI pulse transformers T1 (Port A: IPA/IMA) and T2 (Port B: IPB/IMB), part 74941300
(Würth), each preceded by a 20Ω/330pF RC network and PESD12VL2BT ESD diodes at the IC pins.

**Consequence:** an Arduino's native SPI pins cannot connect directly to this board. An
isoSPI transceiver is required between the Arduino's SPI (SCK/MOSI/MISO/CS) and this
board's Port A (through T1). Prabha is using the **ADBMS6822** (dual isoSPI transceiver)
for this, not the LTC6820 originally assumed.

## Command codes — CORRECTED (Certain, verified 2026-09-11 at 400 DPI pixel-level re-read of Table 40)

**Earlier versions of this doc, and earlier chat responses, stated RDI = 0x00,0x0A and
RDVB = 0x00,0x16, and defended those against outside pushback that said they were wrong.
That was a misread of Table 40, confirmed twice before it was caught. The pushback was
correct.** After rendering datasheet page 33 at 400 DPI and reading the bit columns
individually:

- `RDI`  (native) = **0x00, 0x04** — bit pattern `0 0 0 0 0 0 0 0 1 0 0` (bit2=1 only).
  ADBMS6830B-compatible alias `RDFCA` = 0x00,0x12 (not 0x023 as previously stated).
- `RDVB` (native) = **0x00, 0x06** — bit pattern `0 0 0 0 0 0 0 0 1 1 0` (bit2=1, bit1=1).
  ADBMS6830B-compatible alias `RDFCB` = 0x00,0x13 (not 0x027 as previously stated).
- `ADI1` continuous, RD=0 = 0x02,0xF0 and RD=1 = 0x03,0xF0 — these were cross-checked
  against the ADI1 bit template and are correct as originally documented; only RDI/RDVB
  were wrong.
- `RDCFGA` = 0x00,0x02, `WRCFGA` = 0x00,0x01, `RDCFGB` = 0x00,0x26, `WRCFGB` = 0x00,0x24
  (Table 33, 400 DPI verified — added when the GPO fix below was implemented).
- **New, important correction (Certain, datasheet p.25 command table, 2026-09-11):** the
  `RD` bit inside `ADI1` does NOT select between channel 1 and channel 2. The datasheet's
  function column reads "Start I1ADC and VB1ADC" for `ADI1` **regardless of RD** — RD is
  some other option, not a channel selector. `I2ADC`/`VB2ADC` are started ONLY by the
  separate `ADI2` command (function column: "Start I2ADC and VB2ADC"), continuous/
  non-diagnostic form = **0x01,0xF8** (independently PEC15-verified: expected 0x98C0,
  matches the sketch's implementation). An earlier note in this doc (and in chat) said
  "send RD=1 instead of RD=0" to get I2/VB2 running — **that was wrong**; sending `ADI1`
  with RD=1 still only starts I1ADC/VB1ADC. This is the real, much simpler explanation for
  why VB2 read a fixed dead value (0x7FFF, the un-converted reset code) in every single log
  captured so far, completely independent of any GPO/HV1 wiring question — `ADI2` was
  simply never sent. Fixed 2026-09-11: `setup()` now sends both `CMD_ADI1_CONT` and the new
  `CMD_ADI2_CONT`.

Prabha's live sketch already uses the correct 0x04/0x06 codes (he corrected it himself
independently of this doc). No firmware change needed on this point.

**Correction, 2026-09-13 (downgraded from Certain to wrong — found independently in the
parallel session):** the "New, important correction" above, stating the `RD` bit in `ADI1`
does NOT start I2ADC/VB2ADC, is **not what Table 41 (p.34) actually says**. Table 41's own
text: *"RD — Redundancy Enable. 0: Start I1ADC/VB1ADC only. 1: Start I1ADC/VB1ADC and
I2ADC/VB2ADC synchronously."* So `ADI1` with RD=1 **would** have started channel 2 as well
— the RD bit is exactly the channel-selector this doc previously said it wasn't. This is the
second time this doc has stated a Certain claim about this command table that a closer
re-read overturned (see the RDI/RDVB misread above) — flagging plainly rather than editing
over it. **Practically nothing changes**: the sketch now sends the separate `ADI2` command,
which Table 41 confirms is *also* valid (it aligns I2/VB2 to the next accumulation cycle
rather than starting synchronously with I1/VB1) — so no firmware change is needed, only the
justification changes. Do not use `ADI1 RD=1` as a reason to remove the explicit `ADI2` send.

## Protocol details used (from datasheet Rev. 0, pages 22-24)

- SPI mode: CPHA=0/CPOL=0 or CPHA=1/CPOL=1, up to 2 MHz. Sketch currently uses SPI_MODE3
  (matches ADBMS6822 PHAPOL default when floating/VDDS, per its datasheet).
- Every command = 2 command bytes + 2-byte **PEC15** (15-bit CRC, poly x^15+x^14+x^10+x^8+x^7+x^4+x^3+1,
  init 0b000000000010000). The device rejects any command whose PEC15 doesn't match — not optional.
- Every read response (RD48 type) = 6 data bytes + 2-byte **DPEC** (10-bit CRC + 6-bit command
  counter packed in, poly x^10+x^7+x^3+x^2+x+1, init 0b0000010000), computed over the 48 data
  bits + 6-bit CCNT.
- Write commands (WR48, e.g. WRCFGA) use the same 10-bit PEC10, but with the 6 "command
  counter" bits fixed at 0b000000 (Table 31) — not a real counter.
- **isoSPI idle/wake behavior (Likely, per ADBMS6822 datasheet Table 7):** the isoSPI link
  sleeps after ~4.3–5.5 ms (tIDLE). A command sent after a longer gap is silently swallowed
  and reads back all-FF (a null isoSPI reply decodes as 1) unless preceded by a CS-low pulse
  ≥tREADY (10 µs) to wake the link. Prabha added a `wakeupIdle()` step before every
  transaction to handle this — this, not an MSTR strapping issue, appears to be what fixed
  the earlier "MISO stuck HIGH in every diagnostic condition" symptom. Getting clean,
  PEC-valid frames back is itself evidence MSTR is strapped correctly (a real controller/
  controller bus fight would not produce self-consistent CRCs).

## Transfer functions implemented

- I1 (24-bit signed): V_shunt = I1 × 1µV. I2 (24-bit signed, inverted): V_shunt = −(I2 × 1µV).
  Current = V_shunt ÷ R_shunt.
- VB1 (16-bit signed): node voltage = VB1 × 100µV. VB2 (16-bit signed, inverted): node voltage
  = −(VB2 × 85µV). Actual pack voltage = node voltage ÷ g (divider gain — see open item below).

## Bring-up status as of 2026-09-11 15:55 log (packmon_20260911_155521.log)

Real, PEC-valid, changing data now on I1ADC/VB1ADC — genuine SPI/isoSPI communication
established with the correct registers. Two things still make the numbers non-physical:

1. **I2ADC/VB2ADC frozen at full-scale reset codes** (I2 raw locked at 0x03FFFF, VB2 raw
   locked at 0x7FFF, every sample). Cause (Certain, datasheet p.25 command table): `ADI1`
   only ever starts I1ADC/VB1ADC, regardless of its RD bit — I2ADC/VB2ADC need the
   separate `ADI2` command, which the sketch never sent until the 2026-09-11 fix (see
   "Command codes" and "GPO fix" sections below). Not a GPO/wiring issue at all.
2. **R_SHUNT_OHMS (0.00005Ω) and DIVIDER_GAIN_G (1.0) are still placeholders** — I1/VB1
   absolute values are not real amps/volts until these are set to the actual shunt
   resistance and actual divider gain (g = Rlow/(Rlow+Rhigh)) for Prabha's board.
3. Minor: the SPI mode sweep shows MODE0 and MODE3 both return identical DPEC-valid
   frames (MODE1/MODE2 both all-FF) — worth understanding but not currently blocking,
   since the sketch's chosen MODE3 is one of the two working modes.
4. Minor / housekeeping: the top-level `adbms2950b_read.ino` at the Packmonitor folder
   root is stale (still has the old 0x0A/0x16 codes, no wakeupIdle fix) — the actively
   edited and correct sketch is `adbms2950b_read/adbms2950b_read.ino`. Worth deleting the
   stale copy or syncing it to avoid confusion about which is "real."

Sketch under active bring-up: `adbms2950b_read/adbms2950b_read.ino` on Prabha's device
(`D:\My_Workspace\Packmonitor\`).

## HV input connectors and the VBAT1/VBAT2 multiplexer network (Certain — traced from BMSpackmonitor.NET, 2026-09-11)

This resolves the Q1/Q2/Q3 MOSFET network flagged as unexplained in the earliest netlist
pass. Full trace:

**Physical HV connectors.** The board has four dedicated 2-position screw terminals,
separate from J3/J4: **HV1, HV2, HV3, HVISO** (footprint P-236-202). On each terminal both
screw positions (L1/L2) are the *same* net — these are single-node HV taps, not +/− pairs.
There is no "HV1−" return terminal.

**Board ground exposure.** U1's GND/SGND/RGND pins (44/46/47) are one unified net (also
carrying Q1's source and a large resistor network — see below). That net is exposed on
connector pins **J3 pin 1 and J4 pin 1**. Separately, **J1 carries a net named `LGND`**
(logic ground for the ADP7142 LDO and the ADuM6020 isolator's primary side) — this is a
*different*, deliberately isolated ground domain from SGND/RGND/GND. Do not bond a HV
bench supply's return to J1/LGND; use J3-1 or J4-1 for the SGND/RGND/GND reference instead.

**The multiplexer.** HV1's divider chain (3×750 kΩ toward Q1's drain, and separately
3×1.2 MΩ toward Q3's drain) is not passively wired to VBAT1/VBAT2 — it only reaches them
through switch transistors:

- **Q1** (drain: HV-chain, source: GND) — gate driven from **GPO3** (U1 pin 34) via 10 kΩ.
- **Q2** (drain: another HV-chain, source: sums to GND via 12 kΩ, to VDD via 10 kΩ, to
  VBAT2 via 1 kΩ) — gate driven from **GPO1** (U1 pin 32) via 10 kΩ.
- **Q3** (drain: HV1's 1.2 MΩ chain, source: sums to GND via 9.1 kΩ, to VBAT1 via 1 kΩ, to
  VBAT2 via 1 kΩ) — gate driven from a net named **HV1_EN**, which is itself driven by
  **GPO2** (U1 pin 33) through 1 kΩ, biased by a 1 kΩ pull toward VDD and a 330 kΩ pull
  toward GND.

## Official reference design cross-check (Certain — from the actual EVAL-ADBMS2950-BASIC schematic, superseding the wiki-guide table below)

Prabha confirmed this board is derived from Analog Devices' **EVAL-ADBMS2950-BASIC** eval
board. The wiki user-guide page (wiki.analog.com/resources/eval/user-guides/eval-adbms2950-basic)
gives a simplified enable table:

| HV input | Enable | ADBMS2950B pin | ADC |
|---|---|---|---|
| HV1 (BAT+) | GPO2 | VBAT1 | VB1ADC |
| HV1 (BAT+) | GPO1 | VBAT2 | VB2ADC |
| HVISO1 | GPO1 | VBAT2 | VB2ADC |
| HV2 | (none) | V2 | V1ADC, V2ADC |
| HV3 | (none) | V3 | V1ADC, V2ADC |
| NTC1 | (none) | V7 | V1ADC |
| NTC2 | (none) | V9 | V2ADC |

A first pass of this doc took that table at face value and had the firmware drive GPO1
high alongside GPO2. **That was superseded within the same day** after obtaining the
eval board's actual design-support package (schematic, BOM, layout — Prabha found it and
it's now at `eval-adbms2950-basic-designsupport/` in his project folder). The real
schematic (`EVAL-ADBMS2950-BASIC Schematic.pdf`, sheet `HV_DIVIDER`) shows the wiki table
is directionally right but glosses over two things that matter:

1. **GPO naming, confirmed directly off the schematic:** `GPO1 = ISO_EN`, `GPO2 = HV1_EN`,
   `GPO3 = ISO_SW` (matches this board's own netlist net names exactly).
2. **GPO1/ISO_EN's route to VBAT2 is not a clean second HV1 divider.** Its transistor
   (called Q3 on the reference schematic) sources into VBAT2 through a chain shared with
   the **HVISO** isolation-test input (R91-R95, 4.5 MΩ) in series with HV1's *own* first
   three resistors (R57-59, 2.25 MΩ) — the same node that `ISO_SW`/GPO3's bleed transistor
   can short to GND. On the **reference** board, the direct leg from `HV1_EN`'s node to
   VBAT2 (their R71) is explicitly **DNI (not populated)** — so on the stock eval board,
   GPO1 really is required to get any signal onto VBAT2 from HV1.
3. **Prabha's board does not follow that DNI choice.** Re-checking his own netlist
   (`BMSpackmonitor.NET`) directly: the transistor gated by `HV1_EN` (his netlist calls it
   Q3; same net names, same function as the reference schematic's Q4) has its source tied
   to **both** `R65` (1 kΩ → `VBAT1`, U1 pin 12) **and** `R64` (1 kΩ → `VBAT2`, U1 pin 14) —
   both populated, unlike the reference design. So on **this specific board**, `GPO2`
   alone already connects HV1 into VBAT1 *and* VBAT2. `GPO1`/`ISO_EN` is not needed for
   HV1's redundant measurement here, and driving it would only add an unnecessary
   dependency on `GPO3`/`ISO_SW`'s state and pull in the HVISO chain for no benefit.

**Net correction: the firmware fix has been reverted to GPO2-only** (see below). VB2's
dead reading through every log so far is fully explained by the separate, simpler,
now-Certain `ADI1`-vs-`ADI2` finding above — nothing to do with GPO1/ISO_EN.

**Partial correction, 2026-09-13 (from the first real post-fix capture — see the "Bring-up
log 2026-09-13 11:20" section below):** point 3 above is right that GPO2/Q3 puts a real
signal onto VBAT2 via R64 — VB2 is no longer dead, confirming that part. But "GPO2 alone
already connects HV1 into VBAT1 *and* VBAT2" oversold it as a **clean redundant copy of the
same node**, which the first real capture shows is wrong: VBAT2 (R64 → Q3/HV1 source) is
**also** tied to R57 (1k) into a *different* node (Q2's source, `NetQ2_2`), which itself
pulls toward GND (R55, 12k) and toward net `V1`/HV2 (R56, 10k; Q2 drain → R54 1M → HV2
chain) — see the correction in the log section below for the full trace. So VBAT2 is a
genuine mix of the HV1 and HV2/V1 nodes by design, not a redundant tap of HV1 alone, and it
needs its own transfer function/calibration rather than reusing HV1's `DIVIDER_GAIN_G`.
GPO2-only remains the right firmware state (nothing to add or revert), but don't expect
VB1 and VB2 to read the same pack voltage even when only HV1 is powered.

`GPO3`/`ISO_SW` gates a transistor that taps the midpoint of HV1's divider chain to GND —
per the schematic this is part of an **isolation-resistance self-test** feature (HVISO
"connects to chassis GND via an external switch"), unrelated to normal pack-voltage
measurement. Its default state (post-reset high-Z + 330 kΩ pulldown → off) is correct for
a normal HV1 bench test, so firmware leaves it untouched.

HV2/HV3 do NOT feed VBAT1/VBAT2 — per the wiki table they feed the separate auxiliary
channels V2/V3 (no GPO enable, always connected); not re-verified against the schematic
in this pass but no reason to doubt it.

## GPO fix — settled 2026-09-11 as GPO2-only, plus the real VB2 fix (ADI2)

This went through two revisions in one day; this is the final state, and why.

**Revision 1 (first pass this session):** `configureGpoForHv1()` drove only GPO2 high,
holding GPO1/GPO3 untouched, on the (at-the-time) netlist-only theory that GPO1/GPO3 gated
unrelated HV2/HV3 inputs. This DID produce the first-ever real, PEC-valid VB1 data (tight
cluster 0.70-0.72V with 12V on HV1) — direct empirical confirmation the GPO-gated-
multiplexer theory was right in direction. VB2 stayed dead throughout.

**Revision 2 (same session, per the wiki guide table, since reverted):** briefly changed
to drive GPO1 high as well, on the wiki guide's "HV1→GPO1→VBAT2" reading. Reverted once
the actual reference schematic and Prabha's own netlist showed this board doesn't need
GPO1 for that at all (see "Official reference design cross-check" above) — VB2's dead
reading was never a GPO problem.

**Final state:** `configureGpoForHv1()` drives **GPO2 only** push-pull HIGH via a CFGA
read-modify-write:
- `cfg[3] |= 0x02` (byte3 bit1: GPO2C=1)
- `cfg[4] &= ~0x02` (byte4 bit1: GPO2OD=0 → push-pull, driven to VDD)
- GPO1, GPO3, and every other CFGA bit (OCEN, VSx, GPO4-6, SPI3W, GPIO1FE, VB1MUX/VB2MUX,
  COMMBK, ACCI) are read back and re-sent unchanged.

**And, separately, the actual VB2 fix:** `setup()` now sends `CMD_ADI2_CONT` (0x01,0xF8)
in addition to `CMD_ADI1_CONT` — see the "Command codes" section above for why this, not a
GPO or an RD-bit change, is what starts I2ADC/VB2ADC.

**CFGA byte map used (Certain, 400 DPI verified against Table 78, p.57):**
- Byte 3: bit0=GPO1C bit1=GPO2C bit2=GPO3C bit3=GPO4C bit4=GPO5C bit5=GPO6C (bits 6-7 = 0)
- Byte 4: bit0=GPO1OD bit1=GPO2OD bit2=GPO3OD bit3=GPO4OD bit4=GPO5OD bit5=GPO6OD
  bit6=GPIO1FE bit7=SPI3W
- Table 79: OD=0,C=1 → push-pull, driven to VDD. OD=0,C=0 → push-pull, driven to GND.

**Not yet flashed/verified on hardware as of this writing** (edit just committed to the
device). Next capture should show `RDCFGA before/after` byte3/4 matching the GPO2-only
mask above, and — the interesting new result — VB2 should show a real, changing value for
the first time (or, if it doesn't, that would newly implicate something other than "ADI2
was never sent," since this analysis has now converged from three independent sources:
the board's own netlist, the reference schematic, and the command table).

## Open finding: reproducible "device reset" ~0.45–0.65s after GPO2/Q3 engages (Likely, not Certain — needs a hardware-side check)

Across the two logs captured with the (GPO2-only) CFGA fix in place
(`packmon_20260911_165934.log`, `packmon_20260911_171704.log`), the exact same sequence
happens every time: 2-3 real, PEC-valid, changing I1/VB1 samples immediately after the
CFGA write, then — reproducibly at t≈0.65-0.86s from boot, i.e. ~0.45-0.65s after the first
real post-fix sample — every subsequent read for the rest of the ~10s capture returns the
identical frame `RAW RDI: FF FF 03 FF FF 03|02 4B`, `RAW RDVB: FF FF FF 7F FF 7F|02 11`,
flagged by the sketch as `CCNT=0 <<< DEVICE RESET`, and it never recovers for the rest of
either run. This freeze is absent entirely from `packmon_20260911_155521.log`, captured
*before* the CFGA fix existed — so it correlates specifically with GPO2/Q3 turning on, not
with elapsed time or ADI1 alone.

**Important nuance (Likely, worth checking before trusting the "reset" label):** that exact
frozen byte pattern (`FF FF 03 FF FF 03|02 4B`) is bit-for-bit identical to the frames
printed by `spiModeSweep()`/the MISO diagnostic *before any real communication has
happened* — i.e. the canonical "isoSPI link silent, null reply" signature, not necessarily
a distinct "chip register reset" signature. `CCNT=0` is derived mathematically from byte6
of that same frozen frame (`(0x02>>2)&0x3F = 0`), so it may not be independent evidence of
an internal ADBMS2950B reset — it could equally be the isoSPI link going silent again and
staying silent, which `wakeupIdle()` normally recovers from on every call but evidently
isn't recovering from here. Recommend distinguishing these two explanations before
designing a fix around either one:

1. Read the STAT/COMM or reset-latch bit the datasheet defines for an actual internal
   reset event, rather than relying solely on CCNT, to confirm whether the chip itself
   reset.
2. Try power-cycling only the isoSPI/Arduino side (not the ADBMS2950B) after the freeze —
   if communication resumes without re-powering the board, the fault is link-side.
3. Given it's reproducible ~0.5s after Q3/Q2 engage HV1's chains, worth trying the same
   test with HV1 *unpowered* (0V) to see if the CFGA write itself (independent of any real
   HV1 current) still causes the freeze — that would point at the WRCFGA transaction or
   the switch-over itself rather than anything specific to 12V being present. The sketch's
   `CFGA_BISECT_WRITEBACK_ONLY` flag (write CFGA back byte-for-byte unchanged, no GPO bits
   touched) is built for exactly this kind of isolation and hasn't been tried yet.

**Update 2026-09-11 17:10 — bisect run (Certain):** `CFGA_BISECT_WRITEBACK_ONLY = true`
(read CFGA, write the identical bytes back, no GPO bits changed) ran 46 frames with CCNT
holding steady at 4 and **no freeze** (`packmon_20260911_171035.log`). Re-enabling the
GPO2-only edit (`GPO2OD 1→0`) reproduced the freeze at t=0.655s
(`packmon_20260911_171704.log`). So the WRCFGA transaction, its write PEC, and writing back
the read-only REFUP bit are all ruled out; the trigger is specifically GPO2 leaving
open-drain high-Z and driving HV1_EN push-pull.

**Correction to the "link silent" nuance above (Certain):** the frozen frame is *not* the
link-silent signature. A silent isoSPI link reads all-FF on all 8 bytes *with DPEC FAIL*
(see every pre-link log). The frozen frame has a **valid DPEC** and contains exactly the
Table 43 reset codes (I1/I2 = `0x03FFFF`, VB1/VB2 = `0x7FFF`) — that is a live ADBMS2950B
answering with post-reset register contents. CCNT=0 is therefore consistent with a genuine
chip reset/brownout, and the next check is electrical: meter/scope VREG (pin 42) and VDD
(pin 40) through the ~0.65s event, looking for a dip below the 4.325V UV / 4.1V POR levels.

Still open: the cause of the reset, and why VB1 reads ~0.70V with 12V on HV1 when the
netlist divider predicts ~30mV (see reference-code section below).

## Reference code cross-check: ManchesterStingerMotorsports/g474-bms (2026-09-13)

STM32G474 BMS firmware driving ADBMS2950 ("AD29"/"master") + ADBMS6830 over isoSPI.
Relevant files: `Core/custom_lib/src/bms_cmdlist.c`, `bms_libWrapper.c`, `bms_utility.c`,
`bms_mcuWrapper.c`, `inc/bms_datatypes.h`. Findings against this project:

**Agrees with us (independent confirmation):**
- Command codes identical: RDI `00 04`, RDVB `00 06`, RDCFGA `00 02`, WRCFGA `00 01`;
  also gives RDSID `00 2C`, SRST `00 27`, RSTCC `00 2E`, SNAP `00 2D`, UNSNAP `00 2F`,
  RDIACC `00 44`, RDVBACC `00 46`, RDSTAT `00 34`, RDFLAG `00 32`, CLRI `07 11`.
- Post-reset CFGA recorded in their code as `00 00 00 3F 3F 11` — byte-identical to ours.
- `ad29_cfa_t` bitfield layout matches Table 69 (byte3 bit0/1 = GPO1C/GPO2C, byte4 bit0/1 =
  GPO1OD/GPO2OD, byte5 = ACCI/COMMBK/REFUP/SNAPST/VB1MUX/VB2MUX).
- RDI/RDVB byte offsets and little-endian decode identical (VB1 at bytes 2-3, VB2 at 4-5).
- Table-driven PEC15/PEC10 with seed 16, CCNT folded into read PEC, 0 for writes.
- They also drive GPO2 push-pull high (`gpo2c=1, gpo2od=0`) to enable pack-voltage
  measurement "(Refer Schematic)" — plus GPO1, which on *our* netlist is Q2/HV2 and is
  deliberately left alone.

**Directly reusable:**
- **Divider gain.** They scale `VB1 × 100µV × 396.604395604`. 1/396.6044 = 9.1k/(3×1.2M+9.1k)
  = 0.0025214 — exactly our R60/R61/R62 (1.2MΩ) + R63 (9.1kΩ) chain. So
  `DIVIDER_GAIN_G = 0.0025214` for HV1, backed by both our netlist and their working code.
  Their VB2 factor (×751) reflects a different VB2 network on their board; on ours VB2 taps
  the same Q3 source node (R64), so the same 396.604 applies with the −85µV LSB.
- **SRST at boot** (`00 27`) followed by a wake and **RDSID comms check** before any config
  — gives a known register state and CCNT on every Arduino reset (our CCNT currently
  carries over between sketch restarts, e.g. the unexplained CCNT=4 in the bisect run).

**Differs from us (neither is wrong):**
- SPI Mode 0 (CPOL=0/CPHA=1EDGE). Our sweep validated Modes 0 and 3.
- Wake pulse: CS low 1ms / high 1ms per IC (`WAKEUP_DELAY 1 /// 1ms for 2950`), and a
  keep-alive that toggles CS every 1ms during waits. Ours is 20µs low + 300µs settle before
  every command. Theirs is far more conservative; worth adopting if link reliability is
  ever in doubt.
- ADI1 sent as `02 E4` (OPT=0b1000, continuous) vs our `02 F0` (OPT=0b1100) — both valid
  continuous non-diagnostic codes per Table 41.
- Current sign: `I1 / −1e6`, `I2 / +1e6` — both flipped vs the datasheet convention, i.e.
  their shunt is oriented the other way. Set our sign empirically on the bench.
- No SNAP/UNSNAP; I and V are read in separate transactions.

**Cautions — do not copy blindly:**
- Latent bug: `bms_resetConfig()` copies the AD29 defaults into `cfa_Rx`, not `cfa_Tx`, so
  the CFGA they actually *write* is all-zero except GPO1C/GPO2C — i.e. GPO3-6 push-pull LOW
  and ACCI=0. Our read-modify-write approach is safer.
- The 2950 path is **not** proven stable by this repo: `TOTAL_AD29` was toggled 1↔0 across
  2025-06/07 and is **0 in the final competition commit** (`919a8a8`, 2025-10-11, "removed
  master"), which also went from 1 to 7 AD68s. No commit message explains why the 2950 was
  dropped, so it neither confirms nor rules out a GPO2-related reset like ours.
- No evidence anywhere in the repo of the post-GPO2 reset we see, but also no CCNT checking
  (`// TODO: Add command counter fault checker`), so a reset there could have gone unnoticed.

## Bring-up log 2026-09-13 11:20 — `packmon_20260913_112010.log` (Certain, from the log)

Sketch state flashed: GPO2-only CFGA edit, `ADI1` + new `ADI2`, `DIVIDER_GAIN_G = 0.0025214`,
`wakeupIdleLong()` retired, `CFGA_BISECT_WRITEBACK_ONLY = false`. Compiles 8508 B flash /
1083 B RAM. All 5 PEC15 self-tests pass, including ADI2 `01 F8` → `0x98C0` (independently
re-verified; `0x1F8` also matches the ADI2 bit template with OPT=0b1100).

- **At boot the chip is already in its reset state** — the SPI mode sweep returns
  `FF FF 03 FF FF 03|02 4B` (valid DPEC, Table 43 reset codes, CCNT=0) in MODE0 and MODE3,
  i.e. the previous run's reset persists across Arduino restarts. MODE1/MODE2 all-FF as before.
- CFGA before `00 00 00 3F 3F 11` → after `00 00 00 3F 3D 11`, DPEC OK — GPO2OD cleared only.
- **VB2 and I2 are live for the first time.** 6 frames with CCNT=3 (WRCFGA + ADI1 + ADI2):
  VB1 raw 529–539 (node 52.9–53.9 mV → 20.98–21.38 V with g=0.0025214, ±1%);
  VB2 raw −110…−130 (node +9.4…+11.1 mV → 3.71–4.38 V, ±8%). I1/I2 noisy (no shunt fitted).
- **Reset still occurs**, now at t=1.504 s (~1.3 s after the CFGA write, vs 0.44–0.87 s in
  earlier logs), then 63 frames of CCNT=0 reset codes to the end of the 15 s capture. ADI2
  did not prevent it.

**Corrections from this session (Certain unless marked):**
1. *VB2 is not a copy of VB1 on this board* — retracting the reference-code section's
   "same 396.604 applies to VB2" and the "GPO2 alone covers both ADC channels" framing.
   Netlist: VBAT2 = R64 (1k → Q3 source) **and** R57 (1k → `NetQ2_2`, Q2's source node).
   `NetQ2_2` also has R55 12k → GND and R56 10k → net `V1` (U1-48, J4-2), and Q2's drain
   goes through R54 1M to the HV2 chain. So VBAT2 sits between the HV1/Q3 node and a
   V1/HV2-derived node; a VB1≠VB2 reading is expected by design, not a fault, and VB2 needs
   its own transfer function (cf. the reference repo's separate ×751 factor for VB2).
   The extra R57/R55 path to GND also slightly loads Q3's source node, so HV1's effective g
   is not exactly 0.0025214 — calibrate against a known input.
2. *ADI1 RD bit* — the "Command codes" section above states as Certain that RD does not
   start I2ADC/VB2ADC. Table 41 (p.34) reads: "RD — Redundancy Enable. 0: Start
   I1ADC/VB1ADC only. 1: Start I1ADC/VB1ADC and I2ADC/VB2ADC synchronously", and the body
   text says the same. So ADI1 with RD=1 *would* have started channel 2 synchronously.
   Sending ADI2 separately is also valid (it aligns to the next I1 accumulation cycle), so no
   firmware change is needed — but the claim should be downgraded.
3. *Reference repo characterisation* — the sketch comment on `wakeupIdleLong()` calls
   g474-bms's 2950 path "disabled/never hardware-validated". Its history shows the 2950 was
   tested (2024-11-23 "Tested SID with 2950 and 6830", 2025-02-03 "added very basic master
   voltage measurement") and enabled through 2025-07; it was only removed in the final
   competition commit. "Not proven stable" is accurate; "never validated" is not.

## Board rework 2026-09-13 — R113, R79, R56, R64, R77 removed (Certain, `packmon_20260913_113945.log`)

What each removal does per BMSpackmonitor.NET: **R113** (1k HV1_EN→VDD pull-up; Q3 now
controlled by GPO2 alone, R66 330k holds it off when GPO2 is high-Z), **R64** (1k Q3
source→VBAT2; VB2 no longer tied to HV1), **R56** (10k `NetQ2_2`→`V1`/U1-48/J4-2),
**R79** (100k pulldown on `NetR70_1` = R70 1.2M / R71 4.3k / R72 1k tap), **R77** (100k
pulldown on `NetR75_1` = R75 1.2M / R76 4.3k / R78 1k tap).

Result, same firmware as the 11:20 log, live frames only (CCNT=3):

| Log | VB1 node | VB2 node | First reset |
|---|---|---|---|
| 112010 (before rework) | 53.42 mV (sd 0.33) | 10.16 mV (sd 0.68) | t = 1.512 s |
| 113945 (after rework)  | 51.77 mV (sd 0.49) | 7.88 mV (sd 0.99)  | t = 1.513 s |

- **Reset unchanged** — same 6 live frames, then CCNT=0 reset codes, first reset within 1 ms
  of the pre-rework run. So R113/R41's HV1_EN bias path, the R64/R56 VBAT2 legs and the
  R77/R79 tap pulldowns are all ruled out as the trigger.
- **VB1 −3%** (HV1 still reaches VBAT1 via R65; small change consistent with R64's load on
  Q3's source node being gone).
- **VB2 only −22%, not ~0** despite R64 removed. VBAT2 now connects only via R57 1k →
  `NetQ2_2` (R55 12k → GND, Q2 source; Q2 gate held off by R59 330k with GPO1 high-Z). The
  remaining ~8 mV is therefore not coming from HV1 — candidates are Q2 off-state leakage from
  the 12 V also applied to HV2 (through R54 1M), or ADC offset on a 12k-terminated input.
  Test: remove 12 V from HV2/HV3 and re-read VB2.
- Housekeeping: the boot-time MODE2 sweep frame `FF FF 81 FF FF 81|81 25` is the reset frame
  sampled one bit late (0x03→0x81, 0x4B→0x25), a wrong-edge artifact, not a fault.

**Timing observation (Likely):** both 09-13 logs reset after exactly 6 good frames at
~1.51 s, whereas the 09-11 logs (without ADI2) reset at 0.44–0.87 s. The datasheet defines
no watchdog/sleep timeout — the part "remains in the MEASURE state until power is removed or
the SRST command is sent" — so only POR or SRST can produce CCNT=0. Next firmware-side check:
read the FLAG/STAT register (`RDFLAG` 00 32, `RDSTAT` 00 34) after the event and decode its
`RESET` / `VDE` / `VDEL` / `SPIFLT` / `THSD` bits to distinguish a VREG/VDIG brownout POR from
anything else, alongside the VREG (pin 42) / VDD (pin 40) scope check.

## GPO → MOSFET → HV channel map (Certain — confirmed by Prabha 2026-09-13 and re-traced in BMSpackmonitor.NET)

| GPO (U1 pin) | Gate path | MOSFET | Drain reaches | Source reaches | Function |
|---|---|---|---|---|---|
| GPO1 (U1-32) | R58 10k, R59 330k to GND | **Q2** | R54…R50 → **HVISO** | `NetQ2_2` → R57 1k → **VBAT2** (R55 12k → GND) | ISO_EN: HVISO onto VB2 |
| GPO2 (U1-33) | R41 1k → HV1_EN → R67 10k (R66 330k to GND; R113 removed) | **Q3** | R62/R61/R60 → **HV1** | `NetQ3_2` → R65 1k → **VBAT1** (R63 9.1k → GND; R64 to VBAT2 removed) | HV1_EN: HV1 onto VB1 |
| GPO3 (U1-34) | R46 10k, R47 330k to GND | **Q1** | R44/R43/R42 → **HV1** and R45/R48/R49 → **HVISO** | **GND** | ISO_SW: grounds the HV1/HVISO chain junction (isolation-resistance test) |

Note these are the ADBMS2950B **GPO** pins, not GPIO1–4 (which are separate pins; GPIO3/GPIO4
carry the 24LC02 EEPROM I2C bus). Functionally this matches the EVAL-ADBMS2950-BASIC naming
(GPO1=ISO_EN, GPO2=HV1_EN, GPO3=ISO_SW). **No Q1/Q2/Q3 path reaches the HV2 or HV3
terminals** — their chains (R68…, R73…) go elsewhere, so 12 V on HV2/HV3 is not muxed onto
VBAT1/VBAT2 by these switches.

Consequence for the residual VB2 reading (~8 mV after the rework): with GPO1 high-Z, Q2 is
held off by R59, so VB2 can only see HVISO through Q2's off-state leakage. HVISO is not
driven directly, but it is not floating either: HV1's 12 V reaches it through R42–R44 → Q1
drain node → R45/R48/R49. So HV1 → HVISO leakage through an off Q2 into R55 12k is a
plausible source. Test: short HVISO to J3-1/J4-1 (SGND) and re-read VB2; it should drop
toward the ADC offset.

## HV1-only test 2026-09-13 11:52 / 11:53 — common-mode offset on both VBAT inputs (Certain from data; cause Likely)

12 V now on **HV1 only** (HV2/HV3 disconnected), post-rework board, same firmware.
Logs `packmon_20260913_115205.log` and `packmon_20260913_115305.log`. Pin voltages vs SGND
from live frames (VB1 = raw×100µV, VB2 = −raw×85µV):

| Log | VB1 (mV) | VB2 (mV) | VB1 − VB2 (mV) | Reset |
|---|---|---|---|---|
| 115205 | 51.6, 27.6, 31.9, 30.8, 46.3, 51.6 | 7.9, −17.9, −15.1, −17.4, 0.8, 6.8 | 43.7–48.2 (mean 45.8, sd 1.5) | 1.514 s, after 6 frames |
| 115305 | 22.8, 20.5, 6.8, 8.1, 8.4 | −23.8, −27.5, −41.8, −41.1, −40.5 | 46.6–49.2 (mean 48.3, sd 0.9) | 1.302 s, after 5 frames |

- **VB1 and VB2 move together by the same amount** (VB1 sd 7–10 mV, spanning 6.8→51.6 mV),
  while **their difference is steady to ~1 mV**. That is a common-mode shift between the
  divider/input-network ground (R63, R55 → GND) and the ADC's SGND reference, not a change in
  HV1. Single-ended VB1 therefore cannot be trusted on this bench setup. This also explains the
  earlier "VB1 ≈ 53 mV vs 30 mV predicted" discrepancy: the earlier logs happened to sit at a
  high offset; the lowest single-ended readings here (~28–31 mV) bracket the predicted
  12 V × 0.0025214 = 30.3 mV.
- VB2 reached −41.8 mV (below SGND) — inside the −0.1 V input limit but worth watching.
- **Correction:** the "reset after exactly 6 frames at ~1.51 s" observation was not a fixed
  timer — this run reset at 1.302 s after 5 frames. Timing varies run to run.
- Correction: the earlier "12 V on HV2 leaking through Q2" candidate for VB2's residual does
  not apply to these runs (HV2 unpowered), and VB2 now simply tracks the same common-mode shift.
- Unexplained: VB1−VB2 ≈ 46–48 mV. With R64 removed VBAT2 should sit near board ground
  (R57 → `NetQ2_2` → R55 12k → GND, Q2 off), so the difference should be ≈ the HV1 node
  ≈ 30 mV. Either HV1 is actually ~18–19 V, the VB2 path has an offset, or the ground the
  divider returns to is not the same potential as VBAT2's. Needs DMM readings.

**Checks requested (hardware):** (1) confirm the 12 V supply's return is bonded to J3-1 or
J4-1 (SGND/GND), not J1/LGND, and not floating; (2) DMM, all vs U1 SGND pin 46: HV1 terminal,
VBAT1 pin 12, VBAT2 pin 14, and the R63 ground end.

**Firmware option (not yet applied):** CFGA byte 5 bit 6 = `VB1MUX` (Table 69; matches
g474-bms `ad29_cfa_t`). `VB1MUX=1` makes VB1ADC measure **VBAT1 vs VBAT2** instead of vs SGND,
rejecting the common-mode shift; it latches on the next `ADI1`, so it must be written before
`ADI1` is sent (as `configureGpoForHv1()` already is). That turns the steady VB1−VB2 difference
into the primary reading — but only meaningful once VBAT2's reference point is understood.

## Bench supply topology — LV and HV sides share ONE supply (reported by Prabha 2026-09-13)

Power path traced from BMSpackmonitor.NET:
`J1-1 LVCC → FB4 → Q4 (SI2301 P-FET) → LDOIN → U3 ADP7142 5V [LGND] → U4 ADuM6020 VDDP →
isolated VISO (C45) → FB1 → VREG (C46 10µF; J2-1, J3-14) → FB6 → VREGF → U1-42` and
`VREG → FB3 → VDD (J2-4) → U1-40`; `U4 GNDISO → FB2 → GND` (J2-2, J2-5, J3-1, J4-1; this
board ties GND/SGND/RGND into one net). So the ADBMS2950B's entire supply and ground are on the
**isolated** side of U4, and J1 (LVCC/LGND) is the non-isolated input side.

Feeding HV1 and J1 from the same bench supply (Likely — the most plausible single cause of both
the common-mode VBAT wander and possibly the reset):
- If the supply's negative goes **only to J1-2 (LGND)**, the HV1 divider's bottom (R63 → GND) has
  no DC return to the supply. The HV1 node then floats relative to SGND, set by U4's barrier
  capacitance and switching, which matches VB1/VB2 moving together by tens of mV while their
  difference stays steady.
- If the negative goes to **both J1-2 and J4-1**, LGND and GND are shorted externally, bypassing
  U4's isolation. U4's switching common-mode current then circulates through the bench wiring
  loop, causing ground bounce on SGND, which could also disturb VISO/VREG.
- Recommended bench setup: **two independent supplies**. HV1 from its own isolated source (a
  9V/12V battery is plenty; HV1 draws ≈ 12V / 3.6MΩ ≈ 3.3 µA) with its return **only** on
  J4-1/J3-1; LV side on J1-1/J1-2 from a separate supply. Before powering, confirm J1-2 ↔ J4-1
  reads open.

**Netlist observation, input protection (Certain from netlist, not checked on the board):**
Q4's gate net contains only C40 (100nF to LGND) and no DC bias. D5 (6.2V zener) runs
`LDOIN → D5 → R80 10k → LGND`, not across Q4's gate-source as a typical reverse-polarity P-FET
circuit would. As drawn, Q4 likely never enhances fully, so load current flows through its body
diode (~0.6V drop). Not blocking: 12V on LVCC is safe (D5 ≈ 0.58 mA; ADP7142 VIN up to 40V).
Worth checking against the physical layout.

## Separate HV1 supply test 2026-09-13 12:24 — `packmon_20260913_122414.log` (Certain from data)

Prabha moved HV1 onto a second, separate supply (LV side still on the original supply).
Same firmware; CFGA before `3F 3F` → after `3F 3D`, DPEC OK.

| t (s) | VB1 (mV) | VB2 (mV) | VB1−VB2 |
|---|---|---|---|
| 0.238–2.150 (10 live frames, CCNT=3) | −8.1 typ (excursions to −22.6) | −8.2 typ (to −23.7) | **0.3 mean, sd 0.8** |

- **VB1 now equals VB2.** With R64 removed, VBAT2 has no path to HV1, so VB1 ≈ VB2 means the HV1
  signal is **not reaching VBAT1 at all** (expected ≈ +30 mV). The previous runs' steady ~46 mV
  VB1−VB2 difference was therefore the HV1 signal; it has disappeared with the supply change.
- Most likely cause (Likely): the new HV1 supply's negative is not connected to the board's
  GND (J4-1/J3-1). A floating supply with only + on HV1 has no DC return, so no current flows in
  R60–R62/R63 and the Q3-source node sits at ground. Other candidates: HV1 supply output off, or
  Q3 not conducting.
- Both inputs sit ~−8 mV below SGND with brief common dips to ~−23 mV — the remaining
  common-mode/offset component with no HV1 signal present.
- **Reset still occurs**, but later: first reset t=2.364 s after 10 live frames (vs 1.30–1.51 s
  after 5–6 frames with the shared supply). Changing the supply arrangement moved the timing,
  which supports a supply/ground-related cause over anything in firmware.

## Working test-rig driver cross-check: `Packmonitor/adbms/` (2026-09-13)

Four files from the team's working test-rig firmware (simtestlab, Infineon XMC/DAVE, RTOS):
`adbms2950_cmd_list.c`, `adbms2950_lib_wrapper.c`, `adbms2950_measurement.c`,
`adbms2950_utils.c`. This is the strongest reference so far: code that is **working on our rig**,
rather than a third-party repo. (Assumed to run on this same Packmonitor board design — confirm.)

**Init sequence (`adbms2950_Init`)** — differs from our sketch in almost every step:
1. `SRST` (00 27) — soft reset first, so every boot starts from known registers and CCNT=0.
2. Write a **complete fixed CFGA** (no read-modify-write): `bms_resetConfig()` →
   `0x30073200014` → bytes 0..5 = `14 00 20 73 00 03`. Decoded with Table 69:
   - byte0 `0x14`: VS2=01, VS3=1 (V-ADC input selects), OCEN=0
   - byte2 `0x20`: SOAK=001
   - **byte3 `0x73`: GPO1C=1, GPO2C=1, GPO3C=0, GPO4C=0, GPO5C=1, GPO6C=11**
   - **byte4 `0x00`: all GPOxOD=0 → push-pull.** So GPO1 HIGH (Q2 on, HVISO→VBAT2),
     **GPO2 HIGH (Q3 on, HV1→VBAT1)**, GPO3 LOW (Q1 off), GPO4 LOW, GPO5 HIGH.
   - byte5 `0x03`: ACCI=3 (ACCN=16), VB1MUX=VB2MUX=0
3. Write CFGB `0xF00100000000` → `00 00 00 00 01 F0`; read back CFGA and CFGB.
4. `ADI1` **02 E0** + `ADI2` **01 E8** (OPT=0b1000, continuous; we use 02 F0 / 01 F8, OPT=0b1100
   — both listed as "Continuous measurement" in Table 41).
5. `ADCV` 02 60 (= ADI1 with OPT=0b0000, single-shot) and `ADV` 04 39 (V-ADC channels 0–8).

**Cyclic measurement (`adbmsPackMeasurement`, 5 ms RTOS task):** `UNMUTE` (00 29) as a wake
frame → `ADCV` 02 60 → `ADV` 04 39 → reads RDXA, RDVB, RDI, RDV1A–RDV1D, RDV2C, RDV2D → ADG728
mux via WRCOMM/STCOMM/RDCOMM. **The link is exercised every 5 ms — it never idles past tIDLE.**
Our sketch idles 200 ms between reads and relies on a 20 µs CS wake pulse.

**Conversions (agree with ours):** VB1 = raw×100µV×(3.6MΩ+9.1kΩ)/9.1kΩ; VB2 = raw×(−85µV)×same
ratio (implies R64 fitted on the rig board, VBAT2 also on the HV1 node); I1 = raw×1µV/Rsense,
I2 = −raw×1µV/Rsense; **reset/clear sentinels rejected** (I: 0x03FFFF/0xFC0000, VB/V:
0x7FFF/0x8000); PEC failures mark values invalid. Also reads VREF1P25 (×100µV), TMP1
(raw/61.8−250) and **VREG (×240µV) from RDXA** — a firmware-side VREG monitor (only valid if
the AUX ADC is running; `ADX` is commented out in the rig code). V2/V3 (fuse/link) use a
VREF1P25-biased divider (R71/R76 4.3k → VREF1P25 on our netlist); V4/V5 HVISO ±
use (4.5MΩ+12kΩ)/12kΩ.

**Implications for our reset investigation (Likely):** the rig drives GPO2 push-pull HIGH (and
GPO1 too) without resetting the chip. So "GPO2 high ⇒ reset" is not inherent to the part or this
board design. The differences that remain: (a) no SRST at our boot, (b) our read-modify-write vs
their full fixed CFGA write, (c) no CFGB write, (d) our 200 ms idle gaps vs their continuous
5 ms activity, (e) our bench supply/grounding arrangement (see sections above), (f) the R113/
R64/R56/R77/R79 rework on our board.

**GPO4/5/6 on this board** go only to J3-4/J3-3/J3-2 with 3.3k pull-ups to VREG (R31/R30/R29) —
no on-board load, so the rig's GPO5-high / GPO6C=0b11 settings are irrelevant here. (Datasheet:
GPO6C=0b10 = 200 kHz clock output; 0b11 is not listed.) U5 (74HC2G14) is a self-running RC
Schmitt oscillator (R81 10k / C50 470pF) with the D3/D4 BAS70-04 charge pump — not driven by any GPO.

**Open:** VB1 node reads ~53 mV with (presumably) 12 V on HV1 vs ~30 mV predicted — ~1.76×,
much closer than the earlier ~0.70 V readings; confirm what voltage is actually on HV1/HV2/V1
for this capture. Reset cause still needs the VREG (pin 42) / VDD (pin 40) measurement.

## Addendum to the g474-bms cross-check (2026-09-13, second pass)

Independently re-checked the same repo (cloned directly, not just browsed) before seeing
the section above already existed — reports converge, so recording only what's additional
or worth reconciling:

- **ADI1 second byte, reconciled.** This doc's cross-check above gives their value as
  `02 E4` (OPT=0b1000); tracing their code, that's their `ADCV_default` struct fully
  decoded, built by explicitly reusing the ADBMS6830's `ADCV_t` option-bit layout under an
  own-admitted, never-independently-verified "ADI1 = ADCV" comment — not a re-read of the
  2950's own ADI1 option table, and on a path that's never run on real hardware
  (`TOTAL_AD29=0` in the current HEAD). So `02 E4` vs. our 400-DPI-verified `02 F0` is a
  difference in OPT bits between two continuous/non-diagnostic variants, not a red flag
  against ours — noted here so nobody spends time reconciling it further.
- **No ADI2 opcode exists anywhere in the repo.** Their own mental-model comment reads
  `ADI1 = ADCV`, `ADI2 = ADSV` (agreeing that these are two distinct commands, not one
  RD-selected command — supports our top-level ADI1/ADI2 finding structurally), but the
  code comment where they'd resolve "what does 2950's ADI1 RD bit actually do" is left
  **blank**, and no `ADI2`-equivalent command is ever built or sent. They hit the identical
  fork in the datasheet we did and punted rather than resolving it a different way — this
  neither confirms nor refutes our specific `ADI2 = 0x01,0xF8` derivation, it just means a
  second team independently flagged the same ambiguity without answering it.
- **VB1/VB2 LSB asymmetry, confirmed as intentional (not a copy-paste artifact).** Their
  code uses `+0.000100` for VB1 and `-0.000085` for VB2 — the identical 100µV/−85µV
  asymmetry already implemented in our `readPackVoltage()`. Good independent confirmation
  our transfer function reading of Table 43 was right.
- **Our `sext24()` bit-23 sign-extension is correct.** Their git history has a fixed
  off-by-one (originally testing bit 24 instead of bit 23 for the 24-bit I1/I2 sign bit);
  checked ours (`v & 0x800000`) against the same mistake — already correct.
- **Ruled out (Certain, checked directly against BMSpackmonitor.NET before writing this
  down):** a slow-RC-settling explanation for "VB1 reads ~0.70V when the divider predicts
  ~30mV" (still open, per the "Still open" note above this section). There is no capacitor
  anywhere on the HV1 -> R60 -> R61 -> R62 -> Q3(drain) chain or on Q3's source node beyond
  what's already in the transfer-function math (C25/C26, each fed through a fast 1kΩ series
  resistor -> ~100us settle, not slow). So a multi-hundred-ms settling artifact from a
  hidden filter cap is not the explanation — don't spend time on that lead.
- **Firmware changes made this pass (committed 2026-09-13):**
  - `DIVIDER_GAIN_G` set to **0.0025214** (was still the 1.0 placeholder) — the value this
    doc's "Directly reusable" section above already derived and cross-checked against
    g474-bms's independent `x396.604395604` factor (1/396.604395604 = 0.0025214). VB1's
    absolute-voltage output should now be physically meaningful (still pending a fresh
    hardware capture to confirm).
  - The `wakeupIdleLong()` experiment (added 2026-09-11, see the "Open finding" section's
    "New experimental mitigation" note) has been **retired** — called out as superseded by
    the bisect-test + valid-DPEC-on-reset-codes finding already recorded above, which shows
    this is a real chip reset, not a link-timing issue a longer wake pulse could fix. The
    function is left defined but no longer invoked from `setup()`, so the next capture
    isn't muddied by an irrelevant variable.

**Still genuinely open, no new lead from this pass:** why VB1's raw reading (~0.70V) is
~23x the passive-divider prediction (~30mV) at 12V on HV1, and the root cause of the
reset/brownout itself. Both need the electrical check already recommended above (scope/
meter on VREG pin 42 and VDD pin 40 through the ~0.65s event) — worth doing on the SAME
capture, since if VDD/VREG genuinely dips there, that would plausibly also disturb the
VBAT1 divider math (e.g. if REFUP/VREF1P25 isn't fully stable yet), giving one electrical
root cause for both open questions rather than two unrelated ones.

**Note (written after this Addendum, chronologically — see "Bring-up log 2026-09-13 11:20"
above, which appears earlier in the file but was captured/analyzed later in the day):** the
~23x figure above is superseded by that section's own numbers — the first real post-fix
capture shows VB1's raw node voltage (~53 mV) is only ~1.76x the ~30 mV prediction, much
closer, though still unresolved and still pending confirmation of what voltage was actually
on HV1 for that capture. Keeping this old figure here rather than editing it, since the two
were computed under different firmware states (pre- vs post-`ADI2`/CFGA-mask confirmation)
and it's useful to see how the discrepancy shrank as fixes landed.

## Rig-sequence port + A/B test (2026-09-13 14:22–14:27) — reset is NOT a firmware-sequence issue

`adbms2950b_read/adbms2950b_read.ino` was restructured to follow the working rig driver
(`Packmonitor/adbms/`). Old sketch backed up as `adbms2950b_read_pre_rig_20260913.ino.bak`.

New sketch: pre-SRST RDCFGA (diagnostic) → SRST 00 27 → WRCFGA `14 00 20 73 00 03` (full rig
value; `RIG_GPO1_HIGH` switch → `...72...` for GPO1 low) → WRCFGB `00 00 00 00 01 F0` →
RDCFGA/RDCFGB verify → ADI1 02 E0 → ADI2 01 E8 → poll every 5 ms: UNMUTE 00 29, RDVB, RDI.
Reset/clear sentinels → NaN, PEC gates values, CCNT tracker + "LINK UP / LINK SILENT (all-FF)"
transition log, serial output decimated to 200 ms (logger format unchanged). Wake pulse only
when the link has been idle ≥3 ms. PEC15 re-implemented (shift form) and checked against the
rig's hard-coded frames (RDI 07C2, RDVB 9A94, STCOMM B9E4, RDFLAG C678); PEC10 shift form
matched the old datasheet bit-serial version on 20 000 random vectors.
`RIG_SEND_ADCV_ADV` (rig's 02 60 / 04 39) is off by default; `AUTO_REINIT_ON_RESET` off.

| Log | Firmware | Result |
|---|---|---|
| `packmon_20260913_142212` | rig sketch v1 | Link silent from boot (init never landed) until 3.4 s; then POR-default CFGA `00 00 00 3F 3F 11`, CCNT=0; flapping; silent from 13.1 s. No GPO was ever driven in this run. |
| `packmon_20260913_142521` | **old** read-modify-write sketch (A/B) | Talks at boot (CFGA RMW OK, CCNT=3, live data), **all-FF at 0.655 s** (~0.45 s after GPO2 high), POR codes at 1.3 s, then mostly silent/flapping (63/94 rows all-FF). |
| `packmon_20260913_142655` | rig sketch v2 | pre-SRST CFGA `00 00 00 3F 3F 11` CCNT=0 (alive). Full init landed: CFGA read `14 00 20 73 00 13` (byte5 bit4 = read-only REFUP), CFGB matches, CCNT=2 as expected, ADCs running. **Link silent at t=564 ms, back at 589 ms with POR codes / CCNT=0** → reset #1. Then ~35 LINK SILENT/UP flaps over 25 s with all GPOs back in reset high-Z. |

Findings:
- **The rig init/polling sequence does not prevent the reset.** SRST, a full CFGA/CFGB write,
  rig ADI codes and 5 ms continuous traffic all landed and verified, and the chip still dropped
  ~0.5 s after the GPOs were driven. Sequence/timing differences vs the rig are ruled out.
- **New symptom, worse than earlier logs:** the chip now goes fully silent (all-FF = no isoSPI
  reply at all, i.e. chip unpowered / below POR), comes back through POR, and keeps flapping
  **even with GPO1/GPO2 back in reset high-Z** — and with both the 200 ms and 5 ms firmware.
  Earlier logs showed a single persistent reset with valid DPEC. This points at board power
  (isolated DC-DC ADuM6020 → FB1 → VREG / VDD, or the bench supply/wiring changed for the
  separate HV1 supply) rather than anything the firmware does.
- UNMUTE 00 29 does **not** increment CCNT on the ADBMS2950B (CCNT stayed 0 across ~2000).
- **Correction (Prabha, after these captures): NO voltage was connected to HV1 (or any HV
  input) for the 14:22–14:27 runs** — only the LV supply. So VB1 ≈ −8 mV at the pin is the
  expected open-input offset, not a lost HV1 signal (withdrawn: the "HV1 return not on J4-1"
  explanation for these runs). VB2 ~0x9428 with GPO1 high is a floating HVISO/Q2 node, not data.
- **Consequence for the reset:** it happens with zero HV applied, so no current flows through
  the HV1/HVISO divider chains when Q2/Q3 turn on. HV-side load / HV switching transients are
  ruled out as the trigger; the fault is on the LV power chain (J1 bench supply → LDO →
  ADuM6020 isolated DC-DC → FB1 → VREG/VDD) or a load on VDD/VREG from the GPO drive itself,
  and since the chip keeps flapping after the reset returns GPOs to high-Z, the LV chain is
  marginal on its own.
- Next step is electrical: check the J1 bench supply's voltage setting and **current limit**
  (a foldback/hiccup on ADuM6020 start-up would give exactly this flapping), then meter/scope
  J1 input, ADuM6020 input/output, VREG (C32/C33, U1-42) and VDD (J2-4) while the link flaps.

## Dropout classifier run (2026-09-13 14:45, `packmon_20260913_144536`) — dropouts are isoSPI LINK-ONLY

Bench: 40 V on HV1 (first HV applied since the 14:xx runs; none was connected 14:22–14:27).
Firmware: `DRIVE_GPOS=false` (CFGA never written, GPOs stay reset high-Z), plus a CCNT marker:
CCNT is kept non-zero (WRCFGB rewrite whenever a good frame shows CCNT=0), so on each
LINK SILENT → LINK UP transition CCNT=0 ⇒ chip reset/POR during the silence, CCNT≠0 ⇒ only the
isoSPI link dropped.

Result:
- Boot init was lost (link silent from t=0 to 4.1 s); one counted command landed → CCNT=1.
- **33 dropouts in 30 s (5 ms to 5 s long), every one classified LINK-ONLY: CCNT stayed 1
  throughout, chip never reset.** GPOs were never driven. 104/149 printed rows all-FF.
- ADCs not running (ADI1/ADI2 lost during the boot silence) → RDVB/RDI reset codes, so the
  40 V HV1 reading could not be checked in this run.

All-FF frame count per capture (old logs included):
all logs 2026-09-11 15:53 → 2026-09-13 12:24: **0 all-FF frames**;
14:22 / 14:25 (old sketch) / 14:26 / 14:45: 59 / 63 / 57 / 104.

Conclusions:
1. **Two separate faults now.** (a) The original GPO-drive-triggered real reset (CCNT→0, POR
   CFGA, valid DPEC) — still open. (b) New since 12:24–14:22: intermittent isoSPI link loss with
   the ADBMS2950B staying powered. (b) is independent of firmware (old sketch shows it too),
   of GPO state, and of HV1 voltage.
2. (b) started between the 12:24 and 14:22 captures, i.e. with the bench changes made then
   (separate supply added/removed, HV1 disconnected, rewiring). Suspects, in order: loose
   isoSPI twisted pair / connector (IPA/IMA, 6822 side IP/IM), ADBMS6822 board supply
   (VDD/VDDS) or its MSTR/PHAPOL jumper wires, Arduino↔6822 SPI jumper wires / common GND,
   ground loop between the added supply and the Arduino USB ground.
3. The earlier "board power/brownout" reading of the flapping (14:27 section above) is
   withdrawn for the flapping itself — VREG measured 5 V static, and CCNT proves the chip kept
   state. It remains the candidate for fault (a).

## HV1 = 40 V runs with GPO2 driven (2026-09-13 14:55 / 14:58)

Bench: 40 V on HV1 (Prabha), link hardware re-checked ("all ready") before 14:55.
Firmware: rig sequence, `DRIVE_GPOS=true`, `RIG_GPO1_HIGH=false` (CFGA `14 00 20 72 00 03`,
GPO2 push-pull high, GPO1/GPO3 low), init waits for a PEC-valid pre-SRST read before sending
SRST/config, CCNT marker classifier as in the 14:45 section.

`packmon_20260913_145551` (no auto re-init): init landed, VB1 = **24.0 V** scaled
(raw 0x025D → 60.5 mV at pin) vs 40 V applied (expected 100.9 mV) — ratio ≈ 0.60. VB2 5.4 V
(raw 0xFF60, floating Q2 node, not data). **Reset at t = 365 ms, classified CHIP RESET
(CCNT 4 → 0, CFGA POR `00 00 00 3F 3F 11`).** Then 24 LINK-ONLY dropouts in 30 s.

`packmon_20260913_145821` (`AUTO_REINIT_ON_RESET=true`): **184 resets in 40 s, strictly
periodic**: GPO2 written → ~140 ms normal operation → ~30 ms all-FF (chip silent) → back with
POR registers, CCNT=0 → re-init → repeat. Reset-to-reset 166–186 ms, converging to ~167 ms.
Only 4 LINK-ONLY dropouts in 40 s (vs 24–33 in the previous runs), so the link fix helped.
VB1 steady 23.9–24.35 V scaled between resets.

Findings:
- The GPO2-triggered reset is a real chip power-down/POR (≈30 ms silent, then POR codes), not
  a register-only reset and not a link problem. It is **periodic when GPO2 is re-asserted** —
  a relaxation/hiccup signature (something charges for ~140 ms after GPO2 goes high, the chip
  drops out, recovers).
- GPO2's electrical load is negligible: GPO2 → R41 1k → HV1_EN → R66 330k to GND and R67 10k
  → Q3 gate (STD4NK100Z); R113 1k to VDD is removed. ~15 µA. Q3 with 40 V on HV1 carries
  ~11 µA through R60–R62 (3×1.2M) into R63 9.1k. So neither a GPO load nor HV divider current
  can brown out VDD/VREG directly → look for a path that Q3 switching creates, e.g. HV1 supply
  return not referenced to GND (J4-1/J3-1) so Q3 closes a loop through the isolation barrier /
  LGND, or a damaged Q3. The 0.60 VB1 ratio (and the 1.76 ratio at 12 V earlier) also argue the
  HV source is not referenced as assumed.
- Timing correlates with HV: first reset 0.36–0.56 s with no HV vs ~140 ms with 40 V.
- **Netlist observation (LV input, check on the PCB):** Q4 (SI2301 PMOS, LVCC J1-1 → FB4 → D,
  S = LDOIN → ADP7142 U3) has its gate on net NetC40_2 = only C40 (100 nF to LGND) — no DC
  path. D5 (6V2 zener, cathode LDOIN) anode + R80 10k to LGND form a node (NetD5_2) with
  nothing else on it — the usual gate-bias/clamp node for a reverse-polarity PMOS, so the gate
  was probably meant to be on NetD5_2. As netlisted, Q4's gate floats on C40 and the LDO may be
  fed through Q4's body diode. Measure Q4 gate–LGND and LDOIN with power on.

## FLAG/STAT readout of the GPO2-triggered reset (2026-09-13 15:04–15:06)

Firmware additions: RDFLAG 00 32 / RDSTAT 00 34 printed before SRST and immediately after each
detected reset (before re-init); CLRFLAG 07 17 (data FF×6) after WRCFGB; RDFLAG every good 5 ms
cycle, printed on change. `AUTO_REINIT_ON_RESET=true`, GPO2 high, GPO1 low, 40 V on HV1.
Logs: `packmon_20260913_150443` (85 resets / 20 s), `packmon_20260913_150636` (38 resets / 20 s,
fewer only because FLAG printing slows the loop).

FLAG decode (Table 73, rendered page 54 — text extraction of this table is unreliable):
- **After every reset: `3F 3F 00 00 FF DB`** = byte0 VDRUV,OCMM,OC3L,OCAGD,OCAL,OC1L; byte1
  VDDUV,NOCLK,REFFLT,OCBGD,OCBL,OC2L; byte4 all set; byte5 VDEL,VDE,SPIFLT,**RESET=1**,
  **THSD=0**,TMODE,OSCFLT. Identical to the pre-SRST read at boot → this is the power-on-reset
  latch pattern. **Genuine POR, not thermal shutdown.**
- **After CLRFLAG: `20 00 00 00 00 00`** — only VDRUV (byte0 bit5) cannot be cleared.
  Expected on this board: VDD pin (U1-40) is tied to VREG via FB3 = the datasheet's "5 V only
  supply option" (pin table: "Connect to VREG for 5V only supply option"), and VDRUV is the
  DRIVE-regulator UV monitor on VDD (threshold ≈ 8 V, Table 13), so it is permanently set at
  VDD = 5 V. Benign, not the reset cause.
- **Between CLRFLAG and the dropout only bytes 2–3 change** (I2CNT/I1CNT/I1PHA counters).
  VREGUV, VREGOV, VDIGUV, VDDUV, OSCFLT, SPIFLT never set in any of the 38 cycles before the
  chip goes silent. With a 5 ms poll, a slow VREG sag through the UV window (4.325–4.425 V)
  down to POR (2.8–4.1 V) would normally be caught as VREGUV first; not seeing it means the
  supply at the chip collapses in < ~5 ms, then stays off ~30 ms (the all-FF window).
- STAT byte3/4 GPO readback changes as configured (pre `A2 83`, after config `49 A3`); STAT
  confirms nothing else.

Conclusion: the GPO2-triggered event is an abrupt loss of the chip's supply followed by POR,
repeating every ~170–230 ms while GPO2 is re-driven — hiccup-like. Firmware has now been
exhausted as a cause (rig sequence, RMW sequence, flags, timing all checked). Next is a scope on
the 5 V isolated rail (ADuM6020 VISO at C45 / FB1), VREG (C32/C33), VDD (J2-4) and GPO2 (J3-6)
triggered on the dropout — the auto-re-init firmware on the Uno makes it repeat ~5×/s. Also check
what is attached to J3 (GPO2 = J3-6, VREG = J3-14) and ohm GPO2/HV1_EN to GND and VREG with power
off (a short on the GPO2 path would load VDD/VREG and trip the ADuM6020 into hiccup).

## Bench measurements with GPO2 driven, 40 V on HV1 (2026-09-13 ~15:15, Prabha)

Board running the auto-re-init firmware (GPO2 high ~140 ms of every ~170–230 ms), DMM readings:

| Point | Reading | Expected |
|---|---|---|
| Across R63 (Q3 source node → GND) | **2.2 V** | 40 V × 0.0025214 = **0.10 V** |
| ADuM6020 VISO at C45 / FB1 | 5.0 V | 5 V |
| VREG at C32/C33 | 4.9 V | 5 V |
| VDD at J2-4 | 4.9 V | 5 V |
| GPO2 at J3-6 | 4.9 V | ≈ VDD |
| Ohms GPO2 (J3-6) → HV1_EN | 0.997 kΩ | R41 1 kΩ ✓ |
| Ohms HV1_EN → GND (power off, in circuit) | 1.26 kΩ | ≈ R66 330 kΩ if Q3 gate isolated |
| Ohms HV1_EN → VREG (power off, in circuit) | 2.5 kΩ | high |

Analysis:
- **2.2 V across R63 equals the GPO2 path driving R63 directly:** 4.9 V × R63 / (R41 + R67 + R63)
  = 4.9 × 9.1k / (1k + 10k + 9.1k) = **2.22 V**. HV1 at 40 V can only contribute ~0.1 V through
  3.6 MΩ. So Q3's gate is NOT isolated from its source node — GPO2 current (~0.24 mA) flows
  R41 → HV1_EN → R67 → Q3 → R63. Two candidate causes:
  1. **Q3 gate–source short** (STD4NK100Z has integrated gate–source Zener protection; a failed
     Zener is a common damage mode) → V(R63) = 2.22 V, gate pad = source pad voltage.
  2. **Q3 footprint/symbol pin mismatch.** Netlist symbol: Q3-1 = D (R62 HV chain), Q3-2 = S
     (R63/R64/R65), Q3-3 = G (R67). The STD4NK100Z TO-252 package leads are 1 = G, 2/tab = D,
     3 = S. If pads follow package numbering, the real source sits on R67, the drain tab on
     R63/R65 and the gate on the HV chain → GPO2 conducts through the body diode:
     V(R63) ≈ (4.9 − ~0.55) × 9.1/20.1 ≈ 1.97 V; R67-side pad ≈ 0.5 V above the R63 node.
     In that case Q3 never switches HV1 as intended.
  Discriminator: with GPO2 high, measure R67's Q3-side pad and the R63 node vs GND — equal
  ⇒ G–S short; ~0.5 V apart ⇒ body diode (pin swap). Power off: diode-test Q3 G–S both ways
  (healthy Zener-protected gate ≈ open at DMM levels).
- The low in-circuit ohms from HV1_EN (1.26 k to GND, 2.5 k to VREG) are consistent with a
  low-impedance Q3 path plus the unpowered ADBMS2950B's GPO2 pin ESD structures via R41; not
  conclusive alone.
- **Unresolved contradiction:** VBAT1 connects to the R63 node through R65 1 kΩ, and VBAT1's
  input range is up to +2.6 V vs SGND (abs max −0.3 V to VDD+0.3 V, so 2.2 V is safe), yet VB1
  reads ~60.5 mV. Either the 2.2 V was measured at a different node/state or the R65/VBAT1 path
  is not as netlisted. Need VBAT1 at C25 with GPO2 high.
- A 0.24 mA GPO2 load is far below the 10 mA GPO rating and does not by itself explain a supply
  collapse; rails read normal on a DMM. The Q3 fault is real and must be fixed regardless, and the
  quickest causality test for the reset is to **lift R67 (or R41)** and run the same firmware:
  resets stop ⇒ the reset is caused through the HV1_EN/Q3 path.

### Correction (2026-09-15): VBAT1 does follow the R63 node
The "unresolved contradiction" above is resolved: in `packmon_20260913_150636` (15:06, the run
closest to Prabha's DMM readings) VB1 read **~862–865 V scaled = 2.17–2.18 V at the VBAT1 pin**,
matching the 2.2 V measured across R63. The ~60.5 mV VB1 readings came from the earlier 14:55 /
14:58 runs. So between 14:58 and 15:06 the R63 node went from ~60 mV to ~2.2 V with GPO2 high —
consistent with Q3 changing state (e.g. its gate–source junction failing short around then) or a
bench change in that window. The R65/VBAT1 path is fine as netlisted.

## Link completely dead (2026-09-15 16:22 / 17:25)

After the 09-13 Q3/R63 measurements, on 09-15 the ADBMS2950B no longer answers at all:
- `packmon_20260915_162258` (rig sketch, unchanged since the working 09-13 15:06 build): 10 s of
  pre-SRST retries (1747) all-FF, 0/100 PEC-OK rows, no resets, link silent throughout.
- `packmon_20260915_172547` (old pre-rig diagnostic sketch): MISO HIGH in every condition, all-FF
  in all four SPI modes (MODE0/MODE3 previously returned DPEC-valid `FF FF 03 FF FF 03|02 4B`),
  0/71 PEC-OK rows.
- Prabha reports the power supply is correct.

All-FF + MISO high = the far end is silent (null isoSPI reply decodes as 1); same firmware worked
on 09-13, so this is hardware: isoSPI pair/connector, ADBMS6822 supply/MSTR/PHAPOL straps,
ADBMS2950B not powered at the chip (VREGF U1-42 via FB6) or not responding (latched / damaged
after the Q3 fault), or Arduino↔6822 wiring. The Arduino MISO input itself can be proven with the
pin-12-to-GND test (should flip the diagnostic to LOW).

### Update (2026-09-15): board answers on the working test rig
Prabha: on the working test rig (team MCU + `Packmonitor/adbms` driver) the board connects and
sends data. Assuming that is this same Packmonitor board, the ADBMS2950B, its power and its
isoSPI port are alive, so the 09-15 all-FF silence is on the Arduino side of the chain:
Arduino UNO ↔ ADBMS6822 wiring, ADBMS6822 board power/straps (MSTR→VDDS, PHAPOL), or the
isoSPI pair/connector used with the Arduino setup. Bisect by swapping parts with the rig
(its isoSPI cable/transceiver) one at a time. Still open from 09-13: Q3/HV1_EN fault
(2.2 V across R63 with GPO2 high) and the GPO2-triggered reset — worth checking whether the rig
shows the same when it drives GPO2 on this board.

## Clean run — no resets, no dropouts (2026-09-17 17:10, `packmon_20260917_171019`)

Firmware on the Uno is the rig-style sketch's final build again (banner "Rig init …", CLRFLAG +
FLAG watch; re-flashed since the 09-15 17:25 diagnostic upload — by Prabha, not from this session).
GPO2 driven push-pull high (CFGA readback `14 00 20 72 00 13`), GPO1 low, `AUTO_REINIT_ON_RESET`
on, 40 V-era bench state unknown for this run.

**20 s / 3660 cycles: 0 resets, 0 link dropouts, 0 bad PECs, 0 all-FF frames.** Both 09-13 faults
are absent in this run:
- The GPO2-triggered POR (previously every ~170–230 ms with GPO2 high) did not occur once.
- No isoSPI LINK SILENT events (previously 24–33 per 30 s), and the 09-15 total silence is gone.
- `pre-SRST CFGA` read back `14 00 20 72 00 13` with **CCNT=5** at boot, i.e. the chip still held
  the previous run's configuration — it had not POR'd since that earlier run.
- FLAG bytes 4–5 stayed `00` for the whole run (no VREGUV/VDIGUV/OSCFLT/SPIFLT), and only VDRUV
  (expected in 5 V-only supply mode) remains set after CLRFLAG.

Still visible: **VB1 steady at 832.4–832.7 V scaled = raw 0x5201 ≈ 2.099 V at the VBAT1 pin**,
i.e. the R63 node still sits at ~2.1 V with GPO2 high — the same GPO2→R41→R67→Q3→R63 injection
computed on 09-13 (4.9 V × 9.1k/20.1k = 2.22 V). So the Q3 gate-path fault (G–S short or
footprint pin swap) appears unchanged; only the reset/link symptoms went away. What changed on the
bench between 09-15 and 09-17 is not recorded — needs Prabha's note, plus whether HV1 is
currently energised (40 V would add only ~0.1 V on top of the 2.1 V injection).
