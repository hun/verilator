-- DESCRIPTION: Verilator: VHDL 'abs' as the exponent without parentheses
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity t is
end entity;

architecture rtl of t is
  constant a : integer := 3;
  constant b : integer := 2 ** abs a;
begin
end architecture;
