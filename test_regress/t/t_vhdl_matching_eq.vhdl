-- DESCRIPTION: Verilator: VHDL matching equality on std_logic character literals
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The table of IEEE 1076-2008 9.2.3 gives 'X' when an operand is unknown or
-- high-impedance, '1' when either operand is '-', and the equality otherwise.
-- Only an assertion that fails prints, so the golden output lists the finish alone.

library ieee;
use ieee.std_logic_1164.all;

entity t_vhdl_matching_eq is
end entity;

architecture sim of t_vhdl_matching_eq is
  constant ceq11 : std_logic := '1' ?= '1';
  constant ceq1h : std_logic := '1' ?= 'H';
  constant ceq0l : std_logic := '0' ?= 'L';
  constant ceq10 : std_logic := '1' ?= '0';
  constant ceq1w : std_logic := '1' ?= 'W';
  constant ceq1z : std_logic := '1' ?= 'Z';
  constant ceqx1 : std_logic := 'X' ?= '1';
  constant ceqdc : std_logic := '1' ?= '-';
  constant cne10 : std_logic := '1' ?/= '0';
  constant cne1w : std_logic := '1' ?/= 'W';
begin
  process
  begin
    assert ceq11 = '1' report "1 ?= 1" severity error;
    assert ceq1h = '1' report "1 ?= H" severity error;
    assert ceq0l = '1' report "0 ?= L" severity error;
    assert ceq10 = '0' report "1 ?= 0" severity error;
    assert ceq1w = 'X' report "1 ?= W" severity error;
    assert ceq1z = 'X' report "1 ?= Z" severity error;
    assert ceqx1 = 'X' report "X ?= 1" severity error;
    assert ceqdc = '1' report "1 ?= -" severity error;
    assert cne10 = '1' report "1 ?/= 0" severity error;
    assert cne1w = 'X' report "1 ?/= W" severity error;
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture;
