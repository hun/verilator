-- DESCRIPTION: Verilator: the context picks among functions that differ only in their result
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- IEEE 1076-2008 12.5: the expected type decides. The values are GHDL's and NVC's.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture rtl of t is
  type color is (red, green);
  type light is (red, amber);
  type rec is record
    a : integer;
    b : unsigned(7 downto 0);
  end record;

  function f(x : integer) return integer is begin return x + 1; end function;
  function f(x : integer) return unsigned is begin return to_unsigned(x, 8); end function;
  function f(x : integer) return real is begin return real(x) + 0.5; end function;
  function f(x : integer) return boolean is begin return x > 4; end function;
  function f(x : integer) return std_logic_vector is
  begin
    return std_logic_vector(to_unsigned(x * 2, 8));
  end function;
  function f(x : integer) return color is begin return green; end function;
  function f(x : integer) return light is begin return red; end function;

  -- Only one of these is a single return, which the constant folder evaluates itself
  function g(x : integer) return integer is begin return x + 1; end function;
  function g(x : integer) return unsigned is
    variable r : unsigned(7 downto 0);
  begin
    r := to_unsigned(x, 8);
    return r;
  end function;

  alias f_int is f [integer return integer];
  alias f_vec is f [integer return unsigned];

  function h(x : integer) return integer is begin return x + 1; end function;
  function h(x : integer) return real is begin return real(x) + 1.0; end function;

  function "+"(l, r : rec) return rec is begin return (l.a + r.a, l.b); end function;
  function "+"(l, r : rec) return integer is begin return l.a + r.a + 100; end function;

  function takes_vec(a : unsigned) return integer is begin return to_integer(a); end function;
  function defaults(a : integer := f(2); u : unsigned := f(7)) return integer is
  begin
    return a * 1000 + to_integer(u);
  end function;
  function returns_int(x : integer) return integer is begin return f(x); end function;
  function returns_vec(x : integer) return unsigned is begin return f(x); end function;

  constant ci : integer := f(5);
  constant cu : unsigned(7 downto 0) := f(5);
  constant open_vec : unsigned := f(6);
  constant cb : boolean := f(5);
  constant cr : real := f(5);
  constant gi : integer := g(5);
  constant gu : unsigned(7 downto 0) := g(5);
  signal n : integer := 0;
  signal u, u2 : unsigned(7 downto 0);
  signal i, i2 : integer;
  signal v : std_logic_vector(7 downto 0);
  signal b : boolean;
  signal c : color;
  signal l : light;
  signal r, r2 : rec := (4, x"01");
begin
  u2 <= f(n);
  i2 <= f(n) when n > 3 else f(0);

  process
    variable vi : integer := f(3);
    variable vu : unsigned(7 downto 0) := f(3);
  begin
    assert ci = 6 and cu = 5 and open_vec = 6 and cb report "constants" severity failure;
    assert cr > 5.4 and cr < 5.6 report "real constant" severity failure;
    assert gi = 6 and gu = 5 report "folded" severity failure;
    assert vi = 4 and vu = 3 report "variables" severity failure;
    n <= 5;
    wait for 1 ns;
    u <= f(n);
    i <= f(n);
    v <= f(n);
    b <= f(n);
    c <= f(n);
    l <= f(n);
    r <= (f(n), f(n));
    wait for 1 ns;
    assert u = 5 and i = 6 and v = x"0a" and b and c = green and l = red
      report "assignments" severity failure;
    assert r.a = 6 and r.b = 5 report "aggregate" severity failure;
    assert u2 = 5 and i2 = 6 report "concurrent" severity failure;
    -- A condition is a boolean, and so are the operands of a logical operator in it
    if not f(n) then
      assert false report "not" severity failure;
    end if;
    assert f(n) and n = 5 report "and" severity failure;
    -- The other operand, a literal included, or the result picks an operand
    assert h(1) = 2 report "integer operand" severity failure;
    assert h(1) = 2.0 report "real operand" severity failure;
    assert f(n) = c and f(n) /= amber report "enumeration" severity failure;
    u <= f(n) + 1;
    i <= (f(n)) + 1;
    wait for 1 ns;
    assert u = 6 and i = 7 report "result of an operator" severity failure;
    assert v(f(0)) = '1' and v(f(1)) = '0' report "index" severity failure;
    assert to_unsigned(f(n), 8) = 6 and shift_left(r.b, f(0)) = 10 report "ieee" severity failure;
    i <= f(n) * 2 + n;
    u <= f(5) + 1;
    wait for 1 ns;
    assert i = 17 and u = 6 report "nested operators" severity failure;
    -- The signature of an alias leaves nothing to pick
    case f_int(n) is
      when 6 => null;
      when others => assert false report "alias" severity failure;
    end case;
    assert std_logic_vector(f_vec(n)) = x"05" report "converted alias" severity failure;
    assert unsigned'(f(n)) = 5 and integer'(f(n)) = 6 report "qualified" severity failure;
    assert takes_vec(f(n)) = 5 and defaults = 3007 report "formals" severity failure;
    assert returns_int(n) = 6 and returns_vec(n) = 5 report "returns" severity failure;
    r2 <= r + r;
    i <= r + r;
    wait for 1 ns;
    assert r2.a = 12 and i = 112 report "operators" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture;
