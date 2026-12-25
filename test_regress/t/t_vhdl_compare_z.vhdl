-- DESCRIPTION: Verilator: VHDL comparison with 'Z'
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The expected values are what GHDL and NVC both give

library ieee;
use ieee.std_logic_1164.all;

-- Compares its ports and generics
entity watch is
  generic (
    g_z : std_logic := 'Z';
    g_0 : std_logic := '0'
  );
  port (
    i : in std_logic;
    v : in std_logic_vector(1 downto 0);
    o : out std_logic;
    io : inout std_logic;
    hits : out integer
  );
end entity;

architecture rtl of watch is
begin
  o <= i;
  hits <= 1 when i = 'Z' or 'Z' = v(1) or v = "ZZ" or o = 'Z' or i = g_z or g_0 = 'Z'
                 or io = 'Z'
          else 2;
  no_z : if g_0 = 'Z' generate
    assert false report "generic" severity failure;
  end generate;
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity pad is
  port (
    en, d : in std_logic;
    io : inout std_logic;
    free : out boolean
  );
end entity;

architecture rtl of pad is
begin
  io <= d when en = '1' else 'Z';
  free <= io = 'Z';
end architecture;

library ieee;
use ieee.std_logic_1164.all;

entity t is
end entity;

architecture sim of t is
  type arr_t is array (0 to 1) of std_logic;
  type mem_t is array (0 to 1) of std_logic_vector(1 downto 0);
  type rec_t is record
    b : std_logic;
    v : std_logic_vector(1 downto 0);
  end record;
  constant HIZ : std_logic := 'Z';
  constant ZV : std_logic_vector(1 downto 0) := "Z0";
  constant ZR : rec_t := ('Z', "00");

  signal n : integer := 1;
  signal s : std_logic := '0';
  signal vec : std_logic_vector(3 downto 0) := "0000";
  signal arr : arr_t := ('0', '0');
  signal mem : mem_t := ("00", "00");
  signal rec : rec_t := ('0', "00");
  signal plain, o : std_logic;
  signal hits, chosen, woken : integer := 0;

  signal en, d : std_logic := '0';
  signal cond, proc, two, pin : std_logic;
  signal part : std_logic_vector(1 downto 0);
  signal free : boolean;

  function invert(x : std_logic) return std_logic is
  begin
    return not x;
  end function;
  function is_z(x : std_logic) return boolean is
  begin
    return x = 'Z';
  end function;
begin
  plain <= s;
  u_watch : entity work.watch
    port map (i => s, v => vec(1 downto 0), o => o, io => plain, hits => hits);
  chosen <= 1 when s = 'Z' else 2 when 'Z' /= s else 3;
  process
  begin
    wait until s /= 'Z' and s = '1';
    woken <= 1;
    wait until s = 'Z';
    woken <= 2;
    wait;
  end process;

  -- Signals that a driver releases
  cond <= d when en = '1' else 'Z';
  process (en, d)
  begin
    if en = '1' then
      proc <= d;
    else
      proc <= 'Z';
    end if;
  end process;
  two <= d when en = '1' else 'Z';
  two <= '0' when d = '1' and en = '0' else 'Z';
  part(0) <= d when en = '1' else 'Z';
  part(1) <= d;
  u_pad : entity work.pad port map (en => en, d => d, io => pin, free => free);

  process
    variable x : std_logic := '0';
    variable xv : std_logic_vector(3 downto 0) := "0000";
    variable xa : arr_t := ('0', '0');
    variable xr : rec_t := ('0', "00");

    procedure check_bus(released : boolean) is
    begin
      assert (cond = 'Z') = released and (cond /= 'Z') = not released
        report "conditional driver" severity failure;
      assert ('Z' = proc) = released report "process driver" severity failure;
      assert (two = 'Z') = (released and d = '0') report "two drivers" severity failure;
      assert (part(0) = 'Z') = released and part(1) /= 'Z' report "part" severity failure;
      assert (part = "0Z") = (released and d = '0') report "vector" severity failure;
      assert (pin = 'Z') = released and free = released report "port" severity failure;
      assert (not cond) /= 'Z' and (cond and d) /= 'Z' report "operator" severity failure;
      assert is_z(cond) = released report "actual" severity failure;
    end procedure;
  begin
    for i in 0 to 1 loop
      wait for 1 ns;
      -- A value of '0' and then one of '1'
      assert not (s = 'Z') and not ('Z' = s) and s /= 'Z' and 'Z' /= s
        report "signal" severity failure;
      assert not (x = 'Z') and x /= HIZ and ZV(1) /= x and x /= ZR.b
        report "variable" severity failure;
      assert vec(n) /= 'Z' and vec(3) /= 'Z' and xv(n) /= 'Z' report "element" severity failure;
      assert vec /= "ZZZZ" and vec(1 downto 0) /= "ZZ" and xv /= (xv'range => 'Z')
        report "vector" severity failure;
      assert arr(n) /= 'Z' and mem(n)(0) /= 'Z' and mem(0) /= "ZZ" and xa(n) /= 'Z'
             and arr /= arr_t'('Z', 'Z')
        report "array" severity failure;
      assert rec.b /= 'Z' and rec.v(n) /= 'Z' and rec /= ZR and xr.b /= 'Z' and xr /= ZR
             and rec /= rec_t'('Z', "ZZ")
        report "record" severity failure;
      assert invert(s) /= 'Z' and (s and x) /= 'Z' and not is_z(s) and is_z('Z')
        report "function" severity failure;
      assert (s ?= 'Z') /= '1' and (s ?= 'Z') /= '0' and (HIZ ?/= s) /= '1' and (s ?= '-') = '1'
        report "matching" severity failure;
      assert hits = 2 and chosen = 2 and woken = i report "concurrent" severity failure;
      s <= '1';
      vec <= "1111";
      arr <= ('1', '1');
      mem <= ("11", "11");
      rec <= ('1', "11");
      x := '1';
      xv := "1111";
      xa := ('1', '1');
      xr := ('1', "11");
    end loop;

    for i in 0 to 1 loop
      wait for 1 ns;
      check_bus(true);
      en <= '1';
      wait for 1 ns;
      check_bus(false);
      en <= '0';
      d <= '1';
    end loop;
    report "*-* All Finished *-*";
    std.env.finish;
  end process;
end architecture;
