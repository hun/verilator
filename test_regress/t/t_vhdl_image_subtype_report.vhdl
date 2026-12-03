-- DESCRIPTION: Verilator: VHDL integer subtype 'image in a report
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- 'image of any integer type or subtype is the decimal of its argument
-- (IEEE 1076-2008 16.2.2), so a declared subtype prints its value, not `?`.

entity t is
  port (v : in integer);
end entity t;

architecture rtl of t is
  subtype byte_t is integer range 0 to 255;
  subtype nat7 is natural range 0 to 7;
  subtype pos3 is positive range 1 to 3;
  subtype neg4 is integer range -4 to 4;
begin
  process (v)
  begin
    report "byte=" & byte_t'image(v);
    report "nat=" & nat7'image(1);
    report "pos=" & pos3'image(2);
    report "neg=" & neg4'image(-3);
  end process;
end architecture rtl;
