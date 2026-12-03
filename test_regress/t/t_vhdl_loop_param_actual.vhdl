-- DESCRIPTION: Verilator: a function called with a loop parameter as its actual
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The formal's value depends on the sign and magnitude of its argument, so a
-- mis-bound actual shows as a wrong result, not as a wrapped one. The expected
-- value is computed inline from the loop parameter, never through a call, so
-- that a fault in the binding cannot make both sides agree.

library ieee;
use ieee.std_logic_1164.all;

entity t is
  port (o : out integer);
end entity t;

architecture rtl of t is
  function f(v : integer) return integer is
  begin
    if v < 0 then
      return v * 3 - 7;
    else
      return v * 5 + 2;
    end if;
  end function f;
begin
  process
    variable e : integer;
    variable v : integer;
    variable total : integer := 0;
  begin
    wait for 1 ns;
    for i in -3 to 2 loop
      e := f(i);
      if i < 0 then
        assert e = i * 3 - 7 report "ascending loop parameter actual" severity failure;
      else
        assert e = i * 5 + 2 report "ascending loop parameter actual" severity failure;
      end if;
      total := total + e;
    end loop;
    for i in 2 downto -3 loop
      e := f(i);
      if i < 0 then
        assert e = i * 3 - 7 report "descending loop parameter actual" severity failure;
      else
        assert e = i * 5 + 2 report "descending loop parameter actual" severity failure;
      end if;
      total := total + e;
    end loop;
    for i in -3 to 2 loop
      v := i;
      e := f(v);
      if i < 0 then
        assert e = i * 3 - 7 report "ascending variable actual" severity failure;
      else
        assert e = i * 5 + 2 report "ascending variable actual" severity failure;
      end if;
      total := total + e;
    end loop;
    o <= total;
    std.env.finish;
    wait;
  end process;
end architecture rtl;
