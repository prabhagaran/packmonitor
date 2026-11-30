/**
 * @file    adbms2950_lib_wrapper.c
 * @brief   High-level library wrapper implementation for ADBMS2950 device.
 *
 * @details
 * This module provides the functional interface for:
 *   - Configuration register read/write for ADBMS2950 & ADBMS6830
 *   - PWM generation for balancing
 *   - Reading voltage, current, auxiliary channels
 *   - PEC validation and data decoding
 *   - Conversion of ADC raw register response into engineering values
 *   - Updating APP/BSW monitoring variables
 *
 * All SPI transfers and timing dependencies are handled by:
 *   - bms_spi.c (SPI abstraction)
 *
 * This file interacts with:
 *   - Command tables (adbms2950_cmd_list)
 *   - Data structures (adbms2950_data_types)
 *   - Monitoring configuration (adbms2950_config)
 *   - External signal database (appBsw_signal_db)
 *
 * @version 2.0.1
 * author   simtestlab software team
 */
#include "DAVE.h"
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "adbms2950_cmd_list.h"
#include "adbms2950_data_types.h"
#include "adbms2950_lib_wrapper.h"
#include "bms_spi.h"
#include "adbms2950_utils.h"
#include "app_bsw_signal_db.h"
#include "adbms2950_config.h"

/* ========================================================================== */
/*                         GLOBAL DATA BUFFERS (SPI FRAMES)                   */
/* ========================================================================== */

/**
 * @brief Transmit data buffer for IC frames.
 */
uint8_t txData[ADBMS2950_IC][ADBMS29_DATA_LEN];

/**
 * @brief Receive data buffer for IC frames.
 */
uint8_t rxData[ADBMS2950_IC][ADBMS29_DATA_LEN];

uint8_t rxData_A[ADBMS2950_IC][ADBMS29_DATA_LEN];

uint8_t rxData_B[ADBMS2950_IC][ADBMS29_DATA_LEN];

/**
 * @brief PEC values for rx buffer validation.
 */
uint16_t rxPec[ADBMS2950_IC];

/**
 * @brief Command count per IC.
 */
uint8_t rxCc[ADBMS2950_IC];

/* ========================================================================== */
/*                    INTERNAL MEASUREMENT TEMPORARY VARIABLES                */
/* ========================================================================== */

/**
 * @brief Internal hold value: voltage channel 1.
 */
static volatile float drv_adbms2950_V1 = 0.0f;
/** @brief Voltage channel 2. */
static volatile float drv_adbms2950_V2 = 0.0f;
/** @brief Voltage channel 3. */
static volatile float drv_adbms2950_V3 = 0.0f;
/** @brief Voltage channel 4. */
static volatile float drv_adbms2950_V4 = 0.0f;
/** @brief Voltage channel 5. */
static volatile float drv_adbms2950_V5 = 0.0f;
/** @brief Voltage channel 6. */
static volatile float drv_adbms2950_V6 = 0.0f;
/** @brief Voltage channel 7. */
static volatile float drv_adbms2950_V7 = 0.0f;
/** @brief Voltage channel 8. */
static volatile float drv_adbms2950_V8 = 0.0f;
/** @brief Voltage channel 9. */
static volatile float drv_adbms2950_V9 = 0.0f;
/** @brief Voltage channel 10. */
static volatile float drv_adbms2950_V10 = 0.0f;

/** @brief VB1 voltage measurement. */
static volatile float drv_adbms2950_VB1 = 0.0f;
/** @brief VB2 voltage measurement. */
static volatile float drv_adbms2950_VB2 = 0.0f;

/** @brief Current channel I1 value. */
static volatile float drv_adbms2950_RDI_I1 = 0.0f;
/** @brief Current channel I2 value. */
static volatile float drv_adbms2950_RDI_I2 = 0.0f;

static volatile float drv_adbms2950_VREF1P25 = 0.0f;

static volatile float drv_adbms2950_TMP1 = 0.0f;

static volatile float drv_adbms2950_VREG = 0.0f;

float BMS_VREF1P25 = 0.0f;
float BMS_TMP1 = 0.0f;
float BMS_VREG = 0.0f;

/* ========================================================================== */
/*                   EXTERNAL MONITORING VARIABLE STORAGE BUFFERS            */
/* ========================================================================== */

/**
 * @brief Array containing all measured ADBMS2950 variables.
 */
float measuredVariables[ADBMS2950_BAT_PACK_MON_VAR_COUNT];

/**
 * @brief Validity flags for each measurement variable.
 */
bool measuredStatus[ADBMS2950_BAT_PACK_MON_VAR_COUNT];

