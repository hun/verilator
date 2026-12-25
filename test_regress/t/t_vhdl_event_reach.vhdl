-- DESCRIPTION: Verilator: VHDL clock edge tests that no other wait can reach
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A wait that does not determine an event matters only where a test of the event can
-- follow it with no other wait between
library ieee; use ieee.std_logic_1164.all;
entity t is end;
architecture a of t is
  signal clk, rst, stop, y : std_logic := '0';
begin
  clkgen : process begin for i in 1 to 30 loop wait for 5 ns; clk <= not clk; end loop; report "*-* All Finished *-*"; wait; end process;
  p1 : process begin  -- reset by time, then clock waits
    rst <= '1'; wait for 12 ns; rst <= '0';
    wait until rising_edge(clk);
    if clk'event and clk = '1' then report "p1 a"; end if;
    if rising_edge(clk) then report "p1 b"; end if;
    wait for 1 ns;
    stop <= '1';
    wait until falling_edge(clk);
    if falling_edge(clk) then report "p1 c"; end if;
    wait;
  end process;
  p2 : process
    variable n : integer := 0;
  begin
    loop
      wait on clk;
      if rising_edge(clk) then report "p2 rise"; n := n + 1; end if;
      exit when n = 3;
    end loop;
    wait for 3 ns;
    for i in 1 to 4 loop
      wait until clk'event;
      next when i = 2;
      if rising_edge(clk) then report "p2 for rise"; end if;
    end loop;
    if clk'event then report "p2 after"; end if;
    wait for 20 ns;
    wait;
  end process;
  p3 : process begin  -- a timed wait in a branch that waits for the clock again
    wait on clk;
    if rst = '1' then
      wait for 2 ns;
      wait on clk;
    end if;
    if rising_edge(clk) then report "p3 rise"; end if;
    case clk is
      when '1' => wait for 1 ns; wait until rising_edge(clk) or rising_edge(y);
        if rising_edge(clk) then report "p3 next"; end if;
      when others => null;
    end case;
  end process;
  p4 : process
    procedure edge is begin wait until rising_edge(clk); if rising_edge(clk) then report "p4"; end if; end procedure;
  begin
    wait for 7 ns;
    edge;
    edge;
    wait;
  end process;
end;
