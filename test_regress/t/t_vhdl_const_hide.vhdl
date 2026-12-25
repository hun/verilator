-- DESCRIPTION: Verilator: a constant of a nested declarative part hides the outer one
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The expected values are what GHDL and NVC both give

package pkg is
  constant p : real := 55.0;
  function scaled(n : integer) return integer;
end package pkg;

package body pkg is
  constant k : real := 2.5;
  function scaled(n : integer) return integer is
  begin
    return integer(k * real(n) * 10.0);
  end function;
end package body pkg;

library ieee;
use ieee.std_logic_1164.all;
use work.pkg.all;

entity t is
end entity t;

architecture sim of t is
  type ints is array (0 to 3) of integer;
  constant r : real := 99.0;
  constant n : integer := 8;
  -- A function declared here reads this n, whatever its caller declares
  function plus_n(k : integer) return integer is
  begin
    return k + n;
  end function;
  signal gen_s, proc_s, blk_s, pkg_s : ints;
  signal blk_r, blk_n, arch_r, len, len_n, before, before_c, call_a, call_b : integer := 0;
  signal fn_blk, fn_len, fn_proc, typed_len, typed_n : integer := 0;
begin
  -- Every iteration declares its own constants, hiding the outer ones
  gg : for i in 0 to 3 generate
    constant r : real := real(i / 2) * 10.0;
    constant p : real := real(i) * 3.0;
  begin
    gen_s(i) <= integer(r);
    pkg_s(i) <= integer(p);
    process is
      constant r : real := real(i) * 100.0;
    begin
      proc_s(i) <= integer(r);
      wait;
    end process;
    bb : block
      constant r : real := real(i) * 1000.0;
    begin
      blk_s(i) <= integer(r);
    end block;
  end generate;

  blk : block
    constant r : real := 2.0;
    constant n : integer := 2;
    subtype word is std_logic_vector(n - 1 downto 0);
    signal w : word;
  begin
    blk_r <= integer(r * 10.0);
    blk_n <= n;
    len <= w'length;
  end block;
  arch_r <= integer(r);
  len_n <= n;

  -- Before its own declaration a name still means the outer one
  early : block
    constant first : integer := n;
    constant n : integer := 2;
  begin
    before <= first;
    before_c <= n;
  end block;

  calls : block
    constant n : integer := 2;
    constant m : integer := plus_n(1);
    signal w : std_logic_vector(plus_n(0) - 1 downto 0);
  begin
    fn_blk <= m;
    fn_len <= w'length;
  end block;
  process is
    constant n : integer := 3;
    constant m : integer := plus_n(1);
  begin
    fn_proc <= m;
    wait;
  end process;

  -- A type ahead of the hiding constant still names the outer one
  typed : block
    subtype word is std_logic_vector(n - 1 downto 0);
    constant n : integer := 2;
    signal w : word;
  begin
    typed_len <= w'length;
    typed_n <= n;
  end block;

  process is
  begin
    call_a <= scaled(2);
    wait;
  end process;
  process is
  begin
    call_b <= scaled(3);
    wait;
  end process;

  process is
    constant n : integer := 3;
    subtype word is bit_vector(n - 1 downto 0);
    variable w : word;
  begin
    wait for 1 ns;
    assert w'length = 3 report "process subtype" severity failure;
    assert gen_s = (0, 0, 10, 10) report "generate" severity failure;
    assert pkg_s = (0, 3, 6, 9) report "generate over a package constant" severity failure;
    assert proc_s = (0, 100, 200, 300) report "process in generate" severity failure;
    assert blk_s = (0, 1000, 2000, 3000) report "block in generate" severity failure;
    assert blk_r = 20 and blk_n = 2 and len = 2 report "block" severity failure;
    assert arch_r = 99 and len_n = 8 report "outer constants" severity failure;
    assert before = 8 and before_c = 2 report "before the declaration" severity failure;
    assert call_a = 50 and call_b = 75 report "package body constant" severity failure;
    assert fn_blk = 9 and fn_len = 8 and fn_proc = 9 report "function" severity failure;
    assert typed_len = 8 and typed_n = 2 report "type before the constant" severity failure;
    report "constants hide";
    wait;
  end process;
end architecture sim;
