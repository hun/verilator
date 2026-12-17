-- DESCRIPTION: Verilator: VHDL block header with an invalid generic association
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- Each block below has a generic association that is invalid.

entity t is
end entity t;

architecture rtl of t is
  signal s : bit;
  signal w4 : bit_vector(3 downto 0);
begin
  -- The actual is written in the enclosing scope, where no c is declared
  b1: block is
    generic (w : integer);
    generic map (w => c);
  begin
  end block b1;

  -- No association names the generic, and it has no default value
  b2: block is
    generic (w : integer);
  begin
  end block b2;

  -- The association names a generic that the block does not declare
  b3: block is
    generic (w : integer := 1);
    generic map (x => 2);
  begin
  end block b3;

  -- An open actual has no value for the generic
  b5: block is
    generic (w : integer := 1);
    generic map (w => open);
  begin
  end block b5;

  -- A port must have the length of its actual
  b6: block is
    port (i : in bit_vector(0 to 2));
    port map (i => w4);
  begin
  end block b6;

  -- The association names a port that the block does not declare
  b4: block is
    port (i : in bit);
    port map (i => s, j => s);
  begin
  end block b4;
end architecture rtl;
