-- DESCRIPTION: Verilator: widen or shrink a vector to a static width far above the fold limit
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity t;

architecture sim of t is
  signal u : unsigned(7 downto 0) := "10100101";
  signal w5 : unsigned(4999 downto 0);
  signal w8 : unsigned(8191 downto 0);
begin
  -- A static result width is static whatever its size; numeric_std RESIZE pads a widened
  -- value with zeros and keeps the low bits when it shrinks (IEEE 1076.3 9.1)
  w5 <= resize(u, 5000);
  w8 <= resize(u, 8192);

  check : process
  begin
    wait for 1 ns;
    assert w5(7 downto 0) = u report "resize should keep the low eight bits" severity failure;
    assert w5(4999 downto 8) = 0 report "resize should zero the new high bits" severity failure;
    assert w8(7 downto 0) = u report "resize should keep the low eight bits" severity failure;
    assert w8(8191 downto 8) = 0 report "resize should zero the new high bits" severity failure;

    assert to_unsigned(165, 5000)(7 downto 0) = u
      report "to_unsigned should keep the value" severity failure;
    assert to_unsigned(165, 5000)(4999 downto 8) = 0
      report "to_unsigned should zero the new high bits" severity failure;

    -- A conversion to a narrower static width keeps the low bits
    assert resize(w8, 8) = u report "resize down should keep the low eight bits" severity failure;

    report "wide resize passed";
    std.env.finish;
    wait;
  end process check;
end architecture sim;
