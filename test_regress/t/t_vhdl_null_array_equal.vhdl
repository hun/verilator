-- DESCRIPTION: Verilator: equality of null arrays
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- Two null arrays of the same type are equal, whatever their elements would be
-- (IEEE 1076-2008 9.2.3). numeric_std's "=" is its own function: its body returns
-- false when either operand is null, so a null unsigned never equals another
-- unsigned nor an integer (IEEE 1076.3).

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity t;

architecture sim of t is
  subtype age_t is unsigned(-1 downto 0);
  signal slv1 : std_logic_vector(0 downto 1);
  signal slv2 : std_logic_vector(0 downto 1);
  signal u1   : unsigned(0 downto 1);
  signal u2   : unsigned(0 downto 1);
  signal lit  : unsigned(7 downto 0) := x"2F";
begin
  process
  begin
    wait for 1 ns;
    -- A VHDL array type compares its elements, and two null arrays have none
    assert slv1 = slv2 report "two null std_logic_vectors" severity failure;
    assert not (slv1 /= slv2) report "two null std_logic_vectors /=" severity failure;
    -- numeric_std's "=" returns false for a null operand
    assert not (u1 = u2) report "two null unsigned values" severity failure;
    assert u1 /= u2 report "two null unsigned values /=" severity failure;
    assert not (u1 = 0) report "null unsigned = 0" severity failure;
    assert not (u1 = 50000000) report "null unsigned = 50000000" severity failure;
    assert not (u1 = lit) report "null unsigned = a non-null unsigned" severity failure;
    assert not (lit = u1) report "non-null unsigned = null unsigned" severity failure;
    -- Its ordering operators return false for a null operand too
    assert not (u1 > u2) report "two null unsigned values >" severity failure;
    assert not (u1 <= lit) report "null unsigned <= a non-null unsigned" severity failure;
    assert not (lit >= u1) report "non-null unsigned >= null unsigned" severity failure;
    assert not (u1 < 3) report "null unsigned < 3" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture sim;