/**
 * @brief Array containing external (postprocessed) BMS monitoring variables.
 */
float externalVariables[ADBMS2950_BAT_PACK_MON_BMS_NUM_VARIABLES];

/**
 * @brief Validity flags for external monitoring variables.
 */
bool variableStatus[ADBMS2950_BAT_PACK_MON_BMS_NUM_VARIABLES];

/* ========================================================================== */
/*                        DIAGNOSTIC SUPPORT VARIABLES                         */
/* ========================================================================== */

uint32_t packCurrent;
float voltage1;
float voltage2;

float packCurrent1;
float packCurrent2;

static uint8_t drv_adbms2950_adg728ReadWrite = 0;
static uint8_t drv_adbms2950_adg728Input = 0x02;
/* ========================================================================== */
/*                  DEVICE REGISTER STRUCTURE INSTANCES (IC DATA)             */
/* ========================================================================== */

/**
 * @brief ADBMS2950 IC register map instance (MUX-based).
 */
typedef struct
{
    ad29_cfa_t cfa_Tx; /**< TX structure for CFGA. */
    ad29_cfa_t cfa_Rx; /**< RX structure for CFGA. */

    ad29_cfb_t cfb_Tx; /**< TX structure for CFGB. */
    ad29_cfb_t cfb_Rx; /**< RX structure for CFGB. */

} ic_ad29_t;



/* ========================================================================== */
/*                   GLOBAL IC INSTANCES 1 ADBMS2950         */
/* ========================================================================== */

/**
 * @brief IC instance for ADBMS2950.
 */
ic_ad29_t ic_ad29;


// Static filter instances
static MovingAverageFilter linkVoltageFilter;
static MovingAverageFilter fuseVoltageFilter;
static CurrentMovingAverageFilter currentFilterI1;
static CurrentMovingAverageFilter currentFilterI2;
static bool filtersInitialized = false;

// Filter initialization function
static void init_all_filters(void) {
    if (!filtersInitialized) {
        filter_init(&linkVoltageFilter);
        filter_init(&fuseVoltageFilter);
        current_filter_init(&currentFilterI1);
        current_filter_init(&currentFilterI2);
        filtersInitialized = true;
    }
}

/* ========================================================================== */
/*                                RESET CONFIG                                 */
/* ========================================================================== */

/**
 * @brief Reset configuration registers for ADBMS2950 & ADBMS6830.
 */
void bms_resetConfig(void)
{
    uint64_t const ad29_cfaDefault = 0x30073200014;
    uint64_t const ad29_cfbDefault = 0xF00100000000;

    memcpy(&ic_ad29.cfa_Tx, &ad29_cfaDefault, ADBMS29_DATA_LEN);
    memcpy(&ic_ad29.cfb_Tx, &ad29_cfbDefault, ADBMS29_DATA_LEN);
}

/* ========================================================================== */
/*                           DEVICE INITIALIZATION                             */
/* ========================================================================== */

void bms2950_init(void)
{
    bms_resetConfig();
}

/* ========================================================================== */
/*                        CONFIG REGISTER WRITE FUNCTIONS                      */
/* ========================================================================== */

/**
 * @brief Write Configuration Register A to the ADBMS2950 & ADBMS6830 ICs.
 */
void bms_writeConfigA(void)
{
    memcpy(txData[0], &ic_ad29.cfa_Tx, ADBMS29_DATA_LEN);

    bms_transmitData(WRCFGA, txData);
}

/**
 * @brief Write Configuration Register B to the ADBMS2950 & ADBMS6830 ICs.
 */
void bms_writeConfigB(void)
{
    memcpy(txData[0], &ic_ad29.cfb_Tx, ADBMS29_DATA_LEN);

    bms_transmitData(WRCFGB, txData);
}

/* ========================================================================== */
/*                               PWM GENERATION                                */
/* ========================================================================== */

/**
 * @brief Write PWM block A (PWM1–PWM12) to all downstream ICs.
 */
void bms_writePwmA(void)
{
    memset(txData[0], 0x00, ADBMS29_DATA_LEN);

    bms_transmitData(WRPWM1, txData);
}

/**
 * @brief Write PWM block B (PWM13–PWM16) to all ICs.
 */
void bms_writePwmB(void)
{
    memset(txData[0], 0x00, ADBMS29_DATA_LEN);

    bms_transmitData(WRPWM2, txData);
}

/* ========================================================================== */
/*                            GPIO / GPO CONTROL                               */
/* ========================================================================== */

/**
 * @brief Set GPO4 and GPO5 on all ICs using a 2-bit encoded mode.
 */
void bms68_setGpo45(uint8_t twoBitIndex)
{

    bms_writeConfigA();
}

