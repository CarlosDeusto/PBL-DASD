/*
 * juego.c - "ESQUIVA": nave que esquiva asteroides, controlada solo con el
 * potenciometro (ver juego.h)
 *
 * Coordenadas en pixeles; las posiciones horizontales van en punto fijo x16
 * para tener velocidades fraccionarias (1/16 de pixel por tick).
 */
#include <stdio.h>
#include <string.h>
#include "oled_ui.h"
#include "juego.h"

#define Y_MIN        10          // zona de juego: debajo del marcador
#define Y_MAX        63
#define NAVE_X       4
#define NAVE_W       10
#define NAVE_H       7

#define MAX_AST      7
#define MAX_EXPL     6
#define MAX_ESTR     16

#define FP           16          // punto fijo: 1 pixel = 16
#define T_CUENTA     150         // cuenta atras 3-2-1 (3 s a 50 Hz)
#define T_EXPLOSION  40          // explosion de la nave (0,8 s)
#define T_FIN        200         // pantalla de puntos antes de otra partida (4 s)

enum { SIN_POT, CUENTA, JUGANDO, PAUSA, EXPLOTANDO, FIN };

typedef struct { int x, y, r, v, activo; } asteroide_t;  // x en FP, v en FP/tick
typedef struct { int x, y, t; } explosion_t;              // t = ticks restantes
typedef struct { int x, y, v; } estrella_t;

static int estado = CUENTA;
static int nueva_partida = 1;    // la cuenta atras empieza una partida (0 = reanuda)
static int temporizador = T_CUENTA;
static int nave_y = 30, nave_y16 = 30 * FP;
static int puntos = 0, record = 0, ticks = 0, proximo = 30;
static float pos_mando = 0.5f;
static u32 semilla = 12345;

static asteroide_t ast[MAX_AST];
static explosion_t expl[MAX_EXPL];
static estrella_t  estr[MAX_ESTR];

// Nave mirando a la derecha (10x7)
static const char *sprite_nave[NAVE_H] = {
    "##........",
    ".###......",
    ".######...",
    "##########",
    ".######...",
    ".###......",
    "##........",
};

//=====================================================================
//  Utilidades
//=====================================================================
static int azar(int n)
{
    semilla = semilla * 1103515245u + 12345u;
    return (int)((semilla >> 16) % (u32)n);
}

static int nivel(void) { return puntos / 100; }

static void circulo(int cx, int cy, int r)
{
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        ui_px(cx + x, cy + y, 1); ui_px(cx - x, cy + y, 1);
        ui_px(cx + x, cy - y, 1); ui_px(cx - x, cy - y, 1);
        ui_px(cx + y, cy + x, 1); ui_px(cx - y, cy + x, 1);
        ui_px(cx + y, cy - x, 1); ui_px(cx - y, cy - x, 1);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x) + 1; }
    }
}

static void dibujar_nave(int x, int y, int llama)
{
    int f, c;
    for (f = 0; f < NAVE_H; f++)
        for (c = 0; c < NAVE_W; c++)
            if (sprite_nave[f][c] == '#') ui_px(x + c, y + f, 1);
    if (llama) { ui_px(x - 1, y + 3, 1); ui_px(x - 2, y + 3, 1); ui_px(x - 1, y + 2, 1); ui_px(x - 1, y + 4, 1); }
}

static void nueva_explosion(int x, int y)
{
    int i;
    for (i = 0; i < MAX_EXPL; i++)
        if (expl[i].t == 0) { expl[i].x = x; expl[i].y = y; expl[i].t = 12; return; }
}

// Choque entre la caja de la nave y un circulo (con un poco de margen a favor del jugador)
static int choca(const asteroide_t *a)
{
    int cx = a->x / FP, cy = a->y, r = a->r - 1;
    int px = cx < NAVE_X ? NAVE_X : (cx > NAVE_X + NAVE_W - 2 ? NAVE_X + NAVE_W - 2 : cx);
    int py = cy < nave_y + 1 ? nave_y + 1 : (cy > nave_y + NAVE_H - 2 ? nave_y + NAVE_H - 2 : cy);
    int dx = cx - px, dy = cy - py;
    return dx * dx + dy * dy <= r * r;
}

static void cuenta_atras(int nueva)
{
    estado = CUENTA;
    nueva_partida = nueva;
    temporizador = T_CUENTA;
}

static void empezar_partida(void)
{
    int i;
    for (i = 0; i < MAX_AST; i++)  ast[i].activo = 0;
    for (i = 0; i < MAX_EXPL; i++) expl[i].t = 0;
    puntos = 0;
    proximo = 20;
    semilla ^= (u32)ticks * 2654435761u;      // cada partida distinta
}

