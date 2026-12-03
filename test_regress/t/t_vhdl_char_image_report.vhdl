-- DESCRIPTION: Verilator: VHDL character'image in a report prints the character
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A character has one text per value, so its 'image in a report prints that
-- character (IEEE 1076-2008 16.2.2). GHDL prints the same text.

entity t is
end entity t;

architecture rtl of t is
begin
  process
    variable c : character;
  begin
    c := 'a';
    report "char=" & character'image(c);
    c := 'Z';
    report "upper=" & character'image(c);
    wait;
  end process;
end architecture rtl;
