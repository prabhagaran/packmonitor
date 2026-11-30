# ADBMS2950B — Pinout & Power Reference

Source: ADBMS2950B Data Sheet, Rev. 0 (8/2024), Analog Devices. 48-lead side-solderable QFN (CS-48) + exposed pad.

## Power supply pins

| Pin | Mnemonic | Type | Function |
|---|---|---|---|
| 40 | VDD | Supply input | GPO/DRIVE power supply input. |
| 42 | VREG | Supply input | Main power supply. |
| 41 | DRIVE | Regulator control output | Drives external NPN base (collector→VDD, emitter→VREG) to locally regulate VREG from a higher VDD. Float if unused (5 V-only mode). |

## Ground pins

| Pin | Mnemonic | Type | Function |
|---|---|---|---|
| 44 | GND | Power ground | Main power-supply return, connect to PCB ground plane. |
| 46 | SGND | Signal ground (Kelvin) | Return for Kelvin current/voltage sense signal path. Keep separated from power ground. |
| 47 | RGND | Reference ground (Kelvin) | Return for internal voltage references (VREF1/VREF2/VREF1P25). Keep separated from power ground. |
| 49 (EPAD) | EPAD | Exposed pad | Internally tied to GND. Ground through multiple vias. |

## Operating voltage ranges (Table 12, General DC Specifications)

| Parameter | Min | Typ | Max | Unit | Condition |
|---|---|---|---|---|---|
| VDD Range 1 | 4.5 | — | 5.5 | V | DRIVE output disabled (5 V-only mode, VDD tied to VREG) |
| VDD Range 2 | 11 | — | 20 | V | DRIVE output enabled (on-chip regulator generates VREG) |
| VREG | 4.5 | — | 5.5 | V | — |
| DRIVE output voltage | 5.5 | 5.7 | 5.9 | V | Tj = 25°C, Iload = 2 mA, VDD ≥ 11 V |
| DRIVE output current | −0.2 | — | +5 | mA | — |
| DRIVE tempco | — | −1.6 | — | mV/°C | ΔVDRIVE < ±100 mV |

**Two power architectures:**
- **5 V-only:** VDD tied directly to VREG, both driven at 4.5–5.5 V. DRIVE floats, on-chip regulator unused.
- **High-voltage (11–20 V) VDD:** DRIVE controls an external NPN pass transistor to regulate VREG down to 4.5–5.5 V from VDD.

## Supply current (Table 12)

| Rail / Mode | Typ | Max | Unit | Condition |
|---|---|---|---|---|
| VDD (4.5–5.5 V) | — | 0.06 | mA | Excludes GPO sourcing current |
| VDD (≥11 V) | — | 0.1 | mA | Also excludes DRIVE output current |
| VREG, REFUP (OCEN=0) | 3.9 | 4.3 | mA | — |
| VREG, REFUP (OCEN=1) | 4.3 | — | mA | REFUP + OC ADCs active |
| VREG, MEASURE | 16.3 | 19.5 | mA | REFUP + all ADCs active |
| VREG, isoSPI READY (ISOMD=0) | 3.2 | 3.9 | mA | — |
| VREG, isoSPI ACTIVE (ISOMD=0) | 8.5 | 11.5 | mA | tCLK = 0.5 µs |

## Supply monitors / reset thresholds (Table 13)

| Parameter | Min | Max | Unit | Note |
|---|---|---|---|---|
| VREG Power-on Reset | 2.8 | 4.1 | V | Min = negative-going reset threshold, Max = positive-going |
| VREG Undervoltage (UV) | 4.325 | 4.425 | V | Leaving VREG operating range |
| VREG Overvoltage (OV) | 5.575 | 5.675 | V | Leaving VREG operating range |
| VDIG Undervoltage (UV) | 2.725 | 2.825 | V | Leaving VDIG operating range |
| VDIG Overvoltage (OV) | 3.475 | 3.575 | V | Leaving VDIG operating range |
| VDD Undervoltage (VDDUV) | 3.925 | 4.475 | V | — |
| VDD Undervoltage (VDRUV) | — | — | 8 V typ | Threshold above which DRIVE regulator engages |
| Thermal Shutdown | — | 150 | °C | typ |

## Internal references (Table 7 — not primary power, but power-adjacent)

| Ref | Nominal | Range | Pin |
|---|---|---|---|
| VREF1 | 3.2 V typ | 3.05–3.3 V | 45 |
| VREF2 | 3.0 V typ | 2.975–3.03 V | 43 |
| VREF1P25 | 1.25 V typ | 1.2–1.3 V | 15 |

VREF1/VREF2 bypass with 1 µF each to PCB ground; VREF1P25 with 1 µF. No DC loads allowed on VREF1/VREF2.

## Absolute Maximum Ratings — power/ground pins (Table 18)

Voltages relative to GND, unless otherwise noted. **Stress ratings only — not implied operating conditions.**

| Pin | Rating |
|---|---|
| VDD | (VREG − 0.3 V) to 21 V |
| VREG | 6 V |
| DRIVE | −0.3 V to +7 V |
| SGND | −0.1 V to +0.1 V |
| RGND | −0.1 V to +0.1 V |
| VREF1P25 current in/out | −5 mA to +5 mA |
| VREG current in/out | −5 mA to +54 mA |

Other absolute max context:
- Operating junction temp: −40°C to +125°C
- Storage temp: −65°C to +150°C
- Junction temp (Tjmax): 150°C
- Lead temp (soldering, 10 sec): 300°C
- Thermal resistance (CS-48 package): θJA = 28 K/W, θJC = 3 K/W
- ESD: HBM Level 2, CDM Level C2

## Layout note (from datasheet guidance)

GND, SGND, and RGND are three physically separate returns on this part — power ground, Kelvin signal ground, and Kelvin reference ground. This is a precision current-sense IC (±1 µV offset on I1ADC/I2ADC), so any shared IR drop between SGND/RGND and the power-ground path shows up directly as measurement error. Datasheet calls for separating these ground paths by component/via placement, not a single unbroken plane pour — see "Current Sense Layout Recommendation" and "Footprint Recommendation" sections (~pages 70, 95) for the specific via/plane split.
