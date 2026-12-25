-- DESCRIPTION: Verilator: objects without an initial value start at the left bound of their type
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- IEEE 1076-2008 6.4.2.3 and 6.4.2.4: the default value of a scalar is T'left, and that of a
-- composite is the default of each of its scalars.

package defaults_pkg is
  type color is (red, green, blue, white);
  subtype warm is color range blue downto green;
  subtype small is integer range 3 to 9;
  subtype down is integer range 9 downto 3;
  type leaf is record
    bits : bit_vector(2 downto 0);
    num : small;
    shade : warm;
    flag : boolean;
  end record;
  type leaves is array (natural range <>) of leaf;
  type tree is record
    head : leaves(1 to 2);
    count : positive;
  end record;
  type grid is array (0 to 1, 1 to 3) of down;
  signal pkg_int : integer;
  signal pkg_leaf : leaf;
end package;

use work.defaults_pkg.all;

entity child is
  port (
    clk : in bit;
    num : out integer;
    shade : out warm;
    preset : out integer := 12;
    level : out bit := '1';
    rec : out leaf
  );
end entity;

architecture rtl of child is
begin
  process (clk)
  begin
    if clk'event and clk = '1' then
      num <= 1;
      shade <= green;
      preset <= 2;
      level <= '0';
      rec.num <= 4;
    end if;
  end process;
end architecture;

use work.defaults_pkg.all;

entity t is
end entity t;

architecture sim of t is
  signal int_s : integer;
  signal nat_s : natural;
  signal pos_s : positive;
  signal small_s : small;
  signal down_s : down;
  signal color_s : color;
  signal warm_s : warm;
  signal bool_s : boolean;
  signal bit_s : bit;
  subtype lower is character range 'a' to 'z';
  signal char_s : lower;
  signal real_s : real;
  signal unit_s : real range 1.5 to 9.0;
  signal tree_s : tree;
  signal grid_s : grid;
  signal vec_s : integer_vector(0 to 2);
  signal many_s : leaves(1 to 300);
  type table_t is array (0 to 9999) of integer;
  signal table_s : table_t;

  signal clk : bit;
  signal num, preset : integer;
  signal shade : warm;
  signal level : bit;
  signal rec : leaf;

  signal gen_s : integer_vector(0 to 1);
  signal block_s : integer;
  signal enable : bit;
  signal held : integer;
  signal source : integer := 6;

  -- Without a constant actual this runs at run time, and with one it folds
  function local_sum(n : integer) return integer is
    variable first : small;
    variable list : integer_vector(0 to 2);
    variable last : integer range 2 to 90;
  begin
    for i in 0 to 2 loop
      if i < n then
        list(i) := i;
        last := last + 1;
      end if;
    end loop;
    if list(2) = integer'left then
      return first * 100 + last;
    end if;
    return last;
  end function;

  function local_pick(n : integer) return integer is
    variable first : small;
  begin
    if n > 5 then
      first := 8;
    end if;
    return first;
  end function;

  constant FOLDED_SUM : integer := local_sum(1);
  constant FOLDED_PICK : integer := local_pick(1);

  procedure outputs(n : in integer; res : out integer; shd : out warm) is
    variable total : positive;
  begin
    total := total + n;
    if n > 2 then
      res := total;
      shd := green;
    end if;
  end procedure;
begin
  u_child : entity work.child port map (clk, num, shade, preset, level, rec);

  gen : for j in 0 to 1 generate
    signal inner : integer range 3 + j to 9;
  begin
    gen_s(j) <= inner;
  end generate;

  blk : block
    signal inner : positive;
  begin
    block_s <= inner;
  end block;

  held <= source when enable = '1';

  process
    variable int_v : integer;
    variable leaf_v : leaf;
    variable real_v : real;
    variable num_v : integer := 77;
    variable shade_v : warm := green;
  begin
    assert int_s = integer'left report "integer" severity failure;
    assert nat_s = 0 report "natural" severity failure;
    assert pos_s = 1 report "positive" severity failure;
    assert small_s = 3 report "ascending range" severity failure;
    assert down_s = 9 report "descending range" severity failure;
    assert color_s = red report "enumeration" severity failure;
    assert warm_s = blue report "enumeration subtype" severity failure;
    assert not bool_s report "boolean" severity failure;
    assert bit_s = '0' report "bit" severity failure;
    assert char_s = 'a' report "character subtype" severity failure;
    assert real_s < -1.7e308 report "real" severity failure;
    assert unit_s = 1.5 report "real subtype" severity failure;

    assert tree_s.count = 1 report "record element" severity failure;
    assert tree_s.head(2) = ("000", 3, blue, false) report "nested record" severity failure;
    assert grid_s(1, 3) = 9 report "two dimensions" severity failure;
    assert vec_s = (integer'left, integer'left, integer'left)
      report "integer_vector" severity failure;
    assert many_s(1) = ("000", 3, blue, false) report "first element" severity failure;
    assert many_s(300) = ("000", 3, blue, false) report "last element" severity failure;
    assert table_s(0) = integer'left report "first of many" severity failure;
    assert table_s(9999) = integer'left report "last of many" severity failure;

    assert pkg_int = integer'left report "package signal" severity failure;
    assert pkg_leaf = ("000", 3, blue, false) report "package record" severity failure;

    assert int_v = integer'left report "variable" severity failure;
    assert leaf_v = ("000", 3, blue, false) report "record variable" severity failure;
    assert real_v < -1.7e308 report "real variable" severity failure;

    assert FOLDED_SUM = 303 report "folded loop" severity failure;
    assert FOLDED_PICK = 3 report "folded" severity failure;

    wait for 1 ns;
    assert num = integer'left report "out port" severity failure;
    assert shade = blue report "enumeration out port" severity failure;
    assert preset = 12 report "out port default" severity failure;
    assert level = '1' report "bit out port default" severity failure;
    assert rec = ("000", 3, blue, false) report "record out port" severity failure;
    assert gen_s = (3, 4) report "generate" severity failure;
    assert block_s = 1 report "block" severity failure;
    assert held = integer'left report "latch" severity failure;

    -- Every call starts its locals and its variable out parameters over
    for i in 1 to 2 loop
      assert local_sum(source - 5) = 303 report "run-time locals" severity failure;
      assert local_pick(source - 5) = 3 report "inlined locals" severity failure;
      outputs(source, num_v, shade_v);
      assert num_v = 7 and shade_v = green report "assigned outputs" severity failure;
    end loop;

    clk <= '1';
    enable <= '1';
    source <= 5;
    wait for 1 ns;
    assert num = 1 and shade = green and preset = 2 and level = '0'
      report "clocked ports" severity failure;
    assert rec = ("000", 4, blue, false) report "clocked record port" severity failure;
    assert held = 5 report "enabled latch" severity failure;
    assert local_pick(source + 3) = 8 report "assigned local" severity failure;
    report "*-* All Finished *-*";
    wait;
  end process;
end architecture;
