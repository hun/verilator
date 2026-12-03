-- DESCRIPTION: Verilator: VHDL sequential selected signal and variable assignment
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

-- A sequential selected assignment is a case statement with one assignment per arm
-- (IEEE 1076-2008 10.5.4 for a signal, 10.6.4 for a variable). Every expected value
-- below was checked against GHDL --std=08.
entity t is
end entity t;

architecture sim of t is
  signal sel : std_logic_vector(1 downto 0);
  signal a   : std_logic_vector(3 downto 0);
  signal b   : std_logic_vector(3 downto 0);
  signal c   : std_logic_vector(3 downto 0);
  signal d   : std_logic_vector(3 downto 0);
  signal o   : std_logic_vector(3 downto 0);
  signal v   : std_logic_vector(3 downto 0);
  signal w   : std_logic_vector(7 downto 0);
  signal y   : std_logic_vector(7 downto 0);
  signal u   : std_logic_vector(3 downto 0) := "0000";
begin
  process (sel, a, b, c, d)
    variable r : std_logic_vector(3 downto 0);
    variable q : std_logic_vector(7 downto 0);
  begin
    -- selected signal assignment, with a shared choice list
    with sel select
      o <= a when "00",
           b when "01" | "10",
           d when others;
    -- selected variable assignment, followed by a use of the variable
    with sel select
      r := a when "00",
           b when "01",
           c when "10",
           d when others;
    v <= r;
    -- a variable selected from a bit-string choice list
    with sel select
      q := x"85" when "10",
           x"ab" when "00",
           x"ef" when "01",
           x"00" when others;
    w <= q;
    -- sequential conditional signal assignment already lowers as an if chain
    y <= x"11" when sel = "00" else x"22" when sel = "01" else x"33";
    -- `unaffected` holds the target, as the case self-assignment does
    with sel select
      u <= a when "00",
           unaffected when "01",
           d when others;
  end process;

  check : process
  begin
    sel <= "00";
    a <= x"1"; b <= x"2"; c <= x"4"; d <= x"8";
    wait for 1 ns;
    assert o = x"1" report "o sel=00" severity failure;
    assert v = x"1" report "v sel=00" severity failure;
    assert w = x"ab" report "w sel=00" severity failure;
    assert y = x"11" report "y sel=00" severity failure;
    assert u = x"1" report "u sel=00" severity failure;

    sel <= "01";
    wait for 1 ns;
    assert o = x"2" report "o sel=01" severity failure;
    assert v = x"2" report "v sel=01" severity failure;
    assert w = x"ef" report "w sel=01" severity failure;
    assert y = x"22" report "y sel=01" severity failure;
    -- the "01" arm holds the value the "00" arm left
    assert u = x"1" report "u sel=01" severity failure;

    sel <= "10";
    wait for 1 ns;
    assert o = x"2" report "o sel=10" severity failure;
    assert v = x"4" report "v sel=10" severity failure;
    assert w = x"85" report "w sel=10" severity failure;
    assert y = x"33" report "y sel=10" severity failure;
    assert u = x"8" report "u sel=10" severity failure;

    sel <= "11";
    wait for 1 ns;
    assert o = x"8" report "o sel=11" severity failure;
    assert v = x"8" report "v sel=11" severity failure;
    assert w = x"00" report "w sel=11" severity failure;
    assert y = x"33" report "y sel=11" severity failure;
    assert u = x"8" report "u sel=11" severity failure;

    std.env.finish;
    wait;
  end process check;
end architecture;
