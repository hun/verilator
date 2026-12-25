-- DESCRIPTION: Verilator: VHDL choices that leave out std_logic metavalues
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

entity t is
  port (
    s : in std_logic;
    v : in std_logic_vector(1 downto 0);
    q : out std_logic;
    r : out std_logic;
    u : out std_logic
  );
end entity;

architecture rtl of t is
  function value(a : std_logic) return std_logic is
  begin
    case a is
      when '0' => return '1';
      when '1' => return '0';
    end case;
  end function;

  function merged(a : std_logic) return std_logic is
    variable y : std_logic;
  begin
    case a is
      when '0' => y := '1';
      when '1' => y := '0';
    end case;
    return y;
  end function;

  procedure proc(signal a : in std_logic) is
  begin
    case a is
      when '0' => report "0";
      when '1' => report "1";
    end case;
  end procedure;
begin
  with s select q <= '1' when '0', '0' when '1';
  r <= value(s);
  u <= merged(s);
  process (all) is
  begin
    case s is
      when '0' => null;
      when '1' => null;
    end case;
    case v is
      when "00" | "01" => null;
      when "10" | "11" => null;
    end case;
    proc(s);
  end process;
end architecture;
