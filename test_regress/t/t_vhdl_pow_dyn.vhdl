-- DESCRIPTION: Verilator: VHDL integer exponentiation with a run-time exponent
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity t is end entity;
architecture a of t is
  signal n : natural range 0 to 30 := 0;
  signal b : integer := 2;
  signal p, q : integer;
begin
  p <= 2 ** n;
  q <= b ** n;

  process
  begin
    wait for 1 ns;
    assert p = 1 and q = 1 report "zero" severity failure;
    n <= 5;
    b <= -3;
    wait for 1 ns;
    assert p = 32 and q = -243 report "five " & integer'image(q) severity failure;
    n <= 30;
    b <= 1;
    wait for 1 ns;
    assert p = 1073741824 and q = 1 report "thirty" severity failure;
    report "*-* All Finished *-*";
    wait;
  end process;
end architecture;
