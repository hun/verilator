-- DESCRIPTION: Verilator: reset randomization leaves integers beside a vector at their default
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- Only the integers of the record have a default other than 0, so its vectors keep taking
-- part in +verilator+rand+reset.

library ieee;
use ieee.std_logic_1164.all;

entity t is
end entity t;

architecture sim of t is
  type item is record
    low : std_logic_vector(63 downto 0);
    num : integer;
    high : std_logic_vector(63 downto 0);
  end record;
  type items is array (0 to 99) of item;
  signal clk : std_logic := '0';
  signal one : item;
  signal many : items;
begin
  process (clk)
  begin
    if clk'event and clk = '1' then
      one.low <= one.high;
      many(0) <= many(99);
    end if;
  end process;

  process
  begin
    assert one.num = integer'left report "record" severity failure;
    assert many(0).num = integer'left report "first element" severity failure;
    assert many(99).num = integer'left report "last element" severity failure;
    assert many(99).low /= X"0000000000000000" report "low vector" severity failure;
    assert many(99).high /= X"0000000000000000" report "high vector" severity failure;
    report "*-* All Finished *-*";
    wait;
  end process;
end architecture;
