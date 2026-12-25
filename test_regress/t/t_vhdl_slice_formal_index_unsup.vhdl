-- DESCRIPTION: Verilator: element of a very long run-time slice as a formal
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity t is
  port (
    i : in integer range 0 to 4;
    v : in bit_vector(39999 downto 0);
    o : out bit
  );
end entity;

architecture rtl of t is
  function f(s : bit_vector) return bit is
  begin
    return s(s'left);
  end function;
begin
  o <= f(v(i + 19999 downto i));
end architecture;
