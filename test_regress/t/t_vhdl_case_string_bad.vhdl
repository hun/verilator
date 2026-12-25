-- DESCRIPTION: Verilator: VHDL choices that do not fit a string selector
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- IEEE 1076-2008 10.9: the choices have the length of the selector, and each value is
-- chosen once.

entity t is
end entity;

architecture sim of t is
  signal s    : string(1 to 3) := "abc";
  signal long : string(1 to 5) := "abcde";
  signal y    : integer;

  function code(name : string) return integer is
  begin
    case name is
      when "abc" => return 1;
      when others => return 2;
    end case;
  end function;

  procedure decode(name : string) is
  begin
    case name is
      when "101" => report "101";
      when others => null;
    end case;
  end procedure;

begin
  with s select y <= 1 when "abc" | "ab", 2 when others;

  process
  begin
    case s is
      when "abcd" => null;
      when others => null;
    end case;
    case s is
      when "10" => null;
      when others => null;
    end case;
    case s is
      when "" => null;
      when others => null;
    end case;
    case long is
      when "abcde" => null;
      when "abcd" & "e" => null;
      when others => null;
    end case;
    case long is
      when "abcde" => null;
    end case;
    assert code(long) = 2;
    decode("10");
    wait;
  end process;
end architecture;
