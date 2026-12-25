-- DESCRIPTION: Verilator: a VHDL subprogram sees the names of the part that declares it
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A block, generate, process, body or loop around a call hides a name the called subprogram
-- reads; the subprogram still reads the one that was visible where it is declared
-- (IEEE 1076-2008 12.3).

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity top is
end entity top;

architecture sim of top is
  constant k : integer := 3;
  constant r : real := 2.0;
  constant st : string := "abc";
  constant hidden : integer := 6;
  type t is array (0 to 2) of integer;
  signal two : integer := 2;
  signal b : std_logic_vector(7 downto 0) := x"C3";
  alias high : std_logic_vector(3 downto 0) is b(7 downto 4);
  signal finished : std_logic_vector(4 downto 0) := "00000";

  function times (a : integer) return integer is
  begin
    return a * k;
  end function times;

  function times_real (a : integer) return integer is
  begin
    return integer(real(a) * r);
  end function times_real;

  function sized (a : integer) return integer is
    variable v : t := (1, 2, 3);
  begin
    return v(a) + v'length * 10 + st'length * 100;
  end function sized;

  impure function read_high return integer is
  begin
    return to_integer(unsigned(high));
  end function read_high;

  -- An inner declaration hides a formal of the enclosing body
  function nested (k : integer) return integer is
    function inner (a : integer) return integer is
      variable k : integer := 40;
    begin
      k := k + a;
      return k;
    end function inner;
    function defaulted (a : integer; k : integer := 9) return integer is
    begin
      return a * k;
    end function defaulted;
  begin
    return inner(k) + defaulted(k) * 100 + k * 10000;
  end function nested;

  -- A loop parameter hides a formal, also when the loop runs at run time
  function digits (k, n : integer) return integer is
    variable s : integer := 0;
  begin
    for k in 1 to n loop
      s := s * 10 + k;
    end loop;
    return s * 100 + k;
  end function digits;

  -- A local hides a constant of the architecture
  function local_hides (a : integer) return integer is
    constant k : integer := 11;
    constant r : integer := 7;
  begin
    return a * k + r;
  end function local_hides;

  procedure check (what : in string; got, want : in integer) is
  begin
    assert got = want
      report what & ": got " & integer'image(got) & ", want " & integer'image(want)
      severity failure;
  end procedure check;

  procedure local_procedure (a, want : in integer) is
    constant k : integer := 13;
    variable r : integer := 5;
  begin
    r := r + a * k;
    check("local of a procedure", r, want);
  end procedure local_procedure;
begin
  in_process : process
    constant k : integer := 50;
    constant r : real := 51.0;
    constant st : string := "pqrstu";
    type t is array (0 to 5) of std_logic;
    variable b : std_logic_vector(3 downto 0) := "0101";
    variable hidden : integer := 52;
    function own (a : integer) return integer is
    begin
      return a * k;
    end function own;
    function through (k : integer) return integer is
    begin
      return own(1) + k;
    end function through;
    -- Overloads the function of the architecture, which takes an integer
    function times (a : string) return integer is
    begin
      return a'length + 500;
    end function times;
  begin
    wait for 1 ns;
    check("process", times(two), 6);
    check("process static", times(2), 6);
    check("process real", times_real(3), 6);
    check("process type and string", sized(1), 332);
    check("process alias of a function", read_high, 12);
    check("process alias", to_integer(unsigned(high)), 12);
    check("process variable", to_integer(unsigned(b)) + hidden, 57);
    check("process function", own(two), 100);
    check("process function in a function", through(two), 52);
    check("overload", times("four"), 504);
    for k in 5 to 5 loop
      check("loop", times(two) + own(2) + k, 111);
    end loop;
    for k in two to two + 1 loop
      check("run-time loop", times(two) + own(2) + k - k, 106);
    end loop;
    check("nested static", nested(3), 32743);
    check("nested", nested(two), 21842);
    check("digits static", digits(55, 3), 12355);
    check("digits", digits(55, two), 1255);
    check("local static", local_hides(2), 29);
    check("local", local_hides(two), 29);
    local_procedure(two, 31);
    local_procedure(3, 44);
    finished(0) <= '1';
    wait;
  end process in_process;

  in_block : block
    constant k : integer := 60;
    function own (a : integer) return integer is
    begin
      return a * k;
    end function own;
    type own_t is array (1 to own(2)) of integer;  -- The constant is read by the function alone
    signal sized_by_own : own_t;
  begin
    inner : block
      constant k : integer := 70;
      constant c : integer := own(1) + times(1);
    begin
      process
        constant k : integer := 80;
      begin
        wait for 1 ns;
        check("inner constant", c, 63);
        check("inner", own(two) + times(two) + k, 206);
        finished(1) <= '1';
        wait;
      end process;
    end block inner;

    process
    begin
      wait for 1 ns;
      check("block", own(two) + times(two) + k, 186);
      check("block type", sized_by_own'length, 120);
      finished(2) <= '1';
      wait;
    end process;
  end block in_block;

  in_generate : for i in 0 to 1 generate
    constant k : integer := 10 * (i + 1);
    function own (a : integer) return integer is
    begin
      return a * k + i;
    end function own;
  begin
    inner : for i in 5 to 5 generate
      constant k : integer := 500;
      constant c : integer := own(1);
    begin
      process
      begin
        wait for 1 ns;
        check("generate constant", c / 10 * 10 + times(1), 13 + c / 20 * 10);
        check("generate", own(two) mod 10 + (own(two) - own(two) mod 10) / 20,
              c mod 10 + c / 10);
        check("generate parameter", i + k, 505);
        finished(3 + c mod 10) <= '1';
        wait;
      end process;
    end generate inner;
  end generate in_generate;

  done : process
  begin
    wait for 2 ns;
    assert finished = "11111" report "a check did not run" severity failure;
    report "scopes done";
    wait;
  end process done;
end architecture sim;
