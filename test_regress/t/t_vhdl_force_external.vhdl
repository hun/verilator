-- DESCRIPTION: Verilator: VHDL force on an external name
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A process forces a signal of an instance through an external name; the force is
-- lowered before the name is linked

entity sub is
end entity;

architecture rtl of sub is
  signal s : bit;
begin
end architecture;

entity t is
end entity;

architecture sim of t is
begin
  uut : entity work.sub;

  process is
    alias s is << signal uut.s : bit >>;
  begin
    assert s = '0' report "s starts at its initial value" severity failure;
    s <= force '1';
    wait for 1 ns;
    assert s = '1' report "s is forced" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
  end process;
end architecture;
