-- DESCRIPTION: Verilator: VHDL a process reads a signal it assigned in the same activation
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A signal assignment schedules a transaction; the signal keeps its current
-- value until the update step of the simulation cycle, after every process has
-- suspended (IEEE 1076-2008 10.5.2.2, 14.7.5.2). So a read after the assignment
-- in the same process activation sees the old value. Each process runs once at
-- time zero (14.7.5.2 step f), and that first activation reads the declared
-- initializer.
--
-- The same body is written three ways: process(all), a complete explicit
-- sensitivity list, and an incomplete one. All three must read the old value.

library ieee;
use ieee.std_logic_1164.all;

entity t is
end entity;

architecture sim of t is
  signal a : std_logic := '0';
  signal y_all, y_list, y_part : std_logic := '0';
  signal s_all, s_list, s_part : std_logic := '1';
  signal first_all, first_list, first_part : std_logic := '1';
begin
  -- process(all): every signal read is a sensitivity item
  p_all : process (all)
  begin
    if first_all = '1' then
      s_all <= a;
      -- The signal was assigned above; this reads the old value '1'
      if s_all = '1' then
        y_all <= '1';
      else
        y_all <= '0';
      end if;
      first_all <= '0';
    else
      s_all <= a;
    end if;
  end process;

  -- A complete explicit list names everything the body reads
  p_list : process (a, s_list, first_list)
  begin
    if first_list = '1' then
      s_list <= a;
      if s_list = '1' then
        y_list <= '1';
      else
        y_list <= '0';
      end if;
      first_list <= '0';
    else
      s_list <= a;
    end if;
  end process;

  -- An incomplete list reads s_part without being sensitive to it
  p_part : process (a)
  begin
    if first_part = '1' then
      s_part <= a;
      if s_part = '1' then
        y_part <= '1';
      else
        y_part <= '0';
      end if;
      first_part <= '0';
    else
      s_part <= a;
    end if;
  end process;

  check : process
  begin
    -- The first activation runs at time zero and reads the old value
    wait for 1 ns;
    assert y_all = '1'
      report "process(all) did not read the old signal value" severity failure;
    assert y_list = '1' report "explicit-list process did not read the old signal value"
      severity failure;
    assert y_part = '1' report "incomplete-list process did not read the old signal value"
      severity failure;
    assert s_all = '0' and s_list = '0' and s_part = '0'
      report "a signal assignment did not update the signal" severity failure;

    a <= '1';
    wait for 1 ns;
    -- The retained values come from the time-zero activation
    assert y_all = '1' and y_list = '1' and y_part = '1'
      report "a later activation changed the held value" severity failure;
    assert s_all = '1' and s_list = '1' and s_part = '1'
      report "an input change did not reach the signals" severity failure;

    a <= '0';
    wait for 1 ns;
    assert s_all = '0' and s_list = '0' and s_part = '0'
      report "the signals did not follow the second input change" severity failure;

    report "t_vhdl_process_all_nba_read finished";
    std.env.finish;
    wait;
  end process;
end architecture;