/* ========================================================================== */
/*                        CONFIG REGISTER READ FUNCTIONS                       */
/* ========================================================================== */

void bms_readSid(void)
{
    bms_receiveData(RDSID, rxData, rxPec, rxCc);
    printf("SID: \n");
    bms_checkRxPec(rxData, rxPec, rxCc);
}

void bms_readConfigA(void)
{
    bms_receiveData(RDCFGA, rxData, rxPec, rxCc);
    printf("CFGA: \n");
    bms_checkRxPec(rxData, rxPec, rxCc);

    memcpy(rxData_A[0], &rxData, ADBMS29_DATA_LEN);
}

void bms_readConfigB(void)
{
    bms_receiveData(RDCFGB, rxData, rxPec, rxCc);
    printf("CFGB: \n");
    bms_checkRxPec(rxData, rxPec, rxCc);
    memcpy(rxData_B[0], &rxData, ADBMS29_DATA_LEN);
}

void sendWakeUp()
{
	bms_transmitCmd(UNMUTE);
}
/* ========================================================================== */
/*                        ADC CONVERSION CONTROL COMMAND                       */
/* ========================================================================== */


void bms_startAdcvmeasurement(void)
{
    bms_transmitCmd((uint8_t *)&ADCV);
}

void bms_startAdvCont(void)
{
    bms_transmitCmd((uint8_t *)&ADV);
}

void bms_startAdxCont(void)
{
    bms_transmitCmd((uint8_t *)&ADX);
}

void bms_adv_0to8(void)
{
    bms_transmitCmd(DRV_ADBMS2950_CMD_ADV_0TO8);
}

void bms_startAdi1And2Cont(void)
{
    bms_transmitCmd((uint8_t *)&ADI1);
    bms_transmitCmd((uint8_t *)&ADI2);
}

/* ========================================================================== */
/*                        GENERAL CONTROL COMMANDS                             */
/* ========================================================================== */

void bms_stopDischarge(void)
{
    bms_transmitCmd(SRST);
}

void bms_softReset(void)
{
    bms_transmitCmd(SRST);
}

/**
 * @brief Configure GPO pins on the ADBMS2950 device.
 */
void bms29_setGpo(void)
{
    bms_writeConfigA();
}

void filter_init(MovingAverageFilter* filter) {
    for (int i = 0; i < FILTER_WINDOW_SIZE; i++) {
        filter->buffer[i] = 0.0f;
    }
    filter->index = 0;
    filter->sum = 0.0f;
    filter->count = 0;
}

float filter_apply(MovingAverageFilter* filter, float new_value) {
    // Remove oldest value from sum if buffer is full
    if (filter->count < FILTER_WINDOW_SIZE) {
        filter->count++;
    } else {
        filter->sum -= filter->buffer[filter->index];
    }

    // Add new value
    filter->buffer[filter->index] = new_value;
    filter->sum += new_value;

    // Move index
    filter->index = (filter->index + 1) % FILTER_WINDOW_SIZE;

    // Return average
    return filter->sum / filter->count;
}

void current_filter_init(CurrentMovingAverageFilter* filter) {
    for (int i = 0; i < CURRENT_FILTER_WINDOW; i++) {
        filter->buffer[i] = 0.0f;
    }
    filter->index = 0;
    filter->sum = 0.0f;
    filter->count = 0;
}

float current_filter_apply(CurrentMovingAverageFilter* filter, float new_value) {
    if (filter->count < CURRENT_FILTER_WINDOW) {
        filter->count++;
    } else {
        filter->sum -= filter->buffer[filter->index];
    }

    filter->buffer[filter->index] = new_value;
    filter->sum += new_value;
    filter->index = (filter->index + 1) % CURRENT_FILTER_WINDOW;

    return filter->sum / filter->count;
}

/* ========================================================================== */
/*                   VARIABLE / SIGNAL DATABASE UPDATE FUNCTIONS               */
/* ========================================================================== */

void drv_adbms2950_setVariable(adbms2950_battery_pack_monitoring_pre_variables var,
                               float value,
                               bool isValueValid)
{
    if (var < ADBMS2950_BAT_PACK_MON_VAR_COUNT && isValueValid)
    {
        measuredVariables[var] = value;
        measuredStatus[var] = isValueValid;
    }
    else if (var < ADBMS2950_BAT_PACK_MON_VAR_COUNT)
    {
        measuredStatus[var] = isValueValid;
    }
}



/* ========================================================================== */
/*                         RESPONSE CONVERSION UTILITIES                       */
/* ========================================================================== */

