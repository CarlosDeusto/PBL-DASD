/*
 * juego.h - "ESQUIVA": nave que esquiva asteroides en el OLED
 *
 * Se juega con los switches en 01 y SOLO con el potenciometro (sin botones):
 *   - Al entrar, cuenta atras 3-2-1 y empieza.
 *   - El potenciometro mueve la nave arriba / abajo. Hay que esquivar.
 *   - Puntos por tiempo vivo y por cada asteroide esquivado; cada 100 puntos
 *     sube el nivel (mas rapidos y mas seguidos).
 *   - Al chocar: puntos y record, y a los 4 s empieza otra partida.
 *   - Al salir de SW = 01 se pausa; al volver, cuenta atras y sigue.
 *
 * La logica va a 50 Hz (juego_tick cada 20 ms), independiente del refresco
 * del OLED. El dibujo lo hace oled_ui (ui_dibujar llama a juego_dibujar con SW = 01).
 */
#ifndef JUEGO_H
#define JUEGO_H

// Cada 20 ms mientras SW = 01. pos = pot_posicion(): 0..1, o -1 si no hay potenciometro
void juego_tick(float pos);

// Llamar al salir de SW = 01 (al volver habra cuenta atras)
void juego_pausar(void);

#endif
