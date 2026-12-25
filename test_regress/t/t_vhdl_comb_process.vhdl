-- DESCRIPTION: Verilator: VHDL a combinational process becomes a combinational block
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

-- A process that reads and drives a port
entity comb_add is
  port (a : in integer; y : out integer);
end entity;

architecture rtl of comb_add is
begin
  process (a)
  begin
    y <= a + 100;
  end process;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture sim of t is
  type rec_t is record
    valid : std_logic;
    data : unsigned(7 downto 0);
  end record;
  type mem_t is array (0 to 255) of rec_t;
  type state_t is (s0, s1, s2);
  signal clk : std_logic := '0';
  signal rst_pipe : std_logic := '1';
  signal rst : std_logic := '1';
  signal mem : mem_t := (others => (valid => '0', data => x"00"));
  signal addr : unsigned(7 downto 0) := (others => '0');
  -- An explicit initial value on a signal the process drives
  signal rdata : unsigned(7 downto 0) := x"5a";
  signal onehot : std_logic_vector(3 downto 0) := "1111";
  signal state : state_t := s2;
  signal nxt : state_t := s2;
  signal parts : unsigned(7 downto 0) := x"ff";
  signal bits : std_logic_vector(3 downto 0) := "1111";
  signal kons : integer := 3;
  signal sum : integer := 7;
  signal total : integer := 0;
  alias top_bit : std_logic is addr(1);
  signal alias_bit : std_logic := '1';
begin
  process (clk)
  begin
    if rising_edge(clk) then
      mem(to_integer(addr)) <= (valid => addr(0), data => addr + 16);
      addr <= addr + 1;
      if addr = 5 then
        addr <= (others => '0');
      end if;
      rst_pipe <= '0';
      rst <= rst_pipe;
    end if;
  end process;

  -- The reset is itself a register, which leaves the clocked data unaffected
  process (clk, rst)
  begin
    if rst = '1' then
      state <= s0;
      total <= 0;
    elsif rising_edge(clk) then
      state <= nxt;
      total <= total + to_integer(rdata);
    end if;
  end process;

  -- The later of two assignments wins
  read_mem : process (all)
    variable word : rec_t;
  begin
    word := mem(to_integer(addr));
    rdata <= word.data;
    if word.valid = '0' then
      rdata <= (others => '0');
    end if;
  end process;

  decode : process (all)
  begin
    onehot <= (others => '0');
    onehot(to_integer(addr(1 downto 0))) <= '1';
  end process;

  next_state : process (state)
  begin
    case state is
      when s0 => nxt <= s1;
      when s1 => nxt <= s2;
      when s2 => nxt <= s0;
    end case;
  end process;

  by_parts : process (addr)
  begin
    if addr(0) = '1' then
      parts(3 downto 0) <= addr(3 downto 0);
      parts(7 downto 4) <= x"a";
    else
      for i in parts'range loop
        parts(i) <= addr(7 - i);
      end loop;
    end if;
  end process;

  -- Each process drives its own bit
  gen : for i in 0 to 3 generate
    process (all)
    begin
      bits(i) <= addr(i) xor '1';
    end process;
  end generate;

  constant_only : process (addr)
    constant k : integer := 12;
  begin
    kons <= k;
  end process;

  through_alias : process (all)
  begin
    alias_bit <= top_bit;
  end process;

  u_add : entity work.comb_add port map (a => kons, y => sum);

  check : process
  begin
    wait for 1 ns;
    -- No clock edge yet: the time-zero run replaces the initial values
    assert rdata = 0 and onehot = "0001" and nxt = s1 and parts = 0 and bits = "1111"
      report "time zero" severity failure;
    assert kons = 12 and sum = 112 and alias_bit = '0' report "time zero 2" severity failure;
    for i in 1 to 40 loop
      clk <= not clk;
      wait for 5 ns;
    end loop;
    assert addr = 2 report "addr" severity failure;
    assert rdata = 0 and onehot = "0100" and parts = x"40" and bits = "1101" and alias_bit = '1'
      report "after the clocks" severity failure;
    assert state = s0 and nxt = s1 report "state" severity failure;
    assert total = 131 report integer'image(total) severity failure;
    std.env.finish;
    wait;
  end process;
end architecture;
