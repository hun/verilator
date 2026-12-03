-- DESCRIPTION: Verilator: VHDL case and selected choices with integer ranges
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- Every range form of a choice on an integer selector: positive, negative,
-- descending, and a range mixed with single values in one alternative, in a
-- process case, a selected assignment, and a function case that runs at
-- simulation time (IEEE 1076-2008 10.9, 10.5.4). The expected values are what
-- GHDL produces for the same source.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity dut is
  port (
    x : in  integer;
    c : out integer;
    s : out integer;
    f : out integer
  );
end entity;

architecture rtl of dut is
  -- The same choices at run time in a function body
  function classify(v : integer) return integer is
  begin
    case v is
      when -40 to -21          => return 1;
      when -20 to -1           => return 2;
      when 0                   => return 3;
      when 1 to 20             => return 4;
      when 25 downto 21        => return 5;
      when 26 | 27 to 29 | 30  => return 6;
      when others              => return 0;
    end case;
  end function;
begin
  -- Case statement: positive, negative and descending ranges, and a range
  -- mixed with single values in one alternative
  p_case : process (all)
  begin
    case x is
      when -40 to -21          => c <= 1;
      when -20 to -1           => c <= 2;
      when 0                   => c <= 3;
      when 1 to 20             => c <= 4;
      when 25 downto 21        => c <= 5;
      when 26 | 27 to 29 | 30  => c <= 6;
      when others              => c <= 0;
    end case;
  end process;

  -- The same choices in a selected signal assignment
  with x select
    s <= 1 when -40 to -21,
         2 when -20 to -1,
         3 when 0,
         4 when 1 to 20,
         5 when 25 downto 21,
         6 when 26 | 27 to 29 | 30,
         0 when others;

  f <= classify(x);
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture sim of t is
  signal x : integer := 0;
  signal c, s, f : integer := 0;
begin
  u : entity work.dut port map (x => x, c => c, s => s, f => f);

  stim : process
    variable expect : integer;
  begin
    wait for 1 ns;
    for v in -50 to 50 loop
      x <= v;
      wait for 1 ns;
      -- What the choices above select for v
      if v >= -40 and v <= -21 then
        expect := 1;
      elsif v >= -20 and v <= -1 then
        expect := 2;
      elsif v = 0 then
        expect := 3;
      elsif v >= 1 and v <= 20 then
        expect := 4;
      elsif v >= 21 and v <= 25 then
        expect := 5;
      elsif v = 26 or (v >= 27 and v <= 29) or v = 30 then
        expect := 6;
      else
        expect := 0;
      end if;
      assert c = expect
        report "case at " & integer'image(v) & " gave " & integer'image(c) severity failure;
      assert s = expect
        report "selected assignment at " & integer'image(v) & " gave " & integer'image(s)
        severity failure;
      assert f = expect
        report "function case at " & integer'image(v) & " gave " & integer'image(f)
        severity failure;
    end loop;
    report "t_vhdl_case_range_cmp finished";
    std.env.finish;
    wait;
  end process;
end architecture;
