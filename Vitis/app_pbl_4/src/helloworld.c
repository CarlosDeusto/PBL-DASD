/*
 * helloworld.c - PBL: motor DC con PI + sensores + servo + RGB + IP de modos + OLED/juego
 *
 * Plataforma: plat_pbl2 (XSA_pbl2, incluye MY_IP_MODOS).
 *
 * Reparto de trabajo:
 *   HARDWARE (IP de modos):  botones, switches, menus, y decide quien manda en el duty
 *                              STOP -> 0   MANUAL -> duty de la IP   AUTO (resto) -> salida del PI
 *   SOFTWARE (este main):    lee los registros de la IP de modos, calcula la consigna efectiva
 *                              y las ganancias del PI, activa/desactiva el PI, lee sensores,
 *                              mueve servo y RGB, y pinta el OLED / juego.
 *
 * Bucle principal SIN bloqueos (el OLED se envia por trozos con ui_tick()):
 *   cada 20 ms : modos, medidas rapidas (rpm, temperatura, distancia), PI, servo, RGB, grafica, juego
 *   cada 150 ms: redibuja el OLED (en el juego, en cuanto esta libre)
 *   cada 1 s   : INA219, printf
 */
#include <stdio.h>
#include <string.h>
#include "platform.h"
#include "sleep.h"
#include "xparameters.h"
#include "xil_io.h"
#include "xiic_l.h"

#include "MY_IP_DC_G1.h"
#include "MY_IP_HALL_G1.h"
#include "MY_IP_RGB_1_BLOQUE.h"
#include "MY_IP_SENSOR_TEMP.h"
#include "my_ip_filtro.h"
#include "REG_PI_10000_FR_addr.h"
#include "MY_IP_HCSR04.h"
#include "MY_IP_SERVO.h"
#include "MY_IP_MODOS.h"

#include "oled_ui.h"      // libreria del OLED (OLED_juego/libreria)
#include "ip_modos.h"
#include "pot.h"
#include "juego.h"

//=====================================================================
//  PARAMETROS AJUSTABLES
//=====================================================================
#define TS_US           (UI_TS_MS * 1000)   // 20 ms: modos, PI, grafica y juego
#define T_OLED_US       150000              // refresco del OLED fuera del juego
#define T_LENTO_US      1000000             // 1 s: INA219, printf

#define RPM_MAX         150      // tope de la consigna (se escribe en reg10 de la IP de modos)
#define PI_ZONA_MUERTA  0.0f     // zona muerta del PI en % de duty (v1 no la usaba; la planta
                                 // simulada del OLED usa ~11). Dejar a 0 = comportamiento v1.

// Modos de ejecucion: valor de modo_app (reg3) en la IP de modos
enum { MODO_STOP = 0, MODO_MANUAL, MODO_AUTO_MAN, MODO_AUTO_T, MODO_AUTO_US, MODO_CUSTOM };
// Reguladores: valor de modo_PI (reg4)
enum { PI_DEFECTO = 0, PI_SUB1, PI_SUB2, PI_SOBRE, PI_AUTO, PI_CUSTOM };

// Ganancias de cada regulador (Kp, Ki). PI_CUSTOM usa los valores editados en la IP de modos.
// DEFECTO = SUB1 = las de vuestro helloworld v1. SUB2 y SOBRE salen de las tablas del OLED
// (planta_sim/modos_emulador). PI_AUTO: de momento igual que DEFECTO -> CAMBIAR si definis otra cosa.
static const float PI_KP[5] = { 0.8695f,  0.8695f,  0.5362f, 1.3398f, 0.8695f };
static const float PI_KI[5] = { 11.1664f, 11.1664f, 12.7278f, 5.9189f, 11.1664f };

