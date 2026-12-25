-- DESCRIPTION: Verilator: VHDL processes that are no function of their sensitivity list
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity adder is
  port (a, b : in integer; y : out integer);
end entity;

architecture rtl of adder is
begin
  -- The list leaves out an input port that another entity drives
  process (a)
  begin
    y <= a + b;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture sim of t is
  type mem_t is array (0 to 3) of integer;
  signal clk : std_logic := '0';
  signal r : integer := 0;
  signal m : mem_t := (others => 0);
  signal other : integer := 7;
  signal incomplete : integer := 5;
  signal element : integer := 5;
  signal latched : integer := 5;
  signal held : integer := 42;
  signal half : unsigned(7 downto 0) := x"a5";
  signal own : integer := 5;
  signal count : integer := 5;
  signal partial : unsigned(7 downto 0) := x"00";
  signal runs : integer := 5;
  signal first, second : integer := 5;
  signal port_a, port_b, port_y : integer := 1;
begin
  u_adder : entity work.adder port map (a => port_a, b => port_b, y => port_y);

  process (clk)
  begin
    if rising_edge(clk) then
      r <= r + 1;
      m(r mod 4) <= r * 3;
      other <= other * 2;
    end if;
  end process;

  incomplete_list : process (r)
  begin
    incomplete <= r + other;
  end process;

  -- An element in the list does not cover the whole signal
  element_list : process (m(0))
  begin
    element <= m(0) + m(1);
  end process;

  latch : process (all)
  begin
    if r = 2 then
      latched <= m(1);
    end if;
  end process;

  never_open : process (all)
  begin
    if r = 9 then
      held <= m(1);
    end if;
  end process;

  half_latch : process (all)
  begin
    half(3 downto 0) <= to_unsigned(r, 4);
    if r = 1 then
      half(7 downto 4) <= x"c";
    end if;
  end process;

  reads_own : process (all)
  begin
    if own < r * 4 then
      own <= own + 3;
    end if;
  end process;

  keeps_variable : process (all)
    variable v : integer := 100;
  begin
    v := v + r;
    count <= v;
  end process;

  -- Only half of the variable is assigned before it is read
  keeps_part : process (all)
    variable v : unsigned(7 downto 0) := x"00";
  begin
    v(3 downto 0) := to_unsigned(r, 4);
    partial <= v;
    if r = 2 then
      v(7 downto 4) := x"9";
    end if;
  end process;

  reports : process (all)
  begin
    runs <= r;
    report "ran with " & integer'image(r);
  end process;

  -- The assignment does not change what the rest of the run reads
  old_value : process (all)
  begin
    first <= r;
    if first = 1 then
      second <= 10;
    else
      second <= 20;
    end if;
  end process;

  check : process
  begin
    wait for 1 ns;
    assert latched = 5 and held = 42 and half = x"a0" report "initial" severity failure;
    port_b <= 10;
    wait for 1 ns;
    assert port_y = 2 report integer'image(port_y) severity failure;
    port_a <= 2;
    wait for 1 ns;
    assert port_y = 12 report integer'image(port_y) severity failure;
    for i in 1 to 6 loop
      clk <= not clk;
      wait for 5 ns;
    end loop;
    assert incomplete = 59 report integer'image(incomplete) severity failure;
    assert element = 0 report integer'image(element) severity failure;
    assert latched = 3 report integer'image(latched) severity failure;
    assert held = 42 report integer'image(held) severity failure;
    assert half = x"c3" report "half" severity failure;
    assert own = 14 report integer'image(own) severity failure;
    assert count = 106 report integer'image(count) severity failure;
    assert partial = x"93" report "partial" severity failure;
    assert runs = 3 report integer'image(runs) severity failure;
    assert first = 3 and second = 20 report "old value" severity failure;
    std.env.finish;
    wait;
  end process;
end architecture;
