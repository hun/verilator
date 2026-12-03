-- -*- mode: verilog -*-
-- DESCRIPTION: Verilator: user operators over record types
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The operator a call selects must resolve the same while its body is inlined. A
-- record operator has a record result, so its body reads and writes the result type
-- of the call itself; a lookup that takes the reference from a copied table would
-- lose it once the copy is gone.

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
  port(
    a : in integer;
    b : in integer;
    o_add_a : out integer;
    o_add_b : out integer;
    o_neg_a : out integer;
    o_neg_b : out integer;
    o_eq_a : out integer;
    o_eq_b : out integer
  );
end entity t;

architecture rtl of t is
  type rec_a is record v : integer; end record;
  type rec_b is record w : integer; end record;

  function "+"(l, r : rec_a) return rec_a is
  begin
    return (v => l.v + r.v + 100);
  end function "+";
  function "+"(l, r : rec_b) return rec_b is
  begin
    return (w => l.w + r.w + 200);
  end function "+";
  function "-"(x : rec_a) return rec_a is
  begin
    return (v => 0 - x.v);
  end function "-";
  function "-"(x : rec_b) return rec_b is
  begin
    return (w => 0 - x.w);
  end function "-";
  function "="(l, r : rec_a) return boolean is
  begin
    return l.v = r.v;
  end function "=";
  function "="(l, r : rec_b) return boolean is
  begin
    return l.w = r.w;
  end function "=";
begin
  process(a, b)
    variable a1, a2, a3 : rec_a;
    variable b1, b2, b3 : rec_b;
  begin
    a1.v := a;
    a2.v := b;
    a3 := a1 + a2;
    o_add_a <= a3.v;
    b1.w := a;
    b2.w := b;
    b3 := b1 + b2;
    o_add_b <= b3.w;
    a3 := -a1;
    o_neg_a <= a3.v;
    b3 := -b1;
    o_neg_b <= b3.w;
    if a1 = a2 then
      o_eq_a <= 1;
    else
      o_eq_a <= 0;
    end if;
    if b1 = b2 then
      o_eq_b <= 1;
    else
      o_eq_b <= 0;
    end if;
  end process;
end architecture rtl;
