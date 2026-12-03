-- DESCRIPTION: Verilator: VHDL slices in a statically dead branch are not checked
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- An out-of-range slice is a run-time bounds check, so a branch a static condition
-- never takes may hold one (IEEE 1076-2008 8.5). Generic-parameterized code relies on
-- it: each call of `pack` below has both dead branches out of range for its own width.

library ieee;
use ieee.std_logic_1164.all;

entity t is
  generic (W : integer := 32);
  port (
    a  : in  std_logic_vector(31 downto 0);
    b  : in  std_logic_vector(63 downto 0);
    oa : out std_logic_vector(33 downto 0);
    ob : out std_logic_vector(65 downto 0);
    q  : out std_logic_vector(31 downto 0);
    p  : out std_logic_vector(63 downto 0)
  );
end entity t;

architecture sim of t is
  subtype word64 is std_logic_vector(63 downto 0);

  function pack (data : std_logic_vector) return std_logic_vector is
    variable r : std_logic_vector(data'length + 1 downto 0) := (others => '0');
  begin
    if r'length > data'length + 2 then
      r(r'high + 2 downto 12) := data(data'high downto 10);
    elsif r'length < data'length then
      r(r'high downto 12) := data(data'high + 4 downto 12);
    else
      r(r'high downto 12) := data(data'high downto 10);
    end if;
    return r;
  end function;

  procedure fill (d : in std_logic_vector(31 downto 0); v : inout word64) is
  begin
    if W > 40 then
      -- Dead while W is 32, and out of range of `d` at that width
      v(63 downto 32) := d(63 downto 32);
    else
      v(31 downto 0) := d(31 downto 0);
    end if;
  end procedure;

begin
  oa <= pack(a);
  ob <= pack(b);

  -- A generic condition of the process itself
  process (a)
  begin
    if W > 40 then
      q(31 downto 0) <= a(63 downto 32);
    else
      q <= (others => '0');
    end if;
  end process;

  -- A generic condition in a procedure body called from a process
  process (a)
    variable v : word64;
  begin
    v := (others => '1');
    fill(a, v);
    p <= v;
  end process;

  check : process
  begin
    wait for 1 ns;
    -- 32-bit call: r is 33 downto 0, data(31 downto 10) lands at r(33 downto 12)
    assert oa(33 downto 12) = a(31 downto 10) report "oa slice" severity failure;
    assert oa(11 downto 0) = "000000000000" report "oa low" severity failure;
    -- 64-bit call: r is 65 downto 0, data(63 downto 10) lands at r(65 downto 12)
    assert ob(65 downto 12) = b(63 downto 10) report "ob slice" severity failure;
    assert ob(11 downto 0) = "000000000000" report "ob low" severity failure;
    assert q = "00000000000000000000000000000000" report "q generic branch" severity failure;
    assert p(31 downto 0) = a report "p slice" severity failure;
    assert p(63 downto 32) = "11111111111111111111111111111111" report "p high" severity failure;
    report "PASS";
    std.env.finish;
    wait;
  end process check;
end architecture sim;
