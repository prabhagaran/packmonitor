/*
  ADBMS2950B — Read Pack Current (I1/I2) and Pack Voltage (VB1/VB2) via Arduino
  ------------------------------------------------------------------------------
  HARDWARE PREREQUISITE (read this before wiring):
  This code assumes the Arduino talks standard 4-wire SPI to an isoSPI
  transceiver (e.g. LTC6820), and the LTC6820's transformer-coupled output
  connects over a twisted pair to the ADBMS2950B's Port A (IPA/IMA, pins 26/27).

  Why: on the "Packmonitor" board, ISOMD (pin 25) is hard-wired to VREG
  (logic high) in the netlist, and SDO/SDI (pins 21/24) are tied to GND.
  That means Port A/B are configured for isoSPI, NOT 4-wire SPI. A bare
  Arduino SPI port CANNOT connect directly to IPA/IMA or IPB/IMB — you need
  an isoSPI driver (LTC6820) in between. The Arduino-side code below is
  identical to talking to any normal SPI peripheral; the LTC6820 handles
  turning your SPI transitions into isoSPI pulses transparently.

  Arduino  --SPI (SCK,MOSI,MISO,CS)-->  LTC6820  --twisted pair-->  T1 (Port A: IPA/IMA)

  Wiring to LTC6820 (typical):
    Arduino SCK  -> LTC6820 SCK
    Arduino MOSI -> LTC6820 SDI
    Arduino MISO -> LTC6820 SDO
    Arduino CS   -> LTC6820 CSBI

  Command/Data PEC (CRC) implementation is transcribed directly from the
  ADBMS2950B datasheet (Rev. 0, 8/2024), "Command PEC" / "Data PEC" sections,
  pages 23-24 — not from a generic lookup table, so it matches this exact part.
*/

#include <SPI.h>

// ---- Pin assignment (adjust to your wiring) --------------------------------
const uint8_t PIN_CS = 10;   // Arduino CS -> LTC6820 CSBI

// ---- SPI transaction settings ----------------------------------------------
// Datasheet: CPHA=0/CPOL=0 or CPHA=1/CPOL=1. Use MODE0. Keep well under the
// 2 MHz max while bringing the link up for the first time.
SPISettings ADBMS_SPI(1000000, MSBFIRST, SPI_MODE0);

// ---- Command codes (derived bit-for-bit from Table 33/40/41) --------------
// ADI1, RD=0, OPT=0b1100 (continuous, non-diagnostic measurement)
const uint8_t CMD_ADI1_CONT[2]    = {0x02, 0xF0};
// RDVB: read VB1ADC/VB2ADC results
const uint8_t CMD_RDVB[2]         = {0x00, 0x16};
// RDI: read I1ADC/I2ADC results
const uint8_t CMD_RDI[2]          = {0x00, 0x0A};

