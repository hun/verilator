-- DESCRIPTION: Verilator: VHDL 'event in processes with wait statements
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- IEEE 1076-2008 16.2: true only in the delta of an event on the signal
entity t is end;
architecture a of t is
  signal clk, rst, x, y : bit := '0';
  signal n : integer := 0;
  procedure chk(signal s : in bit; tag : string) is
  begin
    if s'event then report tag & " yes"; else report tag & " no"; end if;
  end procedure;
begin
  clkgen : process begin
    for i in 1 to 6 loop wait for 5 ns; clk <= not clk; end loop; wait;
  end process;
  stim : process begin
    wait for 3 ns; x <= '1'; wait for 4 ns; y <= '1'; wait for 4 ns; x <= '0'; wait for 1 ns; y <= '0'; wait for 30 ns; report "*-* All Finished *-*"; wait;
  end process;

  p1 : process begin  -- wait on two signals
    wait on x, y;
    if x'event then report "p1 x"; end if;
    if y'event then report "p1 y"; end if;
    chk(x, "p1 chk");
  end process;

  p2 : process begin  -- repeated edge waits
    wait until clk'event and clk = '1';
    if clk'event then report "p2 a"; end if;
    wait until rising_edge(clk);
    if clk'event and clk = '1' then report "p2 b"; end if;
  end process;

  p3 : process begin  -- level and event in a body
    wait on clk;
    if clk'event and clk = '1' then report "p3 rise"; else report "p3 fall"; end if;
    wait on clk;
    if clk'event and clk = '0' then report "p3 fall2"; else report "p3 rise2"; end if;
  end process;

  p4 : process begin  -- condition that mixes signals
    wait on x, y until x'event and y = '1';
    report "p4";
  end process;

  p5 : process begin  -- single signal wait
    wait on x;
    if x'event then report "p5"; end if;
  end process;

  p7 : process begin  -- a condition read by one wait of several
    wait until (clk'event and clk = '1');
    report "p7 rise";
    wait for 1 ns;
    wait until (x'event) or (y'event);
    report "p7 either";
  end process;

  p6 : process begin  -- two waits of different sets
    wait on x, y;
    if x'event then report "p6 first"; else report "p6 not"; end if;
    wait on y, x;
    if y'event then report "p6 second"; else report "p6 not2"; end if;
  end process;
end;