// AUTO-T: consigna proporcional a la temperatura (mas calor -> mas rpm)
#define AUTO_T_MIN_C        25.0f    // a esta temperatura o menos: 0 rpm
#define AUTO_T_MAX_C        35.0f    // a esta o mas: RPM_MAX
// AUTO-U: consigna proporcional a la distancia (mas cerca -> mas despacio; a D_MIN o menos: parado)
#define AUTO_US_MIN_MM      100.0f
#define AUTO_US_MAX_MM      400.0f
// Filtro de mediana del ultrasonidos. El IP hace una medida cada ~61 ms: se toma una muestra
// cada 80 ms para no repetir la misma medida dentro de la ventana
#define US_MEDIANA_N        5        // muestras de la ventana (mas = mas suave y mas lento)
#define US_CADA             4        // una muestra cada 4 x 20 ms

// Servo y RGB (muestran las rpm)
#define SERVO_MIN       0
#define SERVO_MAX       180
#define SERVO_RPM_MAX   100.0f   // rpm que corresponden a SERVO_MAX grados (50 rpm -> 90)
#define RGB_RPM_VERDE   50       // rpm en verde; a 0 y a 100 (o mas) en rojo
#define RGB_RPM_PASO    2        // cambio minimo de rpm para actualizar el color

//=====================================================================
//  DIRECCIONES Y REGISTROS (igual que v1 + modos)
//=====================================================================
// Motor DC
#define DC_BASE        XPAR_MY_IP_DC_G1_0_BASEADDR
#define DC_RESET       MY_IP_DC_G1_S00_AXI_SLV_REG0_OFFSET
#define DC_DIR         MY_IP_DC_G1_S00_AXI_SLV_REG1_OFFSET
#define DC_FREQ        MY_IP_DC_G1_S00_AXI_SLV_REG3_OFFSET
#define DC_ERROR       MY_IP_DC_G1_S00_AXI_SLV_REG4_OFFSET   // duty fuera de 0-100
#define DC_DUTY        MY_IP_DC_G1_S00_AXI_SLV_REG5_OFFSET   // duty que sale al motor

// Filtros de las senales Hall
#define FILTRO0_BASE   XPAR_MY_IP_FILTRO_0_BASEADDR
#define FILTRO1_BASE   XPAR_MY_IP_FILTRO_1_BASEADDR
#define FILTRO_INICIO  MY_IP_FILTRO_S00_AXI_SLV_REG0_OFFSET
#define FILTRO_VENTANA MY_IP_FILTRO_S00_AXI_SLV_REG1_OFFSET

// Sensor Hall (rpm en punto fijo 16.16)
#define HALL_BASE      XPAR_MY_IP_HALL_G1_0_BASEADDR
#define HALL_RESET     MY_IP_HALL_G1_S00_AXI_SLV_REG0_OFFSET
#define HALL_RPM_INST  MY_IP_HALL_G1_S00_AXI_SLV_REG2_OFFSET

// Regulador PI (Simulink). Sensor = rpm del Hall (cableado dentro de la PL), salida = duty a la IP de modos
#define PI_BASE        XPAR_REG_PI_10000_FR_0_BASEADDR
#define PI_RESET       IPCore_Reset_REG_PI_10000_FR
#define PI_ENABLE      IPCore_Enable_REG_PI_10000_FR
#define PI_CONSIGNA    Consigna_Data_REG_PI_10000_FR
#define PI_P           P_Data_REG_PI_10000_FR
#define PI_I           I_Data_REG_PI_10000_FR
#define PI_ZM          Zona_Muerta_Data_REG_PI_10000_FR

// Sensor de temperatura
#define TEMP_BASE      XPAR_MY_IP_SENSOR_TEMP_0_BASEADDR
#define TEMP_ENTERO    MY_IP_SENSOR_TEMP_S00_AXI_SLV_REG1_OFFSET
#define TEMP_DECIMAL   MY_IP_SENSOR_TEMP_S00_AXI_SLV_REG2_OFFSET   // 4 bits, 0,0625 C por unidad

// HC-SR04
#define HCSR04_BASE    XPAR_MY_IP_HCSR04_0_BASEADDR
#define HCSR04_RESET   MY_IP_HCSR04_S00_AXI_SLV_REG0_OFFSET
#define HCSR04_ECHO    MY_IP_HCSR04_S00_AXI_SLV_REG1_OFFSET        // tiempo de eco en us

