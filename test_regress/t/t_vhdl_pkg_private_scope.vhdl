-- DESCRIPTION: Verilator: a VHDL package body does not see the names of its caller
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- Every name the body of p reads has a homograph with another value at each place that calls
-- it, so a lookup in the scope of the caller changes a result.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package p is
  function scaled (a : integer) return integer;
  function scaled_real (a : integer) return integer;
  function masked (a : std_logic_vector(3 downto 0)) return integer;
  function name_length return integer;
  function is_named return boolean;
  function via_private (a : integer) return integer;
  function private_local (a : integer) return integer;
  function private_types (a : integer) return integer;
  function private_literal (a : integer) return integer;
  function private_alias (a : integer) return integer;
  function real_value (a : integer) return real;
  procedure scale (a : in integer; y : out integer);
end package p;

package body p is
  constant k : integer := 2;
  constant r : real := 3.0;
  constant m : std_logic_vector(3 downto 0) := "0110";
  constant nm : string := "abcdef";
  constant byte : std_logic_vector(7 downto 0) := x"5A";
  alias high : std_logic_vector(3 downto 0) is byte(7 downto 4);
  type t is array (0 to 2) of integer;
  type e is (red, green, blue);
  constant table : t := (13, 15, 17);

  function aux (a : integer) return integer is
  begin
    return a * k + 1;
  end function aux;

  function scaled (a : integer) return integer is
  begin
    return a * k;
  end function scaled;

  function scaled_real (a : integer) return integer is
  begin
    return integer(real(a) * r);
  end function scaled_real;

  function masked (a : std_logic_vector(3 downto 0)) return integer is
  begin
    return to_integer(unsigned(a and m));
  end function masked;

  function name_length return integer is
  begin
    return nm'length;
  end function name_length;

  function is_named return boolean is
  begin
    return nm = "abcdef";
  end function is_named;

  function via_private (a : integer) return integer is
  begin
    return aux(a) * 10;
  end function via_private;

  function private_local (a : integer) return integer is
    constant double : integer := k * 2;
  begin
    return a * double;
  end function private_local;

  function private_types (a : integer) return integer is
    variable v : t := (1, 2, 3);
  begin
    v(a) := v(a) * 10;
    return v(0) + v(1) + v(2) + v'length * 1000 + table(a) * 10000;
  end function private_types;

  function private_literal (a : integer) return integer is
    variable s : e := blue;
  begin
    if a = 1 then
      s := green;
    end if;
    return e'pos(s) * 10 + e'pos(e'high);
  end function private_literal;

  -- The local hides what the designator of the alias names
  function private_alias (a : integer) return integer is
    variable byte : integer := 7;
  begin
    return to_integer(unsigned(high)) * 100 + byte + a;
  end function private_alias;

  function real_value (a : integer) return real is
  begin
    return real(a) * r + 1.0;
  end function real_value;

  procedure scale (a : in integer; y : out integer) is
  begin
    y := a * k + integer(r);
  end procedure scale;
end package body p;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.p.all;

-- The generics hide nothing of p
entity leaf is
  generic (
    k  : integer := 77;
    r  : real := 7.0;
    nm : string := "xyz"
  );
  port (
    d : in std_logic_vector(scaled(4) - 1 downto 0);
    q : out integer
  );
end entity leaf;

architecture rtl of leaf is
begin
  q <= scaled(3) + scaled_real(5) * 100 + name_length * 10000 + d'length * 100000
       + (k + nm'length) * 1000000;
end architecture rtl;

-- A package between the caller and p, with homographs of its own
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.p.all;

package q is
  function chained (a : integer) return integer;
end package q;

package body q is
  constant k : integer := 9;
  constant r : real := 8.0;

  function aux (a : integer) return integer is
  begin
    return a + 4;
  end function aux;

  function chained (a : integer) return integer is
  begin
    return scaled(a) + scaled_real(a) * 100 + aux(k) * 10000 + via_private(a) * 1000000;
  end function chained;
end package body q;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.p.all;
use work.q.all;

entity top is
end entity top;

architecture sim of top is
  constant k : integer := 100;
  constant r : real := 50.0;
  constant m : std_logic_vector(3 downto 0) := "1111";
  constant nm : string := "qq";
  type t is array (0 to 5) of std_logic;
  type e is (blue, black, green, red);
  signal byte : std_logic_vector(7 downto 0) := x"C3";
  alias high : std_logic_vector(3 downto 0) is byte(3 downto 0);

  function aux (a : integer) return integer is
  begin
    return a + 500;
  end function aux;

  -- Folded on the paths of a constant, a real constant, a type and a port width
  constant c_scaled : integer := scaled(2);
  constant c_real : integer := scaled_real(2);
  constant c_local : integer := private_local(2);
  constant c_private : integer := via_private(2);
  constant c_value : real := real_value(4);
  signal width : std_logic_vector(via_private(1) - 1 downto 0);

  signal two : integer := 2;
  signal bits : std_logic_vector(3 downto 0) := "1011";
  signal d : std_logic_vector(7 downto 0) := (others => '0');
  signal y : integer;
  signal finished : std_logic_vector(3 downto 0) := "0000";

  procedure check (what : in string; got, want : in integer) is
  begin
    assert got = want
      report what & ": got " & integer'image(got) & ", want " & integer'image(want)
      severity failure;
  end procedure check;
begin
  u_leaf : entity work.leaf
    generic map (k => 33, r => 11.0, nm => "four")
    port map (d => d, q => y);

  main : process
    variable v : integer := 0;
  begin
    wait for 1 ns;
    check("constant", c_scaled, 4);
    check("real constant", c_real, 6);
    check("local constant", c_local, 8);
    check("private function constant", c_private, 50);
    check("real function constant", integer(c_value), 13);
    check("signal width", width'length, 30);
    check("generics", y, 37861506);
    check("scaled static", scaled(3), 6);
    check("scaled", scaled(two), 4);
    check("scaled_real static", scaled_real(3), 9);
    check("scaled_real", scaled_real(two), 6);
    check("masked static", masked("1011"), 2);
    check("masked", masked(bits), 2);
    check("name_length", name_length, 6);
    check("is_named", boolean'pos(is_named), 1);
    check("via_private static", via_private(4), 90);
    check("via_private", via_private(two), 50);
    check("private_types static", private_types(1), 153024);
    check("private_types", private_types(two), 173033);
    check("private_literal static", private_literal(1), 12);
    check("private_literal", private_literal(two), 22);
    check("private_alias static", private_alias(1), 508);
    check("private_alias", private_alias(two), 509);
    check("chained static", chained(2), 50130604);
    check("chained", chained(two), 50130604);
    scale(two, v);
    check("procedure", v, 7);
    check("own k", k, 100);
    check("own aux", aux(1), 501);
    check("own literal", e'pos(green), 2);
    check("own alias", to_integer(unsigned(high)), 3);
    finished(0) <= '1';
    wait;
  end process main;

  in_process : process
    constant k : integer := 60;
    constant r : real := 61.0;
    constant nm : string := "p";
    type t is array (0 to 7) of integer;
    type e is (blue, green);
    function aux (a : integer) return integer is
    begin
      return a + 600;
    end function aux;
    variable v : integer := 5;
  begin
    wait for 1 ns;
    check("process scaled", scaled(two), 4);
    check("process scaled_real", scaled_real(4), 12);
    check("process name_length", name_length, 6);
    check("process via_private", via_private(v), 110);
    check("process private_types", private_types(two), 173033);
    check("process private_literal", private_literal(1), 12);
    check("process own k", k + aux(1) + t'length + e'pos(green), 670);
    for k in 8 to 8 loop
      check("loop scaled", scaled(3) + k, 14);
    end loop;
    finished(1) <= '1';
    wait;
  end process in_process;

  in_block : block
    constant k : integer := 70;
    constant r : real := 71.0;
    constant c : integer := via_private(1) + scaled_real(1);
  begin
    process
    begin
      wait for 1 ns;
      check("block constant", c, 33);
      check("block scaled", scaled(two) + k, 74);
      finished(2) <= '1';
      wait;
    end process;
  end block in_block;

  in_generate : for k in scaled(4) to scaled(4) generate
    constant r : real := 81.0;
    constant c : integer := scaled(k) + scaled_real(k);
  begin
    taken : if scaled(1) = 2 generate
      process
      begin
        wait for 1 ns;
        check("generate constant", c, 40);
        check("generate scaled", scaled(two) + k, 12);
        finished(3) <= '1';
        wait;
      end process;
    end generate taken;
  end generate in_generate;

  done : process
  begin
    wait for 2 ns;
    assert finished = "1111" report "a check did not run" severity failure;
    report "scopes done";
    wait;
  end process done;
end architecture sim;