uint32_t drv_adbms2950_genMaskLowZeros(uint8_t bits)
{
#define U32_MAX 0xFFFFFFFF
    return (U32_MAX >> bits) << bits;
}

int32_t drv_adbms2950_convertResponseToSigned(uint32_t unsignedResponse,
                                              const uint8_t bits)
{
    int32_t signedResult;

    if (bits <= 32u && bits != 0u)
    {
        if (1u == unsignedResponse >> (bits - 1u))
            unsignedResponse |= drv_adbms2950_genMaskLowZeros(bits);
    }

    memcpy(&signedResult, &unsignedResponse, sizeof(uint32_t));
    return signedResult;
}

/* ========================================================================== */
/*                         REGISTER READ FUNCTIONS (ADC)                       */
/* ========================================================================== */


static int32_t adbms2950_convert24(uint32_t raw)
{
    if (raw & 0x800000U)
    {
        raw |= 0xFF000000U;   // Sign extend
    }
    return (int32_t)raw;
}

void read_RDI(void)
{
    // Initialize filters on first call
    init_all_filters();

    bms_receiveData(RDI, rxData, rxPec, rxCc);
    if (!bms_checkRxPec(rxData, rxPec, rxCc))
    {
        drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_PACK_CURRENT_I1, 0.0f, false);
        drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_PACK_CURRENT_I2, 0.0f, false);
        return;
    }
        const uint8_t BitsInResponse = 24;
        const uint32_t RESET_VALUE = 0x03FFFF;
        const uint32_t CLEAR_VALUE = 0xFC0000;
        uint32_t unsignedResponse = 0;
        /* ---- Channel I1 ---- */
        unsignedResponse = ((uint32_t)rxData[0][0]) |
                ((uint32_t)rxData[0][1] << 8) |
                ((uint32_t)rxData[0][2] << 16);

        if (unsignedResponse != RESET_VALUE && unsignedResponse != CLEAR_VALUE )
        {
        	float ADI1 = adbms2950_convert24(unsignedResponse);
        	drv_adbms2950_RDI_I1 = ADI1 * DRV_ADBMS2950_MICRO;
        	ADI1 = drv_adbms2950_RDI_I1 / DRV_ADBMS2950_R_SENSE;
        	if (fabs(ADI1) < CURRENT_SCALE_FACTOR)
        	{
        		ADI1 = 0.0f;
        	}
            ADI1 = current_filter_apply(&currentFilterI1, ADI1);
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_PACK_CURRENT_I1, ADI1, true);
        }
        else
        {
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_PACK_CURRENT_I1, 0.f, false);
        }

        /* ---- Channel I2 ---- */
        unsignedResponse = ((uint32_t)rxData[0][3]) |
                ((uint32_t)rxData[0][4] << 8) |
                ((uint32_t)rxData[0][5] << 16);

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
        	float ADI2 = adbms2950_convert24(unsignedResponse);
        	drv_adbms2950_RDI_I2 = ADI2 * -1.0f * DRV_ADBMS2950_MICRO;
        	ADI2 = drv_adbms2950_RDI_I2 / DRV_ADBMS2950_R_SENSE;
        	if (fabs(ADI2) < CURRENT_SCALE_FACTOR)
        	{
        		ADI2 = 0.0f;
        	}
        	ADI2 = current_filter_apply(&currentFilterI2, ADI2);
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_PACK_CURRENT_I2, ADI2, true);
        }
        else
        {
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_PACK_CURRENT_I2, 0.f, false);
        }

}


/* ========================================================================== */
/*                          READ VOLTAGE BLOCK RDVB                            */
/* ========================================================================== */

void read_RDVB(void)
{
    bms_receiveData(RDVB, rxData, rxPec, rxCc);
    bool pecValid = bms_checkRxPec(rxData, rxPec, rxCc);

    if (pecValid)
    {
        const uint8_t BitsInResponse = 16;
        const uint16_t RESET_VALUE = 0x7FFF;
        const uint16_t CLEAR_VALUE = 0x8000;

        uint16_t unsignedResponse = 0;

        /* VBAT1 ------------------------------------------------------------ */
        unsignedResponse = *((uint16_t *)(rxData[0] + 2));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float VBAT1 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            VBAT1 *= 100.f * DRV_ADBMS2950_MICRO;
            drv_adbms2950_VB1 = VBAT1;
            VBAT1 *= (R_3_6MOhm + R_9_1kOhm) / R_9_1kOhm;
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_BATT_POS, VBAT1, true);
        }
        else
        {
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_BATT_POS, 0.f, false);
        }

        /* VBAT2 ------------------------------------------------------------ */
        unsignedResponse = *((uint16_t *)(rxData[0] + 4));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float VBAT2 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            VBAT2 *= (-85.f) * DRV_ADBMS2950_MICRO; //Different scaling for B result registers
            drv_adbms2950_VB2 = VBAT2;
            VBAT2 *= (R_3_6MOhm + R_9_1kOhm) / R_9_1kOhm;
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_BATT_NEG, VBAT2, true);
        }
        else
        {
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_BATT_NEG, 0.f, false);
        }
    }
    else
    {
        drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_BATT_POS, 0.f, false);
        drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_BATT_NEG, 0.f, false);
    }
}

