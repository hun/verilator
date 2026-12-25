-- DESCRIPTION: Verilator: elements and slices of package objects by expanded name
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package k is
  type ivec is array (natural range <>) of integer;
  type imat is array (0 to 1, 0 to 2) of integer;
  type nest is array (0 to 1) of ivec(0 to 2);
  type bytes is array (natural range <>) of std_logic_vector(7 downto 0);
  type rec is record
    x : integer;
    v : std_logic_vector(3 downto 0);
    a : ivec(0 to 1);
  end record;
  type recs is array (0 to 1) of rec;
  constant g : ivec(0 to 3) := (5, 1, 7, 3);
  constant b : std_logic_vector(7 downto 0) := "10100101";
  constant m : imat := ((1, 2, 3), (4, 5, 6));
  constant n : nest := ((1, 2, 3), (4, 5, 6));
  constant s : bytes(0 to 2) := (x"12", x"34", x"56");
  constant r : recs := ((9, "1010", (3, 4)), (8, "0101", (6, 7)));
  constant str : string(1 to 5) := "hello";
  signal sv : std_logic_vector(3 downto 0) := "0110";
  signal sb : bytes(0 to 1) := (x"9a", x"bc");
  function f(i : integer) return integer;
end package;

package body k is
  function f(i : integer) return integer is
  begin
    return i + 1;
  end function;
end package body;

package gp is
  generic (w : integer);
  type ivec is array (natural range <>) of integer;
  constant g : ivec(0 to 1) := (w, w + 1);
end package;

package pi is new work.gp generic map (w => 4);

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity sub is
  generic (
    n : integer;
    v : std_logic_vector(3 downto 0)
  );
  port (
    i : in integer;
    o : out integer
  );
end entity;

architecture rtl of sub is
begin
  o <= n + to_integer(unsigned(v)) + i;
end architecture;

library ieee;
library work;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture rtl of t is
  signal i : integer := 2;
  signal calls : integer := 0;
  signal conc, sel, inst, gen : integer := 0;
  signal sized : std_logic_vector(work.k.g(0) downto 0);

  -- A visible function with the name of a package object
  function g(i : integer) return integer is
  begin
    return 99;
  end function;

  procedure take(x : std_logic; y : integer; z : std_logic_vector; signal n : inout integer) is
  begin
    if x = '1' and y = 7 and z = "1010" then
      n <= n + 1;
    end if;
  end procedure;
begin
  conc <= work.k.g(2) when work.k.b(0) = '1' else 0;
  with work.k.g(1) select sel <= 10 when 1, 20 when others;
  u_sub : entity work.sub
    generic map (n => work.k.g(3), v => work.k.b(3 downto 0))
    port map (i => work.k.m(1, 1), o => inst);
  g_on : if work.k.g(0) = 5 generate
    gen <= work.k.n(1)(0);
  end generate;

  process
    variable sum : integer := 0;
  begin
    wait for 1 ns;
    -- A condition and a procedure call
    if work.k.b(0) = '1' then
      sum := 1;
    end if;
    assert sum = 1 severity failure;
    take(work.k.b(0), work.k.g(2), work.k.b(7 downto 4), calls);
    wait for 1 ns;
    assert calls = 1 severity failure;
    -- Elements at static and run-time indices
    assert work.k.g(0) = 5 and work.k.g(i) = 7 severity failure;
    assert work.k.m(1, 2) = 6 and work.k.m(1, i) = 6 and work.k.n(1)(i) = 6 severity failure;
    assert work.k.b(1) = '0' and work.k.b(i) = '1' severity failure;
    assert work.k.s(1) = x"34" and work.k.s(i)(6 downto 4) = "101" severity failure;
    -- Record fields behind an index
    assert work.k.r(1).x = 8 and work.k.r(0).a(1) = 4 and work.k.r(1).v(3) = '0' severity failure;
    -- Slices
    assert work.k.b(3 downto 0) = "0101" and work.k.str(2 to 3) = "el" severity failure;
    assert to_integer(unsigned(work.k.r(0).v(3 downto 2))) = 2 severity failure;
    -- Attributes
    assert work.k.g'length = 4 and work.k.s(1)'length = 8 and work.k.r(1).v'left = 3
      severity failure;
    sum := 0;
    for j in work.k.g'range loop
      sum := sum + work.k.g(j);
    end loop;
    assert sum = 16 severity failure;
    -- Choices, where a slice is a value and not a range
    case i + 3 is
      when work.k.g(1) | work.k.g(3) => sum := 1;
      when work.k.g(0) => sum := 2;
      when others => sum := 3;
    end case;
    assert sum = 2 severity failure;
    case work.k.sv is
      when work.k.b(3 downto 0) => sum := 1;
      when work.k.b(6 downto 3) => sum := 2;
      when "0110" => sum := 3;
      when others => sum := 4;
    end case;
    assert sum = 3 severity failure;
    -- Functions and homographs
    assert g(0) = 99 and work.k.f(work.k.g(0)) = 6 severity failure;
    assert work.pi.g(1) = 5 severity failure;
    -- Signals
    assert work.k.sv(1) = '1' and work.k.sv(2 downto 0) = "110" and work.k.sb(1)(7) = '1'
      severity failure;
    work.k.sv(0) <= '1';
    work.k.sb(0) <= x"55";
    wait for 1 ns;
    assert work.k.sv = "0111" and work.k.sb(0) = x"55" severity failure;
    -- Concurrent uses
    assert conc = 7 and sel = 10 and inst = 13 and gen = 4 severity failure;
    assert sized'length = 6 severity failure;
    report "done";
    std.env.finish;
  end process;
end architecture;
