-- DESCRIPTION: Verilator: a delayed conditional assignment that is clocked or run-time indexed
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity t is end entity;
architecture a of t is
  signal clk, d, q : bit;
  signal v : bit_vector(3 downto 0);
  signal i : integer range 0 to 3;
begin
  q <= d after 1 ns when clk'event and clk = '1';
  v(i) <= d after 1 ns when d = '1' else '0';
end architecture;
