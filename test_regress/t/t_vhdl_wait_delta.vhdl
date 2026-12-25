-- DESCRIPTION: Verilator: a VHDL wait for a static zero time is a delta cycle
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A process that waits for zero time resumes after the signal updates that are due, at the
-- same simulated time, however the zero is written.

entity delta_child is
  generic (
    HOLD : integer := 5;
    STEPS : integer := 1
  );
  port (
    q : out integer := 0
  );
end entity delta_child;

architecture sim of delta_child is
  signal s : integer := 0;
begin
  p : process
  begin
    s <= STEPS;
    wait for HOLD * 1 ns;
    assert s = STEPS report "generic zero" severity failure;
    q <= s;
    wait for (STEPS + 1) * HOLD * 1 ns;
    assert q = STEPS report "static expression" severity failure;
    wait;
  end process p;
end architecture sim;

entity t_vhdl_wait_delta is
end entity t_vhdl_wait_delta;

architecture sim of t_vhdl_wait_delta is
  constant ZERO : time := 0 ns;

  signal s : integer := 0;
  signal a : integer := 0;
  signal b : integer := 0;
  signal single : integer := 0;
  signal bv : bit_vector(3 downto 0) := "0000";
  signal clk : bit := '0';
  signal d : integer := 0;
  signal q : integer := 0;
  signal edges : integer := 0;
  signal child0 : integer;
  signal child1 : integer;

  -- Called from two processes that run at the same time
  procedure step (
    signal x : inout integer;
    n : in integer
  ) is
    variable first : integer := x;
  begin
    for i in 1 to n loop
      x <= x + 1;
      wait for 0 ns;
      assert x = first + i report "procedure" severity failure;
    end loop;
  end procedure step;
begin
  u0 : entity work.delta_child
    generic map (HOLD => 0, STEPS => 3)
    port map (q => child0);
  u1 : entity work.delta_child
    generic map (HOLD => 0, STEPS => 4)
    port map (q => child1);

  flop : process (clk)
  begin
    if clk'event and clk = '1' then
      q <= d;
      edges <= edges + 1;
    end if;
  end process flop;

  -- One wait at the top level of the body, which repeats once per time step
  one_wait : process
  begin
    single <= single + 1;
    wait for 0 ns;
    if single = 3 then
      wait;
    end if;
  end process one_wait;

  call_a : process
  begin
    step(a, 2);
    step(a, 7);
    wait;
  end process call_a;

  call_b : process
  begin
    step(b, 5);
    wait;
  end process call_b;

  main : process
    variable v : integer := 0;
  begin
    -- Time zero, before anything else ran
    s <= 7;
    wait for 0 ns;
    assert s = 7 report "time zero" severity failure;
    s <= 8;
    bv(1) <= '1';
    bv(3 downto 2) <= "10";
    assert s = 7 report "early update" severity failure;
    wait for 0 fs;
    assert s = 8 and bv = "1010" report "0 fs" severity failure;
    s <= 9;
    wait for ZERO;
    assert s = 9 report "constant" severity failure;
    s <= 10;
    wait for 2 * ZERO + 0 ps;
    assert s = 10 report "expression" severity failure;

    -- Loops and branches
    for i in 1 to 5 loop
      s <= s + i;
      if i mod 2 = 1 then
        wait for 0 ns;
        assert s = 10 + i * (i + 1) / 2 report "if arm" severity failure;
      else
        case i is
          when 2 => wait for 0 ns;
          when others => wait for ZERO;
        end case;
        assert s = 10 + i * (i + 1) / 2 report "case arm" severity failure;
      end if;
    end loop;
    while v < 200 loop
      v := v + 1;
      s <= v;
      wait for 0 ns;
      assert s = v report "while loop" severity failure;
    end loop;

    -- A clock edge and its registers, one delta each. The register samples what changed
    -- together with the clock
    wait for 1 ns;
    assert child0 = 3 and child1 = 4 report "child" severity failure;
    assert single = 3 report "single wait" severity failure;
    d <= 5;
    clk <= '1';
    wait for 0 ns;
    assert clk = '1' and q = 0 and edges = 0 report "register early" severity failure;
    wait for 0 ns;
    assert q = 5 and edges = 1 report "register late" severity failure;
    d <= 6;
    clk <= '0';
    wait for 0 ns;
    wait for 0 ns;
    assert q = 5 and edges = 1 report "falling edge" severity failure;
    d <= 7;
    wait for 0 ns;
    clk <= '1';
    d <= 8;
    wait for 0 ns;
    wait for 0 ns;
    assert q = 8 and edges = 2 report "same delta" severity failure;

    assert a = 9 and b = 5 report "procedures" severity failure;
    report "deltas done";
    std.env.finish;
    wait;
  end process main;
end architecture sim;
