-- DESCRIPTION: Verilator: VHDL a port named like its entity
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A port is declared in the entity's declarative region and the entity name is not, so
-- the two are distinct declarations (IEEE 1076-2008 12.1). GHDL accepts both entities.
-- The test bench is the design top, so its name and its port's meet in the generated
-- wrapper, which shares the C++ class the port is a member of.

library ieee;
use ieee.std_logic_1164.all;

entity eq is
  port (
    i  : in  std_logic;
    eq : out std_logic
  );
end eq;

architecture behavioral of eq is
begin
  eq <= not i;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity tb is
  port (tb : out std_logic);
end entity;

architecture sim of tb is
  signal i : std_logic := '0';
  signal o : std_logic;
begin
  tb <= '1';
  dut : entity work.eq port map (i => i, eq => o);
  process
  begin
    wait for 1 ns;
    assert o = '1' report "an input of '0' drives the output high" severity failure;
    i <= '1';
    wait for 1 ns;
    assert o = '0' report "an input of '1' drives the output low" severity failure;
    i <= '0';
    wait for 1 ns;
    assert o = '1' report "the output follows the input" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture;