/* ========================================================================== */
/*                     READ VOLTAGE BLOCKS RDV1A / RDV1B                       */
/* ========================================================================== */

/* -------------------------------------------------------------------------- */
/* RDV1B                                                                     */
/* -------------------------------------------------------------------------- */

void read_RDXA(void)
{
    bms_receiveData(RDXA, rxData, rxPec, rxCc);
    bool pecValid = bms_checkRxPec(rxData, rxPec, rxCc);

    if (pecValid)
    {
        const uint8_t BitsInResponse = 16;
        const uint16_t RESET_VALUE = 0x7FFF;
        const uint16_t CLEAR_VALUE = 0x8000;

        uint16_t unsignedResponse = 0;

        unsignedResponse = *((uint16_t *)(rxData[0]));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
        	BMS_VREF1P25 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
        	BMS_VREF1P25 *= 100.f * DRV_ADBMS2950_MICRO;
            drv_adbms2950_VREF1P25 = BMS_VREF1P25;
        }
        else
        {
        	drv_adbms2950_VREF1P25 = 0.0f;
        }

        unsignedResponse = *((uint16_t *)(rxData[0] + 2));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
        	BMS_TMP1 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
        	BMS_TMP1 = (BMS_TMP1 / 61.8) - 250;
            drv_adbms2950_TMP1 = BMS_TMP1;
        }
        else
        {
            drv_adbms2950_TMP1 = 0.0f;
        }

        unsignedResponse = *((uint16_t *)(rxData[0] + 4));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
        	BMS_VREG = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
        	BMS_VREG *= 240.f * DRV_ADBMS2950_MICRO;
            drv_adbms2950_VREG = BMS_VREG;
        }
        else
        {
            drv_adbms2950_VREG = 0.0f;
        }
    }
    else
    {
    	drv_adbms2950_VREF1P25 = 0.0f;

    	drv_adbms2950_TMP1 = 0.0f;

    	drv_adbms2950_VREG = 0.0f;
    }
}


void read_RDV1A(void)
{
    // Initialize filters on first call
    init_all_filters();

    bms_receiveData(RDV1A, rxData, rxPec, rxCc);
    bool pecValid = bms_checkRxPec(rxData, rxPec, rxCc);

    if (pecValid)
    {
        const uint8_t BitsInResponse = 16;
        const uint16_t RESET_VALUE = 0x7FFF;
        const uint16_t CLEAR_VALUE = 0x8000;
        float V3_link_voltage;
        uint16_t unsignedResponse = 0;

        /* V1: Shunt Temperature ------------------------------------------ */
        unsignedResponse = *((uint16_t *)(rxData[0]));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V1 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V1 *= 100.f * DRV_ADBMS2950_MICRO;
            drv_adbms2950_V1 = V1; // 0.742599964 // 0.0423000008
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_SHUNT_TEMP, V1, true);
        }
        else
        {
            drv_adbms2950_V1 = 0.0f;
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_SHUNT_TEMP, 0.f, false);
        }

        /* V2: Fuse Voltage ----------------------------------------------- */
        unsignedResponse = *((uint16_t *)(rxData[0] + 2));

        if (unsignedResponse != RESET_VALUE && unsignedResponse != CLEAR_VALUE)
        {
            float V2 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V2 = V2 * (100.f * DRV_ADBMS2950_MICRO);
        	if (fabs(V2) < FUSE_VOLTAGE_SCALE_FACTOR)
        	{
        		V2 = 0.0f;
        	}
        	drv_adbms2950_V2 = V2;
        	if(V2 <= 0)
        	{
        		// Datasheet/UG Eq. (4): VHVx = gain * Vx,REF1P25 + VREF1P25
        		V2 = (HV_GAIN * V2) + VREF1P25;
        		V2 -= VREF1P25;
        	}
        	else
        	{
        		V2 = (HV_GAIN * V2) + VREF1P25;
        	}
//            V2 = filter_apply(&fuseVoltageFilter, V2);
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_FUSE_VOLTAGE, V2, true);
        }
        else
        {
            drv_adbms2950_V2 = 0.0f;
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_FUSE_VOLTAGE, 0.f, false);
        }

        /* V3: Link Voltage ----------------------------------------------- */
        unsignedResponse = *((uint16_t *)(rxData[0] + 4)); // 36 voltage = 12703;

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V3 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V3 = V3 * (100.f * DRV_ADBMS2950_MICRO);
            if (fabs(V3) < LINK_VOLTAGE_SCALE_FACTOR)
            {
            	V3 = 0.0f;
            }
        	drv_adbms2950_V3 = V3;

        	if(V3 <= 0)
        	{
        		// Datasheet/UG Eq. (4): VHVx = gain * Vx,REF1P25 + VREF1P25
        		V3_link_voltage = (HV_GAIN * V3) + VREF1P25;
        		V3_link_voltage -= VREF1P25;
        	}
        	else
        	{
        		V3_link_voltage = (HV_GAIN * V3) + VREF1P25;
        	}
