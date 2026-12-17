----------------------------------------------------------------------------------
-- Company: 
-- Engineer: 
-- 
-- Create Date: 07.10.2025 12:18:30
-- Design Name: 
-- Module Name: my_filtro - Behavioral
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
use IEEE.STD_LOGIC_1164.ALL; 

entity my_filtro is 
Port ( 
clk: in std_logic; 
inicio: in std_logic; 
entrada: in std_logic; 
ventana_filtrado_us: in std_logic_vector (19 downto 0); 
salida_filtrada: out std_logic; 
salida_pin: out std_logic 
 ); 
end my_filtro; 

architecture Behavioral of my_filtro is 

signal cont_filtro: integer range 0 to 100000000; --1 cs a 100 MHz son 1000000 
type estado_nombre_filtro is (START_1, PULSO_1, START_0, PULSO_0); 
 
signal estado_filtro: estado_nombre_filtro; 
signal ventana_filtrado_entero_flancos: integer range 0 to 1000000; 

signal freq_1MHz: integer range 0 to 100; 

begin 

ventana_filtrado_entero_flancos<=to_integer(unsigned(ventana_filtrado_us)); 

process(clk, inicio) 
begin 
if inicio='1' then 
    freq_1MHz<=0; 
elsif rising_edge(clk) then 
    if freq_1MHz=100-1 then 
        freq_1MHz<=0; 
    else    
        freq_1MHz<=freq_1MHz+1; 
    end if; 
end if;     
end process;                 
 
process(clk, inicio) 
begin 
if inicio='1' then 
    estado_filtro<=PULSO_0; 
    cont_filtro<=0; 
elsif rising_edge(clk) then 
    if freq_1MHz=0 then 
        case estado_filtro is 
        when PULSO_0 =>     cont_filtro<=0; 
                            if entrada='1' then 
                                estado_filtro<=START_1; 
                            end if;                         
        when START_1 =>     if entrada='0' then 
                                estado_filtro<=PULSO_0; 
                            else 
                                if cont_filtro>=ventana_filtrado_entero_flancos then 
                                    estado_filtro<=PULSO_1; 
                                else 
                                    cont_filtro<=cont_filtro+1; 
                                    estado_filtro<=START_1;                            
                                end if; 
                            end if;                                                                                                  
        when PULSO_1 =>     cont_filtro<=0; 
                            if entrada='0' then 
                                estado_filtro<=START_0; 
                            end if;                         
        when START_0 =>     if entrada='1' then 
                                estado_filtro<=PULSO_1;                   
                            else 
                                if cont_filtro>=ventana_filtrado_entero_flancos then 
                                    estado_filtro<=PULSO_0; 
                                else 
                                    cont_filtro<=cont_filtro+1; 
                                    estado_filtro<=START_0;                            
                                end if; 
                            end if;                                                                                                                                                                                                    
        when others =>      estado_filtro<=PULSO_0; 
                            cont_filtro<=0;     
        end case; 
    end if;     
end if; 
end process; 

process(estado_filtro) 
begin 
case estado_filtro is 
when PULSO_0 =>  
                salida_pin<='0'; 
                salida_filtrada<='0'; 
when START_1 =>    
                salida_pin<='0'; 
                salida_filtrada<='0'; 
when PULSO_1 =>    
                salida_pin<='1'; 
                salida_filtrada<='1';                
when START_0 =>    
                salida_pin<='1'; 
                salida_filtrada<='1';                 
when others =>   
                salida_pin<='0'; 
                salida_filtrada<='0';                 
end case; 
end process; 
 

end Behavioral; 
