-- DESCRIPTION: Verilator: VHDL subprogram declaration without a body
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

package p is
  function f(a : integer) return integer;
  procedure q(a : integer);
  procedure q(a : boolean);
end package;

package body p is
  function f(a : integer) return integer is
  begin
    return a;
  end function;

  procedure q(a : integer) is
  begin
  end procedure;
end package body;

entity t is
end entity;

architecture rtl of t is
  function g(a : integer) return integer;
begin
end architecture;
