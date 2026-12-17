library IEEE;
use IEEE.STD_LOGIC_1164.ALL;
use IEEE.NUMERIC_STD.ALL;
use IEEE.std_logic_unsigned.all;

entity my_modos is
    Port (
        inicio: in std_logic;
        clk: in std_logic;
        switches: in std_logic_vector(1 downto 0);
        btn_plus: in std_logic;
        btn_minus: in std_logic;
        btn_vis: in std_logic ;
        btn_reg: in std_logic;
        rpm_Max: in std_logic_vector (31 downto 0);
        estado    : out std_logic_vector (1 downto 0);
        seleccion    : out std_logic_vector (2 downto 0);
        modo_app  : out std_logic_vector (2 downto 0);
        modo_pi   : out std_logic_vector (2 downto 0);
        modo_vis  : out std_logic_vector (2 downto 0);
        kp : out std_logic_vector (31 downto 0);
        ki : out std_logic_vector (31 downto 0);
        consigna  : out std_logic_vector (31 downto 0);
        duty_reg    : in  std_logic_vector (31 downto 0);   -- PWM que viene del controlador PI
        duty_out   : out std_logic_vector (31 downto 0);   -- PWM hacia el ventilado
        duty_cfg   : out std_logic_vector (31 downto 0)    -- duty editado con los botones (visible en CONFIG)
    );
end my_modos;

architecture Behavioral of my_modos is

type estados_sistema is (CONFIG, PI_MOD, RUN);
signal estado_aux: estados_sistema;
signal estado_aux_prev: estados_sistema;

type modos_ejecucion is (STOP, MANUAL, AUTO_MAN, AUTO_T, AUTO_US, CUSTOM);
signal modo: modos_ejecucion;

type tipos_PI is (DEFECTO, SUB1, SUB2, SOBRE, AUTO, CUSTOM);
signal controlador: tipos_PI;

signal vis: std_logic_vector (2 downto 0);
signal seleccion_aux: std_logic_vector (2 downto 0);

type estado_btns is (BTN_0, BTN_Pulso, BTN_1);
signal estado_reg_btn: estado_btns;
signal estado_vis_btn: estado_btns;
signal estado_plus_btn: estado_btns;
signal estado_minus_btn: estado_btns;

constant step : integer := 10;
constant step_k : integer := 1;
signal rpm_aux: INTEGER range 0 to 10000;
signal duty_aux: INTEGER range 0 to 100;
signal kp_aux: integer range 0 to 150;  -- Lo mando x10 y en el arm haremos /10
signal ki_aux: integer range 0 to 150;  -- Lo mando x10 y en el arm haremos /10

signal rpm_max_lim: INTEGER range 0 to 10000;

-- Repeticion al mantener pulsado + o - (ciclos de reloj a 100 MHz)
constant T_RETARDO : integer := 50_000_000;   -- 0,5 s pulsado: empieza a repetir
constant T_ACELERA : integer := 200_000_000;  -- 2 s pulsado: repite mas deprisa
constant P_LENTO   : integer := 20_000_000;   -- un paso cada 0,2 s
constant P_RAPIDO  : integer := 5_000_000;    -- un paso cada 0,05 s
signal t_pulsado : integer range 0 to T_ACELERA;
signal t_rep     : integer range 0 to P_LENTO;
signal rep       : std_logic;                 -- pulso de repeticion (1 ciclo)
signal mas, menos : std_logic;                -- orden de sumar / restar

begin

rpm_max_lim <= 10000 when unsigned(rpm_Max) > 10000
    else to_integer(unsigned(rpm_Max));

--==========================================--
----------- RISING EDGE BOTONES --------------
--==========================================--

-- Estados del boton modo para generar el rising edge
process(inicio, clk)
begin
if inicio='1' then
    estado_reg_btn<=BTN_0;
elsif rising_edge(clk) then
    case estado_reg_btn is
    when BTN_0 =>   
        if btn_reg='1' then
            estado_reg_btn<=BTN_Pulso;
        end if;
    when BTN_Pulso =>   estado_reg_btn<=BTN_1;
    when BTN_1 =>   
        if btn_reg='0' then
            estado_reg_btn<=BTN_0;
        end if;                                        
    when others =>      estado_reg_btn<=BTN_0;
    end case;
