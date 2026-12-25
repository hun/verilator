-- DESCRIPTION: Verilator: a VHDL function that prints a line gives a constant its value
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- poc's wide adder prints the plan it computes for a constant that ranges depend on.

use std.textio.all;

entity top is
end entity top;

architecture sim of top is
  type plan_t is array (natural range <>) of integer;

  impure function plan return plan_t is
    variable res : plan_t(0 to 2);
    variable l : line;
  begin
    write(l, string'("plan"));
    for i in res'range loop
      res(i) := (i + 1) * 4;
      write(l, res(i));
    end loop;
    writeline(output, l);
    return res;
  end function plan;

  -- Its own procedure of that name is no output
  function collect (a : integer) return integer is
    variable sum : integer := 0;
    procedure write (x : in integer) is
    begin
      sum := sum + x;
    end procedure write;
  begin
    write(a);
    write(a * 2);
    return sum;
  end function collect;

  constant c : plan_t(0 to 2) := plan;
  constant collected : integer := collect(4);
  signal v : bit_vector(c(1) - 1 downto 0);
begin
  process
  begin
    wait for 1 ns;
    assert c(0) = 4 and c(2) = 12 report "plan" severity failure;
    assert v'length = 8 report "range" severity failure;
    assert collected = 12 report "procedure" severity failure;
    report "scopes done";
    wait;
  end process;
end architecture sim;
