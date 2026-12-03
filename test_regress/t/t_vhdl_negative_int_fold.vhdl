-- DESCRIPTION: Verilator: VHDL negative integers folded through elaboration
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- Every constant here folds to a negative value, so a reader that takes the
-- sign from the value instead of its type sees a large positive one. The
-- expected values were checked against GHDL (IEEE 1076-2008 9.2.3, 9.2.7).

library ieee;
use ieee.std_logic_1164.all;

package neg_pkg is
  constant p_div : integer := (-7) / 2;
  constant p_mod : integer := (-7) mod 2;
  constant p_rem : integer := (-7) rem 2;
  constant p_abs : integer := abs (-8);
  constant p_exp : integer := 2 ** 3;
  constant p_prod : integer := -3 * 4;
end package neg_pkg;

package body neg_pkg is
end package body neg_pkg;

library ieee;
use ieee.std_logic_1164.all;
use work.neg_pkg.all;

entity neg_sub is
  generic (g : integer := 0);
  port (o : out integer);
end entity neg_sub;

architecture rtl of neg_sub is
begin
  o <= g * 2;
end architecture rtl;

library ieee;
use ieee.std_logic_1164.all;
use work.neg_pkg.all;

entity t is
  generic (gneg : integer := -3; gother : integer := -9);
  port (a : in integer range -3 to 2);
end entity t;

architecture rtl of t is
  type neg_t is range -5 to 5;
  subtype negsub_t is integer range -4 to 0;

  function triple(v : integer) return integer is
  begin
    return v * 3;
  end function;

  function pick(v : integer) return integer is
  begin
    case v is
      when -4 to -1 => return 1;
      when others   => return 0;
    end case;
  end function;

  component neg_sub is
    generic (g : integer := 0);
    port (o : out integer);
  end component neg_sub;

  constant c_gen   : integer := gneg * 2;
  constant c_func  : integer := triple(gneg);
  constant c_pick  : integer := pick(gneg);
  constant c_pos   : integer := neg_t'pos(-5);
  constant c_succ  : integer := neg_t'pos(neg_t'succ(-5));
  constant c_pred  : integer := neg_t'pos(neg_t'pred(-4));
  constant c_span  : integer := integer(neg_t'high) - integer(neg_t'low);

  signal so  : integer;
  signal so2 : integer;
  signal sel : bit := '0';
  signal cas : bit := '0';
begin
  u1 : neg_sub generic map (g => gneg) port map (o => so);
  u2 : neg_sub generic map (g => triple(gneg)) port map (o => so2);

  process (a)
  begin
    case a is
      when -3 to -2 => cas <= '0';
      when -1 to 0  => cas <= '1';
      when 1 to 2   => cas <= '0';
    end case;
  end process;

  with a select
    sel <= '0' when -3 to -2,
           '1' when -1 to 0,
           '0' when 1 to 2;

  process
    variable v : integer;
    variable e : integer;
  begin
    wait for 1 ns;
    assert so = -6 and so2 = -18 report "generic map actual" severity failure;
    assert c_pos = -5 and c_succ = -4 and c_pred = -5 and c_span = 10
      report "integer attribute fold" severity failure;
    for i in -3 to 2 loop
      e := triple(i);
      assert e = i * 3 report "for loop parameter actual" severity failure;
    end loop;
    v := gother / 2;
    assert v = -4 report "negative division" severity failure;
    v := gother mod 4;
    assert v = 3 report "negative mod" severity failure;
    v := gother rem 4;
    assert v = -1 report "negative rem" severity failure;
    v := abs gother;
    assert v = 9 report "negative abs" severity failure;
    -- A leading sign applies to the whole first term (IEEE 1076-2008 9.1)
    assert -7 mod 2 = -1 and -7 rem 2 = -1 report "sign and multiplying operator" severity failure;
    assert -2 ** 2 = -4 and -2 ** 3 + 1 = -7 report "sign and exponent" severity failure;
    std.env.finish;
    wait;
  end process;
end architecture rtl;
