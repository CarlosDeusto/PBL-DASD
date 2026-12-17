----------------------------------------------------------------------------------
-- Company: 
-- Engineer: 
-- 
-- Create Date: 28.10.2026 15:31:30
-- Design Name: 
-- Module Name: my_servo - Behavioral
-- Project Name: 
-- Target Devices: 
-- Tool Versions: 
-- Description: 
-- 
-- Dependencies: 
-- 
-- Revision:
-- Revision 0.01 - File Created
-- Additional Comments:
-- 
----------------------------------------------------------------------------------


library IEEE;
use IEEE.std_logic_1164.all;
use IEEE.numeric_std.all;
use IEEE.std_logic_unsigned.all;

entity my_servo is
port(
clk: in std_logic;
reset: in std_logic;
pos_grados: in std_logic_vector (7 downto 0);
frecuencia_pwm: in std_logic_vector (9 downto 0); -- en Hz
tipo_servo: in std_logic_vector (2 downto 0);
servo_pwm: out std_logic;
error_pos_grados: out std_logic
);
end my_servo;

architecture Behavioral of my_servo is

signal contador_base: integer range 0 to 2500000;
signal pwm_tope: integer range 0 to 12500000;
signal estado: std_logic_vector (2 downto 0);
signal frecuencia_pwm_flancos: integer range 0 to 125000000;
signal pos_grados_entero: integer range 0 to 180;
signal frecuencia_clk: integer range 0 to 125000000;
signal frecuencia_pwm_entero: integer range 0 to 1000;

-- signals for the divider
type estado_div_nombre is (DIV_CARGA, DIV_INI, DIV_WAIT, DIV_FIN);
signal estado_div: estado_div_nombre;

signal divisor: std_logic_vector(31 downto 0);
signal dividendo_flancos: std_logic_vector(31 downto 0);
signal div_valid: std_logic := '0';
signal resultado_flancos: std_logic_vector(63 downto 0);
signal resultado_flancos_valid: std_logic;

COMPONENT divider_servo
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

frecuencia_clk<=100000000; -- 100 MHz o 125 MHz
pos_grados_entero<=to_integer(unsigned(pos_grados));
frecuencia_pwm_entero<=to_integer(unsigned(frecuencia_pwm));

-- frecuencia_pwm_flancos = frecuencia_clk / frecuencia_pwm
-- anchura total del pwm en pulsos, a 50 Hz son 20 ms
div_flancos_inst : divider_servo
  PORT MAP (
    aclk => clk,
    s_axis_divisor_tvalid => div_valid,
    s_axis_divisor_tdata => divisor,
    s_axis_dividend_tvalid => div_valid,
    s_axis_dividend_tdata => dividendo_flancos,
    m_axis_dout_tvalid => resultado_flancos_valid,
    m_axis_dout_tdata => resultado_flancos
  );

-- FSM del divisor: recalcula continuamente frecuencia_pwm_flancos
process(clk, reset)
begin
if reset='1' then
    estado_div<=DIV_CARGA;
    div_valid<='0';
    frecuencia_pwm_flancos<=0;
elsif clk='1' and clk'event then
    case estado_div is
    -- latchea los operandos
    when DIV_CARGA =>   div_valid<='0';
                        if frecuencia_pwm_entero=0 then -- evita dividir entre 0
                            frecuencia_pwm_flancos<=0;
                        else
                            divisor<=std_logic_vector(to_unsigned(frecuencia_pwm_entero, 32));
                            dividendo_flancos<=std_logic_vector(to_unsigned(frecuencia_clk, 32));
                            estado_div<=DIV_INI;
                        end if;
    -- arranca la division
    when DIV_INI =>     div_valid<='1';
                        estado_div<=DIV_WAIT;
    -- espera el resultado
    when DIV_WAIT =>    div_valid<='0';
                        if resultado_flancos_valid='1' then
                            estado_div<=DIV_FIN;
                        end if;
    -- recoge el cociente
    when DIV_FIN =>     frecuencia_pwm_flancos<=to_integer(unsigned(resultado_flancos(63 downto 32)));
                        estado_div<=DIV_CARGA;
    when others =>      div_valid<='0';
                        estado_div<=DIV_CARGA;
    end case;
end if;
end process;

-- Duracion del pulso
process(tipo_servo)
begin
case tipo_servo is
when "000" => -- pulso de 1 ms a 2 ms
                pwm_tope<=100000+555*pos_grados_entero;
when "001" => -- pulso de 0,5 ms a 2,5 ms SG90
                pwm_tope<=50000+1111*pos_grados_entero;
when "010" => -- pulso de 0,3 ms a 2,3 ms FUTABA 3003
                pwm_tope<=30000+1111*pos_grados_entero;
-- en los casos libres se pueden poner otros pulsos                
when others =>  pwm_tope<=0;
end case;
end process;                

process(pos_grados)
begin
if pos_grados>180 then
    error_pos_grados<='1';
else
    error_pos_grados<='0';
end if;
end process;     

process(clk, reset)
begin
if reset='1' then
estado<="000";
contador_base<=0;
elsif clk='1' and clk'event then
    case estado is
    --estado reset
    when "000" =>   contador_base<=0;
                    estado<="001";
                                                       
    when "001" =>   contador_base<=contador_base+1;
                    if contador_base=pwm_tope then
                        estado<="010";
                    end if;
    when "010" =>   contador_base<=contador_base+1;
                    if  contador_base=frecuencia_pwm_flancos then 
                        estado<="000";
                    end if;
    when others =>  estado<="000";
                    contador_base<=0;
    end case;
end if;
end process;

process(estado)
begin
case estado is
    when "000" => servo_pwm<='0';
    when "001" => servo_pwm<='1';
    when "010" => servo_pwm<='0';
    when others => servo_pwm<='0';
end case;
end process;

end Behavioral;


