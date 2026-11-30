/*
  ADBMS2950B — Read Pack Current (I1/I2) and Pack Voltage (VB1/VB2) via Arduino
  ------------------------------------------------------------------------------
  Arduino UNO --SPI--> ADBMS6822 (isoSPI controller) --twisted pair--> Packmonitor
  board (ADBMS2950B Port A). ISOMD is tied high on the board, so isoSPI only.

  2026-09-13: init + polling restructured to follow the team's WORKING test-rig
  driver (Packmonitor/adbms/adbms2950_measurement.c, adbms2950_lib_wrapper.c):

    adbms2950_Init():         SRST -> WRCFGA(full) -> WRCFGB -> RDCFGA -> RDCFGB
                              -> ADI1 02E0 -> ADI2 01E8 (-> ADCV 02 60 -> ADV 04 39)
    adbmsPackMeasurement():   every 5 ms: UNMUTE 00 29 (-> ADCV, ADV) -> RDVB -> RDI
                              reset/clear sentinels rejected, PEC gates validity

  The previous read-modify-write sketch (GPO2 only, 200 ms idle polling) is
  kept as ../adbms2950b_read_pre_rig_20260913.ino.bak.

  PEC15/PEC10 are transcribed from the ADBMS2950B datasheet and verified
  against the rig's hard-coded frames (RDI 00 04 07 C2, STCOMM 07 23 B9 E4).
*/

#include <SPI.h>

// ---- Pin / SPI --------------------------------------------------------------
const uint8_t PIN_CS = 10;   // Arduino CS -> ADBMS6822 CSB
// Must match the ADBMS6822 PHAPOL strap. Mode 0 and Mode 3 both verified working.
SPISettings ADBMS_SPI(1000000, MSBFIRST, SPI_MODE3);

// ---- Experiment switches ----------------------------------------------------
// GPO1 drives Q2 (HVISO -> VBAT2). The rig drives it HIGH. Set false to keep Q2
// off for an HV1-only test while still matching every other rig CFGA bit.
#define RIG_GPO1_HIGH          false
// false = never write CFGA: GPOs stay in their reset high-Z state for the whole
// run. Used to test whether the link/power dropouts happen without GPO drive.
#define DRIVE_GPOS             true
// The rig also sends ADCV (02 60) and ADV (04 39) at init and every cycle.
// 02 60 decodes as an ADI1-family code with different option bits, so it is
// off by default here; flip to true for a byte-for-byte copy of the rig cycle.
#define RIG_SEND_ADCV_ADV      false
// Re-run the init sequence automatically when a device reset is detected.
// Off by default so the reset stays visible in the log instead of being masked.
#define AUTO_REINIT_ON_RESET   true
// Boot-time link diagnostics (MISO state + SPI mode sweep). Link is known good.
#define RUN_LINK_DIAGNOSTICS   false
// true = print ONLY the measurement line (I1, I2, VB1, VB2 + PEC status).
// Suppresses raw frames, CCNT, FLAG-change, link-state and reset diagnostics.
// Reset detection and auto re-init still run, just silently.
#define PRINT_MINIMAL          true

const uint16_t POLL_PERIOD_MS  = 5;    // rig: 5 ms task
const uint16_t PRINT_PERIOD_MS = 200;  // serial output decimation (115200 baud)

// ---- Command codes (identical to Packmonitor/adbms/adbms2950_cmd_list.c) ----
const uint8_t CMD_SRST[2]     = {0x00, 0x27};
const uint8_t CMD_UNMUTE[2]   = {0x00, 0x29};  // rig's sendWakeUp()
const uint8_t CMD_WRCFGA[2]   = {0x00, 0x01};
const uint8_t CMD_RDCFGA[2]   = {0x00, 0x02};
const uint8_t CMD_WRCFGB[2]   = {0x00, 0x24};
const uint8_t CMD_RDCFGB[2]   = {0x00, 0x26};
const uint8_t CMD_ADI1[2]     = {0x02, 0xE0};  // rig ADI1 (continuous)
const uint8_t CMD_ADI2[2]     = {0x01, 0xE8};  // rig ADI2 (continuous)
const uint8_t CMD_ADCV[2]     = {0x02, 0x60};
const uint8_t CMD_ADV_0TO8[2] = {0x04, 0x39};
const uint8_t CMD_RDVB[2]     = {0x00, 0x06};
const uint8_t CMD_RDI[2]      = {0x00, 0x04};

