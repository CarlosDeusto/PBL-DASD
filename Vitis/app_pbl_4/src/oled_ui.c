/*
 * oled_ui.c - Visualizacion del PBL en el OLED SSD1306 128x64 (ver oled_ui.h)
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define fabsf(x) ((x) < 0 ? -(x) : (x))   // sin libm (Vitis no enlaza -lm por defecto)
#include "xil_io.h"
#include "oled_ui.h"

extern unsigned char ucSmallFont[];     // fonts.c: 6x8, 6 bytes por caracter

static const char *n_modos[UI_N_MODOS] = UI_NOMBRES_MODOS;
static const char *a_modos[UI_N_MODOS] = UI_AYUDA_MODOS;
static const char *n_pis[UI_N_PIS]     = UI_NOMBRES_PIS;
static const char *a_pis[UI_N_PIS]     = UI_AYUDA_PIS;

//=====================================================================
//  Estado
//=====================================================================
static u32 iic_base;
static u8  iic_addr;
static u8  fb[8][128];          // framebuffer: 8 paginas x 128 columnas
static int pagina_tx = 8;       // pagina que se esta enviando (8 = libre)

static float g_rpm[UI_N_MUESTRAS], g_sp[UI_N_MUESTRAS];
static int   g_pos = 0, g_n = 0, g_edad_escalon = -1;

static ui_captura_t cap;        // captura en curso
static ui_captura_t res;        // ultima captura terminada
static int   cap_activa = 0, cap_nueva = 0, primera = 1;
static float sp_anterior = 0.0f;

//=====================================================================
//  I2C robusto (AXI IIC en modo dinamico, con tiempo maximo de espera)
//
//  XIic_Send() tiene bucles de espera sin limite: si hay un fallo en el bus
//  (cable flojo, ruido) el programa se queda colgado para siempre. Aqui cada
//  espera tiene limite; si algo falla se resetea el AXI IIC, se reenvia la
//  configuracion del OLED y se repite la pantalla. El programa nunca se cuelga.
//  OJO: el AXI IIC del OLED no se debe compartir con otro dispositivo.
//=====================================================================
#define IIC_ISR       0x020     // registros del AXI IIC (PG090)
#define IIC_SOFTR     0x040
#define IIC_CR        0x100
#define IIC_SR        0x104
#define IIC_TX_FIFO   0x108
#define IIC_RX_PIRQ   0x120
#define CR_EN         0x01
#define CR_TXRST      0x02
#define SR_BB         0x04      // bus ocupado
#define SR_TXFULL     0x10
#define SR_TXEMPTY    0x80
#define ISR_ERRORES   0x03      // arbitraje perdido | NACK
#define TX_START      0x100
#define TX_STOP       0x200
#define IIC_TIMEOUT   100000    // vueltas de espera (~10-20 ms)

static u32 errores_i2c = 0;
static int oled_config_pendiente = 1;   // hay que (re)enviar la configuracion
static int frames = 0;

// Configuracion del SSD1306 (sin 0xAE: se puede reenviar sin parpadeo)
static const u8 oled_config[] = {
    0x00,                     // byte de control: siguen comandos
    0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14,
    0x20, 0x00, 0xA0, 0xC0, 0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1,
    0xDB, 0x40, 0xA4, 0xA6, 0xAF
};

static void iic_reset(void)
{
    Xil_Out32(iic_base + IIC_SOFTR, 0xA);
    Xil_Out32(iic_base + IIC_RX_PIRQ, 0x0F);
    Xil_Out32(iic_base + IIC_CR, CR_TXRST);
    Xil_Out32(iic_base + IIC_CR, CR_EN);
    Xil_Out32(iic_base + IIC_ISR, Xil_In32(iic_base + IIC_ISR));   // limpia flags
}

// Espera a que (SR & mascara) == valor. 0 = ok, -1 = timeout o error en el bus
// 'errores' = bits del ISR que cuentan como error mientras se espera
static int iic_esperar_e(u32 mascara, u32 valor, u32 errores)
{
    u32 n;
    for (n = 0; n < IIC_TIMEOUT; n++) {
        if ((Xil_In32(iic_base + IIC_SR) & mascara) == valor) return 0;
        if (Xil_In32(iic_base + IIC_ISR) & errores) return -1;
    }
    return -1;
}

static int iic_esperar(u32 mascara, u32 valor) { return iic_esperar_e(mascara, valor, ISR_ERRORES); }

#define IIC_RX_FIFO   0x10C
#define SR_RXEMPTY    0x40

// Error en el bus: se resetea el AXI IIC (entre transacciones, sin afectar al OLED)
static void iic_error(void)
{
    iic_reset();
}

// START + direccion + n bytes + STOP. 0 = ok, -1 = error (ya recuperado)
static int iic_escribir_a(u8 addr, const u8 *buf, int n)
{
    int i;
    Xil_Out32(iic_base + IIC_ISR, Xil_In32(iic_base + IIC_ISR) & ISR_ERRORES);
    if (iic_esperar(SR_BB, 0)) goto error;

    Xil_Out32(iic_base + IIC_TX_FIFO, TX_START | (addr << 1));
    for (i = 0; i < n; i++) {
        if (iic_esperar(SR_TXFULL, 0)) goto error;
        Xil_Out32(iic_base + IIC_TX_FIFO, (i == n - 1 ? TX_STOP : 0) | buf[i]);
    }
    if (iic_esperar(SR_TXEMPTY, SR_TXEMPTY)) goto error;
    if (iic_esperar(SR_BB, 0)) goto error;
    if (Xil_In32(iic_base + IIC_ISR) & ISR_ERRORES) goto error;
    return 0;
error:
    iic_error();
    return -1;
}

// Escritura al OLED: si falla, ademas se reenvia su configuracion
static int iic_escribir(const u8 *buf, int n)
{
    if (iic_escribir_a(iic_addr, buf, n) == 0) return 0;
    errores_i2c++;                      // solo cuentan los errores del OLED
    oled_config_pendiente = 1;
    return -1;
}

// Lee n bytes del registro 'reg' de otro dispositivo del mismo bus
// (START, dir+W, reg, START repetido, dir+R, n bytes, STOP). 0 = ok, -1 = error
//
// OJO: al leer, el maestro responde NACK al ultimo byte (asi se indica el final)
// y el AXI IIC lo marca con el mismo bit que un error (ISR bit 1). Por eso aqui
// solo cuenta como error perder el arbitraje; si el dispositivo no existe, no
// llega ningun byte y salta el tiempo maximo de espera.
#define ISR_ARB_PERDIDO 0x01
static int iic_leer_a(u8 addr, u8 reg, u8 *buf, int n)
{
    int i;
    Xil_Out32(iic_base + IIC_ISR, Xil_In32(iic_base + IIC_ISR) & ISR_ERRORES);
    if (iic_esperar(SR_BB, 0)) goto error;

    Xil_Out32(iic_base + IIC_TX_FIFO, TX_START | (addr << 1));        // escritura
    Xil_Out32(iic_base + IIC_TX_FIFO, reg);
    Xil_Out32(iic_base + IIC_TX_FIFO, TX_START | (addr << 1) | 1);    // lectura
    Xil_Out32(iic_base + IIC_TX_FIFO, TX_STOP | n);                   // n bytes y STOP
    for (i = 0; i < n; i++) {
        if (iic_esperar_e(SR_RXEMPTY, 0, ISR_ARB_PERDIDO)) goto error;
        buf[i] = (u8)Xil_In32(iic_base + IIC_RX_FIFO);
    }
    if (iic_esperar_e(SR_BB, 0, ISR_ARB_PERDIDO)) goto error;
    Xil_Out32(iic_base + IIC_ISR, Xil_In32(iic_base + IIC_ISR) & ISR_ERRORES);  // limpia el NACK final
    return 0;
error:
    iic_error();
    return -1;
}

// Acceso publico al bus del OLED para otros dispositivos (ADC del potenciometro)
int ui_iic_escribir(u8 addr, const u8 *buf, int n) { return iic_escribir_a(addr, buf, n); }
int ui_iic_leer(u8 addr, u8 reg, u8 *buf, int n)    { return iic_leer_a(addr, reg, buf, n); }

u32 ui_errores_i2c(void) { return errores_i2c; }
int ui_libre(void) { return pagina_tx >= 8; }
const u8 *ui_framebuffer(void) { return &fb[0][0]; }

int ui_tick(void)
{
    u8 ventana[7] = {0x00, 0x21, 0, 127, 0x22, 0, 0};
    u8 datos[129];

    if (pagina_tx >= 8) return 1;

    if (oled_config_pendiente) {
        if (iic_escribir(oled_config, sizeof(oled_config))) return 0;
        oled_config_pendiente = 0;
        pagina_tx = 0;                      // tras reconfigurar, la pantalla entera
    }

    ventana[5] = ventana[6] = (u8)pagina_tx;
    datos[0] = 0x40;                        // byte de control: siguen datos
    memcpy(&datos[1], fb[pagina_tx], 128);
    if (iic_escribir(ventana, sizeof(ventana)) || iic_escribir(datos, sizeof(datos)))
        return 0;                           // se repetira (empezando por la config)

    pagina_tx++;
    return pagina_tx >= 8;
}

//=====================================================================
//  Dibujo
//=====================================================================
static void px(int x, int y, int on)
{
    if (x < 0 || x > 127 || y < 0 || y > 63) return;
    if (on) fb[y >> 3][x] |=  (1 << (y & 7));
    else    fb[y >> 3][x] &= ~(1 << (y & 7));
}

static void rect(int x, int y, int w, int h, int on)
{
    int i, j;
    for (i = x; i < x + w; i++)
        for (j = y; j < y + h; j++) px(i, j, on);
}

static void marco(int x, int y, int w, int h)
{
    int i;
    for (i = x; i < x + w; i++) { px(i, y, 1); px(i, y + h - 1, 1); }
    for (i = y; i < y + h; i++) { px(x, i, 1); px(x + w - 1, i, 1); }
}

static void linea(int x0, int y0, int x1, int y1)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    while (1) {
        px(x0, y0, 1);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

// Texto 6x8 escalado, opaco. inv = 1 -> texto apagado sobre fondo encendido
static void texto(int x, int y, const char *s, int esc, int inv)
{
    int c, b, sx, sy;
    for (; *s; s++, x += 6 * esc) {
        const unsigned char *g = &ucSmallFont[(unsigned char)*s * 6];
        for (c = 0; c < 6; c++)
            for (b = 0; b < 8; b++) {
                int on = ((g[c] >> b) & 1) ^ inv;
                for (sx = 0; sx < esc; sx++)
                    for (sy = 0; sy < esc; sy++)
                        px(x + c * esc + sx, y + b * esc + sy, on);
            }
    }
}

static int ancho(const char *s, int esc) { return (int)strlen(s) * 6 * esc; }
static void texto_centrado(int y, const char *s, int esc) { texto((128 - ancho(s, esc)) / 2, y, s, esc, 0); }

static void titulo(const char *izq, const char *der)
{
    rect(0, 0, 128, 8, 1);
    texto(1, 0, izq, 1, 1);
    if (der) texto(128 - ancho(der, 1), 0, der, 1, 1);
}

static void pie(const char *s)
{
    int i;
    for (i = 0; i < 128; i += 2) px(i, 54, 1);     // separador punteado
    texto(1, 56, s, 1, 0);
}

static void barra(int x, int y, int w, int h, float pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    marco(x, y, w, h);
    rect(x + 1, y + 1, (int)((w - 2) * pct / 100.0f + 0.5f), h - 2, 1);
}

// Lista de opciones: cursor invertido, '*' en la que esta activa
static void lista(const char *const *nombres, const char *const *ayudas, int n,
                  int cursor, int activa)
{
    char s[24];
    int i;
    int paso = (n > 5) ? 8 : 9;         // con 6 filas hay que apretar: 6 x 8 px = 48 px
    int y0   = (n > 5) ? 9 : 8;         // y un pixel mas abajo para separar el cursor del titulo
    int ty   = (n > 5) ? 0 : 1;
    for (i = 0; i < n && i < 6; i++) {
        snprintf(s, sizeof(s), "%c%-6s %s", i == activa ? '*' : ' ', nombres[i], ayudas[i]);
        if (i == cursor) rect(0, y0 + i * paso, 128, paso, 1);
        texto(1, y0 + i * paso + ty, s, 1, i == cursor);
    }
}

// Caja con etiqueta pequena y valor grande; invertida si esta seleccionada
static void caja_param(int y, const char *etiqueta, const char *valor, int sel)
{
    if (sel) rect(0, y, 128, 20, 1); else marco(0, y, 128, 20);
    texto(4, y + 6, etiqueta, 1, sel);
    texto(124 - ancho(valor, 2), y + 2, valor, 2, sel);
    if (sel) texto(4 + ancho(etiqueta, 1) + 2, y + 6, "<", 1, 1);
}

// Primitivas publicas (para juego.c u otras pantallas)
void ui_px(int x, int y, int on)                     { px(x, y, on); }
void ui_rect(int x, int y, int w, int h, int on)     { rect(x, y, w, h, on); }
void ui_marco(int x, int y, int w, int h)            { marco(x, y, w, h); }
void ui_linea(int x0, int y0, int x1, int y1)        { linea(x0, y0, x1, y1); }
void ui_texto(int x, int y, const char *s, int esc, int inv) { texto(x, y, s, esc, inv); }
void ui_texto_centrado(int y, const char *s, int esc) { texto_centrado(y, s, esc); }

static const char *nombre_modo(u8 i) { return i < UI_N_MODOS ? n_modos[i] : "?"; }
static const char *nombre_pi(u8 i)   { return i < UI_N_PIS   ? n_pis[i]   : "?"; }

//=====================================================================
//  Las 9 pantallas
//=====================================================================
// --- 00 CONF ---
static void p_conf_select(const ui_modos_t *m)
{
    titulo("CONF: modo", "1/2");
    lista(n_modos, a_modos, UI_N_MODOS, m->opcion, m->modo_app);
    if (UI_N_MODOS <= 5) pie("-/+ mover  ENTER ok");   // con 6 filas no hay hueco para el pie
}

static void p_conf_params(const ui_modos_t *m)
{
    char s[16];
    char t[24];
    snprintf(t, sizeof(t), "CONF: %s", nombre_modo(m->modo_app));
    titulo(t, "2/2");
    snprintf(s, sizeof(s), "%.0f%%", m->duty);
    caja_param(11, "Duty", s, m->opcion == PARAM_DUTY);
    snprintf(s, sizeof(s), "%.0f", m->consigna);
    caja_param(33, "rpm", s, m->opcion == PARAM_RPM);
    pie("ENTER cambia  -/+ val");
}

// --- 10 PI ---
static void p_pi_select(const ui_modos_t *m)
{
    titulo("PI: regulador", "1/2");
    lista(n_pis, a_pis, UI_N_PIS, m->opcion, m->modo_pi);
    if (UI_N_PIS <= 5) pie("-/+ mover  ENTER ok");
}

static void p_pi_params(const ui_modos_t *m)
{
    char s[16], t[24];
    snprintf(t, sizeof(t), "PI: %s", nombre_pi(m->modo_pi));
    titulo(t, "2/2");
    snprintf(s, sizeof(s), "%.3f", m->kp);
    caja_param(11, "Kp", s, m->opcion == PARAM_KP);
    snprintf(s, sizeof(s), "%.2f", m->ki);
    caja_param(33, "Ki", s, m->opcion == PARAM_KI);
    pie("ENTER cambia  -/+ val");
}

// --- 11 RUN ---
static int lazo_cerrado(const ui_modos_t *m) { return m->modo_app >= 2; }

static void p_run_conf(const ui_modos_t *m)
{
    char s[24];
    titulo("RUN: config", "1/5");
    snprintf(s, sizeof(s), "Modo     %s", nombre_modo(m->modo_app));   texto(1, 10, s, 1, 0);
    snprintf(s, sizeof(s), "Regul.   %s", lazo_cerrado(m) ? nombre_pi(m->modo_pi) : "-");
    texto(1, 19, s, 1, 0);
    snprintf(s, sizeof(s), "Kp %.3f Ki %.2f", m->kp, m->ki);             texto(1, 28, s, 1, 0);
    snprintf(s, sizeof(s), "Consigna %.0f rpm", m->consigna);            texto(1, 37, s, 1, 0);
    snprintf(s, sizeof(s), "Duty     %.0f %%", m->duty);                 texto(1, 46, s, 1, 0);
    pie("VIS: siguiente");
}

static void p_run_val(const ui_modos_t *m, const ui_medidas_t *d)
{
    char s[24];
    int automatica = (m->modo_app == 3 || m->modo_app == 4);    // AUTO-T / AUTO-U: rpm segun sensor
    titulo("RUN: valores", "2/5");
    // Medida y, a la derecha, la consigna. ">" marca la que cambian los botones -/+
    snprintf(s, sizeof(s), "RPM  %5.1f %s%4.0f", d->rpm,
             automatica ? " aut" : (m->opcion == PARAM_RPM ? ">ref" : " ref"), m->consigna);
    texto(1,  9, s, 1, 0);
    snprintf(s, sizeof(s), "Duty %4.0f%% %s%4.0f", d->duty_real,
             m->opcion == PARAM_DUTY ? ">ref" : " ref", m->duty);
    texto(1, 18, s, 1, 0);
    snprintf(s, sizeof(s), "Corr.   %5.0f mA", d->corriente_mA);           texto(1, 27, s, 1, 0);
    snprintf(s, sizeof(s), "Temp.   %7.1f C", d->temperatura);             texto(1, 36, s, 1, 0);
    snprintf(s, sizeof(s), "Dist.   %5lu mm", (unsigned long)d->distancia_mm); texto(1, 45, s, 1, 0);
    snprintf(s, sizeof(s), "Servo   %5d gr", d->servo_grados);             texto(1, 54, s, 1, 0);
}

static void p_run_pi(const ui_modos_t *m, const ui_medidas_t *d)
{
    char s[24];
    snprintf(s, sizeof(s), "RUN: %s", lazo_cerrado(m) ? nombre_pi(m->modo_pi) : "lazo abierto");
    titulo(s, "3/5");
    snprintf(s, sizeof(s), "Consigna %6.1f rpm", m->consigna);   texto(1, 10, s, 1, 0);
    snprintf(s, sizeof(s), "Medida   %6.1f rpm", d->rpm);        texto(1, 19, s, 1, 0);
    snprintf(s, sizeof(s), "Error    %+6.1f rpm", m->consigna - d->rpm); texto(1, 28, s, 1, 0);
    snprintf(s, sizeof(s), "Kp %.3f Ki %.2f", m->kp, m->ki);      texto(1, 37, s, 1, 0);
    snprintf(s, sizeof(s), "u %3.0f%%", d->duty_real);            texto(1, 47, s, 1, 0);
    barra(42, 47, 85, 8, d->duty_real);
}

#define G_TOP  10
#define G_BOT  44
static int g_y(float v, float lo, float hi)
{
    return G_BOT - (int)((v - lo) * (G_BOT - G_TOP) / (hi - lo) + 0.5f);
}

static void p_run_graph(const ui_modos_t *m, const ui_medidas_t *d)
{
    char s[24];
    float lo = 1e9f, hi = -1e9f, c;
    int i, k, x, y, y_ant = 0;

    snprintf(s, sizeof(s), "y%.1f r%.0f", d->rpm, m->consigna);
    titulo(s, "4/5");
    if (cap_activa) texto(128 - 24 - 20, 0, "REC", 1, 0);

    if (g_n == 0) { texto_centrado(24, "sin datos", 1); return; }

    for (i = 0; i < g_n; i++) {
        k = (g_pos - g_n + i + UI_N_MUESTRAS) % UI_N_MUESTRAS;
        if (g_rpm[k] < lo) lo = g_rpm[k];
        if (g_rpm[k] > hi) hi = g_rpm[k];
        if (g_sp[k]  < lo) lo = g_sp[k];
        if (g_sp[k]  > hi) hi = g_sp[k];
    }
    if (hi - lo < 10.0f) { c = (hi + lo) / 2; lo = c - 5; hi = c + 5; }
    c = (hi - lo) * 0.08f; lo -= c; hi += c;

    for (x = 127; x >= 0; x -= 500 / UI_TS_MS) { px(x, G_BOT + 1, 1); px(x, G_BOT + 2, 1); }
    if (g_edad_escalon >= 0 && g_edad_escalon < g_n)
        for (y = G_TOP; y <= G_BOT; y += 3) px(127 - g_edad_escalon, y, 1);

    for (i = 0; i < g_n; i++) {
        k = (g_pos - g_n + i + UI_N_MUESTRAS) % UI_N_MUESTRAS;
        x = 128 - g_n + i;
        if ((x & 1) == 0) px(x, g_y(g_sp[k], lo, hi), 1);
        y = g_y(g_rpm[k], lo, hi);
        if (i == 0) px(x, y, 1); else linea(x - 1, y_ant, x, y);
        y_ant = y;
    }
    snprintf(s, sizeof(s), "%.0f", hi); texto(0, G_TOP, s, 1, 0);
    snprintf(s, sizeof(s), "%.0f", lo); texto(0, G_BOT - 7, s, 1, 0);

    if (res.valida) {
        snprintf(s, sizeof(s), "Mp%4.1f%% ts%s%.2fs", res.mp, res.asentada ? "" : ">", res.ts);
        texto(1, 48, s, 1, 0);
        snprintf(s, sizeof(s), "tr%.2fs ess%+.1f", res.tr, res.ess);
        texto(1, 56, s, 1, 0);
    } else if (cap_activa) {
        texto(1, 48, "capturando...", 1, 0);
    } else {
        texto(1, 48, "cambia la consigna", 1, 0);
        texto(1, 56, "para ver el escalon", 1, 0);
    }
}

static void p_run_free(const ui_modos_t *m, const ui_medidas_t *d)
{
    char s[16];
    titulo("RUN: libre", "5/5");
    snprintf(s, sizeof(s), "%.0f", d->rpm);
    texto_centrado(14, s, 3);
    texto_centrado(40, "rpm", 1);
    barra(0, 52, 128, 10, m->consigna > 0 ? d->rpm * 100.0f / (m->consigna * 1.5f) : 0);
}

static void p_estado_invalido(const ui_modos_t *m)
{
    char s[24];
    titulo("SIN USO", NULL);
    snprintf(s, sizeof(s), "SW1 SW0 = %d%d", (m->estado >> 1) & 1, m->estado & 1);
    texto_centrado(18, s, 1);
    texto_centrado(32, "00 CONF  10 PI", 1);
    texto_centrado(42, "11 RUN", 1);
}

// Si no se anade juego.c al proyecto, la posicion 01 muestra el aviso "SIN USO"
static ui_modos_t modos_actual;
__attribute__((weak)) void juego_dibujar(void) { p_estado_invalido(&modos_actual); }

int ui_dibujar(const ui_modos_t *m, const ui_medidas_t *d)
{
    if (!ui_libre()) return 0;
    memset(fb, 0, sizeof(fb));
    modos_actual = *m;

    switch (m->estado) {
    case EST_CONF:
        if (m->menu_vis == VIS_PARAMS) p_conf_params(m); else p_conf_select(m);
        break;
    case EST_PI:
        if (m->menu_vis == VIS_PARAMS) p_pi_params(m); else p_pi_select(m);
        break;
    case EST_RUN:
        switch (m->menu_vis) {
        case VIS_RUN_VAL:   p_run_val(m, d);    break;
        case VIS_RUN_PI:    p_run_pi(m, d);     break;
        case VIS_RUN_GRAPH: p_run_graph(m, d);  break;
        case VIS_RUN_FREE:  p_run_free(m, d);   break;
        default:            p_run_conf(m);      break;
        }
        break;
    default:
        juego_dibujar();            // SW = 01: juego (o "SIN USO" si no se enlaza juego.c)
        break;
    }
    // Cada ~1 s se reenvia la configuracion: si el OLED se ha reiniciado
    // (bajon de alimentacion) vuelve a encenderse solo
    if (++frames >= 7) { frames = 0; oled_config_pendiente = 1; }
    pagina_tx = 0;
    return 1;
}

//=====================================================================
//  Grafica y captura del escalon
//=====================================================================
static float media5(int k)
{
    return (cap.rpm[k-2] + cap.rpm[k-1] + cap.rpm[k] + cap.rpm[k+1] + cap.rpm[k+2]) / 5.0f;
}

static void calcular_metricas(void)
{
    int k, k10 = -1, k90 = -1, N = cap.n;
    float A, pico, banda, mn = 1e9f, mx = -1e9f, f, f0, f1, t10, t90;
    float Ts = UI_TS_MS / 1000.0f;

    cap.yf = 0;
    for (k = N - 16; k < N; k++) cap.yf += cap.rpm[k];
    cap.yf /= 16.0f;
    cap.ess = cap.sp - cap.yf;
    A = cap.yf - cap.y0;
    if (fabsf(A) < 1.0f) { cap.valida = 0; return; }

    for (k = 0; k < N; k++) {
        if (cap.rpm[k] < mn) mn = cap.rpm[k];
        if (cap.rpm[k] > mx) mx = cap.rpm[k];
    }
    pico = (A > 0) ? mx : mn;
    cap.mp = (pico - cap.yf) / A * 100.0f;
    if (cap.mp < 0) cap.mp = 0;

    banda = UI_BANDA_TS * fabsf(A);
    cap.ts = 0;
    for (k = N - 3; k >= 2; k--)
        if (fabsf(media5(k) - cap.yf) > banda) { cap.ts = (k + 1) * Ts; break; }
    cap.asentada = 1;
    for (k = N - 16; k < N - 2; k++)
        if (fabsf(media5(k) - cap.yf) > banda) cap.asentada = 0;
    if (!cap.asentada) cap.ts = N * Ts;

    for (k = 0; k < N; k++) {
        f = (cap.rpm[k] - cap.y0) / A;
        if (k10 < 0 && f >= 0.1f) k10 = k;
        if (k90 < 0 && f >= 0.9f) { k90 = k; break; }
    }
    cap.tr = 0;
    if (k10 >= 0 && k90 >= 0) {
        t10 = k10 * Ts; t90 = k90 * Ts;
        if (k10 > 0) { f0 = (cap.rpm[k10-1]-cap.y0)/A; f1 = (cap.rpm[k10]-cap.y0)/A;
                       t10 = (k10 - 1 + (0.1f - f0) / (f1 - f0)) * Ts; }
        if (k90 > 0) { f0 = (cap.rpm[k90-1]-cap.y0)/A; f1 = (cap.rpm[k90]-cap.y0)/A;
                       t90 = (k90 - 1 + (0.9f - f0) / (f1 - f0)) * Ts; }
        cap.tr = t90 - t10;
    }
    cap.valida = 1;
}

static void cerrar_captura(void)
{
    cap_activa = 0;
    calcular_metricas();
    if (cap.valida) { res = cap; cap_nueva = 1; }
}

void ui_muestra(float rpm, float consigna)
{
    int k, n;
    if (primera) { sp_anterior = consigna; primera = 0; }

    if (fabsf(consigna - sp_anterior) >= UI_ESCALON_MIN) {
        if (cap_activa && cap.n >= 32) cerrar_captura();   // escalon antes de llenar la ventana
        n = (g_n < 8) ? g_n : 8;                           // y0 = media de las 8 anteriores
        cap.y0 = 0;
        for (k = 1; k <= n; k++) cap.y0 += g_rpm[(g_pos - k + UI_N_MUESTRAS) % UI_N_MUESTRAS];
        cap.y0 = (n > 0) ? cap.y0 / n : rpm;
        cap_activa = 1;
        cap.valida = 0;
        cap.n  = 0;
        cap.sp = consigna;
    }
    sp_anterior = consigna;

    g_rpm[g_pos] = rpm;
    g_sp[g_pos]  = consigna;
    g_pos = (g_pos + 1) % UI_N_MUESTRAS;
    if (g_n < UI_N_MUESTRAS) g_n++;
    if (cap_activa && cap.n == 0) g_edad_escalon = 0;
    else if (g_edad_escalon >= 0) g_edad_escalon++;

    if (cap_activa) {
        cap.rpm[cap.n++] = rpm;
        if (cap.n >= UI_N_MUESTRAS) cerrar_captura();
    }
}

const ui_captura_t *ui_captura_nueva(void)
{
    if (!cap_nueva) return NULL;
    cap_nueva = 0;
    return &res;
}

//=====================================================================
//  Inicializacion
//=====================================================================
void ui_init(u32 base, u8 addr)
{
    int intentos;
    iic_base = base;
    iic_addr = addr;
    iic_reset();
    oled_config_pendiente = 1;

    memset(fb, 0, sizeof(fb));
    texto_centrado(16, "PBL G1", 2);
    texto_centrado(40, "iniciando...", 1);
    pagina_tx = 0;
    for (intentos = 0; intentos < 50 && !ui_tick(); intentos++);   // sin colgarse si no hay OLED
}
