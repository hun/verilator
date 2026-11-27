-- DESCRIPTION: Verilator: VHDL unconstrained constant takes the index subtype's direction
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A constant whose type leaves the index range open takes the bounds of its initial
-- value; a bit-string literal's value runs from the left bound of the index subtype in
-- its direction (IEEE 1076-2008 9.3.2), which natural makes 0 to N-1. A string's index
-- subtype is positive, so its literal runs 1 to N. The expected values are the ones
-- GHDL reports.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is end entity t;

architecture sim of t is
  constant bits_c : bit_vector := "110101";
  constant slv_c : std_logic_vector := "110101";
  constant uns_c : unsigned := "110101";
  constant text_c : string := "abc";

  -- A literal in `return` takes its bounds the same way, and the call's value keeps them
  function get_bits return bit_vector is
  begin
    return "110101";
  end function;

  constant fn_c : bit_vector := get_bits;
begin
  check : process
  begin
    assert bits_c'left = 0 report "bit_vector left" severity failure;
    assert bits_c'right = 5 report "bit_vector right" severity failure;
    assert bits_c'ascending report "bit_vector ascending" severity failure;
    assert bits_c'length = 6 report "bit_vector length" severity failure;
    assert bits_c(0) = '1' report "bit_vector index 0" severity failure;
    assert bits_c(2) = '0' report "bit_vector index 2" severity failure;
    assert bits_c(5) = '1' report "bit_vector index 5" severity failure;

    assert slv_c'left = 0 report "std_logic_vector left" severity failure;
    assert slv_c'right = 5 report "std_logic_vector right" severity failure;
    assert slv_c'ascending report "std_logic_vector ascending" severity failure;
    assert slv_c(2) = '0' report "std_logic_vector index 2" severity failure;

    assert uns_c'left = 0 report "unsigned left" severity failure;
    assert uns_c'right = 5 report "unsigned right" severity failure;
    assert uns_c'ascending report "unsigned ascending" severity failure;

    assert text_c'left = 1 report "string left" severity failure;
    assert text_c'right = 3 report "string right" severity failure;
    assert text_c'ascending report "string ascending" severity failure;
    assert text_c(1) = 'a' report "string index 1" severity failure;
    assert text_c(3) = 'c' report "string index 3" severity failure;

    assert fn_c'left = 0 report "function result left" severity failure;
    assert fn_c'right = 5 report "function result right" severity failure;
    assert fn_c'ascending report "function result ascending" severity failure;
    assert fn_c(2) = '0' report "function result index 2" severity failure;

    report "PASS";
    std.env.finish;
    wait;
  end process check;
end architecture sim;