// ---- Configuration registers (rig bms_resetConfig()) ------------------------
// Rig: ad29_cfaDefault = 0x30073200014, memcpy'd little-endian into 6 bytes.
//   byte3 0x73: GPO1C=1 GPO2C=1 GPO3C=0 GPO4C=0 GPO5C=1 GPO6C=0b11
//   byte4 0x00: all GPOxOD=0 -> push-pull
//   byte5 0x03: ACCI=3
// On this board GPO1->Q2 (HVISO->VBAT2), GPO2->Q3 (HV1->VBAT1), GPO3->Q1 (ISO test,
// held LOW/off). GPO4-6 only reach J3 with pull-ups.
uint8_t cfgaTx[6] = {0x14, 0x00, 0x20, (uint8_t)(RIG_GPO1_HIGH ? 0x73 : 0x72), 0x00, 0x03};
// Rig: ad29_cfbDefault = 0xF00100000000 -> bytes 00 00 00 00 01 F0.
uint8_t cfgbTx[6] = {0x00, 0x00, 0x00, 0x00, 0x01, 0xF0};
// CFGA byte5 bit4 = REFUP is read-only, so ignore it when comparing readback.
const uint8_t CFGA_RO_MASK[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xEF};

// ---- Scaling ----------------------------------------------------------------
const float R_SHUNT_OHMS   = 0.00005f;   // placeholder — confirm against the shunt part
const float DIVIDER_GAIN_G = 0.0025214f; // 9.1k / (3*1.2M + 9.1k), same as rig's factor

// =============================================================================
// PEC15 (command) and PEC10 (data), per datasheet
// =============================================================================
uint16_t pec15(const uint8_t *data, uint8_t len)
{
  uint16_t rem = 16;
  for (uint8_t i = 0; i < len; i++)
  {
    rem ^= (uint16_t)data[i] << 7;
    for (uint8_t b = 0; b < 8; b++)
    {
      if (rem & 0x4000) rem = (uint16_t)((rem << 1) ^ 0x4599);
      else              rem = (uint16_t)(rem << 1);
      rem &= 0x7FFF;
    }
  }
  return (uint16_t)(rem << 1);
}

// Data PEC10 over 6 data bytes followed by the 6-bit command counter.
uint16_t pec10(const uint8_t *data6, uint8_t ccnt6)
{
  uint16_t rem = 16;
  auto shiftBit = [&](uint8_t din) {
    uint8_t fb = din ^ ((rem >> 9) & 1);
    rem = (uint16_t)((rem << 1) & 0x3FF);
    if (fb) rem ^= 0x08F;  // x^10 + x^7 + x^3 + x^2 + x + 1
  };
  for (uint8_t i = 0; i < 6; i++)
    for (int8_t sh = 7; sh >= 0; sh--) shiftBit((data6[i] >> sh) & 1);
  for (int8_t sh = 5; sh >= 0; sh--) shiftBit((ccnt6 >> sh) & 1);
  return rem;
}

// =============================================================================
// Low-level isoSPI transactions
// =============================================================================
// The rig issues no explicit wake pulse: its 5 ms cycle keeps the link out of
// tIDLE (4.3 ms min). Setup-time gaps and serial printing can exceed that on
// the Arduino, so a CS wake pulse is inserted only when the link has been idle
// long enough to have gone to sleep.
unsigned long lastCsMicros = 0;
uint32_t cmdsSent = 0;       // commands that increment CCNT on the device

void wakeIfIdle()
{
  if ((micros() - lastCsMicros) < 3000UL) return;
  SPI.beginTransaction(ADBMS_SPI);
  digitalWrite(PIN_CS, LOW);
  delayMicroseconds(20);        // > tREADY
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
  delayMicroseconds(300);
}

void txCmdBytes(const uint8_t cmd[2])
{
  uint16_t pec = pec15(cmd, 2);
  SPI.transfer(cmd[0]);
  SPI.transfer(cmd[1]);
  SPI.transfer((uint8_t)(pec >> 8));
  SPI.transfer((uint8_t)pec);
}

