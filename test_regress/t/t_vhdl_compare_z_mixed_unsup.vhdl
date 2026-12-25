-- DESCRIPTION: Verilator: VHDL comparison with 'Z' of an input port that may be 'Z'
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

entity is_free is
  port (
    b : in std_logic;
    free : out std_logic
  );
end entity;

architecture rtl of is_free is
begin
  -- Not decided as false, since the actual may be 'Z'
  free <= '1' when b = 'Z' else '0';
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity inner is
  port (
    b : in std_logic_vector(1 downto 0);
    free : out std_logic
  );
end entity;

architecture rtl of inner is
begin
  free <= '1' when b(0) = 'Z' else '0';
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity outer is
  port (
    en : in std_logic;
    free : out std_logic
  );
end entity;

architecture rtl of outer is
  signal b : std_logic_vector(1 downto 0);
begin
  b(0) <= '1' when en = '1' else 'Z';
  b(1) <= en;
  u_inner : entity work.inner port map (b => b, free => free);
end architecture;
