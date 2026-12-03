-- DESCRIPTION: Verilator: nested calls of an overloaded function pick the right overload
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- Each call's actual fixes its overload: an unsigned, a signed, or an integer operand
-- reaches one of the three g bodies, which add 1, subtract 1, and add 2. Every level is
-- bound to the body its actual asks for, so one level picking the wrong candidate
-- changes the value. The values are GHDL's.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity t;

architecture sim of t is
  function g(x : unsigned(7 downto 0)) return unsigned is
  begin
    return x + 1;
  end function;

  function g(x : signed(7 downto 0)) return signed is
  begin
    return x - 1;
  end function;

  function g(x : integer) return integer is
  begin
    return x + 2;
  end function;
begin
  process
    variable u : unsigned(7 downto 0);
    variable s : signed(7 downto 0);
    variable i : integer;
  begin
    wait for 1 ns;
    -- Nested unsigned calls stay unsigned: +1 each time
    u := g(g(to_unsigned(10, 8)));
    assert to_integer(u) = 12 report "unsigned depth 2" severity failure;
    u := g(g(g(to_unsigned(10, 8))));
    assert to_integer(u) = 13 report "unsigned depth 3" severity failure;
    -- A signed actual picks the signed body, which subtracts one
    s := g(signed(to_signed(10, 8)));
    assert to_integer(s) = 9 report "signed depth 2" severity failure;
    -- The integer body adds two at every level
    i := g(g(g(10 + 0)));
    assert i = 16 report "integer depth 3" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture sim;
