-- DESCRIPTION: Verilator: a constant initialized from a signal keeps the value it was declared with
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A declaration is elaborated once, before any process runs (IEEE 1076-2008 14.4.2.5,
-- 14.7.5.2), so the constant does not follow the signal. The values are GHDL's and NVC's.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package p is
  signal ps : integer := 6;
end package;

entity sub is
  port (i : in integer; o : out integer);
end entity;

architecture rtl of sub is
  signal q : integer := 3;
  constant c : integer := q + 1;
begin
  o <= c + i;
  q <= 10;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture rtl of t is
  type int_array is array (0 to 2) of integer;

  procedure per_call(x : in integer; y : out integer) is
    constant k : integer := x + 1;
  begin
    y := k;
  end procedure;

  signal s : integer := 5;
  constant c : integer := s + 1;
  constant d : integer := c * 2;
  constant from_pkg : integer := work.p.ps + 1;
  signal later : integer := d + c;
  constant e, f : integer := later + 1;
  signal v : unsigned(7 downto 0) := x"12";
  constant vc : unsigned(7 downto 0) := v + 1;
  signal arr : int_array := (1, 2, 3);
  constant arr_c : int_array := arr;
  signal i : integer := 0;
  signal z : integer := 5;
  signal follows : integer;
  signal from_gen : int_array;
  signal from_block : integer;
  signal from_proc : integer := 0;
  signal from_inst : integer;
begin
  follows <= c + s;
  work.p.ps <= 20;

  -- The declarations below come first, although they are after this process
  early : process
  begin
    z <= 7;
    wait;
  end process;

  g : for n in 0 to 2 generate
    constant gc : integer := z + n;
  begin
    from_gen(n) <= gc;
  end generate;

  b : block
    constant bc : integer := z + 100;
  begin
    from_block <= bc;
  end block;

  p : process (s)
    constant pc : integer := z + 10;
  begin
    from_proc <= pc + s;
  end process;

  u : entity work.sub port map (i => s, o => from_inst);

  main : process
    constant pc : integer := s + 20;
    variable w : integer := pc + 1;
    variable y : integer;
  begin
    assert c = 6 and later = 18 report "time zero" severity failure;
    s <= 7;
    wait for 1 ns;
    assert s = 7 and z = 7 and c = 6 and d = 12 report "chain" severity failure;
    later <= 0;
    v <= x"00";
    arr <= (7, 8, 9);
    i <= 2;
    wait for 1 ns;
    assert e = 19 and f = 19 report "from a later signal" severity failure;
    assert vc = x"13" report "vector" severity failure;
    assert arr_c(0) = 1 and arr_c(i) = 3 report "array" severity failure;
    assert follows = 13 report "read in an assignment" severity failure;
    assert from_gen(0) = 5 and from_gen(1) = 6 and from_gen(2) = 7
      report "generate" severity failure;
    assert from_pkg = 7 and work.p.ps = 20 report "package signal" severity failure;
    assert from_block = 105 report "block" severity failure;
    assert from_proc = 22 report "sensitized process" severity failure;
    assert pc = 25 and w = 26 report "process" severity failure;
    assert from_inst = 11 report "signal with a constant driver" severity failure;
    -- A subprogram elaborates its declarative part at each call
    per_call(s, y);
    assert y = 8 report "first call" severity failure;
    s <= 30;
    wait for 1 ns;
    per_call(s, y);
    assert y = 31 report "second call" severity failure;
    assert c = 6 and pc = 25 and from_proc = 45 report "after a change" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture;
