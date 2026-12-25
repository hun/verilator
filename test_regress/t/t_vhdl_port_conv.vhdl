-- DESCRIPTION: Verilator: VHDL conversion on the formal side of a port association
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity sub is
  generic (width : natural := 4);
  port (o_int : out unsigned(width - 1 downto 0);
        o_vec : out unsigned(width - 1 downto 0);
        o_slv : out std_logic_vector(width - 1 downto 0);
        o_int2 : out integer;
        i : in integer);
end entity;

architecture rtl of sub is
begin
  o_int <= to_unsigned(i, width);
  o_vec <= to_unsigned(i + 1, width);
  o_slv <= std_logic_vector(to_unsigned(i + 2, width));
  o_int2 <= i + 3;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

-- IEEE 1076-2008 6.5.7.1: the conversion applies to the value from formal to actual
entity t is end entity;
architecture sim of t is
  signal n : integer := 5;
  signal a : integer;
  signal v : std_logic_vector(5 downto 0);
  signal u : unsigned(5 downto 0);
  signal r : real;

  function twice(x : integer) return integer is
    variable result : integer := 0;
  begin
    for k in 1 to 2 loop
      result := result + x;
    end loop;
    return result;
  end function;
begin
  uut : entity work.sub
    generic map (width => 6)
    port map (to_integer(o_int) => a,
              std_logic_vector(o_vec) => v,
              unsigned(o_slv) => u,
              real(o_int2) => r,
              i => twice(n));

  process
  begin
    wait for 1 ns;
    assert a = 10 report "to_integer " & integer'image(a) severity failure;
    assert v = "001011" report "std_logic_vector" severity failure;
    assert u = 12 report "unsigned" severity failure;
    assert r = 13.0 report "real" severity failure;
    n <= 7;
    wait for 1 ns;
    assert a = 14 and v = "001111" and u = 16 and r = 17.0 report "update" severity failure;
    report "*-* All Finished *-*";
    wait;
  end process;
end architecture;
