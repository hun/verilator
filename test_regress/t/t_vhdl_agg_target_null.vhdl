-- DESCRIPTION: Verilator: VHDL a null array in an aggregate target takes no bits
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A null-range array has no elements, so it takes no bits of the aggregate target's
-- value (IEEE 1076-2008 5.3.2, 10.5). Putting it first or last must leave the other
-- target the whole value. GHDL and NVC give x = v.

entity t is end entity t;

architecture sim of t is
  constant v_c : integer_vector(1 to 5) := (1, 2, 3, 4, 5);
begin
  check : process
    variable x : integer_vector(1 to 5);
    variable y : integer_vector(1 to 0);
    variable z : integer_vector(1 to 2);
    variable w : integer_vector(3 downto 4);
  begin
    (x, y) := v_c;
    assert x(1) = 1 report "(x, y) := v: x(1)" severity failure;
    assert x(5) = 5 report "(x, y) := v: x(5)" severity failure;
    assert y'length = 0 report "(x, y) := v: y length" severity failure;

    x := (others => 0);
    (y, x) := v_c;
    assert x(1) = 1 report "(y, x) := v: x(1)" severity failure;
    assert x(5) = 5 report "(y, x) := v: x(5)" severity failure;
    assert y'length = 0 report "(y, x) := v: y length" severity failure;

    -- A null array on either side of the non-null element takes no bits either
    (y, z, w) := (v_c(1 to 2));
    assert z(1) = 1 report "(y, z, w) := v(1 to 2): z(1)" severity failure;
    assert z(2) = 2 report "(y, z, w) := v(1 to 2): z(2)" severity failure;
    assert w'length = 0 report "(y, z, w) := v(1 to 2): w length" severity failure;

    report "PASS";
    std.env.finish;
    wait;
  end process check;
end architecture sim;