// Servo
#define SERVO_BASE     XPAR_MY_IP_SERVO_0_BASEADDR
#define SERVO_RESET    MY_IP_SERVO_S00_AXI_SLV_REG0_OFFSET
#define SERVO_POS      MY_IP_SERVO_S00_AXI_SLV_REG1_OFFSET
#define SERVO_FREQ     MY_IP_SERVO_S00_AXI_SLV_REG2_OFFSET
#define SERVO_TIPO     MY_IP_SERVO_S00_AXI_SLV_REG3_OFFSET         // 1 = SG90

// LED RGB
#define RGB_BASE       XPAR_MY_IP_RGB_1_BLOQUE_0_BASEADDR
#define RGB_ROJO       MY_IP_RGB_1_BLOQUE_S00_AXI_SLV_REG0_OFFSET
#define RGB_VERDE      MY_IP_RGB_1_BLOQUE_S00_AXI_SLV_REG1_OFFSET
#define RGB_AZUL       MY_IP_RGB_1_BLOQUE_S00_AXI_SLV_REG2_OFFSET
#define RGB_FREQ       MY_IP_RGB_1_BLOQUE_S00_AXI_SLV_REG3_OFFSET

// IP de modos
#define MODOS_BASE     XPAR_MY_IP_MODOS_0_BASEADDR
#define MODOS_RPM_MAX  MY_IP_MODOS_S00_AXI_SLV_REG10_OFFSET        // ENTRADA: tope de la consigna

// INA219 (bus AXI_IIC_0, pines W14/Y14)
#define INA_BASE       XPAR_AXI_IIC_0_BASEADDR
#define INA_ADDR       0x40
#define INA_CONFIG     0x00
#define INA_CURRENT    0x04
#define INA_CALIB      0x05
#define INA_CONFIG_VAL 0x07FF    // 16 V, 40 mV, 12 bits x128 muestras, continuo
#define INA_CALIB_VAL  0x2000    // 50 uA por bit con shunt de 0,1 ohm

// OLED SSD1306 + ADC del potenciometro (bus AXI_IIC_1, pines Y16/Y17)
#define OLED_BASE      XPAR_AXI_IIC_1_BASEADDR
#define OLED_ADDR      0x3C

static const char *const NOM_MODOS[UI_N_MODOS] = UI_NOMBRES_MODOS;
static const char *const NOM_PIS[UI_N_PIS]     = UI_NOMBRES_PIS;

//=====================================================================
//  TIEMPO: temporizador global del Cortex-A9 (en Vitis 2025.2 no hay xtime_l.h)
//=====================================================================
#define GT_CNT_LO   0xF8F00200
#define GT_CNT_HI   0xF8F00204
#define GT_CONTROL  0xF8F00208
#define GT_FREQ_HZ  (XPAR_CPU_CORE_CLOCK_FREQ_HZ / 2)

static void tiempo_init(void)
{
    if ((Xil_In32(GT_CONTROL) & 1) == 0)
        Xil_Out32(GT_CONTROL, Xil_In32(GT_CONTROL) | 1);
}

static u64 ahora_us(void)
{
    u32 hi, lo, hi2;
    do {
        hi  = Xil_In32(GT_CNT_HI);
        lo  = Xil_In32(GT_CNT_LO);
        hi2 = Xil_In32(GT_CNT_HI);
    } while (hi != hi2);
    return (((u64)hi << 32) | lo) / (GT_FREQ_HZ / 1000000);
}

//=====================================================================
//  INA219 (su propio AXI IIC; no mezclar con el del OLED)
//=====================================================================
static int ina_ok = 0;

static int ina_escribir(u8 reg, u16 valor)
{
    u8 wb[3] = {reg, (valor >> 8) & 0xFF, valor & 0xFF};
    return (XIic_Send(INA_BASE, INA_ADDR, wb, 3, XIIC_STOP) == 3) ? 0 : -1;
}

