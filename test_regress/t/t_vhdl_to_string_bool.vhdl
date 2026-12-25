-- DESCRIPTION: Verilator: VHDL to_string of run-time boolean and vector expressions
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

entity t is end entity;
architecture sim of t is
  signal a, b : boolean;
  signal x : std_logic_vector(3 downto 0);
  signal l, m : std_logic;
  signal n : integer := 0;

  function f(v : integer) return boolean is
  begin
    return v > 0;
  end function;
begin
  process
  begin
    a <= true;
    x <= "1010";
    l <= '1';
    m <= '0';
    n <= 3;
    wait for 1 ns;
    report to_string(a);
    report to_string(b);
    report to_string(a and b);
    report to_string(not a);
    report to_string(a xor b);
    report to_string(n = 3);
    report to_string((n > 5) or b);
    report to_string(f(n));
    report to_string(true);
    report to_string(x = "1010");
    report to_string(now < 100 ns);
    report to_string(l and m);
    report to_string(not x);
    report to_string((and x));
    report "a=" & to_string(a) & " x=" & to_string(x) & " r=" & to_string(l = '1');
    report "*-* All Finished *-*";
    wait;
  end process;
end architecture;
