-- DESCRIPTION: Verilator: a guard bit count only known at run time
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;

entity t is
  port (n : in natural;
        y : out ufixed(1 downto -5));
end entity t;

architecture rtl of t is
begin
  y <= to_ufixed(0.3, 1, -5, guard_bits => n);
end architecture rtl;