// =============================================================================
// Command PEC15 (15-bit CRC over the 2 command bytes), per datasheet exactly:
//   init = 0b000000000010000, poly x^15+x^14+x^10+x^8+x^7+x^4+x^3+1
// =============================================================================
uint16_t pec15(const uint8_t *data, uint8_t len)
{
  uint16_t pec = 0x0010; // 0b000000000010000

  for (uint8_t bidx = 0; bidx < len; bidx++)
  {
    for (int8_t sh = 7; sh >= 0; sh--)
    {
      uint8_t din = (data[bidx] >> sh) & 0x01;

      uint8_t p0  = (pec >> 0)  & 1, p1  = (pec >> 1)  & 1, p2  = (pec >> 2)  & 1;
      uint8_t p4  = (pec >> 4)  & 1, p5  = (pec >> 5)  & 1, p8  = (pec >> 8)  & 1;
      uint8_t p10 = (pec >> 10) & 1, p11 = (pec >> 11) & 1, p12 = (pec >> 12) & 1;

      uint8_t in0  = din ^ ((pec >> 14) & 1); // IN0 = DIN xor PEC[14]
      uint8_t in3  = in0 ^ p2;                 // IN3 = IN0 xor PEC[2]
      uint8_t in4  = in0 ^ ((pec >> 3) & 1);   // IN4 = IN0 xor PEC[3]
      uint8_t in7  = in0 ^ ((pec >> 6) & 1);   // IN7 = IN0 xor PEC[6]
      uint8_t in8  = in0 ^ ((pec >> 7) & 1);   // IN8 = IN0 xor PEC[7]
      uint8_t in10 = in0 ^ ((pec >> 9) & 1);    // IN10 = IN0 xor PEC[9]
      uint8_t in14 = in0 ^ ((pec >> 13) & 1);  // IN14 = IN0 xor PEC[13]

      uint16_t next = 0;
      next |= ((uint16_t)in14) << 14; // PEC[14] = IN14
      next |= ((uint16_t)p12)  << 13; // PEC[13] = PEC[12]
      next |= ((uint16_t)p11)  << 12; // PEC[12] = PEC[11]
      next |= ((uint16_t)p10)  << 11; // PEC[11] = PEC[10]
      next |= ((uint16_t)in10) << 10; // PEC[10] = IN10
      next |= ((uint16_t)p8)   << 9;  // PEC[9]  = PEC[8]
      next |= ((uint16_t)in8)  << 8;  // PEC[8]  = IN8
      next |= ((uint16_t)in7)  << 7;  // PEC[7]  = IN7
      next |= ((uint16_t)p5)   << 6;  // PEC[6]  = PEC[5]
      next |= ((uint16_t)p4)   << 5;  // PEC[5]  = PEC[4]
      next |= ((uint16_t)in4)  << 4;  // PEC[4]  = IN4
      next |= ((uint16_t)in3)  << 3;  // PEC[3]  = IN3
      next |= ((uint16_t)p1)   << 2;  // PEC[2]  = PEC[1]
      next |= ((uint16_t)p0)   << 1;  // PEC[1]  = PEC[0]
      next |= ((uint16_t)in0)  << 0;  // PEC[0]  = IN0

      pec = next;
    }
  }
  return (pec << 1); // final 16-bit PEC = 15-bit value with a 0 appended at LSB
}

// =============================================================================
// Data PEC10 (10-bit CRC), per datasheet exactly:
//   init = 0b0000010000, poly x^10+x^7+x^3+x^2+x+1
//   Computed over the 6 data bytes (48 bits) followed by the 6-bit command
//   counter (CCNT[5:0]), MSB first, per the "Data PEC" section.
// =============================================================================
uint16_t pec10(const uint8_t *data6, uint8_t ccnt6)
{
  uint16_t pec = 0b0000010000;

  auto shiftBit = [&](uint8_t din) {
    uint8_t p0 = (pec >> 0) & 1, p1 = (pec >> 1) & 1, p2 = (pec >> 2) & 1;
    uint8_t p3 = (pec >> 3) & 1, p4 = (pec >> 4) & 1, p5 = (pec >> 5) & 1;
    uint8_t p7 = (pec >> 7) & 1, p8 = (pec >> 8) & 1;

    uint8_t in0 = din ^ ((pec >> 9) & 1);   // IN0 = DIN xor PEC[9]
    uint8_t in1 = in0 ^ p0;                  // IN1 = IN0 xor PEC[0]
    uint8_t in2 = in0 ^ p1;                  // IN2 = IN0 xor PEC[1]
    uint8_t in3 = in0 ^ p2;                  // IN3 = IN0 xor PEC[2]
    uint8_t in7 = in0 ^ ((pec >> 6) & 1);      // IN7 = IN0 xor PEC[6]

    uint16_t next = 0;
    next |= ((uint16_t)p8)  << 9; // PEC[9] = PEC[8]
    next |= ((uint16_t)p7)  << 8; // PEC[8] = PEC[7]
    next |= ((uint16_t)in7) << 7; // PEC[7] = IN7
    next |= ((uint16_t)p5)  << 6; // PEC[6] = PEC[5]
    next |= ((uint16_t)p4)  << 5; // PEC[5] = PEC[4]
    next |= ((uint16_t)p3)  << 4; // PEC[4] = PEC[3]
    next |= ((uint16_t)in3) << 3; // PEC[3] = IN3
    next |= ((uint16_t)in2) << 2; // PEC[2] = IN2
    next |= ((uint16_t)in1) << 1; // PEC[1] = IN1
    next |= ((uint16_t)in0) << 0; // PEC[0] = IN0
    pec = next;
  };

  for (uint8_t bidx = 0; bidx < 6; bidx++)
    for (int8_t sh = 7; sh >= 0; sh--)
      shiftBit((data6[bidx] >> sh) & 0x01);

  for (int8_t sh = 5; sh >= 0; sh--)
    shiftBit((ccnt6 >> sh) & 0x01);

  return pec; // 10-bit value
}

