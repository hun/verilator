-- DESCRIPTION: Verilator: VHDL string literal of an array of enumeration values
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The expected values are what GHDL and NVC both give

entity t is
end entity;

architecture sim of t is
  -- No literal is at the position of the logic value it spells
  type level_t is ('1', '0');
  type levels_t is array (natural range <>) of level_t;
  type grade_t is ('Z', 'a', '0', '1', none);
  type grades_t is array (positive range <>) of grade_t;

  constant LEVELS : levels_t := "10";
  constant GRADES : grades_t := "0aZ1";
  signal n : integer := 0;
  signal l : levels_t(0 to 1) := "10";
  signal wide, joined : levels_t(0 to 3);
  signal g : grades_t(1 to 2) := "Z1";
  signal chosen, selected_n : integer := 0;

  function is_10(x : levels_t) return boolean is
  begin
    return x = "10";
  end function;
  function index(x : levels_t := "10") return integer is
  begin
    case x is
      when "01" => return 1;
      when "10" => return 2;
      when others => return 3;
    end case;
  end function;
  function make(k : integer) return levels_t is
  begin
    return "01";
  end function;
begin
  with l select selected_n <= 1 when "10", 2 when "01", 3 when others;

  process
  begin
    wait for 1 ns;
    assert l(0) = '1' and l(1) = '0' and LEVELS(0) = '1' and LEVELS'length = 2
      report "value" severity failure;
    assert GRADES(1) = '0' and GRADES(2) = 'a' and GRADES(3) = 'Z' and GRADES(4) = '1'
      report "value" severity failure;
    assert l = "10" and "10" = l and not (l /= "10") and l /= "01" and l /= "100" and LEVELS = l
      report "equality" severity failure;
    assert g = "Z1" and g /= "11" and GRADES = "0aZ1" and g < "a0" and "ZZZ" < g and g > "Z"
      report "grades" severity failure;
    -- '1' is the lower of the two levels
    assert l < "01" and l > "11" and l <= "10" report "order" severity failure;
    assert levels_t'("10") = l and levels_t'("10") = "10" report "qualified" severity failure;
    assert is_10("10") and is_10(l) and not is_10("01") and make(n) = "01"
           and index = 2 and index("01") = 1
      report "call" severity failure;
    assert (l & "01") = "1001" and (l & '0') = "100" and ('0' & l) = "010"
      report "concatenation" severity failure;
    wide <= l & "11";
    joined <= '1' & "00" & '1';
    case l is
      when "01" => chosen <= 1;
      when "10" => chosen <= 2;
      when others => chosen <= 3;
    end case;
    l <= "01";
    wait for 1 ns;
    assert joined(0) = '1' and joined(1) = '0' and joined(2) = '0' and joined(3) = '1'
      report "literals" severity failure;
    assert wide = "1011" and wide(1) = '0' and l(0) = '0' and chosen = 2 and selected_n = 2
      report "assignment" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
  end process;
end architecture;
