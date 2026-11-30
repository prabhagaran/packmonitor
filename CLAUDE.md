# Packmonitor — ADBMS2950B pack-monitor board bring-up

This file is auto-loaded by Claude Code as project context. It's kept in sync with a
parallel Cowork/claude.ai session (project "Packmonitor") working the same bring-up from
datasheet/netlist analysis rather than live hardware. Read the three companion docs in
this folder for full detail; this file is the current-state summary.

- `adbms2950b-pinout-power-reference.md` — pinout, power/ground pins, operating voltages,
  absolute max ratings.
- `adbms2950b-pack-voltage-measurement.md` — VBAT1/VBAT2 wiring topologies, transfer
  functions, command sequence (generic datasheet reference, not board-specific).
- `adbms2950b-arduino-interface.md` — **board-specific** findings: isoSPI requirement,
  corrected command codes, protocol details, bring-up log status, the HV1/HV2/HV3/HVISO
  connector + Q1/Q2/Q3 GPO-multiplexer trace, the EVAL-ADBMS2950-BASIC schematic
  cross-check, the CFGA bisect test, and the g474-bms reference-code cross-check. Read
  this one first.

## Where things stand (2026-09-13)

- Hardware/link: Arduino → ADBMS6822 (isoSPI transceiver) → this ADBMS2950B board, isoSPI
  hard-wired (ISOMD tied high in the netlist). SPI/isoSPI link works: PEC-valid, changing
  data on I1ADC/VB1ADC.
- Command codes RDI=0x00,0x04, RDVB=0x00,0x06, RDCFGA=0x00,0x02, WRCFGA=0x00,0x01,
  ADI1 cont=0x02,0xF0/0x03,0xF0, ADI2 cont=0x01,0xF8 — all Certain (400 DPI datasheet
  re-read, and independently cross-checked byte-for-byte against a second open-source
  ADBMS2950 codebase, github.com/ManchesterStingerMotorsports/g474-bms).
- **GPO2-only fix, settled and confirmed on hardware.** HV1's divider chain only reaches
  VBAT1 (and, partially — see correction below — VBAT2) through Q3, gated by GPO2 (net
  HV1_EN). `configureGpoForHv1()` drives GPO2 push-pull HIGH via a CFGA read-modify-write.
  GPO1 (ISO_EN) and GPO3 (ISO_SW) are deliberately left untouched.
