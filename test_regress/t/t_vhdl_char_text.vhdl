-- DESCRIPTION: Verilator: to_string and 'image of run-time characters
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use std.textio.all;

entity t is
end entity;

architecture rtl of t is
  type chars is array (0 to 1) of character;
  type bytes is array (0 to 1) of std_logic_vector(7 downto 0);
  signal s : string(1 to 5) := "h1Zlo";
  signal c : character := 'x';
  signal a : chars := ('a', '0');
  signal b : bytes := (x"41", x"42");
  signal i : integer := 1;

  function quote(x : character) return string is
  begin
    return "<" & to_string(x) & ">";
  end function;
begin
  process
    variable l : line;
    variable two : string(1 to 2);
  begin
    for j in 1 to 5 loop
      i <= j;
      wait for 1 ns;
      report "element " & to_string(s(i)) & " " & character'image(s(i)) & " " & quote(s(i));
    end loop;
    -- A character literal is a character here, also one of a logic value
    assert to_string(c) = "x" and to_string(c) /= "1" severity failure;
    two := to_string(s(1)) & to_string(a(i - 5));
    assert two = "ha" severity failure;
    c <= '1';
    wait for 1 ns;
    assert to_string(c) = "1" and c = character'('1') severity failure;
    c <= 'Z';
    wait for 1 ns;
    assert to_string(c) = "Z" and c = character'('Z') and c /= character'('z') severity failure;
    report "literals " & to_string(character'('z')) & to_string(character'('H'));
    -- A vector as wide as a character prints its bits
    assert to_string(b(i - 5)) = "01000001" severity failure;
    -- The image of a control character is its name
    for j in 0 to 1 loop
      i <= 9 + j * 118;
      wait for 1 ns;
      report "code " & integer'image(i) & " " & character'image(character'val(i));
    end loop;
    c <= nul;
    i <= 159;
    wait for 1 ns;
    report "names " & character'image(c) & " " & character'image(character'val(i));
    write(l, string'("line "));
    write(l, to_string(s(1)));
    write(l, character'image(s(2)));
    write(l, character'image(c));
    write(l, character'image(s(3)), right, 5);
    writeline(output, l);
    wait;
  end process;
end architecture;
