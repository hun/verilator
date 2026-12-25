-- DESCRIPTION: Verilator: VHDL run-time slice against the direction of a formal
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The direction of x is that of the actual, so the slice may be legal in another call.
entity t is
  port (o : out bit);
end entity;

architecture rtl of t is
  signal v : bit_vector(0 to 7);
  signal w : bit_vector(1 downto 0);
  signal i : integer range 1 to 7 := 1;

  function pair(x : bit_vector; k : integer) return bit_vector is
  begin
    return x(k downto k - 1);
  end function;
begin
  w <= pair(v, i);
  o <= w(0);
end architecture;