static int ina_leer(u8 reg, u16 *valor)
{
    u8 rb[2] = {0, 0};
    if (XIic_Send(INA_BASE, INA_ADDR, &reg, 1, XIIC_REPEATED_START) != 1) return -1;
    if (XIic_Recv(INA_BASE, INA_ADDR, rb, 2, XIIC_STOP) != 2) return -1;
    *valor = (rb[0] << 8) | rb[1];
    return 0;
}

static void ina_iniciar(void)
{
    ina_ok = 0;
    if (ina_escribir(INA_CONFIG, 0x8000)) return;       // reset
    usleep(1000);
    if (ina_escribir(INA_CALIB, INA_CALIB_VAL)) return;
    if (ina_escribir(INA_CONFIG, INA_CONFIG_VAL)) return;
    ina_ok = 1;
}

//=====================================================================
//  REGULADOR PI
//=====================================================================
static u32 q16(float x)             // sfix32_En16 (los valores aqui son siempre >= 0)
{
    if (x < 0.0f) x = 0.0f;
    return (u32)(x * 65536.0f);
}

static int pi_activo = -1;          // -1 = aun sin inicializar
static float c_ant = -1.0f, kp_ant = -1.0f, ki_ant = -1.0f;   // ultimo valor escrito en el PI

// El reset por software del IP (Simulink) es un PULSO que borra consigna, Kp, Ki y zona muerta.
// Se resetea al cambiar ON/OFF (integrador a cero) y despues hay que volver a escribirlo todo.
static void pi_activar(int on)
{
    if (on == pi_activo) return;
    pi_activo = on;
    Xil_Out32(PI_BASE + PI_RESET, 1);
    usleep(10);
    Xil_Out32(PI_BASE + PI_ZM, q16(PI_ZONA_MUERTA));
    Xil_Out32(PI_BASE + PI_ENABLE, 1);
    c_ant = kp_ant = ki_ant = -1.0f;    // obliga a pi_escribir() a reenviar los valores
}

// Escribe consigna y ganancias solo si cambian
static void pi_escribir(float consigna, float kp, float ki)
{
    if (consigna != c_ant)  { Xil_Out32(PI_BASE + PI_CONSIGNA, q16(consigna)); c_ant  = consigna; }
    if (kp != kp_ant)       { Xil_Out32(PI_BASE + PI_P,        q16(kp));       kp_ant = kp; }
    if (ki != ki_ant)       { Xil_Out32(PI_BASE + PI_I,        q16(ki));       ki_ant = ki; }
}

static float limitar(float x, float lo, float hi)
{
    return (x < lo) ? lo : (x > hi) ? hi : x;
}

// 0..1 segun x entre lo y hi
static float escala01(float x, float lo, float hi)
{
    return limitar((x - lo) / (hi - lo), 0.0f, 1.0f);
}

// Consigna (rpm) que se le da al PI segun el modo
static float consigna_efectiva(const ui_modos_t *m, const ui_medidas_t *d)
{
    float c;
    switch (m->modo_app) {
    case MODO_AUTO_T:
        c = escala01(d->temperatura, AUTO_T_MIN_C, AUTO_T_MAX_C) * RPM_MAX;
        break;
    case MODO_AUTO_US:
        c = (d->distancia_mm == 0) ? 0.0f          // sin eco: parado
          : escala01((float)d->distancia_mm, AUTO_US_MIN_MM, AUTO_US_MAX_MM) * RPM_MAX;
        break;
    default:                                      // AUTO_MAN y CUSTOM: la de la IP (botones)
        c = m->consigna;
        break;
    }
    return limitar(c, 0.0f, (float)RPM_MAX);
}

// Ganancias del regulador elegido (CUSTOM = las editadas con los botones en la IP de modos)
static void ganancias_efectivas(const ui_modos_t *m, float *kp, float *ki)
{
    if (m->modo_pi >= PI_CUSTOM) { *kp = m->kp; *ki = m->ki; }
    else                         { *kp = PI_KP[m->modo_pi]; *ki = PI_KI[m->modo_pi]; }
}

