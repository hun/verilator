-- DESCRIPTION: Verilator: VHDL signal parameter with an expression as its actual
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity t is
  port (
    a, b : in bit;
    q : out bit
  );
end entity;

architecture rtl of t is
  function pass(signal x : in bit) return bit is
  begin
    return x;
  end function;

  procedure show(signal x : in bit) is
  begin
    report bit'image(x);
  end procedure;
begin
  q <= pass(a and b);
  process (a) is
  begin
    show('1');
  end process;
end architecture;
