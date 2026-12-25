-- DESCRIPTION: Verilator: the interface of a VHDL entity is read in its own scope
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The parent gives other meanings to the names the ports and generics of the child use.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package child_types is
  type e is (x0, x1, x2);
  type rec is record
    b : std_logic_vector;
  end record rec;
  constant k : integer := 3;
end package child_types;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.child_types.all;

entity child is
  generic (
    m : e := x1;
    n : std_logic_vector(k - 1 downto 0)
  );
  port (
    d : in integer := k;
    q : out integer
  );
end entity child;

architecture rtl of child is
begin
  q <= e'pos(m) * 100 + n'length * 10 + d;
end architecture rtl;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.child_types.all;

entity child_record is
  port (
    d : in rec;
    q : out integer
  );
end entity child_record;

architecture rtl of child_record is
begin
  q <= d.b'length;
end architecture rtl;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity top is
end entity top;

architecture sim of top is
  constant k : integer := 9;
  type e is (a0, a1);
  type rec is record
    a : integer;
  end record rec;
  signal y_child, y_record : integer;
  signal r : work.child_types.rec(b(5 downto 0)) := (b => "101010");

  procedure check (what : in string; got, want : in integer) is
  begin
    assert got = want
      report what & ": got " & integer'image(got) & ", want " & integer'image(want)
      severity failure;
  end procedure check;
begin
  u_child : entity work.child
    generic map (m => work.child_types.x2, n => "101")
    port map (q => y_child);

  u_record : entity work.child_record
    port map (d => r, q => y_record);

  process
  begin
    wait for 1 ns;
    check("generic types and port default", y_child, 233);
    check("record port", y_record, 6);
    check("own names", k + e'pos(a1), 10);
    report "scopes done";
    wait;
  end process;
end architecture sim;
