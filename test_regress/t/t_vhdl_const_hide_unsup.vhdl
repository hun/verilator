-- DESCRIPTION: Verilator: a hiding constant that a type names after the outer one was read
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
  constant n : integer := 8;
begin
  blk : block
    constant first : integer := n;
    constant n : integer := 2;
    subtype word is std_logic_vector(n - 1 downto 0);
    signal w : word;
  begin
  end block;
end architecture sim;
