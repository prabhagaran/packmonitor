/**
 * @file    adbms2950_cmd_list.c
 * @brief   Command table definitions and default ADC command initialization
 *          for ADBMS2950 / ADBMS6830 ICs.
 *
 * @details
 * Contains:
 *   - Command byte array definitions
 *   - Default ADCV / ADSV / ADAX2 / ADAX register initializers
 *   - init_cfg() function to load default registers
 *
 * These commands follow the Analog Devices protocol and are used by the
 * SPI utilities (bms_transmitCmd, bms_transmitData, etc.).
 *
 * @version 2.0.1
 * author   simtestlab software team
 */
#include "stdint.h"
#include "adbms2950_cmd_list.h"
#include "adbms6830_cmd_list.h"


/* ========================================================================== */
/*                         COMMAND BYTE ARRAY DEFINITIONS                      */
/* ========================================================================== */

/* All command arrays are reproduced exactly as provided in original file */
/* (No code modifications — only documentation added) */

uint8_t WRCFGA[2]        = { 0x00, 0x01 };
uint8_t WRCFGB[2]        = { 0x00, 0x24 };
uint8_t RDCFGA[2]        = { 0x00, 0x02 };
uint8_t RDCFGB[2]        = { 0x00, 0x26 };

uint8_t RDSTATA[2]       = { 0x00U, 0x30U };
uint8_t RDSTATB[2]       = { 0x00U, 0x31U };
uint8_t RDSTATC[2]       = { 0x00U, 0x32U };
uint8_t RDSTATCERR[2]    = { 0x00U, 0x72U };
uint8_t RDSTATD[2]       = { 0x00U, 0x33U };
uint8_t RDSTATE[2]       = { 0x00U, 0x34U };



uint8_t RDI[2]           = { 0x00, 0x04 };
uint8_t RDVB[2]          = { 0x00, 0x06 };
uint8_t RDIVB1[2]        = { 0x00, 0x08 };
uint8_t RDIACC[2]        = { 0x00, 0x44 };
uint8_t RDVBACC[2]       = { 0x00, 0x46 };
uint8_t RDIVB1ACC[2]     = { 0x00, 0x48 };

uint8_t RDOC[2]          = { 0x00, 0x0B };

uint8_t RDV1A[2]         = { 0x00, 0x0A };
uint8_t RDV1B[2]         = { 0x00, 0x09 };
uint8_t RDV1C[2]         = { 0x00, 0x03 };
uint8_t RDV1D[2]         = { 0x00, 0x1B };
uint8_t RDV2A[2]         = { 0x00, 0x07 };
uint8_t RDV2B[2]         = { 0x00, 0x0D };
uint8_t RDV2C[2]         = { 0x00, 0x05 };
uint8_t RDV2D[2]         = { 0x00, 0x1F };
uint8_t RDV2E[2]         = { 0x00, 0x25 };

uint8_t RDSTAT[2]        = { 0x00, 0x34 };

uint8_t RDFLAG[2]        = { 0x00, 0x32 };
uint8_t RDFLAGERR[2]     = { 0x00, 0x72 };

uint8_t RDXA[2]          = { 0x00, 0x30 };
uint8_t RDXB[2]          = { 0x00, 0x31 };
uint8_t RDXC[2]          = { 0x00, 0x33 };

uint8_t RDALLI[2]        = { 0x00, 0x0C };
uint8_t RDALLA[2]        = { 0x00, 0x4C };
uint8_t RDALLC[2]        = { 0x00, 0x10 };
uint8_t RDALLV[2]        = { 0x00, 0x35 };
uint8_t RDALLR[2]        = { 0x00, 0x11 };
uint8_t RDALLX[2]        = { 0x00, 0x51 };

uint8_t WRPWMA[2]        = { 0x00, 0x20 };
uint8_t RDPWMA[2]        = { 0x00, 0x22 };
uint8_t WRPWMB[2]        = { 0x00, 0x21 };
uint8_t RDPWMB[2]        = { 0x00, 0x23 };

uint8_t CLRI[2]          = { 0x07, 0x11 };
uint8_t CLRA[2]          = { 0x07, 0x14 };
uint8_t CLRO[2]          = { 0x07, 0x13 };
uint8_t CLRC[2]          = { 0x07, 0x16 };
uint8_t CLRVX[2]         = { 0x07, 0x12 };

uint8_t ADV[2]           = { 0x04, 0xB9 };
uint8_t ADX[2]           = { 0x05, 0x30 };
uint8_t ADCV[2]         = { 0x02, 0x60 };
uint8_t ADSV[2]         = { 0x01, 0xEA };
uint8_t ADAX[2]         = { 0x04, 0x10 };
uint8_t ADAX2[2]         = { 0x04, 0x00 };