//=====================================================================
//  Logica (50 Hz)
//=====================================================================
static void mover_nave(float pos)
{
    int objetivo;
    pos_mando = pos;
    objetivo = (Y_MIN + (int)(pos * (Y_MAX - NAVE_H + 1 - Y_MIN) + 0.5f)) * FP;
    nave_y16 += (objetivo - nave_y16) / 2;              // sigue al mando con suavidad
    if (nave_y16 < Y_MIN * FP) nave_y16 = Y_MIN * FP;
    if (nave_y16 > (Y_MAX - NAVE_H + 1) * FP) nave_y16 = (Y_MAX - NAVE_H + 1) * FP;
    nave_y = nave_y16 / FP;
}

static void mover_estrellas(void)
{
    int i;
    for (i = 0; i < MAX_ESTR; i++) {
        estr[i].x -= estr[i].v;
        if (estr[i].x < 0) {
            estr[i].x = 127 * FP;
            estr[i].y = Y_MIN + azar(Y_MAX - Y_MIN + 1);
            estr[i].v = 4 + azar(12);
        }
    }
}

static void jugar(void)
{
    int i, periodo, vel_extra;

    // Nuevos asteroides: cada vez mas rapidos y mas seguidos (con limite, sin disparos)
    if (--proximo <= 0) {
        periodo = 34 - 3 * nivel();
        if (periodo < 12) periodo = 12;
        proximo = periodo / 2 + azar(periodo);
        for (i = 0; i < MAX_AST; i++)
            if (!ast[i].activo) {
                vel_extra = 5 * nivel();
                if (vel_extra > 30) vel_extra = 30;
                ast[i].activo = 1;
                ast[i].r = 2 + azar(4);                     // radio 2..5
                ast[i].x = (128 + ast[i].r) * FP;
                ast[i].y = Y_MIN + ast[i].r + azar(Y_MAX - Y_MIN - 2 * ast[i].r + 1);
                ast[i].v = 18 + vel_extra + azar(12);       // 1,1 px/tick o mas
                break;
            }
    }

    for (i = 0; i < MAX_AST; i++) {
        if (!ast[i].activo) continue;
        ast[i].x -= ast[i].v;
        if (ast[i].x < -ast[i].r * FP) {                    // esquivado
            ast[i].activo = 0;
            puntos += ast[i].r;
            continue;
        }
        if (choca(&ast[i])) {
            nueva_explosion(NAVE_X + NAVE_W / 2, nave_y + 3);
            estado = EXPLOTANDO;
            temporizador = T_EXPLOSION;
            if (puntos > record) record = puntos;
            return;
        }
    }

    if (ticks % 10 == 0) puntos++;                          // 5 puntos por segundo vivo
}

void juego_tick(float pos)
{
    int i;
    ticks++;

    if (ticks == 1)                                         // estrellas iniciales
        for (i = 0; i < MAX_ESTR; i++) {
            estr[i].x = azar(128) * FP;
            estr[i].y = Y_MIN + azar(Y_MAX - Y_MIN + 1);
            estr[i].v = 4 + azar(12);
        }
    for (i = 0; i < MAX_EXPL; i++) if (expl[i].t > 0) expl[i].t--;

    // Sin potenciometro no se puede jugar: aviso y espera a que vuelva
    if (pos < 0.0f) {
        if (estado == JUGANDO) { estado = PAUSA; nueva_partida = 0; }
        if (estado != PAUSA && estado != EXPLOTANDO && estado != FIN) estado = SIN_POT;
        if (estado == PAUSA || estado == SIN_POT) return;
    } else if (estado == SIN_POT) {
        cuenta_atras(1);
    } else if (estado == PAUSA) {
        cuenta_atras(nueva_partida);                        // reanuda (o empieza) tras 3-2-1
    }

    switch (estado) {
    case CUENTA:
        mover_estrellas();
        mover_nave(pos);
        if (--temporizador <= 0) {
            if (nueva_partida) empezar_partida();
            estado = JUGANDO;
        }
        break;
    case JUGANDO:
        mover_estrellas();
        mover_nave(pos);
        jugar();
        break;
    case EXPLOTANDO:
        mover_estrellas();
        if (ticks % 4 == 0) nueva_explosion(NAVE_X + azar(NAVE_W), nave_y + azar(NAVE_H));
        if (--temporizador <= 0) { estado = FIN; temporizador = T_FIN; }
        break;
    case FIN:
        mover_estrellas();
        mover_nave(pos);
        if (--temporizador <= 0) cuenta_atras(1);
        break;
    }
}

