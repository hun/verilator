-- DESCRIPTION: Verilator: VHDL slice against the direction of its array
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
  port (
    i : in unsigned(7 downto 0);
    o : out unsigned(7 downto 0);
    p : out unsigned(3 downto 0)
  );
end entity;

architecture rtl of t is
  subtype asc_range_t is natural range 4 to 7;
  signal v : unsigned(7 downto 0);
  signal w : bit_vector(0 to 7);
  signal m, n : natural := 3;
begin
  v <= i;
  o <= v(asc_range_t);
  p <= v(0 to 3);
  p(2 to 3) <= "11";
  w(m downto n) <= "1";
  process (v, w) is
    variable b : bit_vector(1 downto 0);
  begin
    b := w(m downto m - 1);
    -- One element and a null slice have a direction too
    p(0 to 0) <= v(5 to 4);
  end process;
end architecture;
