-- DESCRIPTION: Verilator: VHDL std.env.stop ends the run with status zero
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- There is no interactive mode to stop into, so `std.env.stop` ends the
-- simulation exactly as `std.env.finish` does (IEEE 1076-2008 16.5).

library ieee;
use ieee.std_logic_1164.all;
use std.env.all;

entity t is end entity;
architecture sim of t is
  signal cnt : integer := 0;
begin
  count : process
  begin
    wait for 1 ns;
    cnt <= cnt + 1;
    wait for 1 ns;
    assert cnt = 1 report "the first step did not run" severity failure;
    report "*-* All Finished *-*";
    stop;
  end process;
end architecture sim;