// =============================================================================
// Low-level SPI helpers
// =============================================================================
void sendCommand(const uint8_t cmd[2])
{
  uint16_t pec = pec15(cmd, 2);
  uint8_t pecHi = (pec >> 8) & 0xFF;
  uint8_t pecLo = pec & 0xFF;

  SPI.beginTransaction(ADBMS_SPI);
  digitalWrite(PIN_CS, LOW);
  SPI.transfer(cmd[0]);
  SPI.transfer(cmd[1]);
  SPI.transfer(pecHi);
  SPI.transfer(pecLo);
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
}

// Sends a read command and clocks back 8 bytes: 6 data bytes + 2 DPEC bytes.
// rx[0..5] = data bytes, rx[6..7] = DPEC0, DPEC1.
void readCommand(const uint8_t cmd[2], uint8_t rx[8])
{
  uint16_t pec = pec15(cmd, 2);
  uint8_t pecHi = (pec >> 8) & 0xFF;
  uint8_t pecLo = pec & 0xFF;

  SPI.beginTransaction(ADBMS_SPI);
  digitalWrite(PIN_CS, LOW);
  SPI.transfer(cmd[0]);
  SPI.transfer(cmd[1]);
  SPI.transfer(pecHi);
  SPI.transfer(pecLo);
  for (uint8_t i = 0; i < 8; i++)
  {
    rx[i] = SPI.transfer(0xFF); // clock out dummy bytes, clock in response
  }
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
}

// Validates the DPEC on a received 8-byte read frame. Returns true if OK.
bool checkDataPec(const uint8_t rx[8])
{
  uint8_t ccnt = (rx[6] >> 2) & 0x3F;             // DPEC0 bits [7:2] = CCNT[5:0]
  uint16_t recvPec = ((uint16_t)(rx[6] & 0x03) << 8) | rx[7]; // low 10 bits
  uint16_t calcPec = pec10(rx, ccnt);
  return calcPec == recvPec;
}

// =============================================================================
// Measurement conversion (transfer functions per datasheet Table 43)
// =============================================================================
// !!! FILL IN before trusting absolute values !!!
const float R_SHUNT_OHMS   = 0.00005f; // your shunt resistance, ohms (example: 50 uOhm)
const float DIVIDER_GAIN_G = 1.0f;     // g = Rlow / (Rlow + Rhigh) of YOUR pack-voltage
                                        // divider network. 1.0 is a placeholder —
                                        // do NOT trust VB1/VB2 volts below until this
                                        // is set correctly for your actual board
                                        // (see project note: divider may live on a
                                        // separate HV board feeding J4, not on this PCB).

int32_t sext24(uint32_t v) // sign-extend a 24-bit value held in the low 24 bits
{
  if (v & 0x800000UL) v |= 0xFF000000UL;
  return (int32_t)v;
}

void readCurrent(float &i1_amps, float &i2_amps, bool &pecOk)
{
  uint8_t rx[8];
  readCommand(CMD_RDI, rx);
  pecOk = checkDataPec(rx);

  int32_t i1_raw = sext24((uint32_t)rx[0] | ((uint32_t)rx[1] << 8) | ((uint32_t)rx[2] << 16));
  int32_t i2_raw = sext24((uint32_t)rx[3] | ((uint32_t)rx[4] << 8) | ((uint32_t)rx[5] << 16));

  float vShunt1 = i1_raw * 1e-6f;        // V_SHUNT = I1 x 1uV
  float vShunt2 = -(i2_raw * 1e-6f);     // V_SHUNT = -(I2 x 1uV), inverted gain vs I1

  i1_amps = vShunt1 / R_SHUNT_OHMS;
  i2_amps = vShunt2 / R_SHUNT_OHMS;
}

