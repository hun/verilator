-- DESCRIPTION: Verilator: VHDL block generic that is not an integer is unsupported
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A block generic that is a real or a type, or whose value is not static, is not supported.

entity t is
  port (o : out bit);
end entity t;

architecture rtl of t is
  signal s : integer := 1;
begin
  b: block is generic (r : real := 1.0);
  begin
    o <= '1';
  end block b;

  c: block is generic (type tp);
  begin
  end block c;

  -- A generic actual and a default must be static
  d: block is generic (w : integer := s);
  begin
  end block d;

  e: block is generic (w : integer);
  generic map (w => s);
  begin
  end block e;
end architecture rtl;
