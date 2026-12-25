-- DESCRIPTION: Verilator: a procedure inout actual is an array element with a dynamic index
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- An index into an array actual is run-time: the procedure updates the element
-- the index selects and leaves the other elements alone.

library ieee;
use ieee.std_logic_1164.all;

entity t is
end entity t;

architecture sim of t is
  type t_vec is array (natural range <>) of std_logic_vector(3 downto 0);
  type point is record
    x : std_logic_vector(3 downto 0);
    y : std_logic_vector(3 downto 0);
  end record;
  type t_rec is array (natural range <>) of point;

  procedure neg(v : inout std_logic_vector(3 downto 0)) is
  begin
    v := not v;
  end procedure;

  signal clk : std_logic;
  signal sel : natural range 0 to 1;
  signal a   : std_logic_vector(3 downto 0);
  signal na  : std_logic_vector(3 downto 0);
  signal d0  : std_logic_vector(3 downto 0);
  signal d1  : std_logic_vector(3 downto 0);
  signal s   : t_vec(0 to 1) := (x"1", x"2");
  signal s0  : std_logic_vector(3 downto 0);
  signal s1  : std_logic_vector(3 downto 0);
  signal rx  : std_logic_vector(3 downto 0);
  signal ry  : std_logic_vector(3 downto 0);
begin
  s0 <= s(0);
  s1 <= s(1);

  dut : process (clk)
    variable mem : t_vec(0 to 1) := (x"9", x"6");
    variable rec : t_rec(0 to 1) := ((x"3", x"4"), (x"5", x"7"));
    variable tmp : std_logic_vector(3 downto 0);
  begin
    if rising_edge(clk) then
      mem(sel) := a;
      neg(mem(sel));
      na <= mem(sel);
      d0 <= mem(0);
      d1 <= mem(1);

      -- A signal element with a run-time index: the update takes effect after a delta
      tmp := s(sel);
      neg(tmp);
      s(sel) <= tmp;

      -- A record field of an array element: the other field keeps its value
      neg(rec(sel).x);
      rx <= rec(sel).x;
      ry <= rec(sel).y;
    end if;
  end process dut;

  stim : process
  begin
    clk <= '0';
    a <= x"3";
    sel <= 0;
    wait for 3 ns;
    clk <= '1';
    wait for 10 ns;
    sel <= 1;
    a <= x"5";
    wait for 5 ns;
    clk <= '0';
    wait for 5 ns;
    clk <= '1';
    wait for 20 ns;
    wait;
  end process stim;

  check : process
  begin
    -- First cycle writes and negates element 0; element 1 keeps its value
    wait until rising_edge(clk);
    wait for 1 ns;
    assert na = x"c" report "na after neg on mem(0)" severity failure;
    assert d0 = x"c" report "mem(0) after neg" severity failure;
    assert d1 = x"6" report "mem(1) untouched" severity failure;
    assert s0 = x"e" report "signal element 0 after neg" severity failure;
    assert s1 = x"2" report "signal element 1 untouched" severity failure;
    assert rx = x"c" report "rec(0).x after neg" severity failure;
    assert ry = x"4" report "rec(0).y untouched" severity failure;

    -- Second cycle selects element 1; element 0 keeps what the first cycle left
    wait until rising_edge(clk);
    wait for 1 ns;
    assert na = x"a" report "na after neg on mem(1)" severity failure;
    assert d0 = x"c" report "mem(0) kept" severity failure;
    assert d1 = x"a" report "mem(1) after neg" severity failure;
    assert s0 = x"e" report "signal element 0 kept" severity failure;
    assert s1 = x"d" report "signal element 1 after neg" severity failure;
    assert rx = x"a" report "rec(1).x after neg" severity failure;
    assert ry = x"7" report "rec(1).y untouched" severity failure;

    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process check;
end architecture sim;
