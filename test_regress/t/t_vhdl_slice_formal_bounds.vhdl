-- DESCRIPTION: Verilator: bounds of a formal whose actual is a run-time slice
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture rtl of t is
  type ivec is array (natural range <>) of integer;
  type ints is array (2 to 4) of integer;
  constant E1 : ints := (101, 10102, 101);
  constant E2 : ints := (404, 21, 401);
  constant E3 : ints := (4242, 5353, 6464);
  constant E4 : ints := (33324242, 44435353, 55546464);
  constant E5 : ints := (10000, -1, 10000);
  constant E6 : ints := (21, 404, 423);
  constant E7 : ints := (4224, 5335, 6446);
  constant E8 : ints := (32234224, 43345335, 54456446);
  constant E9 : ints := (60709, 70708, 80707);
  constant E10 : ints := (2150, 2577, 3002);
  constant E11 : ints := (4242, 5353, 6464);
  constant E12 : ints := (39324242, 50435353, 61546464);
  constant E13 : ints := (70604, 60605, 50606);
  constant E14 : ints := (2577, 2150, 1725);
  constant E15 : ints := (4224, 5335, 6446);
  constant E16 : ints := (38234224, 49345335, 60456446);

  signal i : integer := 2;
  signal bu : std_logic_vector(0 to 7) := "01101001";
  signal bd : std_logic_vector(7 downto 0) := "01101001";
  signal wu : ivec(0 to 7) := (3, 4, 5, 6, 7, 8, 9, 10);
  signal wd : ivec(7 downto 0) := (3, 4, 5, 6, 7, 8, 9, 10);
  signal text : string(1 to 8) := "abcdefgh";
  signal conc : integer;

  function val(x : std_logic) return integer is
  begin
    if x = '1' then
      return 1;
    end if;
    return 0;
  end function;

  function val(x : integer) return integer is
  begin
    return x;
  end function;

  -- std_logic_vector, ascending
  function fixed_bu(s : std_logic_vector; k : integer) return integer is
    constant C : integer := 4;
    variable r : integer := 0;
  begin
    r := val(s(4)) + 100 * val(s(C)) + 10000 * val(s(k));
    r := r + val(s(2 + 2)) - val(s(s'low));
    return r;
  end function;

  function relative_bu(s : std_logic_vector) return integer is
    alias a : std_logic_vector(0 to s'length - 1) is s;
    variable c : std_logic_vector(s'range) := s;
    variable r : integer := 0;
  begin
    assert s'length = 3 and s'high - s'low = 2 severity failure;
    assert val(a(1)) = val(s(s'low + 1)) severity failure;
    for q in s'range loop
      r := 20 * r + val(s(q));
      if q = 4 then
        assert val(s(q)) = val(s(4)) and val(c(4)) = val(s(4)) severity failure;
        c(q) := c(s'low);
      end if;
    end loop;
    for q in 0 to s'length - 1 loop
      r := r + val(s(s'low + q));
    end loop;
    return r + val(c(s'high));
  end function;

  function bounds_bu(s : std_logic_vector) return integer is
  begin
    return s'left + 10 * s'right + 100 * s'low + 1000 * s'high;
  end function;

  function nested_bu(s : std_logic_vector) return integer is
  begin
    return bounds_bu(s) + 10000 * bounds_bu(s(s'low to s'high - 1))
           + 100000000 * val(s(4 to 4)(4)) / 100;
  end function;

  -- std_logic_vector, descending
  function fixed_bd(s : std_logic_vector; k : integer) return integer is
    constant C : integer := 4;
    variable r : integer := 0;
  begin
    r := val(s(4)) + 100 * val(s(C)) + 10000 * val(s(k));
    r := r + val(s(2 + 2)) - val(s(s'low));
    return r;
  end function;

  function relative_bd(s : std_logic_vector) return integer is
    alias a : std_logic_vector(s'length - 1 downto 0) is s;
    variable c : std_logic_vector(s'range) := s;
    variable r : integer := 0;
  begin
    assert s'length = 3 and s'high - s'low = 2 severity failure;
    assert val(a(1)) = val(s(s'low + 1)) severity failure;
    for q in s'range loop
      r := 20 * r + val(s(q));
      if q = 4 then
        assert val(s(q)) = val(s(4)) and val(c(4)) = val(s(4)) severity failure;
        c(q) := c(s'low);
      end if;
    end loop;
    for q in 0 to s'length - 1 loop
      r := r + val(s(s'low + q));
    end loop;
    return r + val(c(s'high));
  end function;

  function bounds_bd(s : std_logic_vector) return integer is
  begin
    return s'left + 10 * s'right + 100 * s'low + 1000 * s'high;
  end function;

  function nested_bd(s : std_logic_vector) return integer is
  begin
    return bounds_bd(s) + 10000 * bounds_bd(s(s'high - 1 downto s'low))
           + 100000000 * val(s(4 downto 4)(4)) / 100;
  end function;

  -- ivec, ascending
  function fixed_wu(s : ivec; k : integer) return integer is
    constant C : integer := 4;
    variable r : integer := 0;
  begin
    r := val(s(4)) + 100 * val(s(C)) + 10000 * val(s(k));
    r := r + val(s(2 + 2)) - val(s(s'low));
    return r;
  end function;

  function relative_wu(s : ivec) return integer is
    alias a : ivec(0 to s'length - 1) is s;
    variable c : ivec(s'range) := s;
    variable r : integer := 0;
  begin
    assert s'length = 3 and s'high - s'low = 2 severity failure;
    assert val(a(1)) = val(s(s'low + 1)) severity failure;
    for q in s'range loop
      r := 20 * r + val(s(q));
      if q = 4 then
        assert val(s(q)) = val(s(4)) and val(c(4)) = val(s(4)) severity failure;
        c(q) := c(s'low);
      end if;
    end loop;
    for q in 0 to s'length - 1 loop
      r := r + val(s(s'low + q));
    end loop;
    return r + val(c(s'high));
  end function;

  function bounds_wu(s : ivec) return integer is
  begin
    return s'left + 10 * s'right + 100 * s'low + 1000 * s'high;
  end function;

  function nested_wu(s : ivec) return integer is
  begin
    return bounds_wu(s) + 10000 * bounds_wu(s(s'low to s'high - 1))
           + 100000000 * val(s(4 to 4)(4)) / 100;
  end function;

  -- ivec, descending
  function fixed_wd(s : ivec; k : integer) return integer is
    constant C : integer := 4;
    variable r : integer := 0;
  begin
    r := val(s(4)) + 100 * val(s(C)) + 10000 * val(s(k));
    r := r + val(s(2 + 2)) - val(s(s'low));
    return r;
  end function;

  function relative_wd(s : ivec) return integer is
    alias a : ivec(s'length - 1 downto 0) is s;
    variable c : ivec(s'range) := s;
    variable r : integer := 0;
  begin
    assert s'length = 3 and s'high - s'low = 2 severity failure;
    assert val(a(1)) = val(s(s'low + 1)) severity failure;
    for q in s'range loop
      r := 20 * r + val(s(q));
      if q = 4 then
        assert val(s(q)) = val(s(4)) and val(c(4)) = val(s(4)) severity failure;
        c(q) := c(s'low);
      end if;
    end loop;
    for q in 0 to s'length - 1 loop
      r := r + val(s(s'low + q));
    end loop;
    return r + val(c(s'high));
  end function;

  function bounds_wd(s : ivec) return integer is
  begin
    return s'left + 10 * s'right + 100 * s'low + 1000 * s'high;
  end function;

  function nested_wd(s : ivec) return integer is
  begin
    return bounds_wd(s) + 10000 * bounds_wd(s(s'high - 1 downto s'low))
           + 100000000 * val(s(4 downto 4)(4)) / 100;
  end function;

  -- The actual is a conversion, a string, and a formal with bounds of its own
  function of_unsigned(s : unsigned) return integer is
  begin
    return val(s(4)) + 10 * s'low;
  end function;

  function of_string(s : string) return string is
  begin
    return s(4) & s(s'left) & s(s'right);
  end function;

  function constrained(s : ivec(0 to 2)) return integer is
  begin
    return s(0) + 100 * s(1) + 10000 * s'right;
  end function;

  function same(s : ivec) return ivec is
  begin
    return s;
  end function;

  -- An assertion makes the body run as statements
  function first(s : std_logic_vector) return integer is
  begin
    assert s'length = 3 report "length" severity failure;
    for q in s'range loop
      if s(q) = '1' then
        return q;
      end if;
    end loop;
    return -1;
  end function;

  procedure take(s : in std_logic_vector; w : inout ivec; r : out integer) is
    constant C : integer := 4;
    variable q : integer := w'left;
  begin
    r := val(s(C)) + 10 * s'left;
    w(C) := 77;
    w(q) := w(q) + 1;
  end procedure;

  procedure check(value, expected : integer) is
  begin
    assert value = expected
      report integer'image(value) & " is not " & integer'image(expected) severity failure;
  end procedure;
begin
  conc <= fixed_bu(bu(i to i + 2), i + 1) when i >= 2 and i <= 4 else 0;

  process
    variable k, r : integer;
    variable v : ivec(0 to 7);
  begin
    for step in 2 to 4 loop
      i <= step;
      k := step + 1;
      wait for 1 ns;
      check(fixed_bu(bu(i to i + 2), k), E1(i));
      check(relative_bu(bu(i to i + 2)), E2(i));
      check(bounds_bu(bu(i to i + 2)), E3(i));
      check(nested_bu(bu(i to i + 2)), E4(i));
      check(fixed_bd(bd(i + 2 downto i), k), E5(i));
      check(relative_bd(bd(i + 2 downto i)), E6(i));
      check(bounds_bd(bd(i + 2 downto i)), E7(i));
      check(nested_bd(bd(i + 2 downto i)), E8(i));
      check(fixed_wu(wu(i to i + 2), k), E9(i));
      check(relative_wu(wu(i to i + 2)), E10(i));
      check(bounds_wu(wu(i to i + 2)), E11(i));
      check(nested_wu(wu(i to i + 2)), E12(i));
      check(fixed_wd(wd(i + 2 downto i), k), E13(i));
      check(relative_wd(wd(i + 2 downto i)), E14(i));
      check(bounds_wd(wd(i + 2 downto i)), E15(i));
      check(nested_wd(wd(i + 2 downto i)), E16(i));
      check(conc, E1(i));
      check(of_unsigned(unsigned(bd(i + 2 downto i))), val(bd(4)) + 10 * i);
      assert of_string(text(i to i + 2)) = "d" & text(i to i) & text(i + 2 to i + 2)
        severity failure;
      check(constrained(wu(i to i + 2)), wu(i) + 100 * wu(i + 1) + 20000);
      check(same(wu(i to i + 2))(4), 7);
      check(relative_wu(same(wu(i to i + 2))), relative_wu(wu(i to i + 2)));
      v := wu;
      take(bd(i + 2 downto i), v(i to i + 2), r);
      check(r, val(bd(4)) + 10 * (i + 2));
      for q in v'range loop
        if q = i then
          assert v(q) = wu(q) + 1 or (q = 4 and v(q) = 78) severity failure;
        elsif q = 4 then
          check(v(q), 77);
        else
          check(v(q), wu(q));
        end if;
      end loop;
    end loop;
    i <= 1;
    wait for 1 ns;
    check(first(bu(i to i + 2)), 1);
    check(first(bd(i + 2 downto i)), 3);
    i <= 5;
    wait for 1 ns;
    check(first(bu(i to i + 2)), 7);
    check(first(bd(i + 2 downto i)), 6);
    report "done";
    std.env.finish;
  end process;
end architecture;
