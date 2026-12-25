-- DESCRIPTION: Verilator: VHDL a conversion on the formal side of an inout port
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity sub is
  port (p : inout integer);
end entity;

architecture rtl of sub is
begin
end architecture;

entity t is end entity;
architecture sim of t is
  signal r : real;
begin
  uut : entity work.sub port map (real(p) => r);
end architecture;
