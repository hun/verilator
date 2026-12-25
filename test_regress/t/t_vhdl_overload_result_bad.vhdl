-- DESCRIPTION: Verilator: functions that differ only in their result need a context
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- IEEE 1076-2008 12.5: more than one interpretation is an error

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity;

architecture rtl of t is
  function f(x : integer) return integer is begin return x + 1; end function;
  function f(x : integer) return unsigned is begin return to_unsigned(x, 8); end function;
  function f(x : integer) return signed is begin return to_signed(x, 8); end function;
  alias f_int is f [integer return integer];
  signal n : integer := 0;
  signal u : unsigned(7 downto 0);
begin
  process
  begin
    -- The alias names one declaration
    u <= f_int(5);
    -- A selector and the operand of a conversion have no expected type
    case f(n) is
      when 6 => null;
      when others => null;
    end case;
    u <= unsigned(f(n));
    -- numeric_std compares an unsigned with either
    assert u = f(n);
    assert f(n) = f(n);
    -- No declaration returns a boolean
    assert f(n);
    wait;
  end process;
end architecture;
