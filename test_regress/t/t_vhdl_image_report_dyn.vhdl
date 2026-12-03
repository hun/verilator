-- DESCRIPTION: Verilator: the image attribute of a run-time value in a report
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- Every scalar type has an 'image (IEEE 1076-2008 16.2.2), and a report message
-- must print the value's text rather than a placeholder. An integer prints its
-- decimal with '-' for a negative value; a bit or standard-logic value prints as
-- its literal in apostrophes; a Boolean prints as its name; an enumeration
-- prints as its literal name.
-- The values come from a run-time loop, so none of them folds at elaboration.

library ieee;
use ieee.std_logic_1164.all;

entity t is end entity t;

architecture rtl of t is
  type st_t is (idle, run, done);
begin
  process
    variable n : integer;
    variable e : st_t;
    variable b : bit;
    variable u : std_ulogic;
    variable s : std_logic;
  begin
    wait for 1 ns;
    for i in -2 to 2 loop
      n := i * 3;
      e := st_t'val((i + 3) mod 3);
      b := '1';
      u := '0';
      s := '1';
      report "int=" & integer'image(n);
      report "st=" & st_t'image(e);
      report "bit=" & bit'image(b);
      report "std=" & std_logic'image(s);
      report "ulogic=" & std_ulogic'image(u);
      report "bool=" & boolean'image(n < 0);
    end loop;
    std.env.finish;
    wait;
  end process;
end architecture rtl;