void readPackVoltage(float &vb1_volts, float &vb2_volts, bool &pecOk)
{
  uint8_t rx[8];
  readCommand(CMD_RDVB, rx);
  pecOk = checkDataPec(rx);

  int16_t vb1_raw = (int16_t)((uint16_t)rx[2] | ((uint16_t)rx[3] << 8));
  int16_t vb2_raw = (int16_t)((uint16_t)rx[4] | ((uint16_t)rx[5] << 8));

  float nodeV1 = vb1_raw * 100e-6f;      // VBAT1 divider-node voltage, VB1 x 100uV
  float nodeV2 = -(vb2_raw * 85e-6f);    // VBAT2 divider-node voltage, -(VB2 x 85uV)

  // Convert divider-node voltage back to actual pack voltage: V_pack = V_ADC / g
  vb1_volts = nodeV1 / DIVIDER_GAIN_G;
  vb2_volts = nodeV2 / DIVIDER_GAIN_G;
}

// =============================================================================
// STAGE 0 SELF-TEST — no SPI hardware, no ADBMS6822, no pack board required.
// Verifies the PEC15 math in isolation against independently-computed
// reference values, so you catch a CRC bug before ever touching a wire.
// Set RUN_PEC_SELFTEST_ONLY = true to run *only* this and halt (nothing is
// transmitted on SPI in this mode).
// =============================================================================
#define RUN_PEC_SELFTEST_ONLY false

struct PecTestCase { const char *name; uint8_t cmd[2]; uint16_t expectedPec; };
PecTestCase pecTests[] = {
  {"ADI1 cont RD=0 (0x02,0xF0)", {0x02, 0xF0}, 0x6328},
  {"ADI1 cont RD=1 (0x03,0xF0)", {0x03, 0xF0}, 0xEB64},
  {"RDVB       (0x00,0x16)",     {0x00, 0x16}, 0xC1BA},
  {"RDI        (0x00,0x0A)",     {0x00, 0x0A}, 0xC304},
};

bool runPecSelfTest()
{
  bool allOk = true;
  Serial.println("---- PEC15 self-test (no hardware needed) ----");
  for (auto &t : pecTests)
  {
    uint16_t got = pec15(t.cmd, 2);
    bool ok = (got == t.expectedPec);
    allOk &= ok;
    Serial.print(t.name);
    Serial.print("  expected=0x"); Serial.print(t.expectedPec, HEX);
    Serial.print("  got=0x");      Serial.print(got, HEX);
    Serial.println(ok ? "  [PASS]" : "  [FAIL] <-- fix pec15() before wiring anything");
  }
  Serial.println(allOk ? "All PEC15 self-tests PASSED." : "SELF-TEST FAILED — do not proceed to hardware yet.");
  return allOk;
}

// =============================================================================
// Setup / Loop
// =============================================================================
void setup()
{
  Serial.begin(115200);
  delay(500); // give the Serial monitor time to attach

  bool pecOk = runPecSelfTest();

  if (RUN_PEC_SELFTEST_ONLY)
  {
    while (true) { /* halt here — flip the flag to false once this passes */ }
  }

  if (!pecOk)
  {
    Serial.println("Refusing to start SPI: PEC15 self-test failed.");
    while (true) {}
  }

  pinMode(PIN_CS, OUTPUT);
  digitalWrite(PIN_CS, HIGH);
  SPI.begin();

  delay(10);

  // Start I1ADC/VB1ADC in continuous mode. Add a second sendCommand with
  // RD=1 (CMD_ADI1... with bit8 set, 0x03,0xF0) if you also want I2ADC/VB2ADC
  // running synchronously for the redundancy check.
  sendCommand(CMD_ADI1_CONT);
  delay(10); // let the first conversion complete (~1 ms nominal + margin)

  Serial.println("ADBMS2950B reader started.");
}

void loop()
{
  float i1, i2, vb1, vb2;
  bool pecOkI, pecOkV;

  readCurrent(i1, i2, pecOkI);
  readPackVoltage(vb1, vb2, pecOkV);

  Serial.print("I1: ");  Serial.print(i1, 4);  Serial.print(" A  ");
  Serial.print("I2: ");  Serial.print(i2, 4);  Serial.print(" A  ");
  Serial.print("PEC ");  Serial.print(pecOkI ? "OK" : "FAIL");
  Serial.print("   |   ");
  Serial.print("VB1: "); Serial.print(vb1, 3); Serial.print(" V  ");
  Serial.print("VB2: "); Serial.print(vb2, 3); Serial.print(" V  ");
  Serial.print("PEC ");  Serial.println(pecOkV ? "OK" : "FAIL");

  delay(200);
}
