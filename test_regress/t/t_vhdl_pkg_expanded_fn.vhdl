-- DESCRIPTION: Verilator: VHDL function and procedure called through an expanded name of a package or instance
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

package fn_pkg is
  function f return natural;
end package fn_pkg;

package body fn_pkg is
  function f return natural is
  begin
    return 5;
  end function f;
end package body fn_pkg;

package gen_pkg is
  generic (c : natural);
  function get return natural;
  function add (x : natural) return natural;
  procedure check (x : natural);
end package gen_pkg;

package body gen_pkg is
  function get return natural is
  begin
    return c;
  end function get;

  function add (x : natural) return natural is
  begin
    return x + c;
  end function add;

  procedure check (x : natural) is
  begin
    assert x = c report "check: value differs from the generic" severity failure;
  end procedure check;
end package body gen_pkg;

package fn_alias is
  alias f5 is work.fn_pkg.f [return natural];
end package fn_alias;

entity t is
end entity t;

architecture sim of t is
  -- Two instances of one generic package each see their own generic
  package inst is new work.gen_pkg generic map (c => 3);
  package inst2 is new work.gen_pkg generic map (c => 4);
  -- A homograph in this scope does not hide the function named by an expanded name
  function f return natural is
  begin
    return 9;
  end function f;
begin
  chk : assert inst2.get = 4 report "inst2.get is not 4" severity failure;

  process
  begin
    assert work.fn_pkg.f = 5 report "work.fn_pkg.f is not 5" severity failure;
    assert inst.get = 3 report "inst.get is not 3" severity failure;
    assert inst2.get = 4 report "inst2.get is not 4" severity failure;
    assert inst2.add(10) = 14 report "inst2.add is not 14" severity failure;
    assert work.fn_alias.f5 = 5 report "work.fn_alias.f5 is not 5" severity failure;
    assert f = 9 report "f is not 9" severity failure;
    inst.check(3);
    inst2.check(4);
    wait;
  end process;
end architecture sim;