//        	V3_link_voltage = filter_apply(&linkVoltageFilter, V3_link_voltage);
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_LINK_VOLTAGE, V3_link_voltage, true);
        }
        else
        {
            drv_adbms2950_V3 = 0.0f;
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_LINK_VOLTAGE, 0.f, false);
        }
    }
    else
    {
        drv_adbms2950_V1 = 0.0f;
        drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_SHUNT_TEMP, 0.f, false);

        drv_adbms2950_V2 = 0.0f;
        drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_FUSE_VOLTAGE, 0.f, false);

        drv_adbms2950_V3 = 0.0f;
        drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_LINK_VOLTAGE, 0.f, false);
    }
}


/* -------------------------------------------------------------------------- */
/* RDV1B                                                                     */
/* -------------------------------------------------------------------------- */

void read_RDV1B(void)
{
    bms_receiveData(RDV1B, rxData, rxPec, rxCc);
    bool pecValid = bms_checkRxPec(rxData, rxPec, rxCc);

    if (pecValid)
    {
        const uint8_t BitsInResponse = 16;
        const uint16_t RESET_VALUE = 0x7FFF;
        const uint16_t CLEAR_VALUE = 0x8000;

        uint16_t unsignedResponse = 0;

        /* V4: HVISO POS -------------------------------------------------- */
        unsignedResponse = *((uint16_t *)(rxData[0]));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V4 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V4 *= 100.f * DRV_ADBMS2950_MICRO;
            drv_adbms2950_V4 = V4;
            V4 *= (R_4_5MOhm + R_12kOhm) / R_12kOhm;
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_HVISO_POS_VOLTAGE, V4, true);
        }
        else
        {
            drv_adbms2950_V4 = 0.0f;
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_HVISO_POS_VOLTAGE, 0.f, false);
        }

        /* V5: HVISO NEG -------------------------------------------------- */
        unsignedResponse = *((uint16_t *)(rxData[0] + 2));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V5 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V5 *= 100.f * DRV_ADBMS2950_MICRO;
            drv_adbms2950_V5 = V5;
            V5 *= (R_4_5MOhm + R_12kOhm) / R_12kOhm;
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_HVISO_NEG_VOLTAGE, V5, true);
        }
        else
        {
            drv_adbms2950_V5 = 0.0f;
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_HVISO_NEG_VOLTAGE, 0.f, false);
        }

        /* V6: MUX Value -------------------------------------------------- */
        unsignedResponse = *((uint16_t *)(rxData[0] + 4));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V6 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V6 *= 100.f * DRV_ADBMS2950_MICRO;
            drv_adbms2950_V6 = V6;
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_MUX_VALUE, V6, true);
        }
        else
        {
            drv_adbms2950_V6 = 0.0f;
            drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_MUX_VALUE, 0.f, false);
        }
    }
    else
    {
        drv_adbms2950_V4 = 0.0f;
        drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_HVISO_POS_VOLTAGE, 0.f, false);

        drv_adbms2950_V5 = 0.0f;
        drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_HVISO_NEG_VOLTAGE, 0.f, false);

        drv_adbms2950_V6 = 0.0f;
        drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_MUX_VALUE, 0.f, false);
    }
}

/* ========================================================================== */
/*                        RDV1C / RDV1D / RDV2C / RDV2D FUNCTIONS              */
/* ========================================================================== */

