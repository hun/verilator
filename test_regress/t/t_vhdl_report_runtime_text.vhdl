-- DESCRIPTION: Verilator: a report message prints run-time text parts
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A message built from `&` prints the text of each part whose value is only known
-- at run time: a string variable, signal or function result, a character, a Boolean,
-- an enumeration value, a vector's hex or binary text, an integer's decimal digits,
-- a character's literal and a control character's name such as HT (IEEE 1076-2008
-- 10.4, 16.2.2, 16.3). A whole message that is one string variable prints that text.
-- A user subprogram named to_string is called rather than the predefined one. The
-- values are the ones GHDL prints for this source.

library ieee;
use ieee.std_logic_1164.all;

entity t_vhdl_report_runtime_text is
end entity;

architecture a of t_vhdl_report_runtime_text is
  type some_enum is (ea, eb, ec);
  signal sig_s : string(1 to 3) := "sig";
  signal sig_b : boolean := true;
  signal st : some_enum := ec;
  signal sv : std_logic_vector(7 downto 0) := x"a5";
  function up (s : string) return string is
    variable r : string(s'range);
  begin
    for i in s'range loop
      r(i) := character'val(character'pos(s(i)) - 32);
    end loop;
    return r;
  end function;
begin
  process
    variable s : string(1 to 3) := "var";
    variable ms : string(1 to 2) := "mm";
    variable b : boolean := false;
    variable c : character := 'z';
    variable n : integer := 42;
  begin
    report "one " & s;
    report "two " & sig_s & "!";
    report "three " & boolean'image(b) & " " & boolean'image(sig_b);
    report "four " & c & character'image(c);
    report "five " & some_enum'image(st);
    report "six " & integer'image(n) & " " & to_string(n);
    report s;
    assert false report "seven " & ms & to_string(n) severity note;
    report "eight " & up(ms) & " " & to_hstring(sv) & " " & to_bstring(sv(3 downto 0));
    report "nine" & HT & "tabbed";
    wait;
  end process;

  process
    function to_string (x : integer) return string is
    begin
      return "custom" & character'val(48 + x mod 10);
    end function;
    variable n : integer := 42;
  begin
    wait for 1 ns;
    report "ten " & to_string(n);
    std.env.finish;
    wait;
  end process;
end architecture;
