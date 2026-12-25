-- DESCRIPTION: Verilator: VHDL text of a constant that holds 'Z' or 'X'
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.textio.all;

entity t is
end entity;

architecture sim of t is
  constant ALL_Z : std_logic_vector(3 downto 0) := (others => 'Z');
  constant MIXED : std_logic_vector(5 downto 0) := "0ZX100";
  constant UZ : unsigned(4 downto 0) := "Z1010";
  constant SX : signed(4 downto 0) := "X1010";
  constant S1 : signed(6 downto 0) := "1001010";
  constant BIT_Z : std_logic := 'Z';
  constant TEXT_Z : string := to_string(ALL_Z);

  function brackets(v : std_logic_vector) return string is
  begin
    return "<" & to_string(v) & ">";
  end function;
begin
  process
    variable l : line;
  begin
    assert to_string(ALL_Z) = "ZZZZ" severity failure;
    assert to_string(MIXED) = "0ZX100" severity failure;
    assert to_bstring(MIXED) = "0ZX100" severity failure;
    assert to_string(BIT_Z) = "Z" severity failure;
    assert brackets(ALL_Z) = "<ZZZZ>" severity failure;
    -- A digit of 'Z' alone is Z, another one with a metavalue is X. A short first digit
    -- extends by 'Z', and by the sign of a signed value
    assert to_hstring(ALL_Z) = "Z" severity failure;
    assert to_ostring(ALL_Z) = "ZZ" severity failure;
    assert to_hstring(MIXED) = "XX" severity failure;
    assert to_hstring(UZ) = "ZA" severity failure;
    assert to_ostring(UZ) = "X2" severity failure;
    assert to_hstring(SX) = "XA" severity failure;
    assert to_hstring(S1) = "CA" severity failure;
    -- The same in a message and in a line
    report TEXT_Z;
    report "vector " & to_string(MIXED) & " element " & std_logic'image(MIXED(4))
      & std_logic'image(MIXED(3)) & std_logic'image(MIXED(2));
    write(l, MIXED);
    write(l, string'(" "));
    write(l, BIT_Z);
    writeline(output, l);
    wait;
  end process;
end architecture;
