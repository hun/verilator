-- DESCRIPTION: Verilator: VHDL unaffected in a concurrent assignment holds its target
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A bare `n <= unaffected;` never assigns n, so n keeps its initial value. A selected
-- assignment with an unaffected alternative holds its target while that alternative is
-- selected (IEEE 1076-2008 11.6, 10.5.4). Every expected value was checked against
-- GHDL --std=08.

library ieee;
use ieee.std_logic_1164.all;

entity t is
end entity t;

architecture sim of t is
  signal sel : std_logic_vector(1 downto 0) := "00";
  signal i   : integer range 0 to 1000000 := 0;
  signal a   : std_logic_vector(3 downto 0) := "0001";
  signal b   : std_logic_vector(3 downto 0) := "0010";
  signal c   : std_logic_vector(3 downto 0) := "0100";
  signal d   : std_logic_vector(3 downto 0) := "1000";
  signal o   : std_logic_vector(3 downto 0) := "1111";
  signal q   : std_logic_vector(3 downto 0) := "0110";
  signal r   : std_logic_vector(3 downto 0) := "0011";
  signal n   : std_logic_vector(3 downto 0) := "1010";
begin
  -- "01" holds o; "10" and "11" take b through `others`
  with sel select
    o <= a when "00",
         unaffected when "01",
         b when others;

  -- Every choice is listed, so the `others` branch is never selected
  with sel select
    q <= a when "00",
         b when "01",
         c when "10",
         d when "11",
         unaffected when others;

  -- A wide integer range makes the selection a comparison; i above it holds r
  with i select
    r <= a when 0 to 500000,
         unaffected when others;

  n <= unaffected;

  process
  begin
    wait for 1 ns;
    assert o = "0001" severity failure;
    sel <= "10";
    wait for 1 ns;
    assert o = "0010" severity failure;
    sel <= "01";
    wait for 1 ns;
    assert o = "0010" severity failure;
    a <= "0100";
    wait for 1 ns;
    assert o = "0010" severity failure;
    sel <= "00";
    wait for 1 ns;
    assert o = "0100" severity failure;
    sel <= "01";
    wait for 1 ns;
    assert o = "0100" severity failure;
    assert n = "1010" severity failure;
    sel <= "11";
    wait for 1 ns;
    assert q = "1000" severity failure;
    i <= 600000;
    wait for 1 ns;
    assert r = "0100" severity failure;
    a <= "0001";
    wait for 1 ns;
    assert r = "0100" severity failure;
    i <= 1;
    wait for 1 ns;
    assert r = "0001" severity failure;
    wait;
  end process;
end architecture sim;
