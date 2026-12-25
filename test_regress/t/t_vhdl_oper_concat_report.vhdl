-- DESCRIPTION: Verilator: a user-defined "&" in a report message
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- What the operator's body reports comes before the message, once per failing assertion

entity t is
end entity;

architecture rtl of t is
  function "&"(l : string; r : natural) return string is
  begin
    report "called";
    return l & character'val(r);
  end function;
  constant abc : string := "abc";
  signal n : natural := 67;
begin
  assert n = 66 report "concurrent " & abc & n & abc;

  process
  begin
    wait for 1 ns;
    report "x" & abc & 16#42# & abc;
    assert n = 67 report "not evaluated " & n;
    assert n = 66 report "failed " & n & "z";
    wait;
  end process;
end architecture;
