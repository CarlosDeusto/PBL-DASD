library IEEE;
use IEEE.std_logic_1164.all;
use IEEE.numeric_std.all;

entity my_rgb is
port(
    clk          : in  std_logic;
    reset        : in  std_logic;
    duty_cycle_r : in  std_logic_vector (6 downto 0);
    duty_cycle_g : in  std_logic_vector (6 downto 0);
    duty_cycle_b : in  std_logic_vector (6 downto 0);
    freq_pwm     : in  std_logic_vector (16 downto 0);
    pwm_rgb      : out std_logic_vector (2 downto 0);  -- (0)=R, (1)=G, (2)=B
    error_dc     : out std_logic_vector (2 downto 0)   -- (0)=R, (1)=G, (2)=B
);
end my_rgb;

architecture Behavioral of my_rgb is

    type estado_pwm_nombre is (START, DUTY_0, DUTY_NO_0, PWM_1, PWM_0);

    -- Vectores de 3 elementos: índice 0=R, 1=G, 2=B
    type array_estados  is array (0 to 2) of estado_pwm_nombre;
    type array_contador is array (0 to 2) of integer range 0 to 10000000;
    type array_duty     is array (0 to 2) of integer range 0 to 100;

    signal pwm               : std_logic_vector (2 downto 0);
    signal contador_base     : array_contador;
    signal pwm_tope          : array_contador;
    signal estado_pwm        : array_estados;
    signal duty_cycle_entero : array_duty;

    -- Señales comunes a los tres colores
    signal freq_pwm_entero        : integer range 0 to 100000;
    signal frecuencia_pwm_flancos : integer range 0 to 100000000;

