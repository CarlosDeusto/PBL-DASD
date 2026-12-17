/*
 * pot.c - Potenciometro por el Grove I2C ADC (ver pot.h)
 */
#include "pot.h"
#include "oled_ui.h"

#define REG_RESULTADO  0x00
#define REG_CONFIG     0x02
#define CONFIG_AUTO    0x20     // conversion automatica continua (como el ejemplo de Seeed)
#define FILTRO         0.35f    // suavizado exponencial (0 = nada, 1 = sin filtro)
#define REINTENTO      50       // si falla, reintenta cada 50 llamadas (~1 s a 20 ms)

static int   presente = 0;
static int   espera = 0;
static u16   crudo = 0;
static float filtrado = -1.0f;
#define VENTANA_INI   300.0f     // la calibracion empieza en [primera lectura -300, +300]
                                 // y se AMPLIA al girar el mando de extremo a extremo
                                 // (antes empezaba en 400..3500: si el mando no llegaba a 3500
                                 //  la nave se quedaba en mitad de la pantalla)
static float minimo = 0.0f, maximo = 0.0f;
static int   calibrado = 0;

static int configurar(void)
{
    u8 cfg[2] = {REG_CONFIG, CONFIG_AUTO};
    return ui_iic_escribir(POT_ADDR, cfg, 2);
}

int pot_init(void)
{
    presente = (configurar() == 0);
    espera = 0;
    filtrado = -1.0f;
    calibrado = 0;
    return presente ? 0 : -1;
}

int pot_presente(void) { return presente; }
u16 pot_crudo(void)    { return crudo; }

float pot_posicion(void)
{
    u8 b[2];
    float rango, pos;

    if (!presente) {                        // sin ADC: reintento lento para no saturar el bus
        if (++espera < REINTENTO) return -1.0f;
        espera = 0;
        if (configurar()) return -1.0f;
        presente = 1;
    }

    if (ui_iic_leer(POT_ADDR, REG_RESULTADO, b, 2)) {
        presente = 0;
        return -1.0f;
    }
    crudo = (u16)(((b[0] & 0x0F) << 8) | b[1]);  // 12 bits; el nibble alto son flags

    if (filtrado < 0) filtrado = crudo;
    filtrado += FILTRO * ((float)crudo - filtrado);

    if (!calibrado) {                       // primera lectura valida: ventana inicial alrededor
        minimo = filtrado - VENTANA_INI;
        maximo = filtrado + VENTANA_INI;
        calibrado = 1;
    }

    if (filtrado < minimo) minimo = filtrado;
    if (filtrado > maximo) maximo = filtrado;
    rango = maximo - minimo;
    pos = (filtrado - minimo) / rango;
    if (pos < 0) pos = 0;
    if (pos > 1) pos = 1;
    return pos;
}

void pot_rango(u16 *min, u16 *max)
{
    *min = (u16)(minimo < 0 ? 0 : minimo);
    *max = (u16)(maximo < 0 ? 0 : maximo);
}