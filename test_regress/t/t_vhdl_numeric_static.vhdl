-- DESCRIPTION: Verilator: vectors against integers, integers in real expressions and
-- literals that take their type from where they are used
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The expected values are what GHDL and NVC both give

library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_unsigned.all;

entity slv_unsigned is
end entity slv_unsigned;

architecture sim of slv_unsigned is
  signal u : std_logic_vector(3 downto 0) := "1111";
  signal i : integer := 31;
begin
  process
  begin
    wait for 1 ns;
    -- The integer is truncated to one bit more than the vector
    assert not (u = 31) and not (u < 16) and u = 47 and not (u = i)
      report "std_logic_unsigned" severity failure;
    wait;
  end process;
end architecture sim;

library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_signed.all;

entity slv_signed is
end entity slv_signed;

architecture sim of slv_signed is
  signal u : std_logic_vector(3 downto 0) := "1111";
  signal i : integer := 31;
begin
  process
  begin
    wait for 1 ns;
    assert u = 31 and u < 16 and u = i report "std_logic_signed" severity failure;
    wait;
  end process;
end architecture sim;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std_unsigned.all;

entity slv_numeric is
end entity slv_numeric;

architecture sim of slv_numeric is
  signal u : std_logic_vector(3 downto 0) := "1111";
  signal i : integer := 31;
begin
  process
  begin
    wait for 1 ns;
    assert not (u = 31) and u < 16 and not (u = i) and u < i
      report "numeric_std_unsigned compare" severity failure;
    assert u / 17 = "0000" and u mod 16 = "1111" and u rem 20 = "1111"
      report "numeric_std_unsigned divide" severity failure;
    wait;
  end process;
end architecture sim;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.math_real.all;

entity t is
end entity t;

architecture sim of t is
  constant C_U : unsigned(3 downto 0) := "1111";
  constant C_EQ : boolean := C_U = 31;
  constant C_LT : boolean := C_U < 16;
  constant C_WIDE : signed(7 downto 0) := "10000101";
  constant C_NARROW : signed(3 downto 0) := resize(C_WIDE, 4);

  constant CLK : integer := 100_000_000;
  constant BAUD : integer := 115200;
  constant R_DIV : real := real(CLK / BAUD);
  constant R_LOG : integer := integer(ceil(log2(real(9 / 2))));
  constant R_REM : real := real((-7) rem 2) * 2.0;
  constant R_MOD : real := real((-7) mod 2) * 2.0;
  constant R_NEG : real := -real(abs (-7 / 2));
  constant R_CONV : real := real(integer(2.6) / 2);
  constant R_MIXED : real := 7.0 / 2.0;
  function half(a : integer) return real is
  begin
    return real(a / 2);
  end function;
  constant R_CALL : real := half(9);

  constant T_STEP : time := 7 ns;
  constant R_PHYS : real := real(T_STEP / 2 ns) + real(10 ns / 3 ns);

  constant C_QUAL : std_logic_vector := std_logic_vector'("0111");

  function len(x : std_logic_vector) return integer is
  begin
    return x'length;
  end function;
  function value(x : unsigned) return integer is
  begin
    return to_integer(x);
  end function;
  function left_of(x : std_logic_vector) return integer is
  begin
    return x'left;
  end function;
  function negative(x : signed) return integer is
  begin
    return to_integer(x);
  end function;
  function slen(x : string) return integer is
  begin
    return x'length;
  end function;
  function cat(x : string) return string is
  begin
    return x & "!";
  end function;

  -- A subtype narrower than integer, to print as a signed value
  subtype small is integer range 0 to 15;
  constant C_SMALL : small := 15;
  constant C_NEG : integer := -3;

  signal b : std_logic := '1';
  signal v : signed(3 downto 0) := "0111";
  signal x : unsigned(3 downto 0) := "1111";
begin
  slv_unsigned_i : entity work.slv_unsigned;
  slv_signed_i : entity work.slv_signed;
  slv_numeric_i : entity work.slv_numeric;

  process
    variable n : integer;
  begin
    wait for 2 ns;
    assert not C_EQ and C_LT report "constant compare" severity failure;
    assert C_NARROW = "1101" report "constant resize" severity failure;
    assert R_DIV = 868.0 report "R_DIV" severity failure;
    assert R_LOG = 2 report "R_LOG" severity failure;
    assert R_REM = -2.0 and R_MOD = 2.0 report "R_REM, R_MOD" severity failure;
    assert R_NEG = -3.0 and R_CONV = 1.0 report "R_NEG, R_CONV" severity failure;
    assert R_MIXED = 3.5 and R_CALL = 4.0 report "R_MIXED, R_CALL" severity failure;
    assert R_PHYS = 6.0 report "R_PHYS" severity failure;
    assert left_of(std_logic_vector'("0111")) = 0 report "qualified actual" severity failure;
    assert C_QUAL'left = 0 and C_QUAL'right = 3 and C_QUAL(0) = '0'
      report "qualified literal bounds" severity failure;
    n := value("0101");
    assert n = 5 and negative("1101") = -3 report "literal actual" severity failure;
    n := slen("01" & "1");
    assert n = 3 and slen("0001") = 4 report "string actual" severity failure;
    report "len " & integer'image(len("0001")) & " " & integer'image(len("01" & b));
    report integer'image(len(std_logic_vector'("0111")));
    report "val " & integer'image(value("0101")) & " " & integer'image(negative("1101"));
    report "str " & integer'image(slen("01" & "1")) & " " & cat("01" & "10");
    -- The ordering matching operators truncate the integer, as ?= does
    assert (x ?< 17) = '0' and (x ?> 17) = '1' and (17 ?> x) = '0'
      report "matching unsigned" severity failure;
    assert (v ?< 9) = '0' and (v ?<= -9) = '1' and (v ?>= 23) = '1'
      report "matching signed" severity failure;
    assert minimum(x, 20) = "0100" and minimum(20, x) = "0100" and maximum(20, x) = "1111"
      report "minimum, maximum unsigned" severity failure;
    assert minimum(v, 9) = "1001" and maximum(-9, v) = "0111"
      report "minimum, maximum signed" severity failure;
    assert to_integer(minimum(20, x)) = 4 report "minimum as a value" severity failure;
    assert to_string(C_NEG) = "-3" and to_string(0 - 7) = "-7" and to_string(C_SMALL) = "15"
      report "to_string" severity failure;
    report "neg " & to_string(C_NEG) & " " & to_string(negative("1101")) & " "
      & integer'image(C_NEG);
    -- A bit string is a string of its digits, as written
    assert cat(x"A") = "1010!" and cat(b"0LHz") = "0LHz!" and cat(x"Z-") = "ZZZZ----!"
      and cat(6x"a") = "001010!" and slen(o"7") = 3
      report "bit string actual" severity failure;
    report "hex " & x"C" & " " & cat(x"a-X");
    report "done";
    wait;
  end process;
end architecture sim;
