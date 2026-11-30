# ADBMS2950B — Reading Pack Voltage (VBAT1/VBAT2)

Source: ADBMS2950B Data Sheet, Rev. 0 (8/2024), Analog Devices.

## 1. Pins involved

| Pin | Mnemonic | Function |
|---|---|---|
| 12 | VBAT1 | Battery voltage sense input 1 → VB1ADC |
| 14 | VBAT2 | Battery voltage sense input 2 → VB2ADC |
| 46 | SGND | Kelvin signal ground reference for single-ended VBATx measurement |
| 15 | VREF1P25 | Optional bias point for the low-side divider resistor (for below-GND / bipolar measurement) |

**Input limits (Table 3):** VBATx input-pin range is **−0.1 V to +2.5 V** referred to SGND; differential range (VBAT1−VBAT2) is **−2.6 V to +2.6 V**. Pack voltage can never be applied directly — it must always come in through an external high-voltage resistor divider that brings it into this range.

## 2. Wiring options (Section "VBATx Connection Options", Figures 67–70)

The chip supports four divider topologies depending on whether you need redundancy and whether the pack can go below GND:

1. **Unipolar differential (Figure 67):** Single divider from BAT+ to BAT−, tap feeds VBAT1; VBAT2 tied near BAT− side. One measurement path, differential across the divider.
2. **Unipolar single-ended redundant (Figure 68):** Same single divider, but VBAT1 and VBAT2 both read the same node independently (referenced to SGND) — gives two independent ADC paths (VB1ADC, VB2ADC) off one resistor stack for cross-checking, without needing a second full divider.
3. **Bipolar differential (Figure 69):** Divider biased to VREF1P25 instead of GND, low-side resistor bypassed with 100 nF. Lets you measure pack voltage that can swing below the local GND reference.
4. **Bipolar single-ended redundant (Figure 70):** Bipolar version of #2 — VBAT2 tied to VREF1P25, VBAT1 to the divider tap. Datasheet flags this one as sensitive to noise — not the first choice.

**Example divider (Figure 67/68, for <1000 V):** high side = 3 × 1.2 MΩ in series (stacked for voltage derating and fail-safe-open behavior), low side = 9.1 kΩ.

Gain factor: **g = R_low ÷ (R_low + R_high)**

For a 1500V-class rack, that example ratio won't fit — g=9.1k/3.609M≈0.00252, and 1500V × 0.00252 ≈ 3.78V, which exceeds the 2.5V input-pin max. You'd need to either add a 4th series high-side resistor or resize R_low so that **V_pack,max × g ≤ 2.5 V** with margin — this is a calculation to run against your actual max pack voltage (including overvoltage fault margin), not the 1000V datasheet example.

**Why 3 series resistors on the high side (not 1):** voltage derating per resistor, and so that a single resistor failing short doesn't put full pack voltage on the ADC pin — a safety/reliability requirement at these voltages, not just a BOM choice.

## 3. Converting ADC code back to actual pack voltage

**Step A — ADC register to divider-node voltage** (Table 43, transfer function):
- VB1 = VBAT1_result × **100 µV/LSB** (signed 16-bit, resets to 0x7FFF)
- VB2 = −(VBAT2_result × **85 µV/LSB**) — intentionally inverted gain vs. VB1, so a real fault (e.g., shorted divider) that would fool VB1 doesn't fool VB2 identically — this is the redundancy mechanism, not a bug.

**Step B — divider-node voltage to actual high-voltage pack voltage** (Section "High-Voltage Resistive Dividers"):
- If divider referenced to GND (unipolar configs): **V_pack = V_ADC,SGND ÷ g**
- If divider biased to VREF1P25 (bipolar configs): **V_pack = V_ADC,VREF1P25 ÷ g + VREF1P25**

VREF1P25 itself drifts slightly (1.2–1.3 V spec range) and should be measured periodically via the AUX ADC (VREF1P25 result register) rather than assumed at exactly 1.25 V, especially for the bipolar configs where it's the offset term.

**Calibration note (datasheet-stated):** because g depends on real resistor tolerances, the datasheet recommends calibrating g in-system by applying a known input voltage and back-solving g from the ADC reading, optionally storing that calibration factor in an external EEPROM (the GPIO pins support an I²C EEPROM interface for exactly this).

## 4. Command sequence to actually read it

1. **Trigger conversion:** send **ADI1** (starts I1ADC + VB1ADC together) — set **RD=1** in the command if you also want VB2ADC/I2ADC to run synchronously for redundancy. Recommended mode: continuous (OPT=0b1100 or 0b1000), so VB1/VB2 update every 1 ms without re-triggering.
2. **Wait for conversion:** either wait the spec'd conversion time, or poll with **PLI1** (I1ADC/VB1ADC completion) or the global **PLADC**.
3. **Read result:** send **RDVB** to get both VB1 and VB2 in one transaction (Table 45 byte layout: VB1[15:8], VB1[7:0], VB2[15:8], VB2[7:0]), or **RDIVB1** for I1+VB1 only. **RDALLA/RDALLL** pull everything including VB1ACC/VB2ACC if you want accumulator (averaged) results too.
4. **Apply the transfer function** above to convert the two 16-bit codes into pack voltage, and cross-check VB1-derived vs. VB2-derived pack voltage as your redundancy check.

## 5. Open items to verify against your actual board (not assumed from the datasheet example)

- Confirm your divider's g keeps VBAT1/VBAT2 within −0.1…+2.5 V at your actual max pack voltage, including any overvoltage fault condition — not just nominal pack voltage.
- Decide GND-referenced vs. VREF1P25-biased divider based on whether your pack-minus can go below chassis/local GND in your topology (relevant to a 52S8P rack with contactor/precharge transients).
- If using single-ended redundant config, confirm SGND routing is kept separate from power-ground return per the layout guidance already noted in the pinout/power reference doc.
