-- DESCRIPTION: Verilator: a VHDL character literal actual picks the character-like overload
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A character literal is an overloaded enumeration literal: its type is resolved like a
-- call, so an actual that is one takes only a character-like formal (IEEE 1076-2008
-- 9.3.2, 5.2.2.1, 12.5). Of the four g declarations only the std_logic one is character-
-- like, so every call below reaches it and negates the bit. The values are GHDL's.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is end entity;

architecture sim of t is
  function g(x : unsigned(7 downto 0)) return unsigned is begin return x + 1; end function;
  function g(x : signed(7 downto 0)) return signed is begin return x - 1; end function;
  function g(x : integer) return integer is begin return x + 2; end function;
  function g(x : std_logic) return std_logic is begin return not x; end function;
begin
  process
    variable l : std_logic;
  begin
    wait for 1 ns;
    -- One call of the std_logic body negates the bit
    l := g('1');
    assert l = '0' report "character literal actual" severity failure;
    -- The outer actual is also a character literal, so it negates again: not not '1'
    l := g(g('1'));
    assert l = '1' report "nested character literal actual" severity failure;
    -- Inside a comparison the call is an expression of its own
    assert g(g('1')) = '1' report "nested character literal comparison" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture sim;
