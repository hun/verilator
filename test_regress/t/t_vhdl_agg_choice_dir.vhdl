-- DESCRIPTION: Verilator: an aggregate keeps the direction of a range choice
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A named aggregate with no target type takes its index direction from a range
-- choice whose value is itself of the aggregate type (IEEE 1076-2008 9.3.3.3).
-- `3 downto 2 => '1'` beside `1 downto 0 => v` makes the aggregate descending,
-- so its left bound is 3 and the operand joins the concatenation in that order.

library ieee;
use ieee.std_logic_1164.all;

entity t is
end entity t;

architecture sim of t is
  signal v : std_logic_vector(1 downto 0) := "01";
begin
  process
    variable down : std_logic_vector(7 downto 0);
    variable up   : std_logic_vector(7 downto 0);
    variable rightv : std_logic_vector(7 downto 0);
    variable scal : std_logic_vector(7 downto 0);
  begin
    wait for 1 ns;
    down := (3 downto 2 => '1', 1 downto 0 => v) & "0101";
    up   := (0 to 1 => v, 2 to 3 => "11") & "0101";
    rightv := "0101" & (3 downto 2 => '1', 1 downto 0 => v);
    scal := (3 => '1', 2 => '0', 1 => '1', 0 => '1') & "0101";
    assert down = "11010101" report "descending range choice aggregate" severity failure;
    assert up = "01110101" report "ascending range choice aggregate" severity failure;
    assert rightv = "01011101" report "descending range choice aggregate on the right"
      severity failure;
    assert scal = "11010101" report "scalar choice aggregate" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture sim;
