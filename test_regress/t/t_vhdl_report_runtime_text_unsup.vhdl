-- DESCRIPTION: Verilator: a report message part of run-time text is unsupported
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A message built from `&` must print each part's text (IEEE 1076-2008 10.4).
-- A string variable's text has no model, so it is refused rather than printed
-- shortened; GHDL prints "xvar".

entity t is
  port (o : out bit);
end entity t;

architecture rtl of t is
begin
  process
    variable s : string(1 to 3) := "var";
  begin
    report "x" & s;
    o <= '1';
    wait;
  end process;
end architecture rtl;
