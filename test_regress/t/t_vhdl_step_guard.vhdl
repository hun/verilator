-- DESCRIPTION: Verilator: 'succ, 'pred, 'rightof and 'leftof check their bound only where read
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity t is
end entity t;

architecture sim of t is
  type e_t is (aa, bb, cc);
  signal s : e_t := aa;
  signal n : integer range 0 to 3 := 0;
begin
  process
    variable v : e_t := aa;
    variable w : e_t;
    variable i : integer range 0 to 3 := 0;
    variable j : integer range 0 to 3;
  begin
    -- A signal at the last literal is never stepped in the guarded branch
    s <= cc;
    n <= 3;
    wait for 1 ns;
    if s = cc then
      report "enum guarded";
    else
      s <= e_t'succ(s);
    end if;
    if n = 3 then
      report "integer guarded";
    else
      n <= integer'succ(n);
    end if;
    v := e_t'succ(v);
    w := e_t'rightof(v);
    report "rightof " & e_t'image(w);
    w := e_t'leftof(v);
    report "leftof " & e_t'image(w);
    i := 1;
    j := integer'rightof(i);
    report "int rightof " & integer'image(j);
    j := integer'leftof(i);
    report "int leftof " & integer'image(j);
    std.env.finish;
  end process;
end architecture sim;
