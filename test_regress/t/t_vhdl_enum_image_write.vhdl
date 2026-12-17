-- DESCRIPTION: Verilator: VHDL enumeration 'image written to a line, and constant 'rightof and 'leftof
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

use std.textio.all;

entity t is
end entity t;

architecture sim of t is
  type e_t is (TYPE_1, 'z', \ext\, bb);
  constant ch : e_t := 'z';
  signal sig : e_t := TYPE_1;
begin
  process
    variable v : e_t := TYPE_1;
    variable out_l : line;
  begin
    write(out_l, e_t'image(TYPE_1));
    write(out_l, ' ');
    write(out_l, e_t'image(ch));
    write(out_l, ' ');
    write(out_l, e_t'image(e_t'rightof(TYPE_1)));
    write(out_l, ' ');
    write(out_l, e_t'image(e_t'leftof(bb)));
    writeline(output, out_l);

    v := bb;
    write(out_l, e_t'image(v));
    writeline(output, out_l);
    wait;
  end process;

  process
    variable out_l : line;
  begin
    sig <= bb;
    wait for 1 ns;
    write(out_l, e_t'image(sig));
    writeline(output, out_l);
    wait;
  end process;
end architecture sim;
