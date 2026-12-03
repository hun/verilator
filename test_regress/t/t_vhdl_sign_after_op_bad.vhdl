-- DESCRIPTION: Verilator: VHDL sign after an operator
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A sign belongs to a whole term, not to one factor, so it may only start a
-- simple expression (IEEE 1076-2008 9.1). GHDL rejects all three lines.

entity t is
  port (a : in integer; o : out integer);
end entity t;

architecture rtl of t is
  constant c : integer := a + -2;
  constant d : integer := abs -3;
begin
  o <= 2 ** -2 + c + d;
end architecture rtl;
