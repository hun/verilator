-- DESCRIPTION: Verilator: std.textio write and writeline to output in a process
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
  signal n    : integer := -7;
  signal v    : std_logic_vector(3 downto 0) := "1010";
  signal b    : bit_vector(2 downto 0) := "101";
  signal s    : std_logic := '1';
  signal flag : boolean := false;
  signal ch   : character := 'q';
  constant greeting : string := "hi";
  procedure print(text : string) is
    variable l : line;
  begin
    write(l, text);
    writeline(output, l);
  end procedure print;
begin
  process
    variable l : line;
    variable i : integer := 42;
  begin
    write(l, string'("hello "));
    write(l, i);
    write(l, ' ');
    write(l, v);
    write(l, true);
    writeline(output, l);
    write(l, greeting);
    write(l, n);
    write(l, b);
    write(l, s);
    write(l, flag);
    write(l, ch);
    write(l, string'("100% done"));
    writeline(output, l);
    writeline(output, l);
    write(l, i, right, 6);
    write(l, '|');
    write(l, i, left, 6);
    write(l, '|');
    write(l, string'("ab"), right, 5);
    write(l, string'("cd"), left, 5);
    write(l, ch, right, 3);
    write(l, flag, right, 7);
    writeline(output, l);
    print("from a procedure");
    wait for 1 ns;
    std.env.finish;
  end process;
end architecture sim;
