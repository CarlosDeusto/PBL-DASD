% ===== PASO 1: FUNCIONES DE TRANSFERENCIA =====
tf_30
tf_50
tf_70

% ===== PASO 2: ANÁLISIS DEL MOTOR DC EN PLANO s Y PLANO z =====
Ts = 0.01;

% Convertimos tf_50 a objeto tf limpio (evita problemas de idtf en rlocus/pidTuner)
G_s = tf(7.202, [1 5.058]);
G_z = c2d(G_s, Ts);

disp('--- Modelo continuo G(s) ---'); G_s
disp('--- Modelo discreto G(z) ---'); G_z
fprintf('Ganancia estatica K = %.3f rpm/%%\n', dcgain(G_s));
fprintf('Constante de tiempo tau = %.3f s\n', 1/5.058);
fprintf('Frecuencia de corte fc = %.3f Hz (%.3f rad/s)\n', 5.058/(2*pi), 5.058);

% 1. Análisis en continuo (plano s)
figure('Name', 'Analisis continuo G(s)');
subplot(1,3,1); step(G_s * 50); grid on; title('Respuesta escalon +50% G(s)'); ylabel('\Delta rpm');
subplot(1,3,2); rlocus(G_s);    grid on; title('Lugar de las raices G(s)');
subplot(1,3,3); bode(G_s);      grid on; title('Diagrama de Bode G(s)');

% 2. Análisis en discreto (plano z)
figure('Name', 'Analisis discreto G(z)');
subplot(1,2,1); rlocus(G_z); grid on; title('Lugar de las raices G(z) (Ts=10ms)');
subplot(1,2,2); bode(G_z);   grid on; title('Diagrama de Bode G(z) (Ts=10ms)');