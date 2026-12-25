-- DESCRIPTION: Verilator: the formals of a VHDL subprogram are read in its declaration
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The type marks and defaults of the formals are written where the subprogram is declared.
-- The caller may give those names another meaning, or see none at all: poc's configuration
-- takes a default from a package its users never name.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package hidden_defaults is
  subtype text4 is string(1 to 4);
  constant nul_char : character;
  constant empty : text4;
  constant unbounded : string;
end package hidden_defaults;

package body hidden_defaults is
  constant nul_char : character := '~';
  constant empty : text4 := (others => nul_char);
  constant unbounded : string := (1 to 6 => '~');
end package body hidden_defaults;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.hidden_defaults.all;

package config is
  type e is (e0, e1, e2);
  type t is array (natural range <>) of integer;
  constant d : integer := 5;
  function text_length (s : string := empty) return integer;
  function text_unbounded (s : string := unbounded) return integer;
  function default_integer (a : integer := d) return integer;
  function default_literal (a : e := e2) return integer;
  function sum (a : t) return integer;
  function filled (a : integer) return t;
  constant own_default : integer;
end package config;

package body config is
  function text_length (s : string := empty) return integer is
  begin
    if s = empty then
      return s'length + 100;
    end if;
    return s'length;
  end function text_length;

  function text_unbounded (s : string := unbounded) return integer is
  begin
    return s'length;
  end function text_unbounded;

  function default_integer (a : integer := d) return integer is
  begin
    return a + 1;
  end function default_integer;

  function default_literal (a : e := e2) return integer is
  begin
    return e'pos(a);
  end function default_literal;

  function sum (a : t) return integer is
    variable s : integer := 0;
  begin
    for i in a'range loop
      s := s + a(i);
    end loop;
    return s;
  end function sum;

  function filled (a : integer) return t is
    variable v : t(0 to 1) := (4, 5);
  begin
    v(1) := a;
    return v;
  end function filled;

  constant own_default : integer := text_length;
end package body config;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.config.all;

entity top is
end entity top;

architecture sim of top is
  constant empty : string := "qq";
  constant d : integer := 50;
  type e is (e2, e9);
  type t is (t0, t1);
  constant c_text : integer := text_length;
  constant c_integer : integer := default_integer;
  signal v : work.config.t(0 to 1) := (4, 5);
  signal two : integer := 2;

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
    check("constant text", c_text, 104);
    check("constant integer", c_integer, 6);
    check("constant of the package", own_default, 104);
    check("text", text_length, 104);
    check("text given", text_length("abc"), 3);
    check("text unbounded", text_unbounded, 6);
    check("integer", default_integer, 6);
    check("integer given", default_integer(two), 3);
    check("literal", default_literal, 2);
    check("literal given", default_literal(work.config.e1), 1);
    check("array", sum(v), 9);
    check("array aggregate", sum((1, 2, 3)), 6);
    check("array result", sum(filled(two)), 6);
    check("own names", d + empty'length + e'pos(e2) + t'pos(t1), 53);
    report "scopes done";
    wait;
  end process;
end architecture sim;
