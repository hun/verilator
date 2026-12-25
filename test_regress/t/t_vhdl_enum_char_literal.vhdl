-- DESCRIPTION: Verilator: a character literal beside a part of an enumeration value
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The expected values are what GHDL and NVC both give

entity t is
end entity t;

architecture sim of t is
  -- No literal is at the position of the logic value it spells
  type mvl is ('X', '0', '1', 'Z');
  type mvls is array (0 to 2) of mvl;
  type rec is record
    f : mvl;
    g : mvls;
  end record;
  signal sig : mvls := ('1', '0', 'Z');
  signal sel, when1, when2 : integer := 0;

  function same(c : mvl) return mvl is
  begin
    return c;
  end function;
  function triple return mvls is
  begin
    return ('1', '0', 'Z');
  end function;
  function code(c : mvl) return integer is
  begin
    if c = '1' then
      return 1;
    end if;
    return mvl'pos(c) * 10;
  end function;
begin
  with sig(0) select sel <= 1 when '0', 2 when '1', 3 when others;
  when1 <= 1 when sig(1) = '0' else 2;
  when2 <= 1 when 'Z' = sig(2) else 2;

  process
    variable v : mvls;
    variable r : rec;
    alias first : mvl is v(0);
  begin
    v := ('1', '0', 'Z');
    r := (f => '1', g => ('Z', '1', '0'));

    assert v(0) = '1' and '1' = v(0) and not (v(0) /= '1') report "element" severity failure;
    assert v(1) < '1' and not (v(1) > '1') and v(2) >= 'Z' and '0' <= v(1)
      report "ordering" severity failure;
    assert r.f = '1' and '1' = r.f and r.g(0) = 'Z' and r.g(1) = '1'
      report "field" severity failure;
    assert triple(0) = '1' and '1' = triple(0) and same('1') = '1' and same('Z') = r.g(0)
      report "function result" severity failure;
    assert first = '1' and '1' = first report "alias" severity failure;
    assert code(v(0)) = 1 and code(r.f) = 1 and code('0') = 10 report "actual" severity failure;

    case v(0) is
      when '0' => report "bad" severity failure;
      when '1' => null;
      when others => report "case of an element" severity failure;
    end case;
    case r.f is
      when 'X' | 'Z' => report "case of a field" severity failure;
      when others => null;
    end case;
    case r.g(1) is
      when '0' to '1' => null;
      when others => report "case of a range" severity failure;
    end case;

    v(0) := 'Z';
    r.g(2) := '1';
    first := '0';
    assert v(0) = '0' and r.g(2) = '1' and mvl'pos(r.g(2)) = 2
      report "assignment" severity failure;

    wait for 1 ns;
    assert sel = 2 and when1 = 1 and when2 = 1 report "concurrent" severity failure;
    report "all literals matched";
    wait;
  end process;
end architecture sim;
