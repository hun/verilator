-- DESCRIPTION: Verilator: VHDL `now` in expressions
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- `now` is the current time (IEEE 1076-2008 16.3), whatever the --timescale
entity t is end entity;
architecture sim of t is
  constant c_t : time := 500 ps;
  signal n : integer := 0;
begin
  n <= now / 1 ps when now > 0 ns else 0;

  process
  begin
    assert now = 0 ns report "start" severity failure;
    wait for 1 ns;
    assert now = 1 ns and now >= c_t and now < 100 ns and not (now > 1 ns)
      report "compare" severity failure;
    assert now / 1 ns = 1 and (now - c_t) / 1 ps = 500 report "arith" severity failure;
    report "at " & time'image(now - c_t);
    wait for 1500 ps;
    assert now = 2500 ps and now / 1 ps = 2500 report "half" severity failure;
    wait for 5 ms;  -- Past what a 32-bit count of picoseconds holds
    assert now - 5 ms = 2500 ps report "long " & time'image(now) severity failure;
    report "*-* All Finished *-*";
    wait;
  end process;
end architecture;
