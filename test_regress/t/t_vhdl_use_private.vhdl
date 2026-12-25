-- DESCRIPTION: Verilator: a VHDL use clause makes only the public names visible
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- What only a package body declares, or what a package uses itself, is not visible to its
-- users, so it neither hides nor conflicts with a name another package makes visible. A name
-- a package declares hides a used one inside it (IEEE 1076-2008 12.2, 12.4).

package base is
  constant foo : integer := 6;
  constant bar : integer := 60;
  constant b1 : integer := 66;
end package base;

use work.base.all;

package derived is
  type t is (b0, b1);
  function foo return integer;
  constant bar : integer := 61;
  function sum (a : integer) return integer;
end package derived;

package body derived is
  function foo return integer is
  begin
    return 7;
  end function foo;

  function sum (a : integer) return integer is
  begin
    return foo * 100 + bar + a + t'pos(b1) * 1000;
  end function sum;
end package body derived;

package first is
  function scaled (a : integer) return integer;
end package first;

package body first is
  constant k : integer := 2;
  constant limit : real := 4.0;

  function aux return integer is
  begin
    return 9;
  end function aux;

  function scaled (a : integer) return integer is
  begin
    return a * k + integer(limit) * aux * 100;
  end function scaled;
end package body first;

package second is
  constant k : integer := 600;
  constant limit : integer := 601;
  constant aux : integer := 602;
end package second;

use work.first.all;
use work.second.all;

package both is
  function mixed (a : integer) return integer;
end package both;

package body both is
  function mixed (a : integer) return integer is
  begin
    return scaled(a) * 10000 + k + limit + aux;
  end function mixed;
end package body both;

use work.derived.all;
use work.first.all;
use work.second.all;

entity top is
end entity top;

architecture sim of top is
  signal two : integer := 2;
  constant c : integer := work.both.mixed(1);
  constant bar : integer := 900;

  procedure check (what : in string; got, want : in integer) is
  begin
    assert got = want
      report what & ": got " & integer'image(got) & ", want " & integer'image(want)
      severity failure;
  end procedure check;
begin
  process
  begin
    wait for 1 ns;
    check("function over a used constant", foo, 7);
    check("function in an expression", foo + two, 9);
    check("selected constant", work.derived.bar, 61);
    check("selected constant of the used package", work.base.bar, 60);
    check("own constant", bar, 900);
    check("literal over a used constant", t'pos(b1), 1);
    check("body of the declaring package", sum(two), 1763);
    check("public constants", k + limit + aux, 1803);
    check("private constants", scaled(two), 3604);
    check("both", work.both.mixed(two), 36041803);
    check("both static", c, 36021803);
    report "scopes done";
    wait;
  end process;
end architecture sim;
