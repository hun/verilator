-- DESCRIPTION: Verilator: std.textio readline, read and hread on a file in a process
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;
use std.textio.all;

entity t is
end entity t;

architecture sim of t is
begin
  process
    file data : text open read_mode is "t/t_vhdl_textio_read.dat";
    variable l   : line;
    variable out_l : line;
    variable a, b : integer;
    variable v, w : std_logic_vector(3 downto 0);
    variable h, k : std_logic_vector(7 downto 0);
    variable bi  : bit;
    variable count : integer := 0;
  begin
    readline(data, l);
    read(l, a);
    read(l, b);
    write(out_l, a);
    write(out_l, ' ');
    write(out_l, b);
    writeline(output, out_l);

    readline(data, l);
    read(l, v);
    read(l, w);
    write(out_l, v);
    write(out_l, ' ');
    write(out_l, w);
    writeline(output, out_l);

    readline(data, l);
    hread(l, h);
    hread(l, k);
    write(out_l, h);
    write(out_l, ' ');
    write(out_l, k);
    writeline(output, out_l);

    -- The rest of the file, a line at a time
    while not endfile(data) loop
      readline(data, l);
      count := count + 1;
      read(l, a);
      write(out_l, count);
      write(out_l, string'(": "));
      write(out_l, a);
      writeline(output, out_l);
    end loop;
    file_close(data);
    wait for 1 ns;
    std.env.finish;
  end process;
end architecture sim;
