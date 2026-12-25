-- DESCRIPTION: Verilator: a VHDL package body uses the operators its own clauses make visible
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- std_logic_signed is used by the package body alone, so only its comparison is a signed one.

library ieee;
use ieee.std_logic_1164.all;

package p is
  function less_signed (a, b : std_logic_vector) return integer;
end package p;

library ieee;
use ieee.std_logic_1164.all;
use ieee.std_logic_signed.all;

package body p is
  function less_signed (a, b : std_logic_vector) return integer is
  begin
    if a < b then
      return 1;
    end if;
    return 0;
  end function less_signed;
end package body p;

library ieee;
use ieee.std_logic_1164.all;
use work.p.all;

entity top is
end entity top;

architecture sim of top is
  constant minus8 : std_logic_vector(3 downto 0) := "1000";
  constant one : std_logic_vector(3 downto 0) := "0001";
  constant c : integer := less_signed(minus8, one);
  signal s : std_logic_vector(3 downto 0) := "1000";
begin
  process
  begin
    wait for 1 ns;
    assert c = 1 report "constant" severity failure;
    assert less_signed(minus8, one) = 1 report "static" severity failure;
    assert less_signed(one, minus8) = 0 report "static, swapped" severity failure;
    assert less_signed(s, one) = 1 report "run time" severity failure;
    assert less_signed(one, s) = 0 report "run time, swapped" severity failure;
    assert not (s < one) report "predefined" severity failure;
    report "scopes done";
    wait;
  end process;
end architecture sim;
