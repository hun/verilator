-- DESCRIPTION: Verilator: run-time slices of arrays with wide elements
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture rtl of t is
  type ivec is array (natural range <>) of integer;
  type bytes is array (natural range <>) of std_logic_vector(7 downto 0);
  type nest is array (natural range <>) of bytes(0 to 1);
  type color is (red, green, blue);
  type colors is array (natural range <>) of color;
  type rec is record
    s : string(1 to 4);
    v : ivec(0 to 3);
  end record;

  signal i : integer := 1;
  signal st : string(1 to 8) := "abcdefgh";
  signal up : ivec(0 to 5) := (1, 2, 3, 4, 5, 6);
  signal down : ivec(9 downto 4) := (1, 2, 3, 4, 5, 6);
  signal by : bytes(0 to 3) := (x"01", x"02", x"03", x"04");
  signal ns2 : nest(0 to 2) := ((x"01", x"02"), (x"03", x"04"), (x"05", x"06"));
  signal co : colors(0 to 3) := (blue, red, green, blue);
  signal r : rec := ("wxyz", (1, 2, 3, 4));
  signal lv : std_logic_vector(15 downto 0) := x"1234";
  signal conc : string(1 to 3);
  signal clk : std_logic := '0';
  signal reg : ivec(0 to 5) := (others => 0);

  -- The elements as decimal digits, which reads the slice by its own range
  function digits(v : ivec) return integer is
    variable n : integer := 0;
  begin
    for k in v'range loop
      n := n * 10 + v(k);
    end loop;
    return n;
  end function;

  function kind(v : ivec) return integer is
  begin
    return 1;
  end function;

  function kind(v : bytes) return integer is
  begin
    return 2;
  end function;

  function ends(v : ivec) return integer is
  begin
    return v(v'left) * 10 + v(v'right);
  end function;

  function local(n : integer; v : ivec) return integer is
    variable a : ivec(0 to 5) := v;
    variable b : ivec(0 to 1);
  begin
    b := a(n to n + 1);
    a(n to n + 1) := (0, 9);
    return digits(a) + digits(b) * 1000000;
  end function;

  function part(n : integer; s : string) return string is
  begin
    return s(n to n + 2);
  end function;

  procedure add(v : inout ivec) is
  begin
    for k in v'range loop
      v(k) := v(k) + 5;
    end loop;
  end procedure;
begin
  conc <= st(i to i + 2);

  process (clk)
  begin
    if rising_edge(clk) then
      reg(i to i + 1) <= up(i + 1 to i + 2);
    end if;
  end process;

  process
    variable v : ivec(0 to 5);
    variable w : ivec(9 downto 4);
    variable s : string(1 to 8);
    variable b : bytes(0 to 1);
    variable c : colors(0 to 1);
    variable bits : std_logic_vector(15 downto 0);
  begin
    wait for 1 ns;
    i <= 2;
    clk <= '1';
    wait for 1 ns;
    -- Reads of signals
    assert st(i to i + 2) = "bcd" and conc = "bcd" severity failure;
    assert digits(up(i to i + 1)) = 34 severity failure;
    assert digits(down(i + 5 downto i + 3)) = 345 severity failure;
    assert digits(down(i * 2 + 4 downto i * 2 + 3)) = 23 severity failure;
    b := by(i to i + 1);
    assert b(0) = x"03" and b(1) = x"04" severity failure;
    c := co(i - 1 to i);
    assert c(0) = red and c(1) = green severity failure;
    assert r.s(i + 1 to i + 2) = "yz" and digits(r.v(i - 1 to i)) = 23 severity failure;
    assert reg(1) = 0 and reg(2) = 4 and reg(3) = 5 severity failure;
    -- Elements of a slice keep their indices
    assert up(i to i + 1)(i + 1) = 4 and up(i to i + 1)(2) = 3 severity failure;
    assert lv(i + 3 downto i)(i + 2) = '1' and lv(i + 3 downto i)(i + 1) = '0' severity failure;
    assert ns2(i - 1 to i)(i)(1) = x"06" and ns2(i)(i - 2 to i - 1)(0) = x"05" severity failure;
    -- Writes of variables and signals
    v := up;
    v(i to i + 1) := (8, 9);
    assert digits(v) = 128956 severity failure;
    w := down;
    w(i + 5 downto i + 4) := up(i to i + 1);
    assert digits(w) = 123456 and w(7 downto 6) = (3, 4) severity failure;
    s := st;
    s(i to i + 2) := "XYZ";
    assert s = "aXYZefgh" severity failure;
    bits := lv;
    bits(i + 7 downto i)(i + 5 downto i + 4) := "11";
    assert bits = x"12f4" severity failure;
    by(i - 1 to i) <= (x"0a", x"0b");
    down(i + 3 downto i + 2) <= (7, 8);
    wait for 1 ns;
    assert by(0) = x"01" and by(1) = x"0a" and by(2) = x"0b" and by(3) = x"04" severity failure;
    assert digits(down) = 123478 severity failure;
    -- A width of run time
    v := up;
    v(0 to i) := (others => 7);
    assert digits(v) = 777456 severity failure;
    s := st;
    s(2 to i + 1) := (others => 'x');
    assert s = "axxdefgh" severity failure;
    -- Subprograms: locals, results, actuals and overloads
    assert local(i, up) = 34000000 + 120956 severity failure;
    assert part(i, st) = "bcd" severity failure;
    assert ends(up(i to i + 2)) = 35 and kind(by(i to i + 1)) = 2 severity failure;
    v := up;
    add(v(i to i + 1));
    assert v(1) = 2 and v(2) = 8 and v(3) = 9 and v(4) = 5 severity failure;
    -- Operators
    assert up(i to i + 1) = up(2 to 3) and up(i to i + 1) /= (3, 5) severity failure;
    assert st(i to i + 1) & "-" & st(i + 2 to i + 3) = "bc-de" severity failure;
    report "done";
    std.env.finish;
  end process;
end architecture;