begin

    pwm_rgb <= pwm;

    freq_pwm_entero <= to_integer(unsigned(freq_pwm));

    -- frecuencia_pwm_flancos indica cuántos flancos del reloj del sistema hacen
    -- falta para generar el periodo de PWM contando flancos
    frecuencia_pwm_flancos <= 100000000/freq_pwm_entero;

    -- pwm_tope expresa en flancos cuántos flancos debe estar la salida a 1
    pwm_tope(0) <= frecuencia_pwm_flancos*duty_cycle_entero(0)/100;
    pwm_tope(1) <= frecuencia_pwm_flancos*duty_cycle_entero(1)/100;
    pwm_tope(2) <= frecuencia_pwm_flancos*duty_cycle_entero(2)/100;

    ---------------------------------------------------------------------------
    -- CANAL ROJO (índice 0)
    ---------------------------------------------------------------------------
    process(duty_cycle_r)
    begin
        if unsigned(duty_cycle_r) >= 0 and unsigned(duty_cycle_r) <= 100 then
            duty_cycle_entero(0) <= to_integer(unsigned(duty_cycle_r));
            error_dc(0) <= '0';
        else
            duty_cycle_entero(0) <= 0;
            error_dc(0) <= '1';
        end if;
    end process;

    process(clk, reset)
    begin
        if reset = '1' then
            estado_pwm(0) <= START;
        elsif clk = '1' and clk'event then
            case estado_pwm(0) is
                --estado reset
                when START =>
                    contador_base(0) <= 0;
                    if duty_cycle_entero(0) = 0 then
                        estado_pwm(0) <= DUTY_0;
                    else
                        estado_pwm(0) <= DUTY_NO_0;
                    end if;
                --estado de comienzo pero duty_cycle es 0%, o sea pwm inactivo todo el rato
                when DUTY_0 =>
                    contador_base(0) <= 1;
                    estado_pwm(0) <= PWM_0;
                --estado que comienza con el pwm a 1
                when DUTY_NO_0 =>
                    contador_base(0) <= 1;
                    estado_pwm(0) <= PWM_1;
                --estado que rellena los 0 hasta el final
                when PWM_0 =>
                    contador_base(0) <= contador_base(0)+1;
                    if contador_base(0) < frecuencia_pwm_flancos then
                        estado_pwm(0) <= PWM_0;
                    else
                        if duty_cycle_entero(0) = 0 then
                            estado_pwm(0) <= DUTY_0;
                        else
                            estado_pwm(0) <= DUTY_NO_0;
                        end if;
                    end if;
                --estado que desarrolla el pwm a 1
                when PWM_1 =>
                    contador_base(0) <= contador_base(0)+1;
                    if contador_base(0) = pwm_tope(0) then
                        if duty_cycle_entero(0) = 100 then
                            estado_pwm(0) <= DUTY_NO_0;
                        else
                            estado_pwm(0) <= PWM_0;
                        end if;
                    else
                        estado_pwm(0) <= PWM_1;
                    end if;
                when others =>
                    estado_pwm(0) <= START;
                    contador_base(0) <= 0;
            end case;
        end if;
    end process;

    process(estado_pwm(0))
    begin
        case estado_pwm(0) is
            when START     => pwm(0) <= '0';
            when DUTY_0    => pwm(0) <= '0';
            when DUTY_NO_0 => pwm(0) <= '1';
            when PWM_0     => pwm(0) <= '0';
            when PWM_1     => pwm(0) <= '1';
            when others    => pwm(0) <= '0';
        end case;
    end process;

    ---------------------------------------------------------------------------
    -- CANAL VERDE (índice 1)
    ---------------------------------------------------------------------------
    process(duty_cycle_g)
    begin
        if unsigned(duty_cycle_g) >= 0 and unsigned(duty_cycle_g) <= 100 then
            duty_cycle_entero(1) <= to_integer(unsigned(duty_cycle_g));
            error_dc(1) <= '0';
        else
            duty_cycle_entero(1) <= 0;
            error_dc(1) <= '1';
        end if;
    end process;

    process(clk, reset)
    begin
        if reset = '1' then
            estado_pwm(1) <= START;
        elsif clk = '1' and clk'event then
            case estado_pwm(1) is
                --estado reset
                when START =>
                    contador_base(1) <= 0;
                    if duty_cycle_entero(1) = 0 then
                        estado_pwm(1) <= DUTY_0;
                    else
                        estado_pwm(1) <= DUTY_NO_0;
                    end if;
                --estado de comienzo pero duty_cycle es 0%, o sea pwm inactivo todo el rato
                when DUTY_0 =>
                    contador_base(1) <= 1;
                    estado_pwm(1) <= PWM_0;
                --estado que comienza con el pwm a 1
                when DUTY_NO_0 =>
                    contador_base(1) <= 1;
                    estado_pwm(1) <= PWM_1;
                --estado que rellena los 0 hasta el final
                when PWM_0 =>
                    contador_base(1) <= contador_base(1)+1;
                    if contador_base(1) < frecuencia_pwm_flancos then
                        estado_pwm(1) <= PWM_0;
                    else
                        if duty_cycle_entero(1) = 0 then
                            estado_pwm(1) <= DUTY_0;
                        else
                            estado_pwm(1) <= DUTY_NO_0;
                        end if;
                    end if;
                --estado que desarrolla el pwm a 1
                when PWM_1 =>
                    contador_base(1) <= contador_base(1)+1;
                    if contador_base(1) = pwm_tope(1) then
                        if duty_cycle_entero(1) = 100 then
                            estado_pwm(1) <= DUTY_NO_0;
                        else
                            estado_pwm(1) <= PWM_0;
                        end if;
                    else
                        estado_pwm(1) <= PWM_1;
                    end if;
                when others =>
                    estado_pwm(1) <= START;
                    contador_base(1) <= 0;
            end case;
        end if;
    end process;

    process(estado_pwm(1))
    begin
        case estado_pwm(1) is
            when START     => pwm(1) <= '0';
            when DUTY_0    => pwm(1) <= '0';
            when DUTY_NO_0 => pwm(1) <= '1';
            when PWM_0     => pwm(1) <= '0';
            when PWM_1     => pwm(1) <= '1';
            when others    => pwm(1) <= '0';
        end case;
    end process;

    ---------------------------------------------------------------------------
    -- CANAL AZUL (índice 2)
    ---------------------------------------------------------------------------
    process(duty_cycle_b)
    begin
        if unsigned(duty_cycle_b) >= 0 and unsigned(duty_cycle_b) <= 100 then
            duty_cycle_entero(2) <= to_integer(unsigned(duty_cycle_b));
            error_dc(2) <= '0';
        else
            duty_cycle_entero(2) <= 0;
            error_dc(2) <= '1';
        end if;
    end process;

    process(clk, reset)
    begin
        if reset = '1' then
            estado_pwm(2) <= START;
        elsif clk = '1' and clk'event then
            case estado_pwm(2) is
                --estado reset
                when START =>
                    contador_base(2) <= 0;
                    if duty_cycle_entero(2) = 0 then
                        estado_pwm(2) <= DUTY_0;
                    else
                        estado_pwm(2) <= DUTY_NO_0;
                    end if;
                --estado de comienzo pero duty_cycle es 0%, o sea pwm inactivo todo el rato
                when DUTY_0 =>
                    contador_base(2) <= 1;
                    estado_pwm(2) <= PWM_0;
                --estado que comienza con el pwm a 1
                when DUTY_NO_0 =>
                    contador_base(2) <= 1;
                    estado_pwm(2) <= PWM_1;
                --estado que rellena los 0 hasta el final
                when PWM_0 =>
                    contador_base(2) <= contador_base(2)+1;
                    if contador_base(2) < frecuencia_pwm_flancos then
                        estado_pwm(2) <= PWM_0;
                    else
                        if duty_cycle_entero(2) = 0 then
                            estado_pwm(2) <= DUTY_0;
                        else
                            estado_pwm(2) <= DUTY_NO_0;
                        end if;
                    end if;
                --estado que desarrolla el pwm a 1
                when PWM_1 =>
                    contador_base(2) <= contador_base(2)+1;
                    if contador_base(2) = pwm_tope(2) then
                        if duty_cycle_entero(2) = 100 then
                            estado_pwm(2) <= DUTY_NO_0;
                        else
                            estado_pwm(2) <= PWM_0;
                        end if;
                    else
                        estado_pwm(2) <= PWM_1;
                    end if;
                when others =>
                    estado_pwm(2) <= START;
                    contador_base(2) <= 0;
            end case;
        end if;
    end process;

    process(estado_pwm(2))
    begin
        case estado_pwm(2) is
            when START     => pwm(2) <= '0';
            when DUTY_0    => pwm(2) <= '0';
            when DUTY_NO_0 => pwm(2) <= '1';
            when PWM_0     => pwm(2) <= '0';
            when PWM_1     => pwm(2) <= '1';
            when others    => pwm(2) <= '0';
        end case;
    end process;

end Behavioral;