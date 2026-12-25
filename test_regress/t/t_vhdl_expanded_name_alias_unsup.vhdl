-- DESCRIPTION: Verilator: alias of a package by expanded name
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

package k is
  constant b : bit_vector(7 downto 0) := "10100101";
  alias a : bit_vector(3 downto 0) is b(7 downto 4);
end package;

entity t is
  port (o : out bit);
end entity;

architecture rtl of t is
begin
  o <= work.k.a(3);
end architecture;