- **VB2/I2 dead-reading, fixed and confirmed on hardware.** `setup()` now sends the separate
  `ADI2` command (0x01,0xF8) in addition to `ADI1` — VB2 is no longer stuck at the reset
  code, it shows real changing values for the first time as of the 2026-09-13 11:20 capture.
  **Correction to the earlier reasoning (downgraded from Certain, found by the other
  session's closer Table 41 re-read):** the claim that `ADI1`'s RD bit does NOT also start
  I2ADC/VB2ADC was wrong — Table 41's own text says RD=1 starts both synchronously. Sending
  `ADI2` separately is still valid and is what's flashed; no firmware change needed, just the
  justification. This is the *second* time a "Certain" claim about this command table got
  overturned by a closer read (after the RDI/RDVB misread) — treat command-table claims in
  this doc as Likely until independently re-verified, not Certain by default.
- **Divider gain, fixed and flashed.** `DIVIDER_GAIN_G` was a 1.0 placeholder; now set to
  **0.0025214** (= R63 9.1k / (R60+R61+R62 3×1.2M + R63 9.1k)), cross-checked against
  g474-bms's independently-derived `×396.604395604` factor.
- **Correction, first post-fix capture (2026-09-13 11:20, `packmon_20260913_112010.log`):
  VB1 and VB2 are NOT redundant measurements of the same node — this walks back the earlier
  "GPO2 alone covers both ADC channels" framing.** VB1 read ~21.0-21.4V, VB2 read ~3.7-4.4V
  in the same frames — a real, netlist-explained difference, not a bug: VBAT2 (U1-14) is fed
  by **both** R64 (1k, from Q3's source / the HV1 node) **and** R57 (1k, from Q2's source
  node `NetQ2_2`, which itself pulls toward GND via R55/12k and toward net `V1`/HV2 via
  R56/10k, with Q2's drain going through R54/1M to the HV2 chain). So VBAT2 is a genuine
  mix of the HV1 and HV2/V1 nodes by design, and needs its own calibration/transfer function
  — don't expect it to track VB1 even with only HV1 powered. Full trace in
  `adbms2950b-arduino-interface.md`'s "Bring-up log 2026-09-13 11:20" section (written by
  the other session — better netlist work than my first-pass guess at this, which I've
  corrected in that doc rather than left standing).
- **The "device reset" after GPO2 engages — root cause narrowed, not yet found, and its
  timing is NOT fixed.** A bisect test (`CFGA_BISECT_WRITEBACK_ONLY`) proved it's
  specifically GPO2 leaving open-drain high-Z and driving HV1_EN push-pull that triggers the
  freeze — not the WRCFGA transaction itself. The frozen frame carries a **valid DPEC** over
  the real Table 43 reset codes (not the DPEC-FAIL all-FF pattern a silent isoSPI link
  produces), so this is a genuine ADBMS2950B register reset/brownout, not a link dropout. A
  firmware experiment (`wakeupIdleLong()`) was tried and has been **retired** as addressing
  the wrong hypothesis. **New in the 2026-09-13 capture: the freeze now hit at t≈1.5s
  post-boot (~1.3s after GPO2 engages) instead of the previously-documented ~0.45-0.65s** —
  over 2x longer, same frozen frame, still never recovers (confirmed out to 15s now). The
  delay is evidently variable run-to-run, which leans slightly toward "something
  accumulating" (e.g. a slowly drooping rail) over "an instantaneous transient at the GPIO
  edge" — still needs the electrical check to actually confirm. **Next step is electrical,
  not firmware:** scope or meter VREG (pin 42) and VDD (pin 40) across the whole window from
  GPO2 engage to freeze (now known to be up to ~1.5s, don't assume it'll happen at 0.65s),
  watching for a dip below the 4.325V UV / 4.1V POR thresholds when Q3 switches on.
- **Also still open, but narrower now:** the earlier ~23x VB1-vs-predicted-30mV discrepancy
  (12V-on-HV1 framing) is now more like **~1.76x** on the corrected-gain reading (~53mV node
  vs ~30mV predicted) — much closer, per the 2026-09-13 11:20 capture, but still unconfirmed
  since the actual HV1/HV2/V1 bench voltages for that capture aren't recorded. **Need:** what
  voltage(s) were actually applied to HV1 (and HV2/V1, given the VBAT2 finding above) for
  `packmon_20260913_112010.log` — please note this on the next capture. Ruled out: a
  slow-RC-settling explanation (checked the netlist directly — no capacitor sits on the
  HV1→Q3 chain large enough to explain a multi-hundred-ms settle). Worth checking on the
  same electrical-probe session as the reset investigation below, in case a VDD/VREG dip is
  the common cause.
- Ground reference for a bench HV source: bond the return to J3 pin 1 or J4 pin 1 (the
  SGND/RGND/GND net), NOT J1 (a separately isolated net named LGND).
- `R_SHUNT_OHMS` (0.00005Ω / 50µΩ) is still a placeholder — g474-bms uses the same
  order-of-magnitude value on their board, but confirm against your actual shunt part.
- Housekeeping: the top-level `adbms2950b_read.ino` (this folder's root) is STALE — the
  live, correct sketch is `adbms2950b_read/adbms2950b_read.ino`.
- Reference material pulled into this folder: `eval-adbms2950-basic-designsupport/` (full
  EVAL-ADBMS2950-BASIC schematic/BOM/Gerbers — used to settle the GPO1 question) and a
  `senior-embedded-engineer` subagent definition delivered to `Claude outputs/` (meant for
  `.claude/agents/` — for datasheet-verification and hardware-debugging work generally;
  worth moving there if you want Claude Code to offer it as an agent type).

## Next step

1. Record what voltage(s) were actually applied to HV1 (and HV2/V1, now that VBAT2 is known
   to mix both) for `packmon_20260913_112010.log` and future captures — needed to confirm
   the `DIVIDER_GAIN_G` fix and give VBAT2 its own transfer function.
2. Derive/calibrate VBAT2's own transfer function (it is not `DIVIDER_GAIN_G` — see the
   VBAT2-mixes-HV1-and-HV2 correction above) if VB2 readings are needed for anything beyond
   "is it alive."
3. Do the electrical check: scope/meter VREG and VDD from GPO2-engage through at least 1.5s
   (the freeze delay is now known to vary run-to-run — 0.65s in earlier logs, 1.3s in the
   2026-09-13 one — don't stop watching at 0.65s), looking for a brownout dip below the
   4.325V UV / 4.1V POR thresholds. If confirmed, the fix is downstream of firmware
   (decoupling, sequencing, or the HV1/Q3 switching transient itself) rather than a code
   change — and would plausibly also explain the remaining VB1 gain discrepancy if VREF1P25
   is affected too.

If you (Claude Code, reading this fresh) make a finding or fix, please update
`adbms2950b-arduino-interface.md` in this same folder so the other session stays in sync —
that's the shared-memory convention Prabha set up between the two sessions.
