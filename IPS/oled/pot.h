/*
 * pot.h - Potenciometro Grove leido con el Grove I2C ADC v1.2 (ADC121C021, 12 bits)
 *
 * El ADC va en el MISMO bus I2C que el OLED (conector IIC_ACCEL1 de la placa,
 * Y16/Y17), asi que se usa el AXI IIC del OLED a traves de oled_ui.
 * Llamar a ui_init() antes que a pot_init().
 *
 * La posicion se suaviza y se autocalibra: el ADC tiene referencia de ~3,0 V y
 * se alimenta a 3,3 V, asi que el tope del giro no llega siempre a 4095.
 * Con girar el mando de extremo a extremo una vez basta para calibrar.
 */
#ifndef POT_H
#define POT_H

#include "xil_types.h"

#define POT_ADDR  0x50          // Grove I2C ADC v1.2 (las v1.0/v1.1 usan 0x55)

int   pot_init(void);           // 0 = ADC encontrado, -1 = no responde
int   pot_presente(void);       // 1 si el ADC respondio en la ultima lectura

// Lee el ADC y devuelve la posicion 0.0 (un extremo) .. 1.0 (el otro),
// o -1 si el ADC no responde (si falla, solo reintenta cada ~1 s)
float pot_posicion(void);

u16   pot_crudo(void);          // ultima lectura sin procesar (0..4095)
void  pot_rango(u16 *min, u16 *max);   // extremos aprendidos hasta ahora (diagnostico)

#endif