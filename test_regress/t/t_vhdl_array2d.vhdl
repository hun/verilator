-- DESCRIPTION: Verilator: VHDL two-dimensional array index constraint
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- `array (0 to 1, 3 downto 0)` is a packed two-dimensional array; an element is
-- written and read as `m(i, j)`, with one index per dimension.

library ieee;
use ieee.std_logic_1164.all;

entity t_vhdl_array2d is
  port (
    a : in  std_logic_vector(7 downto 0);
    o : out std_logic_vector(3 downto 0);
    b : out std_logic;
    c : out std_logic
  );
end entity;

architecture a of t_vhdl_array2d is
  type t2 is array (0 to 1, 3 downto 0) of std_logic;
  signal m : t2;
  signal n : t2;
begin
  bits : for i in 3 downto 0 generate
    m(0, i) <= a(4 + i);
    m(1, i) <= a(i);
    o(i)    <= m(1, i);
  end generate;
  b       <= m(0, 1);
  n(0, 0) <= a(0);
  c       <= n(0, 0);
end architecture;
