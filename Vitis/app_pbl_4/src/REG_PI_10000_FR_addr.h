/*
 * File Name:         hdl_prj\ipcore\REG_PI_10000_FR_v1_0\include\REG_PI_10000_FR_addr.h
 * Description:       C Header File
 * Created:           2026-11-24 10:36:55
*/

#ifndef REG_PI_10000_FR_H_
#define REG_PI_10000_FR_H_

#define  IPCore_Reset_REG_PI_10000_FR       0x0  //write 0x1 to bit 0 to reset IP core
#define  IPCore_Enable_REG_PI_10000_FR      0x4  //enabled (by default) when bit 0 is 0x1
#define  IPCore_Timestamp_REG_PI_10000_FR   0x8  //contains unique IP timestamp (yymmddHHMM): 2611241036
#define  Consigna_Data_REG_PI_10000_FR      0x100  //data register for Inport Consigna
#define  P_Data_REG_PI_10000_FR             0x104  //data register for Inport P
#define  I_Data_REG_PI_10000_FR             0x108  //data register for Inport I
#define  Zona_Muerta_Data_REG_PI_10000_FR   0x10C  //data register for Inport Zona Muerta

#endif /* REG_PI_10000_FR_H_ */