void read_RDV1C(void)
{
    bms_receiveData(RDV1C, rxData, rxPec, rxCc);
    bool pecValid = bms_checkRxPec(rxData, rxPec, rxCc);

    if (pecValid)
    {
        const uint8_t BitsInResponse = 16;
        const uint16_t RESET_VALUE = 0x7FFF;
        const uint16_t CLEAR_VALUE = 0x8000;

        uint16_t unsignedResponse = 0;

        /* V7: -------------------------------------------------- */
        unsignedResponse = *((uint16_t *)(rxData[0]));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V7 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V7 *= 100.f * DRV_ADBMS2950_MICRO;
            drv_adbms2950_V7 = V7;
        }
        else
        {
            drv_adbms2950_V7 = 0.0f;
        }

        /* V8:  -------------------------------------------------- */
        unsignedResponse = *((uint16_t *)(rxData[0] + 2));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V8 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V8 *= 100.f * DRV_ADBMS2950_MICRO;
            drv_adbms2950_V8 = V8;
        }
        else
        {
            drv_adbms2950_V8 = 0.0f;
        }

    }
    else
    {
        drv_adbms2950_V7 = 0.0f;
        drv_adbms2950_V8 = 0.0f;
    }
}

void read_RDV1D(void)
{
    bms_receiveData(RDV1D, rxData, rxPec, rxCc);
    bool pecValid = bms_checkRxPec(rxData, rxPec, rxCc);

    if (pecValid)
    {
        const uint8_t BitsInResponse = 16;
        const uint16_t RESET_VALUE = 0x7FFF;
        const uint16_t CLEAR_VALUE = 0x8000;

        uint16_t unsignedResponse = 0;

        /* V7:  -------------------------------------------------- */
        unsignedResponse = *((uint16_t *)(rxData[0]));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V7 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V7 *= 100.f * DRV_ADBMS2950_MICRO;
            drv_adbms2950_V7 = V7;
        }
        else
        {
            drv_adbms2950_V7 = 0.0f;
        }

        /* V8: -------------------------------------------------- */
        unsignedResponse = *((uint16_t *)(rxData[0] + 2));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V8 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V8 *= 100.f * DRV_ADBMS2950_MICRO;
            drv_adbms2950_V8 = V8;
        }
        else
        {
            drv_adbms2950_V8 = 0.0f;
        }

        /* V9:  -------------------------------------------------- */
        unsignedResponse = *((uint16_t *)(rxData[0] + 4));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V9 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V9 *= -85.f * DRV_ADBMS2950_MICRO; //Different scaling for B result registers
            drv_adbms2950_V9 = V9;
        }
        else
        {
            drv_adbms2950_V9 = 0.0f;
        }
    }
    else
    {
        drv_adbms2950_V7 = 0.0f;
        drv_adbms2950_V8 = 0.0f;
        drv_adbms2950_V9 = 0.0f;
    }
}

void read_RDV2C(void)
{
    bms_receiveData(RDV2C, rxData, rxPec, rxCc);

    bool pecValid = bms_checkRxPec(rxData, rxPec, rxCc);

    if (pecValid)
    {
        const uint8_t BitsInResponse = 16;
        const uint16_t RESET_VALUE = 0x7FFF;
        const uint16_t CLEAR_VALUE = 0x8000;
        uint16_t unsignedResponse = 0;

        /* V9:  -------------------------------------------------- */
        unsignedResponse = *((uint16_t *)(rxData[0]));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V9 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V9 *= -85.f * DRV_ADBMS2950_MICRO;  //Different scaling for B result registers
            drv_adbms2950_V9 = V9;
        }
        else
        {
            drv_adbms2950_V9 = 0.0f;
        }

        /* V10: -------------------------------------------------- */
        unsignedResponse = *((uint16_t *)(rxData[0] + 2));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V10 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V10 *= -85.f * DRV_ADBMS2950_MICRO;  //Different scaling for B result registers
            drv_adbms2950_V10 = V10;
        }
        else
        {
            drv_adbms2950_V10 = 0.0f;
        }
    }
    else
    {
        drv_adbms2950_V9 = 0.0f;
        drv_adbms2950_V10 = 0.0f;
    }
}

void read_RDV2D(void)
{
    bms_receiveData(RDV2D, rxData, rxPec, rxCc);

    bool pecValid = bms_checkRxPec(rxData, rxPec, rxCc);

    if (pecValid)
    {
        const uint8_t BitsInResponse = 16;
        const uint16_t RESET_VALUE = 0x7FFF;
        const uint16_t CLEAR_VALUE = 0x8000;

        uint16_t unsignedResponse = 0;

        unsignedResponse = *((uint16_t *)(rxData[0]));

        if (RESET_VALUE != unsignedResponse && CLEAR_VALUE != unsignedResponse)
        {
            float V10 = drv_adbms2950_convertResponseToSigned(unsignedResponse, BitsInResponse);
            V10 *= -85.f * DRV_ADBMS2950_MICRO;  //Different scaling for B result registers
            drv_adbms2950_V10 = V10;
        }
        else
        {
            drv_adbms2950_V10 = 0.0f;
        }
    }
    else
    {
        drv_adbms2950_V10 = 0.0f;
    }
}