// Cada 20 ms. Decide si el PI trabaja, le pasa consigna y ganancias, y deja en *m los valores
// efectivos (para que el OLED y la grafica muestren lo que realmente se esta usando).
static void control(ui_modos_t *m, const ui_medidas_t *d)
{
    float kp, ki, cons;
    int auto_activo = (m->estado == EST_RUN) && (m->modo_app >= MODO_AUTO_MAN);

    ganancias_efectivas(m, &kp, &ki);
    cons = consigna_efectiva(m, d);

    pi_activar(auto_activo);              // primero (resetea y borra los registros)...
    pi_escribir(cons, kp, ki);            // ...y despues los valores

    // Solo en RUN se muestran los valores efectivos. En CONFIG y PI hay que ver lo que
    // se esta editando con los botones (valor de la IP), no el preset ni la consigna automatica.
    if (m->estado == EST_RUN) {
        m->kp = kp;
        m->ki = ki;
        m->consigna = cons;
    }
}

// Depuracion: imprime por UART los registros de la IP de modos SOLO cuando cambian
// (ponedlo a 0 cuando todo funcione)
#define DEPURAR_IP  1
static void depurar_ip(const ui_modos_t *m)
{
#if DEPURAR_IP
    static ui_modos_t a;
    static int primera = 1;
    if (primera || m->estado != a.estado || m->opcion != a.opcion || m->modo_app != a.modo_app ||
        m->modo_pi != a.modo_pi || m->menu_vis != a.menu_vis || m->consigna != a.consigna ||
        m->duty != a.duty || m->kp != a.kp || m->ki != a.ki) {
        printf("IP: sw=%u sel=%u app=%u pi=%u vis=%u | cons=%.0f duty=%.0f kp=%.1f ki=%.1f\n\r",
               (unsigned)m->estado, (unsigned)m->opcion, (unsigned)m->modo_app, (unsigned)m->modo_pi,
               (unsigned)m->menu_vis, m->consigna, m->duty, m->kp, m->ki);
        a = *m;
        primera = 0;
    }
#else
    (void)m;
#endif
}

