-- DESCRIPTION: Verilator: VHDL the predefined IEEE context declarations
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The VHDL-2008 IEEE library declares ieee_std_context, which makes
-- std_logic_1164 and numeric_std visible (IEEE 1076-2008 16.8).
library ieee;
context ieee.ieee_std_context;

entity t is
end entity t;

architecture sim of t is
  signal a   : signed(3 downto 0) := "1110";  -- -2
  signal b   : unsigned(3 downto 0) := "0110";
  signal sa  : signed(7 downto 0);
  signal ub  : unsigned(7 downto 0);
  signal slv : std_logic_vector(3 downto 0);
begin
  -- the numeric_std size_res form takes the length of its second operand
  sa <= resize(a, sa);
  ub <= resize(b, ub);
  slv <= std_logic_vector(b);

  check : process
  begin
    wait for 1 ns;
    assert sa = "11111110" report "sa is wrong" severity failure;
    assert ub = "00000110" report "ub is wrong" severity failure;
    assert slv = "0110" report "slv is wrong" severity failure;
    std.env.finish;
    wait;
  end process check;
end architecture;
