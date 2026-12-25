-- DESCRIPTION: Verilator: VHDL subprogram body in a package declaration
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

package p is
  function f(a : integer) return integer is
  begin
    return a;
  end function;
end package;

use work.p.all;

entity t is
end entity;

architecture rtl of t is
begin
end architecture;
