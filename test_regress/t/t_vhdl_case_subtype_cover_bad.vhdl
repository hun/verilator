-- DESCRIPTION: Verilator: VHDL case over an integer subtype that misses a value
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The selector's subtype is `integer range -3 to 2`; the last choice stops at
-- 1, so the value 2 is uncovered and needs an `others` arm (IEEE 1076-2008 10.9).
-- GHDL rejects this design.

library ieee;
use ieee.std_logic_1164.all;

entity t is
  port (
    a : in  integer range -3 to 2;
    o : out std_logic
  );
end entity t;

architecture rtl of t is
begin
  process (a)
  begin
    case a is
      when -3 to -2 => o <= '0';
      when -1 to 0  => o <= '1';
      when 1        => o <= '0';
    end case;
  end process;
end architecture rtl;
