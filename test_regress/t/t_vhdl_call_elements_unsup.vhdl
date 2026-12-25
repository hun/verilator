-- DESCRIPTION: Verilator: VHDL elements of a function result with bounds only its value has
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity t is
end entity;

architecture sim of t is
  type rec_t is record
    v : bit_vector;
  end record;
  type recs_t is array(natural range <>) of rec_t;
  type vecs_t is array(natural range <>) of bit_vector;

  function rec(n : natural) return rec_t is
  begin
    return (v => (1 to n => '0'));
  end function;

  function recs(n : natural) return recs_t is
    variable r : recs_t(0 to 1)(v(1 to n));
  begin
    return r;
  end function;

  function vecs(n : natural) return vecs_t is
    variable r : vecs_t(0 to 1)(1 to n);
  begin
    return r;
  end function;

  constant FIELD : natural := rec(5).v'length;
  constant NESTED : natural := recs(5)(1).v'length;
  constant ELEMENT : natural := vecs(5)(1)'length;
begin
end architecture;