end if;
end process;


-- Estados del boton visualizacion para generar el rising edge
process(inicio, clk)
begin
if inicio='1' then
    estado_vis_btn<=BTN_0;
elsif rising_edge(clk) then
    case estado_vis_btn is
    when BTN_0 =>   if btn_vis='1' then
                            estado_vis_btn<=BTN_Pulso;
                        end if;
    when BTN_Pulso =>   estado_vis_btn<=BTN_1;
    when BTN_1 =>   if btn_vis='0' then
                            estado_vis_btn<=BTN_0;
                        end if;                                        
    when others =>      estado_vis_btn<=BTN_0;
    end case;
end if;
end process;


-- Estados del boton plus para generar el rising edge
process(inicio, clk)
begin
if inicio='1' then
    estado_plus_btn<=BTN_0;
elsif rising_edge(clk) then
    case estado_plus_btn is
    when BTN_0 =>   if btn_plus='1' then
                            estado_plus_btn<=BTN_Pulso;
                        end if;
    when BTN_Pulso =>   estado_plus_btn<=BTN_1;
    when BTN_1 =>   if btn_plus='0' then
                            estado_plus_btn<=BTN_0;
                        end if;                                        
    when others =>      estado_plus_btn<=BTN_0;
    end case;
end if;
end process;


-- Estados del boton minus para generar el rising edge
process(inicio, clk)
begin
if inicio='1' then
    estado_minus_btn<=BTN_0;
elsif rising_edge(clk) then
    case estado_minus_btn is
    when BTN_0 =>   if btn_minus='1' then
                            estado_minus_btn<=BTN_Pulso;
                        end if;
    when BTN_Pulso =>   estado_minus_btn<=BTN_1;
    when BTN_1 =>   if btn_minus='0' then
                            estado_minus_btn<=BTN_0;
                        end if;                                        
    when others =>      estado_minus_btn<=BTN_0;
    end case;
end if;
end process;


-- Autorepeticion: mientras se mantiene solo + o solo - genera pulsos periodicos
process(inicio, clk)
begin
if inicio='1' then
    t_pulsado <= 0;
    t_rep <= 0;
    rep <= '0';
elsif rising_edge(clk) then
    rep <= '0';
    if btn_plus = btn_minus then          -- ninguno o los dos: se reinicia
        t_pulsado <= 0;
        t_rep <= 0;
    else
        if t_pulsado < T_ACELERA then
            t_pulsado <= t_pulsado + 1;
        end if;
        if t_pulsado >= T_RETARDO then
            if t_rep = 0 then
                rep <= '1';
                if t_pulsado < T_ACELERA then
                    t_rep <= P_LENTO - 1;
                else
                    t_rep <= P_RAPIDO - 1;
                end if;
            else
                t_rep <= t_rep - 1;
            end if;
        end if;
    end if;
end if;
end process;

-- Un paso al pulsar y uno en cada repeticion (solo para valores, no para los menus)
mas   <= '1' when estado_plus_btn  = BTN_Pulso or (rep = '1' and btn_plus  = '1') else '0';
menos <= '1' when estado_minus_btn = BTN_Pulso or (rep = '1' and btn_minus = '1') else '0';


--==========================================--
----------- Estado de trabajo --------------
--==========================================--

-- Seleccion de modo de trabajo (CONFIG, PI_MOD, RUN)
process(clk, inicio)
begin
if inicio='1' then
    estado_aux <= CONFIG;
    estado_aux_prev <= CONFIG;
elsif rising_edge(clk) then
    case switches is
        when "00" => estado_aux <= CONFIG;
        when "10" => estado_aux <= PI_MOD;
        when "11" => estado_aux <= RUN;
        when others => estado_aux <= CONFIG;
    end case;
    estado_aux_prev <= estado_aux;
        
end if;
end process;


--==========================================--
-------- Navegacion menus y selector ---------
--==========================================--

process(clk, inicio)
begin
if inicio='1' then
    seleccion_aux <= (others => '0');
