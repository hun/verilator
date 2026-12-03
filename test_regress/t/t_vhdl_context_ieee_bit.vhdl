-- DESCRIPTION: Verilator: VHDL the predefined ieee_bit_context
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The VHDL-2008 IEEE library declares ieee_bit_context, which makes
-- numeric_bit visible (IEEE 1076-2008 16.8).
library ieee;
context ieee.ieee_bit_context;

entity t is
end entity t;

architecture sim of t is
  signal a : unsigned(3 downto 0) := "0010";
  signal b : unsigned(3 downto 0) := "0101";
  signal s : unsigned(4 downto 0);
  signal t5 : unsigned(3 downto 0);
begin
  s <= resize(a + b, 5);
  t5 <= a - b;

  check : process
  begin
    wait for 1 ns;
    assert s = "00111" report "sum is wrong" severity failure;
    assert t5 = "1101" report "difference is wrong" severity failure;
    std.env.finish;
    wait;
  end process check;
end architecture;
