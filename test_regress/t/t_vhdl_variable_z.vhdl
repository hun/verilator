-- DESCRIPTION: Verilator: VHDL 'Z' stored in a variable
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture sim of t is
  type arr_t is array (0 to 2) of std_logic;
  type rec_t is record
    bit0 : std_logic;
    vec : std_logic_vector(3 downto 0);
    num : integer;
  end record;
  type recs_t is array (0 to 1) of rec_t;

  signal one : std_logic := '1';
  signal n : integer := 2;
  signal zeros : std_logic_vector(3 downto 0) := "0000";
  signal s : arr_t;
  signal allv : std_logic_vector(3 downto 0);

  -- Which elements are '1', the only question a two-state model answers for 'Z'
  function ones(v : std_logic_vector) return bit_vector is
    variable r : bit_vector(v'range);
  begin
    for i in v'range loop
      if v(i) = '1' then
        r(i) := '1';
      end if;
    end loop;
    return r;
  end function;

  function ones(v : arr_t) return bit_vector is
    variable r : bit_vector(0 to 2);
  begin
    for i in r'range loop
      if v(i) = '1' then
        r(i) := '1';
      end if;
    end loop;
    return r;
  end function;

  function make(k : integer) return arr_t is
    variable l : arr_t;
  begin
    l := ('1', 'Z', '1');
    if k = 2 then
      l(0) := 'Z';
    end if;
    return l;
  end function;

  impure function pick(k : integer) return std_logic_vector is
    constant z : std_logic_vector(3 downto 0) := (one, 'Z', '1', one);
  begin
    if k = 2 then
      return z;
    end if;
    return "111Z";
  end function;

  procedure drive(x : out arr_t; y : inout arr_t; z : in arr_t) is
    variable init : arr_t := (one, 'Z', one);
  begin
    x := ('Z', '1', '1');
    y := (y(0), 'Z', z(1));
    assert ones(init) = "101" severity failure;
  end procedure;

begin
  process
    variable a, b : arr_t;
    variable v : std_logic_vector(3 downto 0);
    variable u : unsigned(3 downto 0);
    variable i : signed(0 to 2);
    variable r : rec_t;
    variable rs : recs_t;
    variable init : arr_t := (one, 'Z', '1');
    variable x, y, z : std_logic;
    variable same : boolean;
  begin
    assert ones(init) = "101" severity failure;
    init(2) := 'Z';
    assert ones(init) = "100" severity failure;
    -- Every position, positional, named and others
    a := ('Z', '1', '1');
    assert ones(a) = "011" severity failure;
    a := ('1', 'Z', '1');
    assert ones(a) = "101" severity failure;
    a := ('1', '0', 'Z');
    assert ones(a) = "100" severity failure;
    a := (1 => 'Z', others => '1');
    assert ones(a) = "101" severity failure;
    a := (0 => '1', others => 'Z');
    assert ones(a) = "100" severity failure;
    v := "1Z01";
    assert ones(v) = "1001" severity failure;
    v := one & "Z1" & one;
    assert ones(v) = "1011" severity failure;
    u := "11Z1";
    assert ones(std_logic_vector(u)) = "1101" severity failure;
    i := ('Z', '1', 'Z');
    assert ones(std_logic_vector(i)) = "010" severity failure;
    -- An element, a run-time element and slices
    v := "1111";
    v(0) := 'Z';
    v(n) := 'Z';
    assert ones(v) = "1010" severity failure;
    v(3 downto 2) := "Z1";
    v(n - 1 downto 0) := (others => 'Z');
    assert ones(v) = "0100" severity failure;
    -- Records
    r := ('1', "1Z01", 7);
    assert r.bit0 = '1' and ones(r.vec) = "1001" and r.num = 7 severity failure;
    r.vec := (others => 'Z');
    assert r.bit0 = '1' and ones(r.vec) = "0000" and r.num = 7 severity failure;
    rs := (('1', "1Z01", 7), ('Z', "111Z", 9));
    assert ones(rs(0).vec) = "1001" and rs(0).num = 7 severity failure;
    assert rs(1).bit0 /= '1' and ones(rs(1).vec) = "1110" and rs(1).num = 9 severity failure;
    -- An aggregate target and conditional assignments
    (x, y, z) := std_logic_vector'("1Z1");
    assert x = '1' and y /= '1' and z = '1' severity failure;
    a := ('1', '1', 'Z') when n = 3 else ('Z', '1', one);
    assert ones(a) = "011" severity failure;
    case n is
      when 1 => a := ('Z', '1', '1');
      when others => a := ('1', 'Z', one);
    end case;
    assert ones(a) = "101" severity failure;
    -- Function results and procedure parameters
    a := make(n);
    assert ones(a) = "001" severity failure;
    a := make(1);
    assert ones(a) = "101" severity failure;
    v := pick(n);
    assert ones(v) = "1011" severity failure;
    b := ('1', '1', '1');
    drive(a, b, ('1', 'Z', '1'));
    assert ones(a) = "011" and ones(b) = "100" severity failure;
    -- A comparison with a 'Z' literal is exact, so '0' does not match it
    same := zeros = "000Z";
    assert not same severity failure;
    same := zeros /= "000Z";
    assert same severity failure;
    same := (zeros & 'Z') = "00000";
    assert not same severity failure;
    same := (zeros & 'Z') = "0000Z";
    assert same severity failure;
    -- A variable read by a signal assignment
    a := ('1', 'Z', '1');
    s <= a;
    wait for 1 ns;
    assert ones(s) = "101" severity failure;
    assert ones(allv) = "1101" severity failure;
    zeros <= "0010";
    wait for 1 ns;
    assert ones(allv) = "0000" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
  end process;

  process (all)
    variable v : std_logic_vector(3 downto 0);
  begin
    v := (others => 'Z');
    if zeros = "0000" then
      v := "11Z1";
    end if;
    allv <= v;
  end process;
end architecture;
