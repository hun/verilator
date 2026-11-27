-- DESCRIPTION: Verilator: VHDL force and release of a signal
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

entity t_vhdl_force_driver is
end entity t_vhdl_force_driver;

architecture sim of t_vhdl_force_driver is
  signal d      : integer := 5;
  signal s      : integer := 0;  -- Driven by the stimulus process, which forces it
  signal events : integer := 0;  -- Number of events on s
  -- g is driven by a concurrent assignment, and forced from the stimulus process
  signal g : integer := 0;
  -- An initial value is the value of a signal that has no driver
  signal v : std_logic := '0';
begin
  g <= d;

  watch : process (s) begin
    events <= events + 1;
  end process;

  stim : process
    variable before : integer;
  begin
    s <= 5;
    wait for 1 ns;
    assert s = 5 report "s has its driver value" severity failure;
    assert g = 5 report "g has its driver value" severity failure;

    -- The forced value is the value of s, and the force is an event
    before := events;
    s <= force 7;
    wait for 1 ns;
    assert s = 7 report "s is forced" severity failure;
    assert events > before report "a force is an event on s" severity failure;

    -- A release returns s to its driver value (IEEE 1076-2008 10.5.2.1), which
    -- is also an event on s
    before := events;
    s <= release;
    wait for 1 ns;
    assert s = 5 report "release restores the driver value, s=" & integer'image(s)
      severity failure;
    assert events > before report "a release is an event on s" severity failure;

    -- A driver that changes while the signal is forced gives the value after release
    g <= force 9;
    wait for 1 ns;
    assert g = 9 report "g is forced" severity failure;
    d <= 6;
    wait for 1 ns;
    assert g = 9 report "the force holds over a driver change" severity failure;
    g <= release;
    wait for 1 ns;
    assert g = 6 report "release restores the new driver value, g=" & integer'image(g)
      severity failure;

    -- A signal with no driver returns to its initial value
    v <= force '1';
    wait for 1 ns;
    assert v = '1' report "v is forced" severity failure;
    v <= release;
    wait for 1 ns;
    assert v = '0' report "release restores the initial value" severity failure;

    -- The port form of a force and a release behaves the same
    s <= force out 9;
    wait for 1 ns;
    assert s = 9 report "s is forced out" severity failure;
    s <= release out;
    wait for 1 ns;
    assert s = 5 report "release out restores the driver value" severity failure;

    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture sim;
