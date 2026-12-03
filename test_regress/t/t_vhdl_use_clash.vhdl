-- DESCRIPTION: Verilator: VHDL a package's use clauses are not exported
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- p2's `use work.p1.all` is not exported (IEEE 1076-2008 12.4), so the top sees
-- only K of p3. p2's own constant still reads p1's K, as SHOWN below does.

package p1 is
  constant K : integer := 5;
end package;

use work.p1.all;

package p2 is
  constant SHOWN : integer := K + 1;
end package;

package p3 is
  constant K : integer := 9;
end package;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.p2.all;
use work.p3.all;

entity top is
end entity top;

architecture rtl of top is
begin
  process
  begin
    report "K=" & integer'image(K) & " SHOWN=" & integer'image(SHOWN);
    assert K = 9 report "K is not p3's" severity failure;
    assert SHOWN = 6 report "SHOWN is not p1's K plus one" severity failure;
    std.env.finish;
    wait;
  end process;
end architecture rtl;
