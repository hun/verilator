-- DESCRIPTION: Verilator: a value the frontend cannot lower must not drop its assignment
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
    s : in std_logic;
    i : in integer;
    o : out integer
  );
end entity;

architecture rtl of t is
  function f(s : std_logic; i : integer) return integer is
    variable r : integer := 1;
  begin
    r := i + 1 when s = '1' else i + 2;
    return r;
  end function;
begin
  o <= f(s, i);
end architecture;