elsif rising_edge(clk) then
    if estado_aux /= estado_aux_prev or estado_vis_btn = BTN_Pulso then
        seleccion_aux <= (others => '0');
    -- Seleccion de modo o regulador
    elsif (estado_aux = CONFIG or estado_aux = PI_MOD) and (vis = "000") then
        -- Navegacion (+)
        if (estado_plus_btn = BTN_Pulso) then
            if seleccion_aux<5 then
                seleccion_aux<= seleccion_aux+1;
            else
                seleccion_aux <= (others => '0');
            end if;
        -- navegacion (-)
        elsif (estado_minus_btn = BTN_Pulso) then
            if seleccion_aux>0 then
                seleccion_aux<= seleccion_aux-1;
            else
                seleccion_aux <= "101";
            end if;
        end if;

    -- Configuracion de parametros
    elsif ((estado_aux = CONFIG or estado_aux = PI_MOD) and (vis = "001")) or ((estado_aux = RUN) and ((vis = "001") or (vis = "010"))) then
        -- Navegacion
        if estado_reg_btn = BTN_Pulso then
            if seleccion_aux<1 then
                seleccion_aux<= seleccion_aux+1;
            else
                seleccion_aux <= (others => '0');
            end if;
        end if;
    end if;
end if;
end process;

--==========================================--
---------- Asignacion de modo y PI -----------
--==========================================--

process(clk, inicio)
begin
if inicio='1' then
    modo<=STOP;
    controlador <= DEFECTO;
elsif rising_edge(clk) then
    if (estado_reg_btn = BTN_Pulso) then
        -- Asignacion de modo o regulador
        -- Modo
        if estado_aux = CONFIG and (vis = "000") then
            
            case seleccion_aux is
                when "000" => modo <= STOP;
                when "001" => modo <= MANUAL;
                when "010" => modo <= AUTO_MAN;
                when "011" => modo <= AUTO_T;
                when "100" => modo <= AUTO_US;
                when "101" => modo <= CUSTOM;
                when others => modo <= STOP;
            end case;

        -- PI
        elsif estado_aux = PI_MOD and (vis = "000") then
            case seleccion_aux is
                when "000" => controlador <= DEFECTO;
                when "001" => controlador <= SUB1;
                when "010" => controlador <= SUB2;
                when "011" => controlador <= SOBRE;
                when "100" => controlador <= AUTO;
                when "101" => controlador <= CUSTOM;
                when others => controlador <= DEFECTO;
            end case;
        end if;
    end if;
end if;
end process;


--==========================================--
----------- Asignacion de valores ------------
--==========================================--

process(clk, inicio)
begin
if inicio='1' then
    duty_aux <= 0;
    rpm_aux <= 0;
    kp_aux <= 0;
    ki_aux <= 0;
elsif rising_edge(clk) then
    if (mas='1' or menos='1') then       
        if ((estado_aux = CONFIG) and (vis = "001")) or ((estado_aux = RUN) and (vis = "001"))then
            -- Parametros
            case seleccion_aux is
                -- Duty Cycle
                when "000" => 
                    if mas='1' then
                        if duty_aux+step>100 then
                            duty_aux<=100;
                        else
                            duty_aux<=duty_aux+step;
                        end if;

                    elsif menos='1' then
                        if duty_aux-step<0 then
                            duty_aux<=0;
                        else
                            duty_aux<=duty_aux-step;
                        end if;
                    end if;

                -- Setpoint RPM
                when "001" => 
                    if mas='1' then
                        if rpm_aux+step>rpm_max_lim then
                            rpm_aux<= rpm_max_lim;
                        else
                            rpm_aux<=rpm_aux+step;
                        end if;
                
                    elsif menos='1' then
                        if rpm_aux-step<0 then
                            rpm_aux<=0;
                        else
                            rpm_aux<=rpm_aux-step;
                        end if;
                    end if;
                when others =>
                    null;
            end case;
        elsif ((estado_aux = PI_MOD) and (vis = "001")) or ((estado_aux = RUN) and (vis = "010")) then
            case seleccion_aux is
                -- KP
                when "000" => 
                    if mas='1' then
                        if kp_aux + step_k > 150 then
                            kp_aux <= 150;
                        else
                            kp_aux <= kp_aux + step_k;
                        end if;

                    elsif menos='1' then
                        if kp_aux - step_k < 0 then
                            kp_aux <= 0;
                        else
                            kp_aux <= kp_aux-step_k;
                        end if;
                    end if;

                -- KI
                when "001" => 
                    if mas='1' then
                        if ki_aux + step_k > 150 then
                            ki_aux <= 150;
                        else
                            ki_aux <= ki_aux + step_k;
                        end if;
                
                    elsif menos='1' then
                        if ki_aux - step_k < 0 then
                            ki_aux <= 0;
                        else
                            ki_aux <= ki_aux - step_k;
                        end if;
                    end if;
                when others =>
                    null;
            end case;
        end if;
    end if;

    -- Si rpm_Max baja por debajo de la consigna, se recorta la consigna.
    -- Va al final del proceso para que tenga prioridad sobre los botones
    -- (en VHDL gana la ultima asignacion del proceso).
    if rpm_aux > rpm_max_lim then
        rpm_aux <= rpm_max_lim;
    end if;
