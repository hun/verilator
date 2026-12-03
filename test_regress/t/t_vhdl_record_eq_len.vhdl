-- DESCRIPTION: Verilator: record equality compares unconstrained element lengths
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
  type t_rec is record
    elem : std_logic_vector;
  end record;

  type t_pair is record
    a : std_logic_vector;
    b : std_logic_vector;
  end record;

  subtype r1_t is t_rec(elem(0 to 0));
  subtype r3_t is t_rec(elem(0 to 2));

  signal a : std_logic_vector(0 to 0) := "0";
  signal b : std_logic_vector(0 to 2) := "000";
  signal same_a : std_logic_vector(0 to 0) := "0";
  signal r1 : r1_t := (elem => "0");
  signal r3 : r3_t := (elem => "000");
begin
  check : process
  begin
    wait for 1 ns;
    -- Arrays of different lengths are unequal (IEEE 1076-2008 9.2.3), so records whose
    -- elements have different lengths are unequal
    assert not (t_rec'(elem => "0") = t_rec'(elem => "000"))
      report "records of different element lengths should not be equal" severity failure;
    assert t_rec'(elem => "0") /= t_rec'(elem => "000")
      report "records of different element lengths should differ" severity failure;
    assert not (t_rec'(elem => "000") = t_rec'(elem => "0"))
      report "difference should not depend on the operand order" severity failure;

    -- A record with one equal and one differing element is unequal
    assert not (t_pair'(a => "0", b => "00") = t_pair'(a => "0", b => "000"))
      report "a differing second element should make the records differ" severity failure;
    assert not (t_pair'(a => "0", b => "00") = t_pair'(a => "1", b => "00"))
      report "a differing first element should make the records differ" severity failure;
    assert t_pair'(a => "0", b => "00") = t_pair'(a => "0", b => "00")
      report "records of equal element lengths and values should be equal" severity failure;

    -- The same lengths compare element by element, whatever the index direction
    assert t_rec'(elem => "010") = t_rec'(elem => "010")
      report "equal elements should be equal" severity failure;
    assert not (t_rec'(elem => "010") = t_rec'(elem => "011"))
      report "differing elements should be unequal" severity failure;

    -- The plain array case, for comparison
    assert not (a = b) report "arrays of different lengths should not be equal" severity failure;
    assert a /= b report "arrays of different lengths should differ" severity failure;
    assert a = same_a report "arrays of equal length and value should be equal" severity failure;

    -- Record signals, not only aggregates
    assert not (r1 = r3) report "record signals of different element lengths should differ"
      severity failure;
    assert r1 /= r3 report "record signals of different element lengths should differ"
      severity failure;
    assert r1 = r1 report "a record signal should equal itself" severity failure;

    report "record equality passed";
    std.env.finish;
    wait;
  end process check;
end architecture sim;
