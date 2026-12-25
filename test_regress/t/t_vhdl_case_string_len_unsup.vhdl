-- DESCRIPTION: Verilator: VHDL case on a string whose length is only known at run time
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- IEEE 1076-2008 10.9: it is an error if the selector does not have the length of the
-- choices, which cannot be checked for such a value.

entity t is
end entity;

architecture sim of t is
  signal k : integer := 0;
  signal y : integer;

  function digits(k : integer) return string is
  begin
    if k > 9 then
      return "10";
    end if;
    return "1";
  end function;

  function code(name : string) return integer is
  begin
    case name is
      when "10" => return 1;
      when others => return 2;
    end case;
  end function;

  procedure decode(name : string) is
    constant COPY : string := name;
  begin
    case COPY is
      when "10" => report "10";
      when others => null;
    end case;
  end procedure;

  procedure decode_copy(name : string) is
    variable copy : string(1 to name'length) := name;
  begin
    case copy is
      when "10" => report "10";
      when others => null;
    end case;
  end procedure;
begin
  with digits(k) select y <= 1 when "10", 2 when others;

  process
    variable v : string(1 to 2);
  begin
    case digits(k) is
      when "10" => null;
      when others => null;
    end case;
    case string'("0" & digits(k)) is
      when "010" => null;
      when others => null;
    end case;
    case digits(k)(1 to 1) is
      when "1" => null;
      when others => null;
    end case;
    -- Without a choice the length does not matter
    case digits(k) is
      when others => null;
    end case;
    assert code(digits(k)) = 2;
    decode(digits(k));
    decode_copy(digits(k));
    -- The assignment is the error here, and is not checked
    v := digits(k);
    case v is
      when "10" => null;
      when others => null;
    end case;
    wait;
  end process;
end architecture;
