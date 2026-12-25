-- DESCRIPTION: Verilator: a VHDL formal hides a constant of its name
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The value of a formal may be known at run time only, where a constant of its name around the
-- subprogram would fold.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package p is
  function above (k : integer) return integer;
  function converted (k : integer) return integer;
  function summed (k : integer) return integer;
  function chosen (k : integer) return integer;
  function doubled (r : real) return integer;
  function named (nm : string) return integer;
end package p;

package body p is
  constant k : integer := 2;
  constant r : real := 9.0;
  constant nm : string := "abcdef";

  function above (k : integer) return integer is
  begin
    if k > 3 then
      return 1;
    end if;
    return 0;
  end function above;

  function converted (k : integer) return integer is
  begin
    return to_integer(to_unsigned(k, 8)) + integer(k);
  end function converted;

  function summed (k : integer) return integer is
    variable s : integer := 0;
  begin
    for i in 1 to k loop
      s := s + i;
    end loop;
    return s;
  end function summed;

  function chosen (k : integer) return integer is
  begin
    case k is
      when 2 => return 22;
      when 5 => return 55;
      when others => return 99;
    end case;
  end function chosen;

  function doubled (r : real) return integer is
  begin
    return integer(r * 2.0);
  end function doubled;

  function named (nm : string) return integer is
  begin
    if nm = "abcdef" then
      return 1;
    end if;
    return nm'length;
  end function named;
end package body p;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.p.all;

entity top is
end entity top;

architecture sim of top is
  type e is (e0, e1, e2);
  constant k : integer := 100;
  constant y : e := e2;
  constant v : std_logic_vector(3 downto 0) := "1111";
  signal five : integer := 5;
  signal x : e := e1;
  signal s : std_logic_vector(3 downto 0) := "0010";

  function position (y : e) return integer is
  begin
    return e'pos(y);
  end function position;

  function vector_value (v : std_logic_vector) return integer is
  begin
    return to_integer(unsigned(v)) + v'length * 100;
  end function vector_value;

  -- The formal or local of the enclosing body, in a width that must fold
  function outer_formal (k : integer) return integer is
    function inner (a : integer) return integer is
    begin
      return a * k;
    end function inner;
    variable w : std_logic_vector(inner(2) - 1 downto 0);
  begin
    return w'length;
  end function outer_formal;

  function outer_local (x : integer) return integer is
    constant k : integer := x + 1;
    function inner (a : integer) return integer is
    begin
      return a * k;
    end function inner;
    variable w : std_logic_vector(inner(2) - 1 downto 0);
  begin
    return w'length;
  end function outer_local;

  constant c_above : integer := above(5);
  constant c_named : integer := named("xy");
  constant c_formal : integer := outer_formal(3);
  constant c_local : integer := outer_local(3);

  procedure check (what : in string; got, want : in integer) is
  begin
    assert got = want
      report what & ": got " & integer'image(got) & ", want " & integer'image(want)
      severity failure;
  end procedure check;
begin
  process
  begin
    wait for 1 ns;
    check("above", above(five), 1);
    check("above static", c_above, 1);
    check("converted", converted(five), 10);
    check("converted static", converted(5), 10);
    check("summed", summed(five), 15);
    check("summed static", summed(5), 15);
    check("chosen", chosen(five), 55);
    check("chosen static", chosen(5), 55);
    check("doubled", doubled(3.0), 6);
    check("named", named("xy"), 2);
    check("named static", c_named, 2);
    check("position", position(x), 1);
    check("position static", position(e0), 0);
    check("vector", vector_value(s), 402);
    check("vector static", vector_value("01"), 201);
    check("formal in a width", outer_formal(4), 8);
    check("formal in a width static", c_formal, 6);
    check("local in a width", c_local, 8);
    check("own names", k + e'pos(y) + v'length, 106);
    report "scopes done";
    wait;
  end process;
end architecture sim;
