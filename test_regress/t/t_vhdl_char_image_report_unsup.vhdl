-- DESCRIPTION: Verilator: a character 'image in a report message is unsupported
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The text of a character value is its code's character, or the control character's
-- name (IEEE 1076-2008 16.2.2, 16.3); the model has neither, so it is refused
-- rather than printed as a placeholder.

entity t is
  port (o : out bit);
end entity t;

architecture rtl of t is
begin
  process
    variable c : character;
  begin
    c := 'a';
    report "char=" & character'image(c);
    o <= '1';
    wait;
  end process;
end architecture rtl;
