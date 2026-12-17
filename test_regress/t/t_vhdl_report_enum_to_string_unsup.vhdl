-- DESCRIPTION: Verilator: a report message part of an enumeration's to_string is unsupported
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The text of an enumeration value's to_string is its literal, which is not lowered
-- for a run-time value, so the part is refused rather than printed shortened. GHDL
-- prints "x: green".

entity t is
  port (o : out bit);
end entity t;

architecture rtl of t is
  type color is (red, green);
begin
  process
    variable e : color := green;
  begin
    report "x: " & to_string(e);
    o <= '1';
    wait;
  end process;
end architecture rtl;
