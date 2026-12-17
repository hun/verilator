-- DESCRIPTION: Verilator: an unaffected selected alternative with a high-impedance value is refused
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A holding alternative is a latch, which cannot also release the target.

library ieee;
use ieee.std_logic_1164.all;

entity t is
  port (sel : in std_logic_vector(1 downto 0);
        a   : in std_logic_vector(3 downto 0);
        o   : out std_logic_vector(3 downto 0));
end entity t;

architecture rtl of t is
begin
  with sel select
    o <= a when "00",
         "ZZZZ" when "01",
         unaffected when others;
end architecture rtl;
