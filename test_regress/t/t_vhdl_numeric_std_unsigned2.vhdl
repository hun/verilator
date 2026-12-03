-- DESCRIPTION: Verilator: VHDL numeric_std_unsigned arithmetic and comparison
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std_unsigned.all;

-- numeric_std_unsigned reads a std_logic_vector as an unsigned number (IEEE 1076.3).
-- Every value below was checked against GHDL --std=08.
entity t is
end entity t;

architecture sim of t is
  signal a : std_logic_vector(3 downto 0) := "0110";  -- 6
  signal b : std_logic_vector(2 downto 0) := "101";  -- 5
  signal n : natural range 0 to 15 := 10;

  signal add_slvslv : std_logic_vector(3 downto 0);
  signal add_slvnat : std_logic_vector(3 downto 0);
  signal add_natslv : std_logic_vector(3 downto 0);
  signal sub_slvslv : std_logic_vector(3 downto 0);
  signal sub_slvnat : std_logic_vector(3 downto 0);
  signal sub_natslv : std_logic_vector(3 downto 0);
  signal cmp        : std_logic_vector(5 downto 0);
  signal toi        : integer range 0 to 15;
  signal tos        : std_logic_vector(7 downto 0);
  signal tos2       : std_logic_vector(3 downto 0);
begin
  -- The result has the wider operand's length (IEEE 1076.3 numeric_std_unsigned A.3)
  add_slvslv <= a + a;
  add_slvnat <= a + n;
  add_natslv <= n + a;
  sub_slvslv <= a - a;
  sub_slvnat <= a - n;
  sub_natslv <= n - a;
  -- a (6) against b (5): a > b, a >= b, a /= b, not a < b, not a <= b, not a = b
  cmp(0) <= '1' when a > b else '0';
  cmp(1) <= '1' when a >= b else '0';
  cmp(2) <= '1' when a /= b else '0';
  cmp(3) <= '1' when a < b else '0';
  cmp(4) <= '1' when a <= b else '0';
  cmp(5) <= '1' when a = b else '0';
  toi <= to_integer(a);
  tos <= to_stdlogicvector(n, 8);
  tos2 <= to_slv(n, 4);

  check : process
  begin
    wait for 1 ns;
    assert add_slvslv = "1100" report "add_slvslv is wrong" severity failure;
    assert add_slvnat = "0000" report "add_slvnat is wrong" severity failure;
    assert add_natslv = "0000" report "add_natslv is wrong" severity failure;
    assert sub_slvslv = "0000" report "sub_slvslv is wrong" severity failure;
    assert sub_slvnat = "1100" report "sub_slvnat is wrong" severity failure;
    assert sub_natslv = "0100" report "sub_natslv is wrong" severity failure;
    assert cmp = "000111" report "comparison is wrong" severity failure;
    assert toi = 6 report "to_integer is wrong" severity failure;
    assert tos = "00001010" report "to_stdlogicvector is wrong" severity failure;
    assert tos2 = "1010" report "to_slv is wrong" severity failure;
    std.env.finish;
    wait;
  end process check;
end architecture;
