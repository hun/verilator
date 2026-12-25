-- DESCRIPTION: Verilator: VHDL 'event that no wait determines
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

entity t is end;
architecture a of t is
  signal x, y : std_logic := '0';
  function event_of(signal s : std_logic) return boolean is
  begin
    return s'event;
  end function;
  signal v : std_logic_vector(1 downto 0);
begin
  process begin  -- one timed wait
    wait for 1 ns;
    assert x'event;
  end process;
  process begin  -- several waits, one of them timed
    wait on x;
    wait for 1 ns;
    assert x'event;
  end process;
  process  -- a single wait resumed by another signal too, the test in a procedure
    procedure chk is begin
      assert rising_edge(x);
    end procedure;
  begin
    wait until x = '1' or y = '1';
    chk;
  end process;
  process begin  -- a condition that reads the event through a function
    wait until event_of(x) and y = '1';
  end process;
  process begin  -- a timed wait on one branch
    wait on x;
    if y = '1' then
      wait for 1 ns;
    end if;
    assert x'event;
  end process;
  process begin  -- an exit that leaves a timed wait behind it
    loop
      wait on x;
      if y = '1' then
        wait for 2 ns;
        exit;
      end if;
    end loop;
    assert x'event;
    wait on x;
  end process;
  process begin  -- an element
    wait on v;
    assert v(0)'event;
    wait on v;
  end process;
end;
