-- DESCRIPTION: Verilator: a file local not opened in its declaration is refused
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
  port (
    y : out std_logic
  );
end entity t;

architecture rtl of t is
  impure function f(name : string) return std_logic is
    file data_file : text;
  begin
    return '1';
  end function f;
begin
  y <= f("data");
end architecture rtl;