// countsCcnt=false for commands the ADBMS2950B does not count in CCNT
// (UNMUTE: observed on hardware 2026-09-13, CCNT stayed 0 across ~2000 of them).
void sendCommand(const uint8_t cmd[2], bool countsCcnt = true)
{
  wakeIfIdle();
  SPI.beginTransaction(ADBMS_SPI);
  digitalWrite(PIN_CS, LOW);
  txCmdBytes(cmd);
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
  lastCsMicros = micros();
  if (countsCcnt) cmdsSent++;
}

void writeCommand(const uint8_t cmd[2], const uint8_t data6[6])
{
  wakeIfIdle();
  uint16_t dpec = pec10(data6, 0);  // write DPEC uses CCNT = 0
  SPI.beginTransaction(ADBMS_SPI);
  digitalWrite(PIN_CS, LOW);
  txCmdBytes(cmd);
  for (uint8_t i = 0; i < 6; i++) SPI.transfer(data6[i]);
  SPI.transfer((uint8_t)(dpec >> 8));
  SPI.transfer((uint8_t)dpec);
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
  lastCsMicros = micros();
  cmdsSent++;
}

// rx[0..5] data, rx[6..7] DPEC (CCNT in rx[6] bits 7:2).
void readCommand(const uint8_t cmd[2], uint8_t rx[8])
{
  wakeIfIdle();
  SPI.beginTransaction(ADBMS_SPI);
  digitalWrite(PIN_CS, LOW);
  txCmdBytes(cmd);
  for (uint8_t i = 0; i < 8; i++) rx[i] = SPI.transfer(0xFF);
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
  lastCsMicros = micros();
}

uint8_t frameCcnt(const uint8_t rx[8]) { return (rx[6] >> 2) & 0x3F; }

bool checkDataPec(const uint8_t rx[8])
{
  uint16_t recv = ((uint16_t)(rx[6] & 0x03) << 8) | rx[7];
  return pec10(rx, frameCcnt(rx)) == recv;
}

void printHex6(const uint8_t d[6])
{
  for (uint8_t i = 0; i < 6; i++)
  {
    if (d[i] < 0x10) Serial.print('0');
    Serial.print(d[i], HEX);
    Serial.print(' ');
  }
}

void printFrame(const char *label, const uint8_t rx[8])
{
  Serial.print(label);
  for (uint8_t i = 0; i < 8; i++)
  {
    if (rx[i] < 0x10) Serial.print('0');
    Serial.print(rx[i], HEX);
    Serial.print(i == 5 ? '|' : ' ');
  }
}

// =============================================================================
// Rig init sequence (adbms2950_Init)
// =============================================================================
bool readRegister(const uint8_t cmd[2], uint8_t out[6], uint8_t &ccnt)
{
  uint8_t rx[8];
  readCommand(cmd, rx);
  memcpy(out, rx, 6);
  ccnt = frameCcnt(rx);
  return checkDataPec(rx);
}

// FLAG (reset cause: RESET, VDDUV, VDRUV, VREGUV, VDIGUV, SPIFLT, THSD, ...) and
// STAT registers, read raw so the cause of a reset is captured before SRST
// clears it. Neither read changes CCNT.
const uint8_t CMD_RDFLAG[2] = {0x00, 0x32};
const uint8_t CMD_RDSTAT[2] = {0x00, 0x34};

void printFlagStat(const char *label)
{
  uint8_t f[6], s[6], cc;
  bool okF = readRegister(CMD_RDFLAG, f, cc);
  bool okS = readRegister(CMD_RDSTAT, s, cc);
  Serial.print(label); Serial.print(F("FLAG: ")); printHex6(f);
  Serial.print(okF ? F("[OK]  STAT: ") : F("[FAIL]  STAT: ")); printHex6(s);
  Serial.println(okS ? F("[OK]") : F("[FAIL]"));
}

bool cfgaMatches(const uint8_t rd[6])
{
  for (uint8_t i = 0; i < 6; i++)
    if ((rd[i] & CFGA_RO_MASK[i]) != (cfgaTx[i] & CFGA_RO_MASK[i])) return false;
  return true;
}

