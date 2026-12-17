library IEEE;
use IEEE.std_logic_1164.all;
use IEEE.numeric_std.all;
--use IEEE.std_logic_unsigned.all;

entity my_dc_g1 is
port(
clk: in std_logic;
reset: in std_logic;
direccion: in std_logic;
duty_cycle: in std_logic_vector (31 downto 0);
freq_pwm: in std_logic_vector (16 downto 0);
pwm_dc_motor: out std_logic_vector (1 downto 0);
error_dc: out std_logic;
duty_cycle_sal: out std_logic_vector (31 downto 0)
);
end my_dc_g1;

architecture Behavioral of my_dc_g1 is

signal pwm: std_logic;
signal selector: std_logic_vector (3 downto 0);
--signal duty_cycle: integer range 0 to 100;

signal contador_base: integer range 0 to 10000000;
signal pwm_tope: integer range 0 to 100000000;
type estado_pwm_nombre is (START, DUTY_0, DUTY_NO_0, PWM_1, PWM_0);
signal estado_pwm: estado_pwm_nombre;
signal freq_pwm_entero: integer range 0 to 100000;
signal frecuencia_pwm_flancos: integer range 0 to 100000000;
signal duty_cycle_entero: integer range 0 to 100;

-- señales del divisor
type estado_div_nombre is (DIV_CARGA, DIV_INI, DIV_WAIT, DIV_FIN);
signal estado_div: estado_div_nombre;

signal divisor: std_logic_vector(31 downto 0);
signal dividendo_flancos: std_logic_vector(31 downto 0);
signal dividendo_tope: std_logic_vector(31 downto 0);
signal div_valid: std_logic := '0';
signal resultado_flancos: std_logic_vector(63 downto 0);
signal resultado_tope: std_logic_vector(63 downto 0);
signal resultado_flancos_valid: std_logic;
signal resultado_tope_valid: std_logic;

COMPONENT div_gen_0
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

-- divisor 1: frecuencia_pwm_flancos = 100000000 / freq_pwm
div_flancos_inst : div_gen_0
  PORT MAP (
    aclk => clk,
    s_axis_divisor_tvalid => div_valid,
    s_axis_divisor_tdata => divisor,
    s_axis_dividend_tvalid => div_valid,
    s_axis_dividend_tdata => dividendo_flancos,
    m_axis_dout_tvalid => resultado_flancos_valid,
    m_axis_dout_tdata => resultado_flancos
  );

-- divisor 2: pwm_tope = 1000000*duty_cycle / freq_pwm
-- (equivale a 100000000/freq_pwm*duty_cycle/100 sin desbordar 32 bits)
div_tope_inst : div_gen_0
  PORT MAP (
    aclk => clk,
    s_axis_divisor_tvalid => div_valid,
    s_axis_divisor_tdata => divisor,
    s_axis_dividend_tvalid => div_valid,
    s_axis_dividend_tdata => dividendo_tope,
    m_axis_dout_tvalid => resultado_tope_valid,
    m_axis_dout_tdata => resultado_tope
  );

duty_cycle_sal<=duty_cycle;

process(direccion, pwm)
begin
if direccion='0' then
	pwm_dc_motor(0)<=pwm;
	pwm_dc_motor(1)<='0';
else
	pwm_dc_motor(1)<=pwm;
	pwm_dc_motor(0)<='0';
end if;
end process;

freq_pwm_entero<=to_integer(unsigned(freq_pwm));

process(duty_cycle)
begin
if unsigned(duty_cycle)>=0 and unsigned(duty_cycle)<=100 then
    duty_cycle_entero<=to_integer(unsigned(duty_cycle));
	error_dc<='0';
else
	duty_cycle_entero<=0;
	error_dc<='1';
end if;
end process;

-- FSM del divisor: recalcula continuamente frecuencia_pwm_flancos y pwm_tope
-- (antes eran divisiones combinacionales con "/")
process(clk, reset)
begin
if reset='1' then
	estado_div<=DIV_CARGA;
	div_valid<='0';
	frecuencia_pwm_flancos<=0;
	pwm_tope<=0;
elsif clk='1' and clk'event then
	case estado_div is
	-- latchea los operandos
	when DIV_CARGA =>  div_valid<='0';
	                   if freq_pwm_entero=0 then   -- evita dividir entre 0
	                       frecuencia_pwm_flancos<=0;
	                       pwm_tope<=0;
	                   else
	                       divisor<=std_logic_vector(resize(unsigned(freq_pwm), 32));
	                       dividendo_flancos<=std_logic_vector(to_unsigned(100000000, 32));
	                       dividendo_tope<=std_logic_vector(to_unsigned(1000000*duty_cycle_entero, 32));
	                       estado_div<=DIV_INI;
	                   end if;
	-- arranca la division
	when DIV_INI =>    div_valid<='1';
	                   estado_div<=DIV_WAIT;
	-- espera a que acaben las dos divisiones
	when DIV_WAIT =>   div_valid<='0';
	                   if resultado_flancos_valid='1' and resultado_tope_valid='1' then
	                       estado_div<=DIV_FIN;
	                   end if;
	-- recoge los cocientes
	when DIV_FIN =>    frecuencia_pwm_flancos<=to_integer(unsigned(resultado_flancos(63 downto 32)));
	                   pwm_tope<=to_integer(unsigned(resultado_tope(63 downto 32)));
	                   estado_div<=DIV_CARGA;
	when others =>     div_valid<='0';
	                   estado_div<=DIV_CARGA;
	end case;
end if;
end process;

process(clk, reset)
begin
if reset='1' then
	estado_pwm<=START;
elsif clk='1' and clk'event then
	case estado_pwm is
	--estado reset
	when START =>   contador_base<=0;
                	if  duty_cycle_entero=0 then
                        estado_pwm<=DUTY_0;
                	else
                        estado_pwm<=DUTY_NO_0;
                	end if;
	--estado de comienzo pero duty_cycle es 0%, o sea pwm inactivo todo el rato
	when DUTY_0 =>  contador_base<=1;
                	estado_pwm<=PWM_0;
	--estado que comienza con el pwm a 1
	when DUTY_NO_0 =>  contador_base<=1;
                	   estado_pwm<=PWM_1;
	--estado que rellena los 0 hasta el final
	when PWM_0 =>   contador_base<=contador_base+1;
                	if  contador_base<frecuencia_pwm_flancos then
                        estado_pwm<=PWM_0;
                	else
                    	if  duty_cycle_entero=0 then
                        	estado_pwm<=DUTY_0;
                    	else
                            estado_pwm<=DUTY_NO_0;
                    	end if;
                	end if;
	--estado que desarrolla el pwm a 1
	when PWM_1 =>   contador_base<=contador_base+1;
                	   if duty_cycle_entero=0 then --para evitar problemas al llegar o salir de 0
                	       estado_pwm<=DUTY_0;
                	   elsif  contador_base>=pwm_tope then
                            if  duty_cycle_entero=100 then
                                estado_pwm<=DUTY_NO_0;
                    	    else
                                estado_pwm<=PWM_0;
                    	    end if;
                	   else
                            estado_pwm<=PWM_1;
                	   end if;
	when others =>  estado_pwm<=START;
                	contador_base<=0;
	end case;
end if;
end process;

process(estado_pwm)
begin
case estado_pwm is
	when START => pwm<='0';
	when DUTY_0 => pwm<='0';
	when DUTY_NO_0 => pwm<='1';
	when PWM_0 => pwm<='0';
	when PWM_1 => pwm<='1';
	when others => pwm<='0';
end case;
end process;

end Behavioral;