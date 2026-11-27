-- DESCRIPTION: Verilator: a null string literal as an unconstrained actual
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A null string literal has no elements: its length is zero and its bounds are
-- the index subtype's left and the value before it (IEEE 1076-2008 9.3.2,
-- 5.2.1). A formal of an unconstrained vector type takes those bounds, so a
-- zero-length literal is `0 downto -1`, not the two-element `-1 to 0`.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity t;

architecture sim of t is
  procedure check_u(constant value : unsigned) is
  begin
    assert value'length = 0 report "null unsigned length" severity failure;
    assert value'left = 0 report "null unsigned left" severity failure;
    assert value'right = -1 report "null unsigned right" severity failure;
  end procedure check_u;

  procedure check_slv(constant value : std_logic_vector) is
  begin
    assert value'length = 0 report "null std_logic_vector length" severity failure;
    assert value'left = 0 report "null std_logic_vector left" severity failure;
    assert value'right = -1 report "null std_logic_vector right" severity failure;
  end procedure check_slv;

  procedure check_bv(constant value : bit_vector) is
  begin
    assert value'length = 0 report "null bit_vector length" severity failure;
    assert value'left = 0 report "null bit_vector left" severity failure;
  end procedure check_bv;

  procedure check_str(constant value : string) is
  begin
    assert value'length = 0 report "null string length" severity failure;
    assert value'left = 1 report "null string left" severity failure;
    assert value'right = 0 report "null string right" severity failure;
  end procedure check_str;

  procedure check_one(constant value : unsigned) is
  begin
    assert value'length = 1 report "one-element unsigned length" severity failure;
    assert value'left = 0 report "one-element unsigned left" severity failure;
    assert value'right = 0 report "one-element unsigned right" severity failure;
  end procedure check_one;

  -- A constant of a declared unconstrained type takes the same bounds
  constant null_u : unsigned := unsigned'("");
  constant null_s : string := "";
begin
  process
  begin
    wait for 1 ns;
    check_u(unsigned'(""));
    check_slv(std_logic_vector'(""));
    check_bv(bit_vector'(""));
    check_str(string'(""));
    check_str("");
    assert null_u'length = 0 report "null unsigned constant length" severity failure;
    assert null_u'right = -1 report "null unsigned constant right" severity failure;
    assert null_s'length = 0 report "null string constant length" severity failure;
    check_one(unsigned'("1"));
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture sim;
