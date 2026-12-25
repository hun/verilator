-- DESCRIPTION: Verilator: VHDL comparison of strings of logic characters
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The expected values are what GHDL and NVC both give

package names is
  constant TEXT : string := "1010";
  constant LATER : string;
  function made return string;
  function made(k : integer) return string;
end package;

package body names is
  constant LATER : string := "0Z";
  function made return string is
    constant LOCAL : string := "1L";
  begin
    return LOCAL;
  end function;
  function made(k : integer) return string is
  begin
    return "1L";
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;

entity texts is
  generic (
    text : string := "0";
    dflt : string := "1Z"
  );
end entity;

architecture sim of texts is
begin
  -- 'L' and 'Z' are characters here, not values of a wire
  assert text = "ZL" and "Z0" /= text and text < "ZX" and dflt = "1Z" and dflt < text
    report "generic" severity failure;
  equal : if text = "ZL" generate
  else generate
    assert false report "generate" severity failure;
  end generate;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture sim of t is
  type chars_t is array (natural range <>) of character;
  type rec_t is record
    text : string(1 to 2);
  end record;
  subtype text2_t is string(1 to 2);
  subtype text_t is string;

  constant C : string := "1010";
  constant TWO : string := "2";
  constant TEN : string := "10";
  signal n : integer := 0;
  signal s : string(1 to 4) := "1010";
  signal digit : string(1 to 1) := "2";
  signal chars : chars_t(0 to 1) := "10";
  signal rec : rec_t := (text => "10");
  signal b : std_logic := '1';
  signal v : std_logic_vector(3 downto 0) := "1010";

  function fixed return string is
  begin
    return "1010";
  end function;
  function pick(k : integer) return string is
  begin
    if k = 0 then
      return "10";
    end if;
    return ("00");
  end function;
  function lengths(k : integer) return string is
  begin
    if k = 0 then
      return "10";
    end if;
    return "1010";
  end function;
  impure function impure_text return string is
  begin
    return "1010";
  end function;
  function is_1010(t : string) return boolean is
  begin
    return t = "1010";
  end function;
  function default_is(t : string := "10") return boolean is
  begin
    if t /= "10" then
      return false;
    end if;
    return "10" = t;
  end function;
  function null_default(t : string := "") return boolean is
  begin
    return t = "" and t /= "10";
  end function;
  function sized_default(t : text2_t := "10") return boolean is
  begin
    return t = "10" and t(1) = '1';
  end function;
  function locals(k : integer) return boolean is
    constant FIXED_TEXT : string := "1010";
    variable v : string(1 to 2) := "1L";
  begin
    v(k) := 'Z';
    return FIXED_TEXT = "1010" and FIXED_TEXT(1) = '1' and v = "ZL";
  end function;
begin
  u_texts : entity work.texts generic map (text => "ZL");

  process
    variable x : string(1 to 4) := "1010";
    procedure check(t : string := "10"; expected : string) is
    begin
      assert t = expected and t = "10" and not (t < "10") report "formals" severity failure;
    end procedure;
  begin
    wait for 1 ns;
    -- A constant takes its length from the literal
    assert C'length = 4 and C(1) = '1' and C(4) = '0' and C(2 to 3) = "01"
      report "constant" severity failure;
    assert C = "1010" and "1010" = C and not (C /= "1010") and C /= "1011" and C = s and C = x
      report "constant" severity failure;
    assert C /= "101" and C > "101" and "10100" > C and C < "11" and C <= "1010" and C /= "abcd"
      report "constant order" severity failure;
    assert C = ('1', '0', '1', '0') and C /= ('1', '0') report "aggregate" severity failure;
    assert TEN & '1' = "101" and '1' & TEN = "110" and TEN & "1" = "101"
      report "concatenation" severity failure;
    assert work.names.TEXT = "1010" and "0Z" = work.names.LATER and work.names.made = "1L"
           and work.names.made(1) = "1L"
      report "expanded name" severity failure;
    -- By characters from the left, whatever the lengths
    assert TWO > TEN and digit > "10" and digit > TEN and "10" < digit and TWO /= TEN
      report "lengths" severity failure;
    assert s < "ZZZZ" and x < "ZZZZ" and s > "10--" and s = "1010" and x(n + 1 to n + 4) = "1010"
      report "objects" severity failure;
    assert chars = "10" and chars /= "01" and chars < "11" and rec.text = "10"
      report "parts" severity failure;
    -- Calls
    assert fixed = "1010" and fixed = C and fixed < "ZZZZ" and impure_text = "1010"
           and impure_text < "ZZZZ"
      report "function" severity failure;
    assert pick(n) = "10" and pick(n + 1) /= "10" and pick(0) = TEN and pick(n) < "ZZ"
      report "function" severity failure;
    assert lengths(n) = "10" and lengths(n) /= "1010" and lengths(n + 1) = "1010"
           and "10" /= lengths(n + 1)
      report "function lengths" severity failure;
    assert is_1010("1010") and is_1010(C) and is_1010(s) and not is_1010("0101") and default_is
           and null_default and sized_default and locals(n + 1)
      report "function formal" severity failure;
    check(expected => "10");
    -- Qualified expressions
    assert string'("1010") = C and C = string'("1010") and string'("2") > string'("10")
      report "qualified" severity failure;
    assert text2_t'("10") = TEN and text_t'("1010") = s and chars_t'("10") = chars
      report "qualified subtype" severity failure;
    assert to_string(b) = "1" and to_string(b) = string'("1") and string'("0") /= to_string(b)
      report "to_string" severity failure;
    assert to_string(v) = "1010" and to_string(v) = C and to_string(v) > "0ZZZ"
      report "to_string" severity failure;
    assert to_hstring(v) = string'("A") and to_ostring(v) = string'("12")
      report "to_hstring" severity failure;
    assert integer'image(10) = string'("10") and integer'image(2) > "10"
      report "image" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
  end process;
end architecture;
