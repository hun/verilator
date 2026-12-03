-- DESCRIPTION: Verilator: nested calls of an overloaded function resolve each call on its own
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A call's overload is fixed by its own actuals (IEEE 1076-2008 12.5). A type conversion
-- gives its operand no expected type (IEEE 1076-2008 9.3.6), and a qualified expression
-- states its operand's type rather than taking one from its context (IEEE 1076-2008
-- 9.3.5), so neither the conversion's target nor the qualification may pick the overload
-- of the call inside. The three numeric g bodies return values no other body produces.
-- The values are GHDL's.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is end entity;

architecture sim of t is
  function g(x : unsigned(7 downto 0)) return unsigned is begin return x + 1; end function;
  function g(x : signed(7 downto 0)) return signed is begin return x - 1; end function;
  function g(x : integer) return integer is begin return x + 2; end function;
begin
  process
    variable u : unsigned(7 downto 0);
    variable s : signed(7 downto 0);
    variable i : integer;
  begin
    wait for 1 ns;
    -- The inner call's actual is unsigned, so it adds one; the conversion makes the outer
    -- actual signed, so the outer call subtracts one: 11, then 10
    s := g(signed(g(to_unsigned(10, 8))));
    assert to_integer(s) = 10 report "conversion of nested calls" severity failure;
    -- The qualification states the call's result type; the call still adds one
    u := unsigned'(g(to_unsigned(10, 8)));
    assert to_integer(u) = 11 report "qualified call" severity failure;
    -- The inner call adds one, the qualified result feeds the outer call, which adds one
    u := g(unsigned'(g(to_unsigned(10, 8))));
    assert to_integer(u) = 12 report "qualified nested call" severity failure;
    -- The qualified unsigned operand inside the conversion still adds one twice
    s := g(signed(g(unsigned'(to_unsigned(10, 8)))));
    assert to_integer(s) = 10 report "conversion of qualified nested calls" severity failure;
    -- The integer body adds two at each level
    i := g(g(1));
    assert i = 5 report "nested integer" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture sim;
