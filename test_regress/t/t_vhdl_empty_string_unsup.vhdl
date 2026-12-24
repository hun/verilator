-- DESCRIPTION: Verilator: a string of run-time length that may be empty
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A run-time condition chooses between the null string and a longer one. The packed value
-- has one length, so the null string would gain characters.

entity t_vhdl_empty_string_unsup is
end entity;
architecture a of t_vhdl_empty_string_unsup is
  signal s : integer := 0;
  function by_if (n : integer; t, f : string) return string is
  begin
    if n = 1 then return t; else return f; end if;
  end function;
  function by_case (n : integer; t, f : string) return string is
  begin
    case n is
      when 1 => return t;
      when others => return f;
    end case;
  end function;
begin
  process begin
    report "[" & by_if(s, "abc", "") & "]";
    report "[" & by_case(s, "", "abc") & "]";
    std.env.finish;
    wait;
  end process;
end architecture;
