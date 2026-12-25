-- DESCRIPTION: Verilator: VHDL process(all) is sensitive to every signal its body reads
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

architecture sim of t is
  constant K : integer := 7;
  signal n : integer := 0;
  signal en : std_logic := '1';
  signal v : std_logic_vector(3 downto 0) := "0000";
  signal konst, by_proc, cond, by_name : integer := 1;
  signal by_alias : std_logic := '0';
  alias top_bit : std_logic is v(3);
begin
  -- Reads no signal, so it runs once
  process (all)
  begin
    konst <= K;
  end process;

  process (all)
    procedure p is
    begin
      by_proc <= n + 2;
    end procedure;
  begin
    p;
  end process;

  process (all)
  begin
    by_alias <= top_bit;
  end process;

  process (all)
  begin
    cond <= n when en = '1' else 9;
  end process;

  -- A variable of an earlier process has the name of a signal
  process (n)
    variable same : integer := 0;
  begin
    same := n;
  end process;

  b : block
    signal same : integer := 0;
  begin
    same <= n - 1;
    process (all)
    begin
      by_name <= same;
    end process;
  end block;

  process
  begin
    wait for 1 ns;
    n <= 5;
    v <= "1000";
    wait for 1 ns;
    assert konst = 7 report "konst" severity failure;
    assert by_proc = 7 report "by_proc" severity failure;
    assert by_alias = '1' report "by_alias" severity failure;
    assert cond = 5 report "cond" severity failure;
    assert by_name = 4 report "by_name" severity failure;
    en <= '0';
    wait for 1 ns;
    assert cond = 9 report "cond else" severity failure;
    std.env.finish;
    wait;
  end process;
end architecture;
