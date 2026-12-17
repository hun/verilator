-- DESCRIPTION: Verilator: VHDL procedure formal of an array type with (open) takes its bounds from the actual
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use std.textio.all;

entity t is
end entity t;

architecture sim of t is
  procedure show(a : std_logic_vector(open)) is
    variable l : line;
  begin
    write(l, a'high);
    write(l, ' ');
    write(l, a(a'high));
    writeline(output, l);
  end procedure;
begin
  process
  begin
    show("0110");
    show("1011");
    wait;
  end process;
end architecture sim;
