/*
 * oled_ui.h - Visualizacion del PBL en el OLED SSD1306 128x64
 *
 * 9 pantallas, elegidas con los registros de la IP de modos:
 *
 *   estado (SW)   menu_vis   Pantalla
 *   00 CONF       0          CONF_SELECT : lista de modos (STOP, MANUAL, AUTO-M, AUTO-T, AUTO-U, CUSTOM)
 *                 1          CONF_PARAMS : duty y rpm (ENTER elige cual se edita)
 *   10 PI         0          PI_SELECT   : lista de reguladores (DEFEC, SUB1, SUB2, SOBRE, AUTO, CUSTOM)
 *                 1          PI_PARAMS   : Kp y Ki (ENTER elige cual se edita)
 *   11 RUN        0          RUN_CONF    : resumen de la configuracion
 *                 1          RUN_VAL     : medidas (rpm, duty, I, T, distancia, servo)
 *                 2          RUN_PI      : estado del regulador (consigna, error, salida)
 *                 3          RUN_GRAPH   : respuesta temporal + Mp, tr, ts, ess
 *                 4          RUN_FREE    : pantalla libre (rpm en grande)
 *   01            -          JUEGO       : nave que esquiva asteroides (juego.c, opcional)
 *
 * La libreria NO lee hardware de la IP de modos: recibe los valores en ui_modos_t.
 * Asi se puede usar con la IP real (ip_modos.h) o con el emulador (modos_emulador.h).
 * Solo habla con el OLED: usa su propio AXI IIC (no compartirlo con el INA219),
 * con esperas limitadas y recuperacion automatica si falla el bus.
 */
#ifndef OLED_UI_H
#define OLED_UI_H

#include "xil_types.h"

//------------------------------------------------------------------
// Configuracion (cambiad aqui los nombres si el grupo usa otros)
//------------------------------------------------------------------
// Adaptado a la IP de modos real (MY_IP_MODOS): 6 modos y 6 reguladores.
// Cada fila de la lista son 21 caracteres: marca(1) + nombre(6) + espacio + ayuda(<=13)
#define UI_N_MODOS   6
#define UI_NOMBRES_MODOS   {"STOP", "MANUAL", "AUTO-M", "AUTO-T", "AUTO-U", "CUSTOM"}
#define UI_AYUDA_MODOS     {"motor parado", "duty fijo", "PI con rpm", "PI segun temp", "PI segun dist", "personaliz."}

#define UI_N_PIS     6
#define UI_NOMBRES_PIS     {"DEFEC", "SUB1", "SUB2", "SOBRE", "AUTO", "CUSTOM"}
#define UI_AYUDA_PIS       {"por defecto", "subamort. 1", "subamort. 2", "sobreamort.", "automatico", "Kp/Ki manual"}

#define UI_N_MUESTRAS   128     // 1 muestra por columna
#define UI_TS_MS        20      // periodo de muestreo de la grafica (128*20 ms = 2,56 s)
#define UI_ESCALON_MIN  5.0f    // cambio de consigna (rpm) que se considera escalon
#define UI_BANDA_TS     0.05f   // banda para ts (el Hall tiene +-1-2 rpm de ruido)

// Valores de los registros
enum { EST_CONF = 0, EST_PI = 2, EST_RUN = 3 };      // estado = SW1 SW0 (01 no se usa)
enum { VIS_SELECT = 0, VIS_PARAMS = 1 };             // menu_vis en CONF y PI
enum { VIS_RUN_CONF = 0, VIS_RUN_VAL, VIS_RUN_PI, VIS_RUN_GRAPH, VIS_RUN_FREE };
enum { PARAM_DUTY = 0, PARAM_RPM = 1 };              // opcion en CONF_PARAMS
enum { PARAM_KP = 0, PARAM_KI = 1 };                 // opcion en PI_PARAMS

//------------------------------------------------------------------
// Lo que viene de la IP de modos (registros AXI 1..9)
//------------------------------------------------------------------
typedef struct {
    u8    estado;       // reg1: SWs (00 CONF, 10 PI, 11 RUN)
    u8    opcion;       // reg2: cursor (linea marcada en la lista / parametro elegido)
    u8    modo_app;     // reg3: modo de ejecucion elegido
    u8    modo_pi;      // reg4: regulador elegido
    u8    menu_vis;     // reg5: pantalla dentro del estado
    float consigna;     // reg6: rpm
    float duty;         // reg7: % (consigna de duty en MANUAL)
    float kp;           // reg8
    float ki;           // reg9
} ui_modos_t;

//------------------------------------------------------------------
// Medidas del resto de IPs
//------------------------------------------------------------------
typedef struct {
    float rpm;
    float duty_real;     // duty que sale al motor (%)
    float corriente_mA;
    float temperatura;
    u32   distancia_mm;
    int   servo_grados;
} ui_medidas_t;

typedef struct {
    int   valida, asentada, n;
    float y0, sp, yf;   // rpm antes, consigna nueva, rpm final
    float mp, tr, ts, ess;
    float rpm[UI_N_MUESTRAS];
} ui_captura_t;

// Inicializa el OLED (iic_base = XPAR_AXI_IIC_x_BASEADDR, addr = 0x3C)
void ui_init(u32 iic_base, u8 iic_addr);

// Guarda una muestra para la grafica. Llamar cada UI_TS_MS ms.
void ui_muestra(float rpm, float consigna);

// Dibuja la pantalla que toca y empieza a enviarla.
// Devuelve 0 (sin hacer nada) si el OLED sigue ocupado con la anterior.
int ui_dibujar(const ui_modos_t *m, const ui_medidas_t *med);

// Envia 1/8 de pantalla. Llamar en cada vuelta del bucle. Devuelve 1 si esta libre.
int ui_tick(void);
int ui_libre(void);

// Acceso al mismo bus I2C del OLED para otros dispositivos (p. ej. el ADC del
// potenciometro, 0x50). Llamar solo entre ui_tick() (nunca a la vez). 0 = ok, -1 = error
int ui_iic_escribir(u8 addr, const u8 *buf, int n);
int ui_iic_leer(u8 addr, u8 reg, u8 *buf, int n);

// Numero de errores I2C del OLED recuperados (diagnostico: si sube mucho, revisad los cables)
u32 ui_errores_i2c(void);

// Respuesta al escalon recien terminada (una sola vez), o NULL
const ui_captura_t *ui_captura_nueva(void);

// Primitivas de dibujo (las usa juego.c). Coordenadas en pixeles, 128x64.
void ui_px(int x, int y, int on);
void ui_rect(int x, int y, int w, int h, int on);
void ui_marco(int x, int y, int w, int h);
void ui_linea(int x0, int y0, int x1, int y1);
void ui_texto(int x, int y, const char *s, int esc, int inv);   // fuente 6x8
void ui_texto_centrado(int y, const char *s, int esc);

// Pantalla de la posicion SW = 01. La define juego.c; si no se enlaza, sale "SIN USO".
void juego_dibujar(void);

// Solo para pruebas en PC: acceso al framebuffer
const u8 *ui_framebuffer(void);

#endif
