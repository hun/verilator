-- DESCRIPTION: Verilator: VHDL minimum, maximum and arithmetic on time constants
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity t is
  port (
    q_min  : out integer;  -- minimum (2 sec, 5 sec) / 1 ms
    q_max  : out integer;  -- maximum (2 sec, 5 sec) / 1 ms
    q_diff : out integer;  -- abs (2 sec - 5 sec) / 1 ms
    q_span : out integer;  -- (5 sec - 2 sec) / 1 ms, computed from the minimum and maximum
    q_neg  : out integer   -- -abs (2 sec - 5 sec) / 1 ms
  );
end t;

architecture behav of t is
  constant t1 : time := 2 sec;
  constant t2 : time := 5 sec;
  constant diff : time := abs (t1 - t2);
  -- A 64-bit time value is not narrowed to 32 bits by the constant folder
  constant shorter : time := minimum(t1, t2);
  constant longer : time := maximum(t1, t2);
begin
  q_min <= shorter / 1 ms;
  q_max <= longer / 1 ms;
  q_diff <= diff / 1 ms;
  q_span <= (longer - shorter) / 1 ms;
  q_neg <= (-diff) / 1 ms;
end behav;
