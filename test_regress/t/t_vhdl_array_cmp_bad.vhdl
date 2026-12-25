-- DESCRIPTION: Verilator: VHDL string literal compared with an array that cannot hold it
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The type of a string literal is an array of a character type that declares its characters
-- (IEEE 1076-2008 9.3.2), which neither array below is. GHDL rejects both comparisons.

entity t is
  port (o, p : out bit);
end entity t;

architecture rtl of t is
  type st is (aa, bb, cc);
  type ea is array (natural range <>) of st;
  type ia is array (natural range <>) of integer;
  signal s : ea(0 to 3);
  signal i : ia(0 to 3);
begin
  o <= '1' when s < "0101" else '0';
  p <= '1' when i < "0101" else '0';
end architecture rtl;