//=====================================================================
//  INICIALIZACION DE TODAS LAS IPs
//=====================================================================
static void inicializacion(void)
{
    // Motor DC: reset, sentido 0 y PWM a 500 Hz
    MY_IP_DC_G1_mWriteReg(DC_BASE, DC_RESET, 1);
    usleep(100);
    MY_IP_DC_G1_mWriteReg(DC_BASE, DC_RESET, 0);
    MY_IP_DC_G1_mWriteReg(DC_BASE, DC_DIR, 0);
    MY_IP_DC_G1_mWriteReg(DC_BASE, DC_FREQ, 500);

    // Filtros de las senales Hall: reset y ventana de 100 us
    MY_IP_FILTRO_mWriteReg(FILTRO0_BASE, FILTRO_INICIO, 1);
    usleep(100);
    MY_IP_FILTRO_mWriteReg(FILTRO0_BASE, FILTRO_INICIO, 0);
    usleep(100);
    MY_IP_FILTRO_mWriteReg(FILTRO0_BASE, FILTRO_VENTANA, 100);

    MY_IP_FILTRO_mWriteReg(FILTRO1_BASE, FILTRO_INICIO, 1);
    usleep(100);
    MY_IP_FILTRO_mWriteReg(FILTRO1_BASE, FILTRO_INICIO, 0);
    usleep(100);
    MY_IP_FILTRO_mWriteReg(FILTRO1_BASE, FILTRO_VENTANA, 100);

    // Sensor Hall: reset
    MY_IP_HALL_G1_mWriteReg(HALL_BASE, HALL_RESET, 1);
    usleep(10);
    MY_IP_HALL_G1_mWriteReg(HALL_BASE, HALL_RESET, 0);

    // Regulador PI: reset, zona muerta, ganancias por defecto y consigna 0 (16.16).
    // Luego queda en reset hasta que la IP de modos entre en un modo AUTO (pi_activar).
    // (el IP generado por Simulink no trae mWriteReg, se usa Xil_Out32)
    Xil_Out32(PI_BASE + PI_RESET, 1);
    usleep(10);
    Xil_Out32(PI_BASE + PI_RESET, 0);
    Xil_Out32(PI_BASE + PI_ZM, q16(PI_ZONA_MUERTA));
    Xil_Out32(PI_BASE + PI_P, q16(PI_KP[PI_DEFECTO]));
    Xil_Out32(PI_BASE + PI_I, q16(PI_KI[PI_DEFECTO]));
    Xil_Out32(PI_BASE + PI_CONSIGNA, 0);
    Xil_Out32(PI_BASE + PI_ENABLE, 1);
    pi_activar(0);

    // HC-SR04: reset
    MY_IP_HCSR04_mWriteReg(HCSR04_BASE, HCSR04_RESET, 1);
    usleep(10);
    MY_IP_HCSR04_mWriteReg(HCSR04_BASE, HCSR04_RESET, 0);

    // Servo SG90 (tipo 1) a 50 Hz en la posicion inicial
    MY_IP_SERVO_mWriteReg(SERVO_BASE, SERVO_RESET, 1);
    usleep(10);
    MY_IP_SERVO_mWriteReg(SERVO_BASE, SERVO_RESET, 0);
    MY_IP_SERVO_mWriteReg(SERVO_BASE, SERVO_FREQ, 50);
    MY_IP_SERVO_mWriteReg(SERVO_BASE, SERVO_TIPO, 1);
    MY_IP_SERVO_mWriteReg(SERVO_BASE, SERVO_POS, SERVO_MAX);   // montado al reves: 0 rpm

    // RGB a 200 Hz, empieza en rojo
    MY_IP_RGB_1_BLOQUE_mWriteReg(RGB_BASE, RGB_FREQ, 200);
    MY_IP_RGB_1_BLOQUE_mWriteReg(RGB_BASE, RGB_ROJO, 100);
    MY_IP_RGB_1_BLOQUE_mWriteReg(RGB_BASE, RGB_VERDE, 0);
    MY_IP_RGB_1_BLOQUE_mWriteReg(RGB_BASE, RGB_AZUL, 0);

    // INA219: reset, calibracion y configuracion
    ina_iniciar();

    // IP de modos: reset y tope de la consigna.
    // IMPRESCINDIBLE escribir rpm_Max: si vale 0, la IP recorta siempre la consigna a 0 rpm.
    ip_modos_init(MODOS_BASE);
    MY_IP_MODOS_mWriteReg(MODOS_BASE, MODOS_RPM_MAX, RPM_MAX);
}

//=====================================================================
//  LECTURA DE SENSORES
//=====================================================================
// Mediana de las ultimas US_MEDIANA_N distancias: descarta los picos sueltos
static u32 mediana_distancia(u32 nueva)
{
    static u32 v[US_MEDIANA_N];
    static int pos = 0, n = 0;
    u32 ord[US_MEDIANA_N];
    int i, j;

    v[pos] = nueva;
    pos = (pos + 1) % US_MEDIANA_N;
    if (n < US_MEDIANA_N) n++;

    for (i = 0; i < n; i++) {               // copia ordenada (insercion)
        for (j = i; j > 0 && ord[j - 1] > v[i]; j--) ord[j] = ord[j - 1];
        ord[j] = v[i];
    }
    return ord[n / 2];
}

// Rapidos (cada 20 ms): son solo lecturas de registros AXI
static void leer_medidas_rapidas(ui_medidas_t *med)
{
    med->rpm          = (float)(s32)MY_IP_HALL_G1_mReadReg(HALL_BASE, HALL_RPM_INST) / 65536.0f;
    med->duty_real    = (float)MY_IP_DC_G1_mReadReg(DC_BASE, DC_DUTY);
    med->temperatura  = MY_IP_SENSOR_TEMP_mReadReg(TEMP_BASE, TEMP_ENTERO)
                      + (MY_IP_SENSOR_TEMP_mReadReg(TEMP_BASE, TEMP_DECIMAL) & 0xF) * 0.0625f;

    static int cuenta = 0;
    if (cuenta == 0)
        med->distancia_mm = mediana_distancia(
            (MY_IP_HCSR04_mReadReg(HCSR04_BASE, HCSR04_ECHO) & 0x7FFF) * 10 / 58);
    cuenta = (cuenta + 1) % US_CADA;
}

