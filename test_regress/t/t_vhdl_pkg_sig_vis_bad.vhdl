-- DESCRIPTION: Verilator: VHDL a subprogram signature must see the type marks it names
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The formal parameters and the return type of a subprogram are declared in the
-- declarative region of the design unit, so a type of a standard package must be made
-- visible by a use clause of that unit (IEEE 1076-2008 12.4). GHDL and NVC reject each
-- of these.

package p is
  function f(v : unsigned) return unsigned;
  function g(i : integer) return std_logic_vector;
  procedure h(x : signed; y : out signed);
end package;

entity t is
  port (o : out bit);
end entity t;

architecture rtl of t is
begin
  o <= '0';
end architecture rtl;
