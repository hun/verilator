-- DESCRIPTION: Verilator: A top entity whose generic has no default is refused
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity top_generic is
  generic (str : string);
end entity;

architecture arch of top_generic is
begin
  assert str = "Hello" report "Generic str is not 'Hello'!" severity failure;
end architecture;
