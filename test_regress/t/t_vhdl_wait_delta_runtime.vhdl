-- DESCRIPTION: Verilator: a VHDL wait for a run-time time that may be zero
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The same wait statement is a delta cycle while its time is zero, and a delay otherwise.

entity t_vhdl_wait_delta_runtime is
end entity t_vhdl_wait_delta_runtime;

architecture sim of t_vhdl_wait_delta_runtime is
  signal n : integer := 0;
  signal s : integer := 0;
  signal single : integer := 0;

  -- The number of ones, computed by a loop
  function ones (v : bit_vector(3 downto 0)) return integer is
    variable r : integer := 0;
  begin
    for i in v'range loop
      if v(i) = '1' then
        r := r + 1;
      end if;
    end loop;
    return r;
  end function ones;

  signal bits : bit_vector(3 downto 0) := "0000";

  procedure pause (count : in integer) is
  begin
    wait for count * 1 ns;
  end procedure pause;
begin
  -- One wait at the top level of the body, zero for the first two times
  one_wait : process
  begin
    single <= single + 1;
    wait for (single / 2) * 1 ns;
    if single = 4 then
      wait;
    end if;
  end process one_wait;

  main : process
    variable k : integer := 0;
  begin
    -- Zero for even i, 1 ns for odd i: 2 ns in all
    for i in 1 to 4 loop
      k := i mod 2;
      s <= s + 1;
      wait for k * 1 ns;
      assert s = i report "variable" severity failure;
    end loop;
    s <= 10;
    wait for n * 10 ns;
    assert s = 10 report "signal zero" severity failure;
    n <= 3;
    wait for n * 10 ns;
    assert n = 3 report "signal update" severity failure;
    s <= 11;
    wait for n * 1 ns;
    assert s = 11 report "signal nonzero" severity failure;
    -- 5 ns
    bits <= "0110";
    s <= 12;
    wait for ones(bits) * 1 ns;
    assert s = 12 and bits = "0110" report "function zero" severity failure;
    s <= 13;
    wait for ones(bits) * 1 ns;
    assert s = 13 report "function nonzero" severity failure;
    -- 7 ns
    pause(n - 3);
    s <= 14;
    pause(n - 3);
    assert s = 14 report "procedure zero" severity failure;
    pause(n - 1);
    assert single = 4 report "single wait" severity failure;
    report "run-time deltas done";
    std.env.finish;
    wait;
  end process main;
end architecture sim;
