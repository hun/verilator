-- DESCRIPTION: Verilator: VHDL arithmetic on a concatenation of literals
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

-- IEEE 1076-2008 9.3.2: the literals take their type from the context
entity t is end entity;
architecture a of t is
  signal s, q, r, w : unsigned(4 downto 0);
  signal g : signed(4 downto 0);
begin
  s <= ('0' & "1111") + 1;
  q <= s + ('0' & "0001");
  r <= "00101" + 1;
  w <= ("00" & "101") - ('0' & "0001");
  g <= 1 + ('1' & "1110");

  process
  begin
    wait for 1 ns;
    assert s = "10000" report "s" severity failure;
    assert q = "10001" report "q" severity failure;
    assert r = "00110" report "r" severity failure;
    assert w = "00100" report "w" severity failure;
    assert g = "11111" report "g" severity failure;
    report "*-* All Finished *-*";
    wait;
  end process;
end architecture;
