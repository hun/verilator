-- DESCRIPTION: Verilator: a constant initialized from a signal is not a target
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity t is
end entity;

architecture rtl of t is
  signal s : integer := 5;
  constant c : integer := s + 1;
begin
  process
    constant k : integer := s + 2;
  begin
    c <= 3;
    k := 4;
    wait;
  end process;
end architecture;
