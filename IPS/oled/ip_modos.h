/*
 * ip_modos.h - Lectura de la IP de modos real (AXI) para el OLED
 *
 * Mapa de registros (esquema del grupo):
 *   reg0  in   Init (bit 0)
 *   reg1  out  estado    [1:0]  SWs
 *   reg2  out  opcion    [2:0]  seleccion (cursor)
 *   reg3  out  modo_app  [2:0]  modo elegido
 *   reg4  out  modo_PI   [2:0]  PI elegido
 *   reg5  out  menu_vis  [2:0]  pantalla
 *   reg6  out  consigna  [31:0]
 *   reg7  out  duty
 *   reg8  out  kp
 *   reg9  out  ki
 *
 * FORMATOS (IP de modos real, my_modos.vhd):
 *   consigna (rpm) y duty (%): enteros (escala 1).
 *   Kp y Ki: la IP los saca MULTIPLICADOS POR 10 (kp_aux 0..150 = 0.0..15.0), no en 16.16.
 *   reg10 (offset 0x28) es una ENTRADA: rpm maximos permitidos para la consigna.
 *   Hay que escribirlo desde el ARM o la consigna se queda en 0 (ver main).
 */
#ifndef IP_MODOS_H
#define IP_MODOS_H

#include "xil_io.h"
#include "sleep.h"
#include "oled_ui.h"

#define IPM_ESCALA_CONSIGNA  1.0f
#define IPM_ESCALA_DUTY      1.0f
#define IPM_ESCALA_KP        10.0f
#define IPM_ESCALA_KI        10.0f

#define IPM_REG(n)  ((n) * 4)

// Duty editado con los botones. En la IP original solo se ve el duty de SALIDA (reg7): vale 0 fuera
// de RUN y en RUN solo es el editado en MANUAL. Con el parche de VHDL (duty_cfg en reg11)
// poned esto a 1 para ver el duty editado en CONFIG.
#define IPM_DUTY_CFG_EN_REG11  1

static inline void ip_modos_init(u32 base)
{
    Xil_Out32(base + IPM_REG(0), 1);
    usleep(10);
    Xil_Out32(base + IPM_REG(0), 0);
}

static inline void ip_modos_leer(u32 base, ui_modos_t *m)
{
    m->estado   = Xil_In32(base + IPM_REG(1)) & 0x3;
    m->opcion   = Xil_In32(base + IPM_REG(2)) & 0x7;
    m->modo_app = Xil_In32(base + IPM_REG(3)) & 0x7;
    m->modo_pi  = Xil_In32(base + IPM_REG(4)) & 0x7;
    m->menu_vis = Xil_In32(base + IPM_REG(5)) & 0x7;
    m->consigna = (s32)Xil_In32(base + IPM_REG(6)) / IPM_ESCALA_CONSIGNA;
#if IPM_DUTY_CFG_EN_REG11
    m->duty     = (s32)Xil_In32(base + IPM_REG(11)) / IPM_ESCALA_DUTY;
#else
    m->duty     = (s32)Xil_In32(base + IPM_REG(7)) / IPM_ESCALA_DUTY;
#endif
    m->kp       = (s32)Xil_In32(base + IPM_REG(8)) / IPM_ESCALA_KP;
    m->ki       = (s32)Xil_In32(base + IPM_REG(9)) / IPM_ESCALA_KI;
}

#endif