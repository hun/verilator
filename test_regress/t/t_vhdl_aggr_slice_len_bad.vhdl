-- DESCRIPTION: Verilator: VHDL aggregate slice element of the wrong length
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

entity t is
  port (x : in std_logic_vector(2 downto 0);
        c : out std_logic_vector(7 downto 0));
end entity;

architecture a of t is
begin
  c <= (7 downto 4 => x, 3 downto 0 => '1');
end architecture;
