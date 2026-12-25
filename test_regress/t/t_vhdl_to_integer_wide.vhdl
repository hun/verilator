-- DESCRIPTION: Verilator: VHDL to_integer of a vector wider than an integer
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity top is
end entity top;

architecture sim of top is
  constant c : unsigned(39 downto 0) := x"007FFFFFFF";
  constant folded : integer := to_integer(c);
  signal u : unsigned(39 downto 0) := x"0000000FFF";
  signal s : signed(69 downto 0) := to_signed(-5, 70);
begin
  process
  begin
    wait for 1 ns;
    assert folded = 2147483647 report "constant" severity failure;
    assert to_integer(u) = 4095 report "unsigned" severity failure;
    assert to_integer(u(39 downto 2)) = 1023 report "slice" severity failure;
    assert to_integer(s) = -5 report "signed" severity failure;
    s <= to_signed(integer'low, 70);
    u <= shift_left(u, 19);
    wait for 1 ns;
    assert to_integer(s) = integer'low report "lowest" severity failure;
    assert to_integer(u) = 4095 * 2 ** 19 report "shifted" severity failure;
    report "wide done";
    wait;
  end process;
end architecture sim;