uint8_t PLI1[2]          = { 0x07, 0x1C };
uint8_t PLI2[2]          = { 0x07, 0x1D };
uint8_t PLV[2]           = { 0x07, 0x1E };
uint8_t PLX[2]           = { 0x07, 0x1F };
uint8_t WRCOMM[2]        = { 0x07, 0x21 };
uint8_t RDCOMM[2]        = { 0x07, 0x22 };
uint8_t STCOMM[13]       = { 0x07, 0x23, 0xB9, 0xE4 ,0x00 ,0x00 ,0x00 ,0x00 ,0x00 ,0x00 ,0x00 ,0x00 ,0x00};

uint8_t sADI1[2]         = { 0x02, 0x60 };
uint8_t sADX[2]          = { 0x05, 0x30 };

uint8_t RSTATD[4]        = {0x00, 0x33, 0x4D, 0x4A};
uint8_t RFLAG[4]         = {0x00, 0x32, 0xc6, 0x78};
uint8_t sRDI[4]          = {0x00, 0x04, 0x07, 0xC2};
uint8_t sCLRAB[4]        = {0x07,0x11,0xC9,0xC0};
uint8_t sRDVA[4]         = {0x00, 0x0A , 0xC3 , 0x04};
uint8_t sRDVB[4]         = {0x00, 0x09 , 0xD5 , 0x60};
uint8_t sRDVC[4]         = {0x00, 0x03 , 0xA0, 0x38};
uint8_t sRDVD[4]         = {0x00, 0x05 , 0x8C, 0xF0};
uint8_t sRDIAV[4]        = {0x00, 0x44 , 0xE0, 0x48};
uint8_t sRDVBAT[4]       = {0x00, 0x06 , 0x9A, 0x94};

uint8_t TM_48[2]         = { 0x00, 0x0E };


uint8_t ADI1[2]           = { 0x02, 0xE0 };
uint8_t ADI2[2]           = { 0x01, 0xE8 };

uint8_t DRV_ADBMS2950_CMD_WAKE_UP[2] = {0x00, 0x29};
uint8_t DRV_ADBMS2950_CMD_ADI1[2]    = {0x02, 0xE0};
uint8_t DRV_ADBMS2950_CMD_ADI2[2]    = {0x01, 0xE8};
uint8_t DRV_ADBMS2950_CMD_RDI[2]     = {0x00, 0x04};
uint8_t DRV_ADBMS2950_CMD_RDV1A[2]   = {0x00, 0x0A};
uint8_t DRV_ADBMS2950_CMD_RDV1B[2]   = {0x00, 0x09};
uint8_t DRV_ADBMS2950_CMD_RDV1C[2]   = {0x00, 0x03};
uint8_t DRV_ADBMS2950_CMD_RDV1D[2]   = {0x00, 0x1B};
uint8_t DRV_ADBMS2950_CMD_RDV2C[2]   = {0x00, 0x05};
uint8_t DRV_ADBMS2950_CMD_RDV2D[2]   = {0x00, 0x1F};
uint8_t DRV_ADBMS2950_CMD_RDVB[2]   = {0x00, 0x06};
uint8_t DRV_ADBMS2950_CMD_ADV_0TO3[2]= {0x04, 0x3C};
uint8_t DRV_ADBMS2950_CMD_ADV_0TO8[2]= {0x04, 0x39};
uint8_t DRV_ADBMS2950_CMD_ADV_6[2]   = {0x04, 0x35};
uint8_t DRV_ADBMS2950_CMD_ADV_7_9[2] = {0x04, 0x36};
uint8_t DRV_ADBMS2950_CMD_ADV_8_10[2]= {0x04, 0x37};
uint8_t DRV_ADBMS2950_CMD_RDCFGA[2]  = {0x00, 0x02};
uint8_t DRV_ADBMS2950_CMD_RDCFGB[2]  = {0x00, 0x26};
uint8_t DRV_ADBMS2950_CMD_WRCFGA[2]  = {0x00, 0x01};
uint8_t DRV_ADBMS2950_CMD_WRCFGB[2]  = {0x00, 0x24};
uint8_t DRV_ADBMS2950_CMD_WRCOMM[2]  = {0x07, 0x21};
uint8_t DRV_ADBMS2950_CMD_RDCOMM[2]  = {0x07, 0x22};
uint8_t DRV_ADBMS2950_CMD_STCOMM[2]  = {0x07, 0x23};

