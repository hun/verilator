-- DESCRIPTION: Verilator: an empty string literal as a function argument
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- An empty literal passed to a string formal is the null string: it has no characters, a
-- length of zero and a null range, and a function may return it. The values are the ones
-- GHDL prints for this source.

entity t_vhdl_empty_string_actual is
  generic (on_c : boolean := true; off_c : boolean := false);
end entity;
architecture a of t_vhdl_empty_string_actual is
  function sel (c : boolean; t, f : string) return string is
  begin
    if c then return t; else return f; end if;
  end function;
  function len (t : string) return integer is
  begin
    return t'length;
  end function;
  function commas (t : string) return integer is
    variable n : integer := 0;
  begin
    for i in t'range loop
      if t(i) = ',' then n := n + 1; end if;
    end loop;
    return n;
  end function;
  function wrap (t : string) return string is
  begin
    return "<" & sel(true, t, "q") & ">";
  end function;
  function show (t : string) return integer is
  begin
    report "8 [" & t & "]";
    return t'length;
  end function;
  procedure put (t : string) is
  begin
    report "9 [" & t & "]" & integer'image(t'length);
  end procedure;
  function cat (t, u : string) return string is
  begin
    return "x" & (t & u) & "y";
  end function;
  constant chain : string := sel(off_c, "a", "") & sel(off_c, "b", "") & "z";
  constant paren : string := "x" & (sel(off_c, "a", "")) & "y";
  constant none : string := sel(off_c, "abc", "");
  constant both : string := "x" & sel(off_c, "abc", "") & "y";
begin
  process
    variable n : integer;
  begin
    report "1 [" & sel(on_c, "abc", "") & "]";
    report "2 [" & sel(off_c, "abc", "") & "]";
    report "3 [" & sel(on_c, sel(off_c, "x", "yy"), "") & "]";
    report "4 [" & integer'image(len("")) & "]";
    report "5 [" & integer'image(commas("")) & integer'image(commas("a,b,")) & "]";
    report "6 [" & sel(off_c, "a", "") & sel(on_c, "b", "") & sel(off_c, "c", "") & "]";
    report "7 " & wrap("") & wrap("ab");
    n := show("");
    n := show("cd");
    put("");
    put("ef");
    report "10 [" & none & "][" & both & "]" & integer'image(none'length)
      & integer'image(both'length);
    report "11 [" & cat("", "") & "][" & cat("", "b") & "]";
    report "12 [" & chain & "][" & paren & "]" & integer'image(chain'length)
      & integer'image(paren'length);
    std.env.finish;
    wait;
  end process;
end architecture;
