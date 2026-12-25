-- DESCRIPTION: Verilator: VHDL slices and choices next to the illegal ones
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

entity pick is
  port (
    a : in std_logic_vector;
    y : out std_logic_vector(1 downto 0)
  );
end entity;

architecture rtl of pick is
begin
  -- Only the alternative for the direction of the actual runs
  process (a) is
  begin
    case a'ascending is
      when true => y <= a(0 to 1);
      when false => y <= a(7 downto 6);
    end case;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity t is
end entity;

architecture sim of t is
  type mem_t is array (0 to 2) of std_logic_vector(3 downto 0);
  type rec_t is record
    f : std_logic_vector(0 to 3);
  end record;
  constant STRING_BITS : std_logic_vector := "10100101";  -- 0 to 7
  constant AGGREGATE : std_logic_vector := ('1', '0', '1');  -- 0 to 2
  constant TEXT_C : string := "hello";  -- 1 to 5
  signal down : std_logic_vector(7 downto 0) := "11000101";
  signal up : std_logic_vector(0 to 7) := "11000101";
  signal mem : mem_t := (others => "1010");
  signal rec : rec_t := (f => "0111");
  signal b : bit := '1';
  signal bv : bit_vector(1 downto 0) := "10";
  signal ok : boolean := true;
  signal y_down, y_up : std_logic_vector(1 downto 0);

  -- The branch for the other direction does not run
  function first(x : std_logic_vector) return std_logic_vector is
  begin
    if x'ascending then
      return x(0 to 3);
    else
      return x(7 downto 4);
    end if;
  end function;

  procedure check(x : in std_logic_vector) is
    alias y : std_logic_vector(0 to x'length - 1) is x;
  begin
    assert y(0 to 3) = "1100" severity failure;
    if x'ascending then
      assert x(0 to 3) = "1100" severity failure;
    else
      assert x(7 downto 4) = "1100" severity failure;
    end if;
  end procedure;
begin
  u_down : entity work.pick port map (a => down, y => y_down);
  u_up : entity work.pick port map (a => up, y => y_up);

  process is
    alias as_up : std_logic_vector(0 to 7) is down;
    alias as_down : std_logic_vector(7 downto 0) is up;
    variable seen : integer := 0;
  begin
    wait for 1 ns;
    assert y_down = "11" and y_up = "11" severity failure;
    assert STRING_BITS(0 to 3) = "1010" severity failure;
    assert AGGREGATE(1 to 2) = "01" severity failure;
    assert TEXT_C(2 to 3) = "el" severity failure;
    assert as_up(1 to 3) = "100" severity failure;
    assert as_down(7 downto 5) = "110" severity failure;
    assert first(down) = "1100" and first(up) = "1100" severity failure;
    check(down);
    check(up);
    assert mem(1)(2 downto 1) = "01" and rec.f(1 to 2) = "11" severity failure;
    mem(1 to 2) <= (others => "0110");
    wait for 1 ns;
    assert mem(0) = "1010" and mem(2) = "0110" severity failure;
    -- A bit, a Boolean and an array of bits have no other values to cover
    case b is
      when '0' => null;
      when '1' => seen := seen + 1;
    end case;
    case bv is
      when "00" | "01" | "11" => null;
      when "10" => seen := seen + 1;
    end case;
    case bv & b is
      when "000" | "001" | "010" | "011" => null;
      when "100" | "110" | "111" => null;
      when "101" => seen := seen + 1;
    end case;
    case bv ?= "10" is
      when '0' => null;
      when '1' => seen := seen + 1;
    end case;
    case ok and b = '1' is
      when false => null;
      when true => seen := seen + 1;
    end case;
    case to_bit(up(0)) is
      when '0' => null;
      when '1' => seen := seen + 1;
    end case;
    assert seen = 6 severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
  end process;
end architecture;
