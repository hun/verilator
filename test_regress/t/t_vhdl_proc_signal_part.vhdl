-- DESCRIPTION: Verilator: a procedure that drives part of a signal out formal
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A signal formal of mode out is the actual signal, not a copy (IEEE 1076-2008
-- 4.2.2.3): what the body does not assign keeps the actual's value.

entity t is
end entity t;

architecture sim of t is
  type point is record x : integer; y : integer; end record;

  procedure lo(signal v : out bit_vector(7 downto 0)) is
  begin
    v(3 downto 0) <= X"a";
  end procedure;

  procedure hi(signal v : out bit_vector(7 downto 0)) is
  begin
    v(7 downto 4) <= X"f";
  end procedure;

  procedure set_x(signal q : out point) is
  begin
    q.x <= 7;
  end procedure;

  procedure set_y(signal q : out point) is
  begin
    q.y <= 9;
  end procedure;

  procedure set_bit(signal v : out bit_vector(7 downto 0); constant i : in integer) is
  begin
    v(i) <= '1';
  end procedure;

  signal vec : bit_vector(7 downto 0) := X"00";
  signal p : point := (x => 1, y => 2);
begin
  process
    variable idx : integer := 2;
  begin
    lo(vec);
    wait for 1 ns;
    hi(vec);
    wait for 1 ns;
    assert vec = X"fa" report "two slices" severity failure;

    set_x(p);
    wait for 1 ns;
    assert p.x = 7 report "record x" severity failure;
    assert p.y = 2 report "record y" severity failure;
    set_y(p);
    wait for 1 ns;
    assert p.x = 7 report "record x kept" severity failure;
    assert p.y = 9 report "record y set" severity failure;

    vec <= X"00";
    wait for 1 ns;
    set_bit(vec, idx);
    idx := 5;
    wait for 1 ns;
    set_bit(vec, idx);
    wait for 1 ns;
    assert vec = X"24" report "element index" severity failure;

    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture sim;
