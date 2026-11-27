-- DESCRIPTION: Verilator: a VHDL report or assert in a function runs on every call
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A function without a loop is folded at elaboration, but a call from a process or a
-- concurrent assignment must still run the body's reports (IEEE 1076-2008 10.3, 10.4).
-- GHDL prints the same lines: one per call, and one more per change of the input.

entity t_vhdl_func_report is end entity;

architecture a of t_vhdl_func_report is
  signal cnt : integer := 0;
  signal dbl : integer := 0;

  function bump(x : integer) return integer is
  begin
    report "bump";
    return x + 1;
  end function;

  -- The assertion passes, so nothing prints
  function nonneg(x : integer) return integer is
  begin
    assert x >= 0 report "negative input" severity note;
    return x;
  end function;

  -- The assertion fails with severity note, so the message prints and the run goes on
  function capped(x : integer) return integer is
  begin
    assert x < 10 report "over ten" severity note;
    return x;
  end function;

  function twice(x : integer) return integer is
  begin
    report "twice " & integer'image(x);
    return 2 * x;
  end function;
begin
  dbl <= twice(cnt);

  process
    variable v : integer;
  begin
    v := bump(4);
    assert v = 5 report "bump result" severity failure;
    v := nonneg(7);
    assert v = 7 report "passing assert result" severity failure;
    v := capped(12);
    assert v = 12 report "failing note result" severity failure;
    wait for 1 ns;
    cnt <= 1;
    wait for 1 ns;
    cnt <= 2;
    wait for 2 ns;
    assert dbl = 4 report "concurrent result" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
  end process;
end architecture;