/* ========================================================================== */
/*                                 WRITE COMM                                   */
/* ========================================================================== */

void write_WRCOMM(void)
{


    if(0 == drv_adbms2950_adg728ReadWrite) //Write
    {
       /* Set up the I2C transmission which will write config byte to ADG728. Note that this does not start until a STCOMM is sent to adbms2950. */
    	txData[0u][0u] = 0x68; //ICOM (create start condition, 0110) + FCOM (Expect ack from adg728 so generate nack (no pull down), 1000) for byte 0
    	txData[0u][1u] = 0x9a; //Byte 0 (ADG728 i2c adress (1001101) + write bit 0)
    	txData[0u][2u] = 0x09; //ICOM (no action before (blank), 0000) + FCOM (Expect ack from adg728 so generate nack (no pull down) + stop, 1001) for byte 1
    	txData[0u][3u] = drv_adbms2950_adg728Input; //Byte 1, activate relevant mux input
    	txData[0u][4u] = 0x78; //ICOM (no transmit, 0111) + FCOM (Generate nack (no pull down), 1000) for byte 2
    	txData[0u][5u] = 0xFF; //Byte 2 (Enough with 2 bytes, third not used)

    }
    else
    {
        /* Set up the I2C transmission which will read config byte from ADG728. Note that this does not start until a STCOMM is sent to adbms2950. */
    	txData[0u][0u] = 0x68; //ICOM (create start condition, 0110) + FCOM (Expect ack from adg728 so generate nack (no pull down), 1000) for byte 0
    	txData[0u][1u] = 0x9b; //Byte 0 (ADG728 i2c adress (1001101) + read bit 1)
    	txData[0u][2u] = 0x09; //ICOM (no action before (blank), 0000) + FCOM (generate nack by master + stop, 1001) for byte 1
    	txData[0u][3u] = 0xFF; //Byte 1 (Expect the slave to write this byte) Note that this byte must be 0xff so that the i2c slave can pull down
    	txData[0u][4u] = 0x78; //ICOM (no transmit, 0111) + FCOM (Generate nack (no pull down), 1000) for byte 2
    	txData[0u][5u] = 0xFF; //Byte 2 (Enough with 2 bytes, third not used)

    }

    bms_transmitData(WRCOMM, txData);
}


/* ========================================================================== */
/*                                 WRITE STCOMM                                   */
/* ========================================================================== */

void write_STCOMM(void)
{
    /* Provide clock for the communication. */
	txData[0u][0u] = 0x00;
	txData[0u][1u] = 0x00;
	txData[0u][2u] = 0x00;
	txData[0u][3u] = 0x00;
	txData[0u][4u] = 0x00;
	txData[0u][5u] = 0x00;

    bms_transmitData(STCOMM, txData);
}


/* ========================================================================== */
/*                                 READ COMM                                   */
/* ========================================================================== */

void read_RDCOMM(void)
{
    bms_receiveData(RDCOMM, rxData, rxPec, rxCc);
    bool pecValid = bms_checkRxPec(rxData, rxPec, rxCc);

    uint8_t cmdResponse[6] = {0};
    static bool writeSuccessful = false;


    if (pecValid)
    {
        cmdResponse[0] = rxData[0][0];
        cmdResponse[1] = rxData[0][1];
        cmdResponse[2] = rxData[0][2];
        cmdResponse[3] = rxData[0][3];
        cmdResponse[4] = rxData[0][4];
        cmdResponse[5] = rxData[0][5];

        if (0 == drv_adbms2950_adg728ReadWrite)
        {
            if ((0x67 == cmdResponse[0]) &&
                (0x9A == cmdResponse[1]) &&
                (0x71 == cmdResponse[2]) &&
                (drv_adbms2950_adg728Input == cmdResponse[3]))
            {
                writeSuccessful = true;
            }
        }
        else
        {
            if ((true == writeSuccessful) &&
                ((0x60 == cmdResponse[0]) || (0x67 == cmdResponse[0])) &&
                (0x9B == cmdResponse[1]) &&
                ((0x09 == cmdResponse[2]) || (0x79 == cmdResponse[2])))
            {
                drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_MUX_STATE,
                                          (float)cmdResponse[3], true);
            }
            else
            {
                drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_MUX_STATE,
                                          0.f, false);
            }
            writeSuccessful = false;
        }
    }
    else
    {
        drv_adbms2950_setVariable(ADBMS2950_BAT_PACK_MON_MUX_STATE, 0.f, false);
    }
}
