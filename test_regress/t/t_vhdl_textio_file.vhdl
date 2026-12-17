-- DESCRIPTION: Verilator: std.textio writes a file, then reads it back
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
    file wr : text;
    file rd : text;
    variable l : line;
    variable n : integer;
    variable v : std_logic_vector(5 downto 0);
    variable seen : integer := 0;
  begin
    file_open(wr, "obj_vlt/t_vhdl_textio_file/data.txt", write_mode);
    for i in 1 to 3 loop
      write(l, i * 11);
      write(l, ' ');
      write(l, std_logic_vector'("101010"));
      writeline(wr, l);
    end loop;
    file_close(wr);

    file_open(rd, "obj_vlt/t_vhdl_textio_file/data.txt", read_mode);
    while not endfile(rd) loop
      readline(rd, l);
      read(l, n);
      read(l, v);
      seen := seen + 1;
      write(l, seen);
      write(l, string'(" -> "));
      write(l, n);
      write(l, ' ');
      write(l, v);
      writeline(output, l);
    end loop;
    file_close(rd);
    wait for 1 ns;
    std.env.finish;
  end process;
end architecture sim;
