-- DESCRIPTION: Verilator: VHDL process between an input port and a register
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

entity t is
  port (
    clk : in std_logic;
    d : in integer;
    q : out integer;
    edges : out integer
  );
end entity;

architecture rtl of t is
  signal scaled : integer := 0;
  signal nclk : std_logic := '0';
  signal count : integer := 0;
begin
  scale : process (all)
  begin
    scaled <= d * 10;
  end process;

  process (clk)
  begin
    if rising_edge(clk) then
      q <= scaled;
    end if;
  end process;

  -- Drives a clock, so it stays a process with or without the option
  invert : process (all)
  begin
    nclk <= not clk;
  end process;

  process (nclk)
  begin
    if rising_edge(nclk) then
      count <= count + 1;
    end if;
  end process;

  edges <= count;
end architecture;
