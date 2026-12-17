-- DESCRIPTION: Verilator: an unaffected value in a clocked concurrent assignment has no model
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A clocked conditional assignment of unaffected reaches the expression lowering.

entity t is
  port (clk : in bit; a : in bit; o : out bit);
end entity t;

architecture rtl of t is
begin
  o <= unaffected when rising_edge(clk) else a;
end architecture rtl;
