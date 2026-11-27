-- DESCRIPTION: Verilator: VHDL rol/ror with a negative count rotate the other way
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A negative count is the opposite rotation (IEEE 1076-2008 9.2.4), so `b rol -1` is
-- `b ror 1` and `b ror -2` is `b rol 2`; the count is also taken modulo the length, so
-- -5 on four bits rotates by one. The expected values are the ones GHDL reports for
-- b = "1011".

entity t is end entity t;

architecture sim of t is
begin
  check : process
    variable b : bit_vector(3 downto 0);
    variable c : bit_vector(4 downto 0);
    variable n : integer;
  begin
    b := "1011";
    c := "10110";
    wait for 1 ns;

    -- Constant counts
    assert (b ror 1) = "1101" report "ror 1" severity failure;
    assert (b rol 1) = "0111" report "rol 1" severity failure;
    assert (b rol -1) = "1101" report "rol -1" severity failure;
    assert (b ror -1) = "0111" report "ror -1" severity failure;
    assert (b ror -2) = "1110" report "ror -2" severity failure;
    assert (b rol 5) = "0111" report "rol 5" severity failure;
    assert (b rol -5) = "1101" report "rol -5" severity failure;
    assert (b ror -6) = "1110" report "ror -6" severity failure;

    -- A width that does not divide the negative count evenly
    assert (c rol -1) = "01011" report "c rol -1" severity failure;
    assert (c ror -1) = "01101" report "c ror -1" severity failure;
    assert (c rol -6) = "01011" report "c rol -6" severity failure;
    assert (c rol 2) = "11010" report "c rol 2" severity failure;

    -- A count only known at run time
    n := -1;
    assert (b rol n) = "1101" report "rol variable -1" severity failure;
    n := -2;
    assert (b ror n) = "1110" report "ror variable -2" severity failure;
    n := 3;
    assert (b ror n) = "0111" report "ror variable 3" severity failure;
    n := -3;
    assert (c ror n) = "10101" report "ror variable -3" severity failure;

    report "PASS";
    std.env.finish;
    wait;
  end process check;
end architecture sim;
