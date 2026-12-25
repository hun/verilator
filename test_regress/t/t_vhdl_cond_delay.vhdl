-- DESCRIPTION: Verilator: VHDL conditional concurrent assignments with `after` delays
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

-- IEEE 1076-2008 11.6 and 10.5.2.2: each alternative has its own delay, and a new
-- transaction replaces a pending one of another value or a later time. Every edge is
-- checked at its time, and the run ends by itself.
entity t is end entity;
architecture sim of t is
  signal bounded, holding : std_logic := '0';
  signal gated : std_logic := '0';
  signal run : boolean := true;
  signal a, o, o2 : std_logic := '0';
  signal q : std_logic_vector(3 downto 0) := "0000";
  -- Each checker raises its flag after its last check
  signal d_bounded, d_gated, d_o, d_o2, d_q : boolean := false;
  signal n_gated, n_o, n_q : integer := 0;
  signal x, d, plain : std_logic := '0';
  signal d_sample : boolean := false;
begin
  -- The clock idiom of a testbench, with and without a final else
  bounded <= not bounded after 5 ns when now < 23 ns else '0';
  holding <= not holding after 5 ns when now < 23 ns;
  gated <= not gated after 5 ns when run else '0';
  -- Two different delays
  o <= '1' after 1 ns when a = '1' else '0' after 2 ns;
  o2 <= '1' after 3 ns when a = '1' else unaffected;
  q(2 downto 1) <= "11" after 2 ns when a = '1' else "01";

  run_p : process
  begin
    wait for 6 ns;
    run <= false;
    wait for 20 ns;
    run <= true;
    wait for 12 ns;  -- 38 ns
    run <= false;
    wait;
  end process;

  a_p : process
  begin
    wait for 2 ns;
    a <= '1';
    wait for 10 ns;  -- 12 ns
    a <= '0';
    wait for 10 ns;  -- 22 ns: a pulse shorter than the rising delay never reaches o
    a <= '1';
    wait for 500 ps;
    a <= '0';
    wait;
  end process;

  bounded_p : process
  begin
    for i in 1 to 5 loop
      wait on bounded;
      assert now = i * 5 ns report "bounded " & time'image(now) severity failure;
    end loop;
    -- The else arm has no delay, so the last high phase lasts one delta
    assert bounded = '1' report "bounded high" severity failure;
    wait on bounded;
    assert now = 25 ns and bounded = '0' report "bounded low" severity failure;
    d_bounded <= true;
    wait;
  end process;

  -- A matured transaction updates at the start of its time: a process clocked by one
  -- sees data delayed to the same time, and not data written at that time
  d <= x after 5 ns when now < 100 ns else '0';
  x_p : process
  begin
    x <= '1';
    wait for 5 ns;
    plain <= '1';
    wait for 5 ns;  -- 10 ns
    x <= '0';
    wait;
  end process;

  sample_p : process (bounded)
    variable edges : integer := 0;
  begin
    if rising_edge(bounded) then
      edges := edges + 1;
      if edges = 1 then
        assert d = '1' and plain = '0' report "sample 1" severity failure;
      elsif edges = 2 then
        assert d = '0' and plain = '1' report "sample 2" severity failure;
        d_sample <= true;
      end if;
    end if;
  end process;

  -- Counts the events the checkers below do not wait for, e.g. a transaction that
  -- should have been replaced
  count_gated : process (gated) begin n_gated <= n_gated + 1; end process;
  count_o : process (o) begin n_o <= n_o + 1; end process;
  count_q : process (q) begin n_q <= n_q + 1; end process;

  holding_p : process
  begin
    for i in 1 to 5 loop
      wait on holding;
      assert now = i * 5 ns report "holding " & time'image(now) severity failure;
    end loop;
    wait for 100 ns;
    assert holding = '1' report "holding did not hold" severity failure;
    assert d_bounded and d_gated and d_o and d_o2 and d_q and d_sample
      report "a checker did not finish" severity failure;
    -- Each process runs once at the start, then once per event
    assert n_gated = 5 and n_o = 3 and n_q = 4 report "extra events" severity failure;
    report "*-* All Finished *-*";
    wait;
  end process;

  gated_p : process
  begin
    wait on gated;
    assert now = 5 ns and gated = '1' report "gated 1" severity failure;
    wait on gated;  -- run falls mid phase and the else arm has no delay
    assert now = 6 ns and gated = '0' report "gated 2" severity failure;
    wait on gated;
    assert now = 31 ns and gated = '1' report "gated 3" severity failure;
    wait on gated;
    assert now = 36 ns and gated = '0' report "gated 4" severity failure;
    d_gated <= true;
    wait;
  end process;

  o_p : process
  begin
    wait on o;
    assert now = 3 ns and o = '1' report "o 1 " & time'image(now) severity failure;
    wait on o;
    assert now = 14 ns and o = '0' report "o 2 " & time'image(now) severity failure;
    d_o <= true;
    wait;
  end process;

  o2_p : process
  begin
    wait on o2;
    -- unaffected schedules nothing, so the pulse at 22 ns still arrives
    assert now = 5 ns and o2 = '1' report "o2 " & time'image(now) severity failure;
    d_o2 <= true;
    wait;
  end process;

  q_p : process
  begin
    wait on q;
    assert now = 0 ns and q = "0010" report "q 1" severity failure;
    wait on q;
    assert now = 4 ns and q = "0110" report "q 2 " & time'image(now) severity failure;
    wait on q;
    assert now = 12 ns and q = "0010" report "q 3 " & time'image(now) severity failure;
    d_q <= true;
    wait;
  end process;
end architecture;
