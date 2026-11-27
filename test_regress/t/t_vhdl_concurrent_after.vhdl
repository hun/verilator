-- DESCRIPTION: Verilator: VHDL concurrent delayed assignments take effect after their delay
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

-- A concurrent assignment with an `after` delay drives its target one delay after
-- each change of its value, and a pulse shorter than the delay never reaches it
-- (IEEE 1076-2008 10.5.2.1). With the clock gated off the design has nothing left
-- to do, so the run must end by itself.
entity t is end entity;
architecture sim of t is
  signal running : std_logic := '1';
  signal clk     : std_logic := '0';
  signal x       : std_logic := '0';
  signal s       : std_logic := '0';
  signal y       : std_logic := '0';
  signal p       : std_logic := '0';
begin
  -- The clock idiom of a testbench, gated so the run can end
  clk <= (not clk) and running after 5 ns;

  -- The target follows each change of the value, one delay later
  s <= x after 1 ns;

  -- A change toggled back within the delay never reaches the target
  p <= y after 2 ns;

  drive : process
  begin
    wait for 3200 ps;
    x <= '1';
    wait for 1000 ps;  -- 4.2 ns
    x <= '0';
    wait for 4800 ps;  -- 9 ns
    y <= '1';
    wait for 1500 ps;  -- 10.5 ns
    y <= '0';
    wait for 2500 ps;  -- 13 ns
    y <= '1';
    wait for 4 ns;     -- 17 ns
    y <= '0';
    wait;
  end process drive;

  check : process
  begin
    wait for 3999 ps;
    assert s = '0' report "s changed before its delay" severity failure;
    wait for 51 ps;    -- 4.05 ns
    assert s = '0' report "s changed at the input time, not one delay later" severity failure;
    wait for 650 ps;   -- 4.7 ns
    assert s = '1' report "s did not follow x one delay later" severity failure;
    wait for 449 ps;   -- 5.15 ns
    assert s = '1' report "s fell before one delay after x fell" severity failure;
    wait for 6250 ps;  -- 11.4 ns
    assert p = '0' report "a pulse shorter than the delay reached p" severity failure;
    wait for 3650 ps;  -- 15.05 ns
    assert p = '1' report "a long pulse did not reach p" severity failure;
    wait for 4 ns;     -- 19.05 ns
    assert p = '0' report "p did not fall one delay after its input" severity failure;
    wait;
  end process check;

  -- The fourth rising edge of the clock, at 35 ns, switches the clock off
  edges : process (clk)
    variable count : integer := 0;
  begin
    if rising_edge(clk) then
      count := count + 1;
      if count = 4 then
        running <= '0';
        report "*-* All Finished *-*";
      end if;
    end if;
  end process edges;
end architecture sim;
