/**
 * @file    adbms2950_measurement.c
 * @brief   ADBMS2950 pack-measurement init and cyclic acquisition -- implementation.
 *
 * @details
 * See adbms2950_measurement.h. Logic moved verbatim out of bsw/adbms/bms.c,
 * including comments, along with the two shunt-temperature helpers that
 * only adbmsPackMeasurement() used (grepped: no other file referenced
 * them) -- they were never declared in bms.h, so they become static here.
 *
 * @version 1.0.0
 * author   simtestlab software team
 */

#include "adbms2950_measurement.h"
#include "adbms2950_lib_wrapper.h"   /* also pulls in DAVE.h (TIMER_1) and
                                       * adbms2950_config.h (measuredVariables,
                                       * measuredStatus, ADBMS2950_BAT_PACK_MON_*) */
#include "current.h"                 /* Read_Current_ch1/ch2 */
#include "bms_bus.h"                 /* Adbms_TakeBus/ReleaseBus */
#include "app_bsw_signal_db.h"
#include "bsw_internal_signals.h"    /* se_meas_loadCurrCh1_f/Ch2_f, se_meas_fuseVolt_f,
                                       * se_meas_hvisoPosVolt_f/NegVolt_f, se_meas_muxState_f/Value_f */
#include "filter.h"                  /* Bms_EmaFilterState_t, Bms_ApplyEmaFilter */
#include <math.h>
#include <stdio.h>

/* -------------------------------------------------------------------------- */
/*                      SHUNT TEMPERATURE HELPERS (local)                      */
/* -------------------------------------------------------------------------- */

static float bms_calculate_temperature_from_adc(float adc_voltage)
{
    float R_pullup = 10000.0f;
    float Vref = 5.0f;

    float R_ntc = (adc_voltage * R_pullup) / (Vref - adc_voltage);

    float tempK = 1.0f / ( (1.0f/298.15f) + (1.0f/3435.0f) * logf(R_ntc/10000.0f) );

    return tempK - 273.15f;
}

static float bms_apply_ema_filter(float new_value)
{
    static Bms_EmaFilterState_t s_shuntTempState = {0};
    const float alpha = 0.1f;   // smoothing factor (0.05-0.2 recommended)

    return Bms_ApplyEmaFilter(&s_shuntTempState, new_value, alpha);
}

/* -------------------------------------------------------------------------- */
/*                           ADBMS2950 INITIALIZATION                          */
/* -------------------------------------------------------------------------- */

void adbms2950_Init(void)
{
    /* Same reasoning as adbms6830_Init(): runs inside the 1 ms task with the
     * scheduler already up, so it contends for the bus like any other user.
     * The ADBMS2950 shares the physical bus with the 6830, differing only by
     * chip select. No readback-status flag exists for this device, so a
     * timeout is recorded in the counter only. */
    if (!Adbms_TakeBus(ADBMS_BUS_USER_INIT, ADBMS_BUS_LOCK_TIMEOUT_INIT_MS))
    {
        return;
    }

    bms_softReset();
    printf("BMS Init Sequence Started...\n");

    bms2950_init();

    bms_writeConfigA();
    bms_writeConfigB();

    bms_readConfigA();
    bms_readConfigB();

//    bms_startAdvCont();
    bms_startAdi1And2Cont();
	bms_startAdcvmeasurement();
//	bms_startAdxCont();
	bms_adv_0to8();
    printf("BMS Init Sequence Complete.\n");

    Adbms_ReleaseBus();
}

void ReadloadCurrent(void)
{
	se_meas_loadCurrCh1_f = Read_Current_ch1();
	se_meas_loadCurrCh2_f = Read_Current_ch2();
}
/* -------------------------------------------------------------------------- */
/*                           PACK MEASUREMENT PROCESSING                        */
/* -------------------------------------------------------------------------- */

void adbmsPackMeasurement(void)
{
	static uint8_t adg728SequenceCounter = 0u;

    /* Bus user on the 5 ms task: the ADBMS2950 pack reads below share the same
     * physical SPI bus as the ADBMS6830, distinguished only by chip select, so
     * they contend with the balancing task exactly as the cell reads do
     * (rtos D4).
     *
     * On timeout the whole sequence is skipped and se_meas_packVolt_f /
     * se_meas_packCurr_f keep the previous cycle's values for ~15 ms. No
     * validity flag exists for these signals to signal the staleness through;
     * that is accepted rather than invented here, because the consumers are
     * tolerant: bmspp_packcurrent_pp_runnable() feeds a moving-average filter,
     * and coulomb counting integrates on measured dt, not on an assumed period.
     * The sequence counter is deliberately NOT advanced on a skipped cycle, so
     * the ADG728 mux sequence resumes where it left off. */
    if (!Adbms_TakeBus(ADBMS_BUS_USER_PACKMEAS, ADBMS_BUS_LOCK_TIMEOUT_MEASUREMENT_MS))
    {
        return;
    }

	sendWakeUp();

	bms_startAdcvmeasurement();
//	bms_startAdvCont();
//	bms_startAdxCont();
	bms_adv_0to8();


    /* Set timer interval = 300 microseconds */
    TIMER_Stop(&TIMER_1);
    TIMER_SetTimeInterval(&TIMER_1, 300);
    TIMER_Start(&TIMER_1);


	read_RDXA();
    read_RDVB();
    read_RDI();
    read_RDV1A();
    read_RDV1B();
    read_RDV1C();
    read_RDV1D();
    read_RDV2C();
    read_RDV2D();


    se_meas_packVolt_f     = measuredVariables[ADBMS2950_BAT_PACK_MON_BATT_POS];
    se_meas_packCurr_f     = measuredVariables[ADBMS2950_BAT_PACK_MON_PACK_CURRENT_I1];
    se_meas_linkVolt_f     = measuredVariables[ADBMS2950_BAT_PACK_MON_LINK_VOLTAGE];
    se_meas_fuseVolt_f     = measuredVariables[ADBMS2950_BAT_PACK_MON_FUSE_VOLTAGE];
    se_meas_hvisoPosVolt_f = measuredVariables[ADBMS2950_BAT_PACK_MON_HVISO_POS_VOLTAGE];
    se_meas_hvisoNegVolt_f = measuredVariables[ADBMS2950_BAT_PACK_MON_HVISO_NEG_VOLTAGE];
    se_meas_muxState_f     = measuredVariables[ADBMS2950_BAT_PACK_MON_MUX_STATE];
    se_meas_muxValue_f     = measuredVariables[ADBMS2950_BAT_PACK_MON_MUX_VALUE];

    float shunt_adc = measuredVariables[ADBMS2950_BAT_PACK_MON_SHUNT_TEMP];

    if(measuredStatus[ADBMS2950_BAT_PACK_MON_SHUNT_TEMP])
    {
        float shunt_temp = bms_calculate_temperature_from_adc(shunt_adc);
        se_meas_tempShunt_f = bms_apply_ema_filter(shunt_temp);
    }

    if (0 == adg728SequenceCounter)
    {
    	write_WRCOMM();
    	write_STCOMM();
    	read_RDCOMM();
    }
    else if (1 == adg728SequenceCounter)
    {
    	write_WRCOMM();
    	write_STCOMM();
    	read_RDCOMM();
    }


    adg728SequenceCounter++;
    if(3 == adg728SequenceCounter)
    {
       adg728SequenceCounter = 0;
    }

    Adbms_ReleaseBus();
}
