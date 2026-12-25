-- DESCRIPTION: Verilator: subprograms declared in a procedure call each other
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

package p is
  procedure outer(x : inout integer; y : out integer);
end package;

package body p is
  procedure hidden(x : inout integer) is
  begin
    x := x + 1;
  end procedure;

  procedure outer(x : inout integer; y : out integer) is
    -- Only the package body declares what this one calls
    procedure inner(z : out integer) is
    begin
      hidden(x);
      z := x;
    end procedure;
  begin
    inner(y);
  end procedure;
end package body;

use work.p.all;

entity t is
end entity;

architecture rtl of t is
  procedure siblings(x : inout integer) is
    function twice(i : integer) return integer is begin return i * 2; end function;
    function start(i : integer) return integer is begin return twice(i) + 3; end function;
    variable k : integer := start(x);
    procedure first(v : inout integer) is
    begin
      v := v + k;
    end procedure;
    procedure second(v : inout integer) is
    begin
      first(v);
      v := twice(v) + 1;
    end procedure;
  begin
    k := k + 1;
    second(x);
    x := x + 1;
  end procedure;

  function kind(x : bit) return integer is begin return 1; end function;
  function kind(x : character) return integer is begin return 2; end function;
  procedure kind_of(x : in bit; y : out integer) is begin y := 1; end procedure;
  procedure kind_of(x : in character; y : out integer) is begin y := 2; end procedure;
  -- The literal below fits both, so the signature has to pick
  alias bit_kind is kind [bit return integer];
  alias char_kind is kind [character return integer];
begin
  process
    alias char_kind_of is kind_of [character, integer];
    variable a, b : integer;
  begin
    a := 4;
    siblings(a);
    assert a = 34 report "siblings" severity failure;
    a := 4;
    outer(a, b);
    assert a = 5 and b = 5 report "package body" severity failure;
    assert bit_kind('1') = 1 and char_kind('1') = 2 report "aliases" severity failure;
    char_kind_of('1', a);
    assert a = 2 report "alias of a process" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture;
