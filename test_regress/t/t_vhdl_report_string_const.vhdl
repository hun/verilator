-- DESCRIPTION: Verilator: a report message prints elaboration-time string text
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A message whose parts are fixed at elaboration prints their text: a string
-- constant, a generic, a constant initialized from 'image, from a concatenation
-- or from a function, a process-local constant, a slice of a constant, a
-- character constant, and a call of a function that returns a string
-- (IEEE 1076-2008 10.4). The values are the ones GHDL prints for this source.

entity t_vhdl_report_string_const is
  generic (g : string := "gen");
end entity;

architecture a of t_vhdl_report_string_const is
  function make_string (n : integer) return string is
  begin
    return integer'image(n);
  end function;
  constant s_lit : string := "abc";
  constant s_img : string := integer'image(5);
  constant s_cat : string := "ab" & "cd";
  constant s_fn  : string := make_string(9);
  constant c_ch  : character := 'x';
begin
  process
    constant loc : string := "loc";
  begin
    report "one " & s_lit & " " & s_img & " " & s_cat & " " & s_fn;
    report "two " & g;
    report "three " & loc;
    report "four " & s_lit(2 to 3);
    report "five " & make_string(7);
    report "six " & c_ch;
    report "seven " & integer'image(42);
    std.env.finish;
    wait;
  end process;
end architecture;