void juego_pausar(void)
{
    if (estado == JUGANDO) { estado = PAUSA; nueva_partida = 0; }
    else if (estado == CUENTA) estado = PAUSA;              // conserva si era partida nueva
}

//=====================================================================
//  Dibujo (lo llama ui_dibujar con SW = 01)
//=====================================================================
static void dibujar_escena(int con_nave)
{
    int i, r;
    for (i = 0; i < MAX_ESTR; i++)
        ui_px(estr[i].x / FP, estr[i].y, 1);

    for (i = 0; i < MAX_AST; i++)
        if (ast[i].activo) {
            int cx = ast[i].x / FP, cy = ast[i].y;
            circulo(cx, cy, ast[i].r);
            if (ast[i].r >= 3) { ui_px(cx - 1, cy - 1, 1); ui_px(cx + 1, cy + 1, 1); }  // crateres
        }

    for (i = 0; i < MAX_EXPL; i++)
        if (expl[i].t > 0) {
            r = (12 - expl[i].t) / 2 + 1;
            ui_px(expl[i].x + r, expl[i].y, 1);     ui_px(expl[i].x - r, expl[i].y, 1);
            ui_px(expl[i].x, expl[i].y + r, 1);     ui_px(expl[i].x, expl[i].y - r, 1);
            ui_px(expl[i].x + r, expl[i].y + r, 1); ui_px(expl[i].x - r, expl[i].y - r, 1);
            ui_px(expl[i].x + r, expl[i].y - r, 1); ui_px(expl[i].x - r, expl[i].y + r, 1);
        }

    if (con_nave) dibujar_nave(NAVE_X, nave_y, (ticks / 3) & 1);
}

static void marcador(void)
{
    char s[24];
    int x;
    snprintf(s, sizeof(s), "%d", puntos);
    ui_texto(0, 0, s, 1, 0);
    snprintf(s, sizeof(s), "HI %d", record);
    ui_texto(128 - 6 * (int)strlen(s), 0, s, 1, 0);
    snprintf(s, sizeof(s), "N%d", nivel() + 1);
    ui_texto(58, 0, s, 1, 0);
    for (x = 0; x < 128; x += 2) ui_px(x, 8, 1);
}

static void caja_mensaje(int y, int h)
{
    ui_rect(14, y, 100, h, 0);
    ui_marco(14, y, 100, h);
}

void juego_dibujar(void)
{
    char s[24];

    switch (estado) {
    case SIN_POT:
        caja_mensaje(12, 40);
        ui_texto_centrado(18, "ESQUIVA", 1);
        ui_texto_centrado(30, "conecta el", 1);
        ui_texto_centrado(40, "potenciometro", 1);
        break;

    case CUENTA:
        if (nueva_partida) {
            dibujar_escena(1);
            caja_mensaje(10, 52);
            ui_texto_centrado(13, "ESQUIVA", 2);
            ui_texto_centrado(31, "gira el mando", 1);
            snprintf(s, sizeof(s), "%d", temporizador / 50 + 1);
            ui_texto_centrado(41, s, 1);
            ui_marco(24, 53, 80, 5);                        // indicador del potenciometro
            ui_rect(25, 54, (int)(78 * pos_mando), 3, 1);
        } else {
            marcador();
            dibujar_escena(1);
            caja_mensaje(24, 20);
            snprintf(s, sizeof(s), "sigue en %d", temporizador / 50 + 1);
            ui_texto_centrado(30, s, 1);
        }
        break;

    case JUGANDO:
        marcador();
        dibujar_escena(1);
        break;

    case PAUSA:
        marcador();
        dibujar_escena(1);
        caja_mensaje(24, 20);
        ui_texto_centrado(30, "PAUSA", 1);
        break;

    case EXPLOTANDO:
        marcador();
        dibujar_escena(0);
        break;

    case FIN:
        dibujar_escena(0);
        caja_mensaje(10, 52);
        ui_texto_centrado(13, "BOOM!", 2);
        snprintf(s, sizeof(s), "Puntos %d", puntos);
        ui_texto_centrado(32, s, 1);
        snprintf(s, sizeof(s), "%s %d", puntos >= record && puntos > 0 ? "RECORD!" : "Record", record);
        ui_texto_centrado(41, s, 1);
        snprintf(s, sizeof(s), "otra en %d", temporizador / 50 + 1);
        ui_texto_centrado(51, s, 1);
        break;
    }
}
