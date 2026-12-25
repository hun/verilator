-- DESCRIPTION: Verilator: VHDL rising_edge and falling_edge in processes with wait statements
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee; use ieee.std_logic_1164.all;
entity t is end;
architecture a of t is
  signal clk, rst, en, other : std_logic := '0';
  signal d : std_logic := '0';
  signal pulses : integer := 0;
begin
  clkgen : process begin
    for i in 1 to 10 loop wait for 5 ns; clk <= not clk; end loop;
    -- a change that lasts one delta
    wait for 10 ns;
    clk <= '1'; wait on clk; clk <= '0';
    wait for 10 ns;
    report "*-* All Finished *-*";
    wait;
  end process;
  stim : process begin
    wait for 3 ns; rst <= '1'; wait for 4 ns; rst <= '0'; en <= '1';
    wait for 11 ns; other <= '1'; wait for 4 ns; rst <= '1'; wait for 1 ns; rst <= '0'; en <= '0';
    wait for 13 ns; en <= '1';
    wait;
  end process;

  p1 : process begin  -- wait on, then the edge tests
    wait on clk;
    if rising_edge(clk) then report "p1 rise"; end if;
    if falling_edge(clk) then report "p1 fall"; end if;
  end process;
  p2 : process begin  -- single wait until alone, body edge test
    wait until rising_edge(clk);
    if rising_edge(clk) then report "p2 true"; end if;
    if falling_edge(clk) then report "p2 wrong"; end if;
  end process;
  p3 : process begin  -- condition with a level
    wait until rising_edge(clk) and en = '1';
    report "p3";
  end process;
  p4 : process begin  -- several signals
    wait on clk, rst;
    if rst = '1' then report "p4 rst"; elsif rising_edge(clk) then report "p4 rise"; end if;
  end process;
  p5 : process
    procedure chk is begin
      if rising_edge(clk) then report "p5 rise"; else report "p5 no"; end if;
    end procedure;
  begin
    wait on clk, other;
    chk;
  end process;
  p6 : process
    procedure chk is begin
      if rising_edge(clk) then report "p6 rise"; end if;
    end procedure;
  begin
    wait until rising_edge(clk);
    chk;
  end process;
  p7 : process begin  -- either of two edges
    wait until rising_edge(clk) or rising_edge(rst);
    if rising_edge(clk) then report "p7 clk"; else report "p7 rst"; end if;
  end process;
  p8 : process begin  -- an edge or a level
    wait until rising_edge(clk) or other = '1';
    report "p8";
    wait for 2 ns;
  end process;
  p9 : process begin  -- list and condition
    wait on clk, rst until rising_edge(clk);
    report "p9";
  end process;
  p10 : process begin  -- repeated waits
    wait until rising_edge(clk);
    wait until falling_edge(clk) and en = '1';
    if falling_edge(clk) then report "p10"; end if;
  end process;
  p11 : process begin  -- level and event written out
    wait until (clk'event and clk = '1') and en = '1';
    report "p11";
    wait on clk;
    if clk'event and clk = '0' then report "p11 fall"; end if;
  end process;
end;
