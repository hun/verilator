-- DESCRIPTION: Verilator: VHDL comparison of an external name with 'Z'
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- NVC gives the expected values; GHDL does not read the external names

library ieee;
use ieee.std_logic_1164.all;

entity t is
end entity;

architecture sim of t is
  signal en, d : std_logic := '0';
  signal plain, released : std_logic;
begin
  plain <= d;
  released <= d when en = '1' else 'Z';

  process
  begin
    wait for 1 ns;
    assert not (<< signal .t.plain : std_logic >> = 'Z') severity failure;
    assert << signal .t.released : std_logic >> = 'Z' severity failure;
    en <= '1';
    wait for 1 ns;
    assert << signal .t.released : std_logic >> /= 'Z' severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
  end process;
end architecture;
