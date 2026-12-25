-- DESCRIPTION: Verilator: a user-defined operator that uses the predefined one of its symbol
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The base types of the operands tell the two apart (IEEE 1076-2008 12.5). The values are
-- GHDL's and NVC's.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture rtl of t is
  function "+"(a : std_logic_vector; b : integer) return std_logic_vector is
  begin
    return std_logic_vector(unsigned(a) + b + 1);
  end function;
  function "+"(b : integer; a : std_logic_vector) return std_logic_vector is
  begin
    return std_logic_vector(1 + b + unsigned(a) + 1);
  end function;
  function "-"(a : std_logic_vector; b : integer) return std_logic_vector is
  begin
    return std_logic_vector(signed(a) - b - 1);
  end function;
  function "*"(a : std_logic_vector; b : integer) return std_logic_vector is
  begin
    return std_logic_vector(resize(unsigned(a) * b * 2, 8));
  end function;
  -- Neither of these hides the predefined operator, whose result is a boolean
  function "="(l, r : bit_vector) return bit is
  begin
    if l = r then
      return '0';
    end if;
    return '1';
  end function;
  function "/="(l, r : bit_vector) return bit is
  begin
    if l /= r then
      return '0';
    end if;
    return '1';
  end function;

  signal a : std_logic_vector(7 downto 0) := x"0F";
  function "xor"(l, r : std_logic_vector) return std_logic_vector is
  begin
    return std_logic_vector(unsigned(l) + unsigned(r) + 1);
  end function;

  signal i : integer := 3;
  signal p, q : bit_vector(3 downto 0) := "1010";
  signal as_bit, zero : bit;
  signal as_bool : boolean;
begin
  process
    variable r : std_logic_vector(7 downto 0);
  begin
    wait for 1 ns;
    r := a + 1;
    assert r = x"11" report "+" severity failure;
    r := 1 + a;
    assert r = x"12" report "+ with the integer first" severity failure;
    r := a - 1;
    assert r = x"0D" report "-" severity failure;
    r := a * 2;
    assert r = x"3C" report "*" severity failure;
    r := a xor x"0F";
    assert r = x"1F" report "xor of a literal" severity failure;
    -- A binary "-" leaves the unary one alone
    assert -i = -3 report "unary -" severity failure;
    as_bit <= p = q;
    as_bool <= p = q;
    wait for 1 ns;
    assert as_bit = '0' and as_bool report "=" severity failure;
    as_bit <= (p /= q) or zero;
    wait for 1 ns;
    assert as_bit = '1' report "/=" severity failure;
    assert p = q and as_bit = '1' report "operand of and" severity failure;
    assert not (p /= q) report "operand of not" severity failure;
    if p = q then
      report "*-* All Finished *-*";
    end if;
    std.env.finish;
    wait;
  end process;
end architecture;
