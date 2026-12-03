-- DESCRIPTION: Verilator: VHDL two use clauses making one name visible is an error
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- Both use clauses make a constant K visible, so neither is directly visible and a
-- reference to K is an error (IEEE 1076-2008 12.4). GHDL and NVC both reject the
-- reference; an unused ambiguous name is legal.

package p1 is
  constant K : integer := 5;
end package;

package p3 is
  constant K : integer := 9;
end package;

use work.p1.all;
use work.p3.all;

entity t is
end entity t;

architecture rtl of t is
begin
  process
  begin
    report "K=" & integer'image(K);
    wait;
  end process;
end architecture rtl;
