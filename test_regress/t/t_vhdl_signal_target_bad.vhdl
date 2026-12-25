-- DESCRIPTION: Verilator: VHDL signal assignment in a subprogram to what is not its signal formal
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

package p is
  signal common : bit;
  procedure set(value : in bit);
end package;

package body p is
  procedure set(value : in bit) is
  begin
    common <= value;
  end procedure;
end package body;

use work.p.all;

entity t is
end entity;

architecture rtl of t is
  signal s, x : bit;

  procedure drive(signal a : out bit; b : in bit) is
    procedure nested is
    begin
      a <= '1';  -- A formal of the parent is allowed
      s <= '1';
    end procedure;
  begin
    nested;
    if b = '1' then
      (a, x) <= bit_vector'("11");
    end if;
  end procedure;
begin
  process is
    procedure hides(s : in bit_vector) is
    begin
      x <= s(0);  -- A signal is allowed in a process
      s <= "11";
    end procedure;
    procedure wrong(variable y : out bit) is
    begin
      case s is
        when '0' => y <= '1';
        when others => null;
      end case;
    end procedure;
  begin
    wait;
  end process;
end architecture;