uint8_t expectedCcnt = 0;     // tracked device command counter
uint32_t cmdsAtLastCcnt = 0;

// CCNT increments per accepted command and rolls over 63 -> 1 (0 only on reset).
uint8_t advanceCcnt(uint8_t c, uint32_t n)
{
  while (n--) c = (c >= 63) ? 1 : (uint8_t)(c + 1);
  return c;
}

bool adbms2950Init()
{
  Serial.println(F("---- Rig init: SRST -> WRCFGA/B -> RDCFGA/B -> ADI1/ADI2 ----"));

  // Not part of the rig sequence: wait (up to 10 s) until the chip answers
  // BEFORE sending SRST/config, so init is not lost during a link dropout.
  {
    uint8_t pre[6], preCc;
    bool preOk = false;
    unsigned long t0 = millis();
    uint16_t tries = 0;
    while (!preOk && millis() - t0 < 10000UL)
    {
      preOk = readRegister(CMD_RDCFGA, pre, preCc);
      tries++;
      if (!preOk) delay(5);
    }
    Serial.print(F("  pre-SRST CFGA: ")); printHex6(pre);
    Serial.print(preOk ? F("[DPEC OK] CCNT=") : F("[DPEC FAIL] CCNT="));
    Serial.print(preCc);
    Serial.print(F("  after ")); Serial.print(tries);
    Serial.print(F(" tries, ")); Serial.print(millis() - t0); Serial.println(F(" ms"));
    printFlagStat("  pre-SRST ");
  }

  sendCommand(CMD_SRST);
  delay(10);  // allow the soft reset to complete before reconfiguring

#if DRIVE_GPOS
  writeCommand(CMD_WRCFGA, cfgaTx);
#else
  Serial.println(F("  DRIVE_GPOS=false: CFGA NOT written, GPOs stay reset high-Z."));
#endif
  writeCommand(CMD_WRCFGB, cfgbTx);

  // Clear the sticky FLAG latches (they power up set) so any bit that sets
  // later -- UV, thermal, oscillator fault -- shows up against a clean baseline.
  static const uint8_t CMD_CLRFLAG[2] = {0x07, 0x17};
  static const uint8_t clrAll[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  writeCommand(CMD_CLRFLAG, clrAll);
  printFlagStat("  after CLRFLAG ");

  uint8_t rdA[6], rdB[6], cc;
  bool okA = readRegister(CMD_RDCFGA, rdA, cc);
  bool okB = readRegister(CMD_RDCFGB, rdB, cc);

  Serial.print(F("  CFGA wrote: ")); printHex6(cfgaTx);
  Serial.print(F(" read: "));        printHex6(rdA);
  Serial.println(okA ? F("[DPEC OK]") : F("[DPEC FAIL]"));
  Serial.print(F("  CFGB wrote: ")); printHex6(cfgbTx);
  Serial.print(F(" read: "));        printHex6(rdB);
  Serial.println(okB ? F("[DPEC OK]") : F("[DPEC FAIL]"));
  Serial.print(F("  CCNT after SRST+writes: ")); Serial.println(cc);

#if DRIVE_GPOS
  bool cfgOk = okA && cfgaMatches(rdA);
  Serial.println(cfgOk ? F("  CFGA readback matches.")
                       : F("  WARNING: CFGA readback does not match what was written."));
#else
  bool cfgOk = okA && okB;
  Serial.print(F("  CCNT expect 1 (SRST + WRCFGB only)."));
  Serial.println();
#endif

  sendCommand(CMD_ADI1);
  sendCommand(CMD_ADI2);
#if RIG_SEND_ADCV_ADV
  sendCommand(CMD_ADCV);
  sendCommand(CMD_ADV_0TO8);
#endif

  // Resync the CCNT tracker from the last readback plus commands sent since.
  expectedCcnt = advanceCcnt(cc, RIG_SEND_ADCV_ADV ? 4 : 2);
  cmdsAtLastCcnt = cmdsSent;

  Serial.println(F("--------------------------------------------------------------"));
  return cfgOk;
}

// =============================================================================
// Measurements with the rig's sentinel rejection
// =============================================================================
const uint32_t I_RESET = 0x03FFFFUL, I_CLEAR = 0xFC0000UL;
const uint16_t VB_RESET = 0x7FFF,    VB_CLEAR = 0x8000;

int32_t sext24(uint32_t v)
{
  if (v & 0x800000UL) v |= 0xFF000000UL;
  return (int32_t)v;
}

uint8_t lastRxI[8], lastRxV[8];

void readCurrent(float &i1, float &i2, bool &pecOk)
{
  readCommand(CMD_RDI, lastRxI);
  pecOk = checkDataPec(lastRxI);
  uint32_t r1 = (uint32_t)lastRxI[0] | ((uint32_t)lastRxI[1] << 8) | ((uint32_t)lastRxI[2] << 16);
  uint32_t r2 = (uint32_t)lastRxI[3] | ((uint32_t)lastRxI[4] << 8) | ((uint32_t)lastRxI[5] << 16);
  i1 = (pecOk && r1 != I_RESET && r1 != I_CLEAR) ?  (sext24(r1) * 1e-6f) / R_SHUNT_OHMS : NAN;
  i2 = (pecOk && r2 != I_RESET && r2 != I_CLEAR) ? -(sext24(r2) * 1e-6f) / R_SHUNT_OHMS : NAN;
}

// Raw ADC code and the voltage actually present at the VBAT1/VBAT2 pins, i.e.
// before the /DIVIDER_GAIN_G step that scales back up to the HV input.
int16_t lastVb1Raw = 0, lastVb2Raw = 0;
float lastVb1Pin = NAN, lastVb2Pin = NAN;

void readPackVoltage(float &vb1, float &vb2, bool &pecOk)
{
  readCommand(CMD_RDVB, lastRxV);
  pecOk = checkDataPec(lastRxV);
  uint16_t r1 = (uint16_t)lastRxV[2] | ((uint16_t)lastRxV[3] << 8);
  uint16_t r2 = (uint16_t)lastRxV[4] | ((uint16_t)lastRxV[5] << 8);
  bool ok1 = pecOk && r1 != VB_RESET && r1 != VB_CLEAR;
  bool ok2 = pecOk && r2 != VB_RESET && r2 != VB_CLEAR;

  lastVb1Raw = (int16_t)r1;
  lastVb2Raw = (int16_t)r2;
  lastVb1Pin = ok1 ?  (lastVb1Raw * 100e-6f) : NAN;   // VBAT1 = VB1 x 100 uV
  lastVb2Pin = ok2 ? -(lastVb2Raw * 85e-6f)  : NAN;   // VBAT2 = -(VB2 x 85 uV)

  vb1 = ok1 ? lastVb1Pin / DIVIDER_GAIN_G : NAN;
  vb2 = ok2 ? lastVb2Pin / DIVIDER_GAIN_G : NAN;
}

// =============================================================================
// Optional boot diagnostics
// =============================================================================
#if RUN_LINK_DIAGNOSTICS
void spiModeSweep()
{
  Serial.println(F("---- SPI mode sweep (RDI frame per mode) ----"));
  const uint8_t modes[4] = {SPI_MODE0, SPI_MODE1, SPI_MODE2, SPI_MODE3};
  for (uint8_t m = 0; m < 4; m++)
  {
    uint8_t rx[8];
    lastCsMicros = 0; // force a wake pulse
    wakeIfIdle();
    SPI.beginTransaction(SPISettings(1000000, MSBFIRST, modes[m]));
    digitalWrite(PIN_CS, LOW);
    txCmdBytes(CMD_RDI);
    for (uint8_t i = 0; i < 8; i++) rx[i] = SPI.transfer(0xFF);
    digitalWrite(PIN_CS, HIGH);
    SPI.endTransaction();
    Serial.print(F("  MODE")); Serial.print(m);
    printFrame(" : ", rx);
    if (checkDataPec(rx)) Serial.print(F("  <<< DPEC OK"));
    Serial.println();
    delay(5);
  }
}
#endif

bool runPecSelfTest()
{
  struct T { const char *name; uint8_t cmd[2]; uint16_t pec; };
  const T tests[] = {
    {"RDI    00 04", {0x00, 0x04}, 0x07C2},   // rig sRDI
    {"RDVB   00 06", {0x00, 0x06}, 0x9A94},   // rig sRDVBAT
    {"STCOMM 07 23", {0x07, 0x23}, 0xB9E4},   // rig STCOMM
    {"RDFLAG 00 32", {0x00, 0x32}, 0xC678},   // rig RFLAG
    {"ADI2   01 F8", {0x01, 0xF8}, 0x98C0},   // previously verified
  };
  bool all = true;
  Serial.println(F("---- PEC15 self-test ----"));
  for (const T &t : tests)
  {
    uint16_t got = pec15(t.cmd, 2);
    bool ok = got == t.pec;
    all &= ok;
    Serial.print(t.name); Serial.print(F("  got=0x")); Serial.print(got, HEX);
    Serial.println(ok ? F("  [PASS]") : F("  [FAIL]"));
  }
  return all;
}

// =============================================================================
// Setup / Loop
// =============================================================================
uint32_t resetCount = 0;
uint32_t dropChipReset = 0, dropLinkOnly = 0;
unsigned long silentStartMs = 0;
bool resetLatched = false;
unsigned long bootMs = 0;

void setup()
{
  Serial.begin(115200);
  delay(500);

  if (!runPecSelfTest())
  {
    Serial.println(F("PEC15 self-test FAILED — not starting SPI."));
    while (true) {}
  }

  pinMode(PIN_CS, OUTPUT);
  digitalWrite(PIN_CS, HIGH);
  SPI.begin();
  delay(10);

#if RUN_LINK_DIAGNOSTICS
  spiModeSweep();
#endif

  Serial.print(F("Config: GPO1 ")); Serial.print(RIG_GPO1_HIGH ? F("HIGH") : F("LOW"));
  Serial.print(F(", ADCV/ADV ")); Serial.print(RIG_SEND_ADCV_ADV ? F("on") : F("off"));
  Serial.print(F(", poll ")); Serial.print(POLL_PERIOD_MS); Serial.println(F(" ms"));

  adbms2950Init();
  bootMs = millis();
  Serial.println(F("ADBMS2950B reader started (rig sequence)."));
}

void loop()
{
  static unsigned long lastPoll = 0, lastPrint = 0;
  static uint32_t cycles = 0, badPec = 0;
  unsigned long now = millis();
  if (now - lastPoll < POLL_PERIOD_MS) return;
  lastPoll = now;

  // ---- rig adbmsPackMeasurement() cycle ----
  sendCommand(CMD_UNMUTE, false);
#if RIG_SEND_ADCV_ADV
  sendCommand(CMD_ADCV);
  sendCommand(CMD_ADV_0TO8);
#endif

  float i1, i2, vb1, vb2;
  bool pecOkV, pecOkI;
  readPackVoltage(vb1, vb2, pecOkV);
  readCurrent(i1, i2, pecOkI);
  cycles++;
  if (!pecOkV || !pecOkI) badPec++;

  // Watch FLAG every good cycle; print only when it changes, so a fault bit
  // that sets ahead of a reset is caught with its timestamp.
#if !PRINT_MINIMAL
  if (pecOkV && pecOkI)
  {
    static uint8_t lastFlag[6];
    static bool haveFlag = false;
    uint8_t fl[6], fc;
    if (readRegister(CMD_RDFLAG, fl, fc) && (!haveFlag || memcmp(fl, lastFlag, 6) != 0))
    {
      Serial.print(F("t=")); Serial.print(now - bootMs);
      Serial.print(F(" ms  FLAG change: ")); printHex6(fl);
      Serial.println();
      memcpy(lastFlag, fl, 6);
      haveFlag = true;
    }
  }
#endif

  // ---- link state transitions (all-FF = far end silent) ----
#if !PRINT_MINIMAL
  static int8_t linkUp = -1;  // unknown at boot
  bool allFF = true;
  for (uint8_t k = 0; k < 8; k++) if (lastRxV[k] != 0xFF) { allFF = false; break; }
  int8_t upNow = (pecOkV && pecOkI) ? 1 : (allFF ? 0 : linkUp);
  if (upNow != linkUp)
  {
    Serial.print(F("t=")); Serial.print(now - bootMs);
    if (!upNow)
    {
      Serial.println(F(" ms  LINK SILENT (all-FF)"));
      silentStartMs = now;
    }
    else
    {
      Serial.print(F(" ms  LINK UP (PEC OK)"));
      if (linkUp == 0)
      {
        // CCNT is kept non-zero by the marker below, so a 0 here means the
        // chip reset (POR/brownout) during the silence; non-zero means only
        // the isoSPI link dropped and the chip kept its state.
        uint8_t c = frameCcnt(lastRxV);
        Serial.print(F(" after ")); Serial.print(now - silentStartMs);
        Serial.print(F(" ms silent, CCNT=")); Serial.print(c);
        if (c == 0) { dropChipReset++; Serial.print(F(" -> CHIP RESET during silence")); }
        else        { dropLinkOnly++;  Serial.print(F(" -> LINK-ONLY dropout (chip kept state)")); }
      }
      Serial.println();
    }
    linkUp = upNow;
  }
#endif

  // ---- reset detection: CCNT must follow the commands we sent ----
  if (pecOkV)
  {
    uint8_t ccnt = frameCcnt(lastRxV);
    uint8_t expect = advanceCcnt(expectedCcnt, cmdsSent - cmdsAtLastCcnt);
    bool looksReset = (ccnt == 0 && expect != 0) || (ccnt <= 3 && expect > 3);
    if (looksReset && !resetLatched)
    {
      resetCount++;
      resetLatched = true;
#if !PRINT_MINIMAL
      Serial.print(F("t=")); Serial.print(now - bootMs);
      Serial.print(F(" ms  CCNT=")); Serial.print(ccnt);
      Serial.print(F(" expected=")); Serial.print(expect);
      Serial.print(F("  <<< DEVICE RESET #")); Serial.println(resetCount);
      printFrame("   RAW RDVB : ", lastRxV);
      printFrame("  RAW RDI : ", lastRxI);
      Serial.println();

      uint8_t rdA[6], cc;
      bool okA = readRegister(CMD_RDCFGA, rdA, cc);
      Serial.print(F("   CFGA now: ")); printHex6(rdA);
      Serial.println(okA ? F("[DPEC OK]") : F("[DPEC FAIL]"));
      printFlagStat("   after reset ");
#endif
#if AUTO_REINIT_ON_RESET
      adbms2950Init();
      resetLatched = false;
      return;
#endif
    }
    expectedCcnt = ccnt;
    cmdsAtLastCcnt = cmdsSent;

    // Marker: keep CCNT non-zero so the next reset is distinguishable. WRCFGB
    // rewrites the same rig value and never touches CFGA/GPOs.
    if (ccnt == 0 && pecOkI)
    {
      writeCommand(CMD_WRCFGB, cfgbTx);
      resetLatched = false;
    }
  }

  // ---- decimated output (logger format unchanged) ----
  if (now - lastPrint >= PRINT_PERIOD_MS)
  {
    lastPrint = now;
    Serial.print(F("I1: "));  Serial.print(i1, 4);  Serial.print(F(" A  "));
    Serial.print(F("I2: "));  Serial.print(i2, 4);  Serial.print(F(" A  "));
    Serial.print(F("PEC "));  Serial.print(pecOkI ? F("OK") : F("FAIL"));
    Serial.print(F("   |   "));
    Serial.print(F("VB1: ")); Serial.print(vb1, 3); Serial.print(F(" V  "));
    Serial.print(F("VB2: ")); Serial.print(vb2, 3); Serial.print(F(" V  "));
    Serial.print(F("PEC "));  Serial.println(pecOkV ? F("OK") : F("FAIL"));

#if !PRINT_MINIMAL
    printFrame("   RAW RDI : ", lastRxI);
    printFrame("  RAW RDVB : ", lastRxV);
    Serial.print(F("  CCNT=")); Serial.print(frameCcnt(lastRxV));
    Serial.print(F("  cycles=")); Serial.print(cycles);
    Serial.print(F(" badPEC=")); Serial.print(badPec);
    Serial.print(F(" resets=")); Serial.print(resetCount);
    Serial.print(F(" drops(chipReset/linkOnly)=")); Serial.print(dropChipReset);
    Serial.print('/'); Serial.print(dropLinkOnly);
    Serial.println();
#endif
  }
}
