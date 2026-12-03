-- DESCRIPTION: Verilator: comparing qualified record aggregates
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

entity t is
end entity t;

architecture sim of t is
  -- An unconstrained record: each aggregate fixes its own element ranges
  -- (IEEE 1076-2008 9.3.6), so neither operand supplies the other's type
  type t_rec is record
    elem : std_logic_vector;
  end record;

  -- Two elements of different widths
  type t_pair is record
    a : std_logic_vector;
    b : std_logic_vector;
  end record;
  subtype t_pair_c is t_pair(a(1 downto 0), b(3 downto 0));

  signal s : std_logic_vector(2 downto 0) := "011";
  signal sp : t_pair_c := ("01", "0001");
begin

  check : process
  begin
    wait for 1 ns;
    assert t_rec'(elem => "000") = t_rec'(elem => "000")
      report "equal named aggregates should be equal" severity failure;
    assert t_rec'(elem => "001") /= t_rec'(elem => "000")
      report "unequal named aggregates should differ" severity failure;
    assert not (t_rec'(elem => "001") = t_rec'(elem => "000"))
      report "unequal named aggregates should not be equal" severity failure;
    assert t_rec'(elem => "001") = t_rec'(elem => "001")
      report "equal named aggregates should be equal" severity failure;

    -- A qualified aggregate compared with a signal of the same value
    assert t_rec'(elem => "011") = t_rec'(elem => s)
      report "aggregate should equal the signal's value" severity failure;
    assert t_rec'(elem => s) /= t_rec'(elem => "010")
      report "aggregate should differ from another value" severity failure;

    -- Two elements of different widths, named and positional
    assert t_pair'(a => "01", b => "0001") = t_pair'(a => "01", b => "0001")
      report "equal pairs should be equal" severity failure;
    assert t_pair'(a => "01", b => "0001") /= t_pair'(a => "01", b => "0011")
      report "unequal pairs should differ" severity failure;
    assert t_pair_c'("01", "0001") = t_pair_c'(a => "01", b => "0001")
      report "positional and named pairs should be equal" severity failure;
    assert t_pair_c'("10", "0001") /= t_pair_c'(a => "01", b => "0001")
      report "positional and named pairs should differ" severity failure;

    -- A qualified aggregate compared with a record signal of the same value
    assert t_pair'(a => "01", b => "0001") = sp
      report "aggregate should equal the record signal's value" severity failure;
    assert t_pair_c'(a => "01", b => "0011") /= sp
      report "aggregate should differ from the record signal's value" severity failure;

    report "all comparisons passed";
    std.env.finish;
    wait;
  end process check;
end architecture sim;
