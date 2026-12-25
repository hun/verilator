-- DESCRIPTION: Verilator: VHDL processes whose delta delay the design observes
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture sim of t is
  signal clk : std_logic := '0';
  signal en : std_logic := '1';
  signal gclk, gclk2, nclk, dclk : std_logic := '0';
  signal d, d_times10, sampled : integer := 0;
  signal q, q_gated, q_divided, q_waited, q_glitch, q_latch : integer := 0;
  signal gated, gated_late, ncount, divided, waited, events, opened : integer := 0;
  signal glitch, watched, latch_in : integer := 0;
  signal latch_en : std_logic := '0';
  signal set, reset, sr : std_logic := '0';
  signal sr_n : std_logic := '1';
begin
  -- The data changes in the same delta as the clock
  check : process
  begin
    for i in 1 to 6 loop
      wait for 5 ns;
      clk <= not clk;
      d <= d + 1;
    end loop;
    wait for 1 ns;
    assert q = 3 report integer'image(q) severity failure;
    assert sampled = 40 report integer'image(sampled) severity failure;
    assert gated = 3 report integer'image(gated) severity failure;
    assert gated_late = 20 report integer'image(gated_late) severity failure;
    assert ncount = 4 report integer'image(ncount) severity failure;
    assert divided = 20 report integer'image(divided) severity failure;
    assert waited = 20 report integer'image(waited) severity failure;
    assert events = 7 report integer'image(events) severity failure;
    assert opened = 10 report integer'image(opened) severity failure;
    assert sr = '0' and sr_n = '1' report "sr" severity failure;
    std.env.finish;
    wait;
  end process;

  process (clk)
  begin
    if rising_edge(clk) then
      q <= q + 1;
      sampled <= d_times10;
      dclk <= not dclk;
      set <= '1' when q = 0 else '0';
      reset <= '1' when q = 1 else '0';
    end if;
  end process;

  scale_d : process (all)
  begin
    d_times10 <= d * 10;
  end process;

  -- A register on a gated clock, which is one delta late, sees the new q, but not yet the
  -- value computed from it
  gate : process (all)
  begin
    gclk <= clk and en;
  end process;

  gclk2 <= gclk;

  scale_gated : process (all)
  begin
    q_gated <= q * 10;
  end process;

  process (gclk)
  begin
    if rising_edge(gclk) then
      gated <= q;
      gated_late <= q_gated;
    end if;
  end process;

  -- The time-zero run makes the first edge
  invert : process (all)
  begin
    nclk <= not clk;
  end process;

  process (nclk)
  begin
    if rising_edge(nclk) then
      ncount <= ncount + 1;
    end if;
  end process;

  -- A divided clock changes together with q
  scale_divided : process (all)
  begin
    q_divided <= q * 10;
  end process;

  process (dclk)
  begin
    if rising_edge(dclk) then
      divided <= q_divided;
    end if;
  end process;

  scale_waited : process (all)
  begin
    q_waited <= q * 10;
  end process;

  process
  begin
    wait until rising_edge(clk);
    wait for 0 ns;
    waited <= q_waited;
  end process;

  -- q and q_glitch change one delta apart, which makes two events
  scale_glitch : process (all)
  begin
    q_glitch <= q * 10;
  end process;

  add : process (all)
  begin
    glitch <= q + q_glitch;
  end process;

  count_events : process (glitch)
    variable v : integer := 0;
  begin
    v := v + 1;
    events <= v;
  end process;

  -- An assertion sees the value between the two deltas, as does a latch
  scale_latch : process (all)
  begin
    q_latch <= q * 10;
  end process;

  add_watched : process (all)
  begin
    watched <= q + q_latch;
  end process;

  assert watched /= 12 report "saw the glitch" severity note;

  latch_data : process (all)
  begin
    latch_in <= q_latch;
  end process;

  latch_enable : process (all)
  begin
    latch_en <= '1' when q = 1 else '0';
  end process;

  opened <= latch_in when latch_en = '1' else unaffected;

  -- Two processes that hold a value together
  nor_a : process (all)
  begin
    sr <= not (reset or sr_n);
  end process;

  nor_b : process (all)
  begin
    sr_n <= not (set or sr);
  end process;
end architecture;