// Lentos (cada 1 s): el INA219 va por I2C
static void leer_medidas_lentas(ui_medidas_t *med)
{
    static int reintento = 0;
    u16 raw;

    if (!ina_ok) {                       // si no responde, reintenta cada ~10 s
        med->corriente_mA = 0.0f;
        if (++reintento >= 10) { reintento = 0; ina_iniciar(); }
        return;
    }
    if (ina_leer(INA_CURRENT, &raw) == 0) med->corriente_mA = (s16)raw * 0.05f;
    else                                  ina_ok = 0;
}

//=====================================================================
//  ACTUADORES (servo y RGB)
//=====================================================================
// Cada 20 ms. Devuelve el angulo mostrado (0..180)
static int actualizar_servo(float rpm)
{
    static int anterior = -1;
    // Angulo proporcional a las rpm (0 rpm = SERVO_MIN, SERVO_RPM_MAX o mas = SERVO_MAX)
    int posicion = SERVO_MIN + (int)(escala01(rpm, 0.0f, SERVO_RPM_MAX) * (SERVO_MAX - SERVO_MIN) + 0.5f);

    if (posicion != anterior) {
        anterior = posicion;
        // El IP compara el pulso con "=": si se baja el valor a mitad de pulso, se lo salta.
        // Reiniciando el PWM al escribir, el pulso nuevo sale entero y al momento.
        MY_IP_SERVO_mWriteReg(SERVO_BASE, SERVO_RESET, 1);
        MY_IP_SERVO_mWriteReg(SERVO_BASE, SERVO_POS, SERVO_MAX + SERVO_MIN - posicion);   // servo invertido
        MY_IP_SERVO_mWriteReg(SERVO_BASE, SERVO_RESET, 0);
    }
    return posicion;
}

// Cada 20 ms. Color segun las rpm: rojo (0) -> amarillo -> verde (50) -> amarillo -> rojo (100)
static void actualizar_rgb(float rpm)
{
    static int anterior = -100;
    int r = (int)(limitar(rpm, 0.0f, 2.0f * RGB_RPM_VERDE) + 0.5f);
    int dist, rojo, verde;

    // El IP del RGB puede dar un destello al bajar un canal: solo se escribe si hay un cambio real
    // (en 0, 50 y 100 se escribe siempre, para que el color final sea exacto)
    if (r == anterior) return;
    if (r - anterior < RGB_RPM_PASO && anterior - r < RGB_RPM_PASO &&
        r != 0 && r != RGB_RPM_VERDE && r != 2 * RGB_RPM_VERDE) return;
    anterior = r;

    // dist: 0 en el verde, 100 en los extremos
    dist  = (r > RGB_RPM_VERDE ? r - RGB_RPM_VERDE : RGB_RPM_VERDE - r) * 100 / RGB_RPM_VERDE;
    rojo  = (dist < 50) ? 2 * dist : 100;
    verde = (dist > 50) ? 2 * (100 - dist) : 100;

    MY_IP_RGB_1_BLOQUE_mWriteReg(RGB_BASE, RGB_ROJO,  rojo);
    MY_IP_RGB_1_BLOQUE_mWriteReg(RGB_BASE, RGB_VERDE, verde);
    MY_IP_RGB_1_BLOQUE_mWriteReg(RGB_BASE, RGB_AZUL,  0);
}

