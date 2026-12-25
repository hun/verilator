-- DESCRIPTION: Verilator: VHDL literal with a character its element type does not define
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

-- IEEE 1076-2008 9.3.2
entity t is end entity;
architecture a of t is
  constant c : std_logic_vector := "01G1";
  signal s : std_logic_vector(3 downto 0);
  signal w : std_logic_vector(4 downto 0);
  signal b : bit_vector(3 downto 0);
begin
  s <= b"01G1";
  s <= "01x1";
  w <= "G" & s;
  b <= "01X1";
end architecture;
