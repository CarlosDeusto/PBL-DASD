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
    type array_tope     is array (0 to 2) of integer range 0 to 100000000;
    type array_slv32    is array (0 to 2) of std_logic_vector (31 downto 0);
    type array_slv64    is array (0 to 2) of std_logic_vector (63 downto 0);

    signal pwm               : std_logic_vector (2 downto 0);
    signal contador_base     : array_contador;
    signal pwm_tope          : array_tope;
    signal estado_pwm        : array_estados;
    signal duty_cycle_entero : array_duty;

    -- Señales comunes a los tres colores
    signal freq_pwm_entero        : integer range 0 to 100000;
    signal frecuencia_pwm_flancos : integer range 0 to 100000000;

    -- señales del divisor
    type estado_div_nombre is (DIV_CARGA, DIV_INI, DIV_WAIT, DIV_FIN);
    signal estado_div : estado_div_nombre;

    signal divisor                 : std_logic_vector (31 downto 0);
    signal div_valid               : std_logic := '0';
    signal dividendo_flancos       : std_logic_vector (31 downto 0);
    signal resultado_flancos       : std_logic_vector (63 downto 0);
    signal resultado_flancos_valid : std_logic;
    signal dividendo_tope          : array_slv32;
    signal resultado_tope          : array_slv64;
    signal resultado_tope_valid    : std_logic_vector (2 downto 0);

    COMPONENT divider_rgb
      PORT (
        aclk : IN STD_LOGIC;
        s_axis_divisor_tvalid : IN STD_LOGIC;
        s_axis_divisor_tdata : IN STD_LOGIC_VECTOR(31 DOWNTO 0);
        s_axis_dividend_tvalid : IN STD_LOGIC;
        s_axis_dividend_tdata : IN STD_LOGIC_VECTOR(31 DOWNTO 0);
        m_axis_dout_tvalid : OUT STD_LOGIC;
        m_axis_dout_tdata : OUT STD_LOGIC_VECTOR(63 DOWNTO 0)
      );
    END COMPONENT;

begin

    -- divisor: frecuencia_pwm_flancos = 100000000 / freq_pwm
    div_flancos_inst : divider_rgb
      PORT MAP (
        aclk => clk,
        s_axis_divisor_tvalid => div_valid,
        s_axis_divisor_tdata => divisor,
        s_axis_dividend_tvalid => div_valid,
        s_axis_dividend_tdata => dividendo_flancos,
        m_axis_dout_tvalid => resultado_flancos_valid,
        m_axis_dout_tdata => resultado_flancos
      );

    -- divisores: pwm_tope(i) = 1000000*duty(i) / freq_pwm  (0=R, 1=G, 2=B)
    -- (equivale a 100000000/freq_pwm*duty/100 sin desbordar 32 bits)
    gen_div_tope : for k in 0 to 2 generate
        div_tope_inst : divider_rgb
          PORT MAP (
            aclk => clk,
            s_axis_divisor_tvalid => div_valid,
            s_axis_divisor_tdata => divisor,
            s_axis_dividend_tvalid => div_valid,
            s_axis_dividend_tdata => dividendo_tope(k),
            m_axis_dout_tvalid => resultado_tope_valid(k),
            m_axis_dout_tdata => resultado_tope(k)
          );
    end generate;

    pwm_rgb <= pwm;

    freq_pwm_entero <= to_integer(unsigned(freq_pwm));

    ---------------------------------------------------------------------------
    -- FSM DEL DIVISOR: recalcula continuamente frecuencia_pwm_flancos y
    -- pwm_tope(0..2) (antes eran divisiones combinacionales con "/")
    ---------------------------------------------------------------------------
    -- frecuencia_pwm_flancos indica cuántos flancos del reloj del sistema hacen
    -- falta para generar el periodo de PWM contando flancos
    -- pwm_tope expresa en flancos cuántos flancos debe estar la salida a 1
    process(clk, reset)
    begin
        if reset = '1' then
            estado_div <= DIV_CARGA;
            div_valid <= '0';
            frecuencia_pwm_flancos <= 0;
            pwm_tope(0) <= 0;
            pwm_tope(1) <= 0;
            pwm_tope(2) <= 0;
        elsif clk = '1' and clk'event then
            case estado_div is
                -- latchea los operandos
                when DIV_CARGA =>
                    div_valid <= '0';
                    if freq_pwm_entero = 0 then   -- evita dividir entre 0
                        frecuencia_pwm_flancos <= 0;
                        pwm_tope(0) <= 0;
                        pwm_tope(1) <= 0;
                        pwm_tope(2) <= 0;
                    else
                        divisor <= std_logic_vector(resize(unsigned(freq_pwm), 32));
                        dividendo_flancos <= std_logic_vector(to_unsigned(100000000, 32));
                        dividendo_tope(0) <= std_logic_vector(to_unsigned(1000000*duty_cycle_entero(0), 32));
                        dividendo_tope(1) <= std_logic_vector(to_unsigned(1000000*duty_cycle_entero(1), 32));
                        dividendo_tope(2) <= std_logic_vector(to_unsigned(1000000*duty_cycle_entero(2), 32));
                        estado_div <= DIV_INI;
                    end if;
                -- arranca las divisiones
                when DIV_INI =>
                    div_valid <= '1';
                    estado_div <= DIV_WAIT;
                -- espera a que acaben las cuatro divisiones
                when DIV_WAIT =>
                    div_valid <= '0';
                    if resultado_flancos_valid = '1' and resultado_tope_valid = "111" then
                        estado_div <= DIV_FIN;
                    end if;
                -- recoge los cocientes
                when DIV_FIN =>
                    frecuencia_pwm_flancos <= to_integer(unsigned(resultado_flancos(63 downto 32)));
                    pwm_tope(0) <= to_integer(unsigned(resultado_tope(0)(63 downto 32)));
                    pwm_tope(1) <= to_integer(unsigned(resultado_tope(1)(63 downto 32)));
                    pwm_tope(2) <= to_integer(unsigned(resultado_tope(2)(63 downto 32)));
                    estado_div <= DIV_CARGA;
                when others =>
                    div_valid <= '0';
                    estado_div <= DIV_CARGA;
            end case;
        end if;
    end process;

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