end if;
end process;

--==========================================--
------------- Valores de vis -----------------
--==========================================--

process(clk, inicio)
begin
if inicio='1' then
    vis <= (others => '0');
elsif rising_edge(clk) then
    if estado_aux /= estado_aux_prev then
        vis <= (others => '0');
    elsif estado_vis_btn=BTN_Pulso then
        if (estado_aux = CONFIG or estado_aux = PI_MOD) then
            if vis<1 then
                vis <= vis + 1;
            else
                vis <= (others => '0');
            end if;
        elsif (estado_aux = RUN) then
            if vis<4 then
                vis <= vis+1;
            else
                vis <= (others => '0');
            end if;
        end if;
    end if;
end if;
end process;

--==========================================--
----------- Asignacion salidas ---------------
--==========================================--

process(clk, inicio)
begin
if inicio='1' then
    seleccion        <= (others => '0');
    modo_app        <= (others => '0');
    modo_pi        <= (others => '0');
    modo_vis        <= (others => '0');
    kp        <= (others => '0');
    ki        <= (others => '0');
    consigna        <= (others => '0');
    duty_out        <= (others => '0');
    duty_cfg        <= (others => '0');
    estado <= (others => '0');

elsif rising_edge(clk) then
    seleccion <= seleccion_aux;
    case modo is   --(STOP, MANUAL, AUTO_MAN, AUTO_T, AUTO_US, CUSTOM)
        when MANUAL => modo_app <= "001";
        when AUTO_MAN => modo_app <= "010";
        when AUTO_T => modo_app <= "011";
        when AUTO_US => modo_app <= "100";
        when CUSTOM => modo_app <= "101";
        when others => modo_app <= (others => '0');
    end case;

    case controlador is   --(DEFECTO, SUB1, SUB2, SOBRE, AUTO, CUSTOM)
        when SUB1 => modo_pi <= "001";
        when SUB2 => modo_pi <= "010";
        when SOBRE => modo_pi <= "011";
        when AUTO => modo_pi <= "100";
        when CUSTOM => modo_pi <= "101";
        when others => modo_pi <= (others => '0');
    end case;

    estado <= switches;

    modo_vis <= vis;

    consigna<=STD_LOGIC_VECTOR(to_unsigned(rpm_aux, 32));

    duty_cfg <= STD_LOGIC_VECTOR(to_unsigned(duty_aux, 32));
    
    kp <= std_logic_vector(to_unsigned(kp_aux,32));

    ki <= std_logic_vector(to_unsigned(ki_aux, 32));

    if estado_aux = RUN then
        case modo is
            when STOP   => duty_out <= (others => '0');
            when MANUAL => duty_out <= std_logic_vector(to_unsigned(duty_aux, 32));
            when others => duty_out <= duty_reg;
        end case;
    else
        duty_out <= (others => '0');
    end if;

end if;
end process;
end Behavioral;