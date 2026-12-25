-- DESCRIPTION: Verilator: VHDL bit-string literals with a length and a base specifier
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

-- IEEE 1076-2008 15.8, mostly the examples of the clause
entity t is end entity;
architecture a of t is
  constant c1 : string(1 to 12) := B"1111_1111_1111";
  constant c2 : bit_vector := 12X"F3";
  constant wide : string(1 to 97) := d"123456789012345678901234567890";
  signal v : std_logic_vector(11 downto 0);
begin
  process
  begin
    assert B"1111_1111_1111" = string'("111111111111") report "B" severity failure;
    assert X"FFF" = string'("111111111111") report "X" severity failure;
    assert O"777" = string'("111111111") report "O" severity failure;
    assert X"777" = string'("011101110111") report "X777" severity failure;
    assert B"XXXX_01LH" = string'("XXXX01LH") report "BX" severity failure;
    assert UO"27" = string'("010111") report "UO" severity failure;
    assert UO"2C" = string'("010CCC") report "UO2C" severity failure;
    assert SX"3W" = string'("0011WWWW") report "SX" severity failure;
    assert D"35" = string'("100011") report "D" severity failure;
    assert 12UB"X1" = string'("0000000000X1") report "12UB" severity failure;
    assert 12SB"X1" = string'("XXXXXXXXXXX1") report "12SB" severity failure;
    assert 12UX"F-" = string'("00001111----") report "12UX" severity failure;
    assert 12SX"F-" = string'("11111111----") report "12SX" severity failure;
    assert 12D"13" = string'("000000001101") report "12D" severity failure;
    assert 12UX"000WWW" = string'("WWWWWWWWWWWW") report "12UXW" severity failure;
    assert 12SX"FFFC00" = string'("110000000000") report "12SXF" severity failure;
    assert 12SX"XXXX00" = string'("XXXX00000000") report "12SXX" severity failure;
    assert 7b"1" = string'("0000001") report "7b" severity failure;
    assert 8o"17" = string'("00001111") report "8o" severity failure;
    assert 4x"" = string'("0000") report "4x empty" severity failure;
    assert d"007" = string'("111") report "leading zeros" severity failure;
    assert wide'length = 97 report "wide d" severity failure;
    assert c1'length = 12 report "c1" severity failure;
    assert c2 = "000011110011" report "c2" severity failure;

    v <= 12x"F3";
    wait for 1 ns;
    assert v = "000011110011" report "v x" severity failure;
    v <= 12sx"F3";
    wait for 1 ns;
    assert v = "111111110011" report "v sx" severity failure;
    v <= 12ux"F_3";
    wait for 1 ns;
    assert v = "000011110011" report "v ux" severity failure;
    v <= 12d"300";
    wait for 1 ns;
    assert v = "000100101100" report "v d" severity failure;
    case v is
      when 12d"300" => report to_hstring(v);
      when others => report "case" severity failure;
    end case;
    report "*-* All Finished *-*";
    wait;
  end process;
end architecture;
