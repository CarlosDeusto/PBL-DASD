clear; clc; close all;

archivo = 'Datos_G1.xlsx';

% Leer las 6 hojas
T_zm   = readtable(archivo, 'Sheet', 'Zona Muerta');
T_est  = readtable(archivo, 'Sheet', 'Curva Estatica');
T_frio = readtable(archivo, 'Sheet', 'Arranque Frio');
T_30   = readtable(archivo, 'Sheet', 'Respuesta_30');
T_50   = readtable(archivo, 'Sheet', 'Respuesta_50');
T_70   = readtable(archivo, 'Sheet', 'Respuesta_70');

% Curado automático de los 3 escalones (filas 181:500 -> 20 pre + 300 post)
Ts = 0.01;

% --- Escalón +30% (25 -> 55) ---
u30 = T_30.duty(181:500) - 25;
y30 = T_30.rpm(181:500)  - mean(T_30.rpm(181:200));
y30(1:20) = 0;

% --- Escalón +50% (25 -> 75) ---
u50 = T_50.duty(181:500) - 25;
y50 = T_50.rpm(181:500)  - mean(T_50.rpm(181:200));
y50(1:20) = 0;

% --- Escalón +70% (25 -> 95) ---
u70 = T_70.duty(181:500) - 25;
y70 = T_70.rpm(181:500)  - mean(T_70.rpm(181:200));
y70(1:20) = 0;

t = (0:length(u30)-1)' * Ts;

% Gráficas listas para tu memoria
figure('Name', 'Caracterizacion estatica y arranque');
subplot(1,3,1);
plot(T_zm.duty, T_zm.rpm, '-o', 'LineWidth', 1.5); grid on;
xlabel('Duty cycle (%)'); ylabel('Velocidad (rpm)'); title('Zona muerta (500 Hz)');

subplot(1,3,2);
plot(T_est.duty, T_est.rpm, '-s', 'LineWidth', 1.5); grid on;
xlabel('Duty cycle (%)'); ylabel('Velocidad (rpm)'); title('Curva estática');

subplot(1,3,3);
plot(T_frio.tiempo, T_frio.rpm, 'LineWidth', 1.5); grid on;
xlabel('Tiempo (s)'); ylabel('Velocidad (rpm)'); title('Arranque en frío (0 -> 50%)');

figure('Name', 'Respuestas curadas para modelizacion');
plot(t, y30, 'LineWidth', 1.5); hold on;
plot(t, y50, 'LineWidth', 1.5);
plot(t, y70, 'LineWidth', 1.5); grid on;
xlabel('Tiempo (s)'); ylabel('\Delta Velocidad (rpm)');
title('Respuestas curadas ante escalones (+30%, +50%, +70%)');
legend('Salto +30% (25->55)', 'Salto +50% (25->75)', 'Salto +70% (25->95)', 'Location', 'southeast');