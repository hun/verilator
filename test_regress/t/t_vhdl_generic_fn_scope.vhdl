-- DESCRIPTION: Verilator: a VHDL generic subprogram sees the scope it is declared in
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The child binds a generic of the same name as the constant the actual reads, and the actual
-- calls another function of its own declarative part.

entity child is
  generic (
    k : integer;
    function fn (a : integer) return integer
  );
  port (
    q : out integer
  );
end entity child;

architecture rtl of child is
  function helper (a : integer) return integer is
  begin
    return a * 7;
  end function helper;
begin
  inner : block
    constant k : integer := 70;
  begin
    q <= fn(2) + helper(k) * 1000;
  end block inner;
end architecture rtl;

-- The same function text, with another constant in each instance
entity middle is
  generic (
    r : real
  );
  port (
    q : out integer
  );
end entity middle;

architecture rtl of middle is
  function scaled (a : integer) return integer is
  begin
    return integer(real(a) * r);
  end function scaled;
begin
  u_child : entity work.child
    generic map (k => 50, fn => scaled)
    port map (q => q);
end architecture rtl;

package gen is
  generic (
    k : integer
  );
  function times (a : integer) return integer;
end package gen;

package body gen is
  function times (a : integer) return integer is
  begin
    return a * k;
  end function times;
end package body gen;

package gen3 is new work.gen generic map (k => 3);
package gen5 is new work.gen generic map (k => 5);

entity top is
end entity top;

architecture sim of top is
  constant k : integer := 4;
  type results_t is array (natural range <>) of integer;
  signal y_sibling, y_gen3, y_gen5, y_real3, y_real4 : integer;
  signal y_generate : results_t(1 to 2);
  signal offset : integer := 6;

  function helper (a : integer) return integer is
  begin
    return a * k;
  end function helper;

  function plus (a : integer) return integer is
  begin
    return helper(a) + 1;
  end function plus;

  -- The qualified names below do not mean this one
  function times (a : integer) return integer is
  begin
    return a + 900;
  end function times;

  procedure check (what : in string; got, want : in integer) is
  begin
    assert got = want
      report what & ": got " & integer'image(got) & ", want " & integer'image(want)
      severity failure;
  end procedure check;
begin
  u_sibling : entity work.child
    generic map (k => 50, fn => plus)
    port map (q => y_sibling);
  u_gen3 : entity work.child
    generic map (k => 50, fn => work.gen3.times)
    port map (q => y_gen3);
  u_gen5 : entity work.child
    generic map (k => 50, fn => work.gen5.times)
    port map (q => y_gen5);
  u_real3 : entity work.middle
    generic map (r => 3.0)
    port map (q => y_real3);
  u_real4 : entity work.middle
    generic map (r => 4.0)
    port map (q => y_real4);

  each : for j in 1 to 2 generate
    constant k : integer := j * 10;
    function helper (a : integer) return integer is
    begin
      return a * k;
    end function helper;
    function plus (a : integer) return integer is
    begin
      return helper(a) + j;
    end function plus;
  begin
    u_child : entity work.child
      generic map (k => 50, fn => plus)
      port map (q => y_generate(j));
  end generate each;

  process
  begin
    wait for 1 ns;
    check("sibling", y_sibling, 490009);
    check("gen3", y_gen3, 490006);
    check("gen5", y_gen5, 490010);
    check("real 3", y_real3, 490006);
    check("real 4", y_real4, 490008);
    check("generate 1", y_generate(1), 490021);
    check("generate 2", y_generate(2), 490042);
    check("own calls", plus(offset) + times(1), 926);
    report "scopes done";
    wait;
  end process;
end architecture sim;
