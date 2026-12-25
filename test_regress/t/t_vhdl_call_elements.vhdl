-- DESCRIPTION: Verilator: VHDL elements of a function result that is a nested array
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package p is
  type row_t is array(1 to 3) of integer;
  type mat_t is array(1 to 2) of row_t;
  type cube_t is array(0 to 1) of mat_t;
  type rows_t is array(natural range <>) of row_t;
  type bytes_t is array(0 to 2) of std_logic_vector(7 downto 0);
  type banks_t is array(0 to 1) of bytes_t;
  type rec_t is record
    a : integer;
    m : mat_t;
  end record;
  type recs_t is array(0 to 1) of rec_t;
  -- Element (i)(j) is k * 100 + i * 10 + j
  function mat(k : integer) return mat_t;
end package;

package body p is
  function mat(k : integer) return mat_t is
    variable r : mat_t;
  begin
    for i in 1 to 2 loop
      for j in 1 to 3 loop
        r(i)(j) := k * 100 + i * 10 + j;
      end loop;
    end loop;
    return r;
  end function;
end package body;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.p.all;

entity t is
end entity;

architecture sim of t is
  function cube(k : integer) return cube_t is
  begin
    return (mat(k), mat(k + 1));
  end function;

  function rows(n, k : integer) return rows_t is
    variable r : rows_t(0 to n - 1);
  begin
    for i in r'range loop
      r(i) := (k + i, (k + i) * 10, (k + i) * 100);
    end loop;
    return r;
  end function;

  -- Element (i)(j) is k * 16 + i * 4 + j
  function banks(k : integer) return banks_t is
    variable r : banks_t;
  begin
    for i in 0 to 1 loop
      for j in 0 to 2 loop
        r(i)(j) := std_logic_vector(to_unsigned(k * 16 + i * 4 + j, 8));
      end loop;
    end loop;
    return r;
  end function;

  function rec(k : integer) return rec_t is
  begin
    return (a => k, m => mat(k));
  end function;

  function recs(k : integer) return recs_t is
  begin
    return (rec(k), rec(k + 5));
  end function;

  function text(k : integer) return string is
  begin
    if k = 1 then
      return "abcd";
    end if;
    return "wxyz";
  end function;

  -- An element read in a function body
  function sum(k : integer) return integer is
    variable r : integer := 0;
  begin
    for i in 1 to 2 loop
      for j in 1 to 3 loop
        r := r + mat(k)(i)(j);
      end loop;
    end loop;
    return r;
  end function;

  constant FOLDED : integer := mat(2)(1)(3);
  signal k, i : integer := 1;
  signal driven : integer;
begin
  driven <= cube(k)(i)(2)(3);

  process
    variable row : row_t;
  begin
    for n in 1 to 2 loop
      k <= n;
      i <= 1;
      wait for 1 ns;
      assert mat(k)(2)(3) = n * 100 + 23 report "mat" severity failure;
      assert mat(k)(i)(i + 1) = n * 100 + 12 report "mat dynamic" severity failure;
      assert mat(k)(1)(2) + mat(2)(2)(1) = n * 100 + 333 - 100 report "sum" severity failure;
      assert work.p.mat(k)(2)(1) = n * 100 + 21 report "expanded name" severity failure;
      assert cube(k)(1)(2)(3) = n * 100 + 123 report "cube" severity failure;
      assert driven = n * 100 + 123 report "driven" severity failure;
      assert rows(3, k)(2)(3) = (n + 2) * 100 report "unconstrained" severity failure;
      assert unsigned(banks(k)(1)(2)) = n * 16 + 6 report "vector" severity failure;
      assert banks(k)(1)(2)(2) = '1' and banks(k)(1)(2)(0) = '0' report "bit" severity failure;
      assert banks(k)(1)(i + 1)(3 downto 1) = "011" report "slice" severity failure;
      assert rec(k).m(1)(3) = n * 100 + 13 report "record" severity failure;
      assert recs(k)(1).a = n + 5 report "record element" severity failure;
      assert recs(k)(i).m(2)(i) = (n + 5) * 100 + 21 report "array in record" severity failure;
      row := mat(k)(2);
      assert row = (n * 100 + 21, n * 100 + 22, n * 100 + 23) report "row" severity failure;
      assert sum(k) = n * 600 + 102 report integer'image(sum(k)) severity failure;
    end loop;
    assert text(1)(2) = 'b' and text(k)(i + 2) = 'y' report "string" severity failure;
    assert FOLDED = 213 report "constant" severity failure;
    std.env.finish;
    wait;
  end process;
end architecture;
