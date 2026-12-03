-- DESCRIPTION: Verilator: VHDL exhaustive case over ranged integer selectors
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A case selector that names an object with a locally static subtype must be
-- covered over that subtype, not over the base integer type (IEEE 1076-2008
-- 10.9). A descending choice range covers the same values as an ascending one.

library ieee;
use ieee.std_logic_1164.all;

package cover_pkg is
  subtype small_int is integer range -3 to 2;
end package cover_pkg;

library ieee;
use ieee.std_logic_1164.all;
use work.cover_pkg.all;

entity dut is
  port (
    a : in  integer range -3 to 2;
    b : in  small_int;
    o : out std_logic_vector(3 downto 0)
  );
end entity dut;

architecture rtl of dut is
  signal port_out : std_logic;  -- case over the ranged port
  signal sub_out  : std_logic;  -- case over the declared subtype
  signal var_out  : std_logic;  -- case over a variable
  signal sel_out  : std_logic;  -- selected signal assignment
begin
  -- A ranged port selector with ascending range choices
  process (a)
  begin
    case a is
      when -3 to -2 => port_out <= '0';
      when -1 to 0  => port_out <= '1';
      when 1 to 2   => port_out <= '0';
    end case;
  end process;

  -- A declared integer subtype selector with descending range choices
  process (b)
  begin
    case b is
      when -2 downto -3 => sub_out <= '0';
      when 0 downto -1  => sub_out <= '1';
      when 2 downto 1   => sub_out <= '0';
    end case;
  end process;

  -- A variable selector whose subtype is static, ascending choices
  process (a)
    variable v : integer range -3 to 2;
  begin
    v := a;
    case v is
      when -3 to -2 => var_out <= '0';
      when -1 to 0  => var_out <= '1';
      when 1 to 2   => var_out <= '0';
    end case;
  end process;

  -- A selected signal assignment with descending ranges and no `others`
  with a select
    sel_out <= '0' when 2 downto 1,
               '1' when 0 downto -1,
               '0' when -2 downto -3;

  o <= port_out & sub_out & var_out & sel_out;
end architecture rtl;

library ieee;
use ieee.std_logic_1164.all;
use work.cover_pkg.all;

entity t is
end entity t;

architecture sim of t is
  signal a : integer range -3 to 2 := 0;
  signal b : small_int := 0;
  signal o : std_logic_vector(3 downto 0);
begin
  u_dut : entity work.dut port map (a => a, b => b, o => o);

  process
    variable v : integer;
    variable exp : std_logic;
  begin
    for i in -3 to 2 loop
      -- The mapping the choices express, computed without a case statement
      v := i;
      if v = -3 or v = -2 or v = 1 or v = 2 then
        exp := '0';
      else
        exp := '1';
      end if;
      a <= v;
      b <= v;
      wait for 1 ns;
      assert o(3) = exp report "port case selector" severity failure;
      assert o(2) = exp report "subtype case selector" severity failure;
      assert o(1) = exp report "variable case selector" severity failure;
      assert o(0) = exp report "selected assignment selector" severity failure;
    end loop;
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture sim;