//=====================================================================
//  UART (1 vez por segundo)
//=====================================================================
static void imprimir(const ui_modos_t *m, const ui_medidas_t *d)
{
    const char *modo = (m->modo_app < UI_N_MODOS) ? NOM_MODOS[m->modo_app] : "?";
    const char *pi   = (m->modo_pi  < UI_N_PIS)   ? NOM_PIS[m->modo_pi]    : "?";

    if (m->estado == 1) {                    // juego: lectura cruda del potenciometro (diagnostico)
        u16 pmin, pmax;
        pot_rango(&pmin, &pmax);
        printf("POT crudo %u  rango aprendido %u..%u\n\r", (unsigned)pot_crudo(), (unsigned)pmin, (unsigned)pmax);
    }
    printf("SW%u%u %s/%s | Cons %.0f Kp %.2f Ki %.2f | Vel %.1f rpm duty %.0f | "
           "I %.1f mA | T %.1f C | D %u mm | Servo %d\n\r",
           (unsigned)((m->estado >> 1) & 1), (unsigned)(m->estado & 1), modo, pi,
           m->consigna, m->kp, m->ki, d->rpm, d->duty_real,
           d->corriente_mA, d->temperatura, (unsigned int)d->distancia_mm, d->servo_grados);
}

//=====================================================================
//  MAIN
//=====================================================================
int main()
{
    ui_modos_t   m;
    ui_medidas_t med;
    u64 t, t_muestra, t_oled, t_lento;
    u8  estado_ant = 0;
    u32 errores_ant = 0;

    memset(&m, 0, sizeof(m));
    memset(&med, 0, sizeof(med));

    init_platform();
    printf("\n\rPBL: IPs + modos + OLED\n\r");

    tiempo_init();
    inicializacion();

    // OLED y potenciometro (mismo bus I2C). El OLED tarda en arrancar.
    usleep(500000);
    ui_init(OLED_BASE, OLED_ADDR);
    if (pot_init() != 0) printf("Potenciometro (ADC 0x50) no responde\n\r");
    med.servo_grados = SERVO_MIN;

    t = ahora_us();
    t_muestra = t;
    t_oled    = t;
    t_lento   = t;

    while (1) {
        t = ahora_us();

        // ---- Cada 20 ms ------------------------------------------------
        if (t >= t_muestra) {
            t_muestra += TS_US;
            if (t > t_muestra + 5 * TS_US) t_muestra = t + TS_US;   // tras un printf largo

            ip_modos_leer(MODOS_BASE, &m);
            depurar_ip(&m);
            leer_medidas_rapidas(&med);
            control(&m, &med);                    // PI + consigna/ganancias efectivas
            med.servo_grados = actualizar_servo(med.rpm);
            actualizar_rgb(med.rpm);

            if (m.estado == 1)        juego_tick(pot_posicion());   // SW = 01: juego
            else if (estado_ant == 1) juego_pausar();
            estado_ant = m.estado;

            ui_muestra(med.rpm, m.consigna);      // grafica y metricas

            const ui_captura_t *c = ui_captura_nueva();
            if (c) printf("Escalon %.0f->%.0f rpm: Mp %.1f %% tr %.2f s ts %.2f s ess %.1f\n\r",
                          c->y0, c->sp, c->mp, c->tr, c->ts, c->ess);

            if (ui_errores_i2c() != errores_ant) {
                errores_ant = ui_errores_i2c();
                printf("Aviso: error I2C del OLED recuperado (total %lu)\n\r", (unsigned long)errores_ant);
            }
        }

        // ---- Cada 1 s --------------------------------------------------
        if (t >= t_lento) {
            t_lento += T_LENTO_US;
            if (t > t_lento + 5 * T_LENTO_US) t_lento = t + T_LENTO_US;

            leer_medidas_lentas(&med);
            imprimir(&m, &med);
        }

        // ---- Redibujar el OLED (en el juego, en cuanto este libre) ----------
        if (t >= t_oled && ui_libre()) {
            t_oled = t + (m.estado == 1 ? 0 : T_OLED_US);
            ui_dibujar(&m, &med);
        }

        // ---- SIEMPRE: envia 1/8 de pantalla. Nada del bucle debe bloquear ----
        ui_tick();
    }
    

    cleanup_platform();
    return 0;
}