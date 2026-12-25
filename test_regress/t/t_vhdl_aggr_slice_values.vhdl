-- DESCRIPTION: Verilator: VHDL aggregate elements that are slices of the aggregate
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

-- IEEE 1076-2008 9.3.3.3: an element association may be an array of the aggregate's type
entity t is end entity;
architecture a of t is
  signal c : std_logic_vector(7 downto 0);
  signal x, y : std_logic_vector(3 downto 0);
  signal s : unsigned(3 downto 0);
  signal g, h : std_logic;
begin
  process
  begin
    x <= "1010";
    y <= "0110";
    s <= "0011";
    g <= '1';
    wait for 1 ns;
    c <= (x, "0011");
    wait for 1 ns;
    assert c = "10100011" report "literal" severity failure;
    c <= (not x, x(3 downto 2) & "01");
    wait for 1 ns;
    assert c = "01011001" report "operators" severity failure;
    c <= (g, "000", std_logic_vector(s + 1));
    wait for 1 ns;
    assert c = "10000100" report "mixed" severity failure;
    c <= (7 downto 4 => x, 3 downto 0 => '1');
    wait for 1 ns;
    assert c = "10101111" report "named" severity failure;
    c <= (3 downto 0 => x, 7 downto 4 => "0011");
    wait for 1 ns;
    assert c = "00111010" report "named literal" severity failure;
    c <= (7 downto 4 => y, others => g);
    wait for 1 ns;
    assert c = "01101111" report "others" severity failure;
    (h, x) <= std_logic_vector(s) & '0';
    wait for 1 ns;
    assert h = '0' and x = "0110" report "target" severity failure;
    report "*-* All Finished *-*";
    wait;
  end process;
end architecture;
