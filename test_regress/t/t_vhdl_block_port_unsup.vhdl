-- DESCRIPTION: Verilator: VHDL block port map that is not a whole signal is unsupported
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A block port must be associated with a whole signal, and must have an actual. A view port
-- is not supported.

package vpk is
  type r_t is record
    a : bit;
  end record;

  view r_view of r_t is
    a : in;
  end view;
end package;

use work.vpk.all;

entity t is
  port (o : out bit);
end entity t;

architecture rtl of t is
  signal v : bit_vector(1 downto 0) := "10";
  constant k : bit := '1';
  signal r : r_t;
  subtype nib is bit_vector(0 to 3);
  signal w4 : bit_vector(3 downto 0) := "0110";
begin
  b1: block is
    port (i : in bit);
    port map (i => v(0));
  begin
    o <= i;
  end block b1;

  b2: block is
    port (i : in bit);
    port map (i => open);
  begin
    o <= i;
  end block b2;

  b3: block is
    port (i : in bit);
    port map (i => k);
  begin
    o <= i;
  end block b3;

  b4: block is
    port (p : view r_view);
    port map (p => r);
  begin
  end block b4;

  b5: block is
    port (i : in bit_vector(1 downto 0));
    port map (i(1 downto 0) => v);
  begin
    o <= i(0);
  end block b5;

  -- A port of the same length but a reversed range
  b6: block is
    port (i : in bit_vector(0 to 3));
    port map (i => w4);
  begin
    o <= i(0);
  end block b6;

  b7: block is
    port (i : in nib);
    port map (i => w4);
  begin
    o <= i(0);
  end block b7;
end architecture rtl;
