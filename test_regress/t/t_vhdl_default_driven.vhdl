-- DESCRIPTION: Verilator: a driven signal takes no default value, and the undriven rest of it does
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A signal formal of mode out is the actual signal, not a copy (IEEE 1076-2008
-- An initial value beside the assignments of "chain" and "ripple" would be a second kind of driver,
-- which leaves the path from one element to the next as a combinational loop (UNOPTFLAT).

package driven_pkg is
  type pair is record
    a, b : integer;
  end record;
  type pairs is array (0 to 3) of pair;
end package;

entity child is
  port (
    start : in bit;
    ripple : out bit_vector(3 downto 0) := (others => '0')
  );
end entity;

architecture rtl of child is
begin
  ripple(0) <= start;
  gen : for i in 1 to 3 generate
    ripple(i) <= not ripple(i - 1);
  end generate;
end architecture;

use work.driven_pkg.all;

entity t is
end entity t;

architecture sim of t is
  signal some : pairs;
  signal chain : integer_vector(0 to 5);
  signal source : integer := 1;
  type many_t is array (0 to 999) of pair;
  signal many : many_t;
  signal start : bit;
  signal ripple : bit_vector(3 downto 0);
  signal held : integer;

  procedure hold(signal s : in integer; signal o : out integer) is
  begin
    case s is
      when 7 => o <= 4;
      when others => null;
    end case;
  end procedure;
begin
  u_child : entity work.child port map (start, ripple);

  hold(source, held);

  some(2).b <= source;

  many(500).a <= source;

  chain(0) <= source;
  gen : for i in 1 to 4 generate
    chain(i) <= chain(i - 1) + 1;
  end generate;

  process
  begin
    wait for 1 ns;
    assert some(2) = (integer'left, 1) report "driven element" severity failure;
    assert some(0) = (integer'left, integer'left) and some(1) = some(0) and some(3) = some(0)
      report "other elements" severity failure;
    assert chain = (1, 2, 3, 4, 5, integer'left) report "chain" severity failure;
    assert many(500) = (1, integer'left) report "driven one of many" severity failure;
    assert many(0) = some(0) and many(499) = some(0) and many(501) = some(0)
      and many(999) = some(0) report "rest of many" severity failure;
    assert ripple = "1010" report "port default" severity failure;
    assert held = integer'left report "choice without an assignment" severity failure;
    source <= 7;
    start <= '1';
    some(1).a <= 3;
    wait for 1 ns;
    assert some(2) = (integer'left, 7) report "driven again" severity failure;
    assert some(1) = (3, integer'left) report "written element" severity failure;
    assert ripple = "0101" report "port again" severity failure;
    assert held = 4 report "choice with an assignment" severity failure;
    assert chain(4) = 11 report "chain again" severity failure;
    report "*-* All Finished *-*";
    wait;
  end process;
end architecture;
