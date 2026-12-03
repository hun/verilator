-- DESCRIPTION: Verilator: VHDL a package's use clauses are not exported
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A use clause makes its package's declarations visible only inside the unit it
-- belongs to (IEEE 1076-2008 12.4), so p2's `use work.p1.all` does not make
-- HIDDEN visible to a user of p2. GHDL and NVC both reject this.

package p1 is
  constant HIDDEN : integer := 5;
end package;

use work.p1.all;

package p2 is
  constant SHOWN : integer := HIDDEN + 1;
end package;

library ieee;
use ieee.numeric_std.all;
use work.p2.all;

entity t is
  port (o : out unsigned(7 downto 0));
end entity t;

architecture rtl of t is
begin
  o <= to_unsigned(HIDDEN + SHOWN, 8);
end architecture rtl;
