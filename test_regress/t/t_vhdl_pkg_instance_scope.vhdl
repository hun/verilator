-- DESCRIPTION: Verilator: each instance of a VHDL generic package sees its own generics
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- Both instances share the text of the bodies, so only the instance a call names, or that
-- made the function visible, tells which generics the body reads.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package gen is
  generic (
    k : integer := 1;
    w : integer := 4
  );
  subtype word is std_logic_vector(w - 1 downto 0);
  function scaled (a : integer) return integer;
  function twice (a : integer) return integer;
  function ones return word;
end package gen;

package body gen is
  constant z : integer := k * 2;

  function aux (a : integer) return integer is
  begin
    return a * z;
  end function aux;

  function scaled (a : integer) return integer is
  begin
    return a * k;
  end function scaled;

  function twice (a : integer) return integer is
  begin
    return aux(a);
  end function twice;

  function ones return word is
    variable v : word := (others => '1');
  begin
    return v;
  end function ones;
end package body gen;

package gen3 is new work.gen generic map (k => 3, w => 3);
package gen5 is new work.gen generic map (k => 5, w => 5);

-- A use clause makes the generics of an instance visible as well
use work.gen3.all;

package peek is
  function generics return integer;
end package peek;

package body peek is
  function generics return integer is
  begin
    return k * 10 + w;
  end function generics;
end package body peek;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.gen5.all;

entity top is
end entity top;

architecture sim of top is
  constant k : integer := 100;
  constant z : integer := 1000;
  constant w : integer := 9;
  constant c3 : integer := work.gen3.scaled(2);
  constant c5 : integer := work.gen5.twice(2);
  constant direct : integer := twice(3);
  signal two : integer := 2;
  signal v3 : work.gen3.word := work.gen3.ones;
  signal v5 : word := ones;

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
    check("constant of gen3", c3, 6);
    check("constant of gen5", c5, 20);
    check("constant of the visible instance", direct, 30);
    check("gen3 static", work.gen3.twice(2), 12);
    check("gen3", work.gen3.twice(two), 12);
    check("gen5 static", work.gen5.scaled(2), 10);
    check("gen5", work.gen5.scaled(two), 10);
    check("visible static", scaled(2), 10);
    check("visible", twice(two), 20);
    check("gen3 width", v3'length, 3);
    check("gen5 width", v5'length, 5);
    check("used generics", work.peek.generics, 33);
    check("own names", k + z + w, 1109);
    report "scopes done";
    wait;
  end process;
end architecture sim;
