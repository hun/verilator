-- DESCRIPTION: Verilator: a procedure's out variable is a copy, so the body reads the actual unchanged
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A signal formal of mode out is the actual signal, not a copy (IEEE 1076-2008
-- The body may name the actual a second time, as an in formal or as an object of the
-- enclosing scope. A scalar out formal starts at its default (IEEE 1076-2008 4.2.2.2) without
-- changing what those reads give.

entity t is
end entity t;

architecture sim of t is
  procedure add_one(a : in integer; res : out integer) is
  begin
    res := a + 1;
  end procedure;

  -- Returns early, so the copy back has to follow every path
  procedure clamp(a : in integer; res : out integer) is
  begin
    for i in 0 to 3 loop
      if a = i then
        res := i;
        return;
      end if;
    end loop;
    res := 3;
  end procedure;

  signal start : integer := 5;
begin
  process
    variable num : integer;
    variable list : integer_vector(0 to 1) := (7, 8);

    procedure outer_read(res : out integer) is
    begin
      res := num + 10;
    end procedure;
  begin
    wait for 1 ns;
    num := start;
    add_one(num, num);
    assert num = 6 report "in and out" severity failure;
    outer_read(num);
    assert num = 16 report "enclosing variable" severity failure;
    add_one(list(1), list(1));
    assert list = (7, 9) report "array element" severity failure;
    clamp(num, num);
    assert num = 3 report "clamped" severity failure;
    num := start - 3;
    clamp(num, num);
    assert num = 2 report "early return" severity failure;
    report "*-* All Finished *-*";
    wait;
  end process;
end architecture;
