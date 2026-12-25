-- DESCRIPTION: Verilator: VHDL waveform elements out of order
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity t is
end entity;

architecture rtl of t is
  signal a, b, c : bit;
begin
  a <= '0', '1' after 10 ns, '0' after 5 ns;
  b <= '1' after 3 ns, '0' after 3 ns;
  c <= a after 1 ns, b;
end architecture;
