-- DESCRIPTION: Verilator: VHDL block with a generic and port header
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity t is
end entity t;

architecture rtl of t is
  signal a : bit_vector(3 downto 0) := "0101";
  signal b : bit_vector(3 downto 0) := "1100";
  signal o : bit_vector(3 downto 0);
  signal p : bit_vector(3 downto 0);
  signal q : bit_vector(3 downto 0);
  constant w : integer := 3;
  signal z : integer := 9;
  constant k : bit := '0';
  signal one : bit := '1';
begin
  -- A mapped generic, a defaulted one, and ports named by the actuals
  blk : block is
    generic (w : integer := 4; k : integer);
    generic map (k => 7);
    port (i : in bit_vector(3 downto 0); j : out bit_vector(3 downto 0));
    port map (i => a, j => o);
    constant c : integer := w + k;
    signal s : bit_vector(w - 1 downto 0);
  begin
    s <= i;
    j <= not i;

    check : process
    begin
      wait for 1 ns;
      assert c = 11 severity failure;
      assert s = "0101" severity failure;
      wait;
    end process;
  end block blk;

  -- Positional generic and port maps; the ports swap the outer names they share
  swap : block is
    generic (g : integer; h : integer := 5);
    generic map (3);
    port (a : in bit_vector(3 downto 0); b : in bit_vector(3 downto 0));
    port map (b, a);
  begin
    q <= b;

    check : process
    begin
      wait for 1 ns;
      assert g = 3 severity failure;
      assert h = 5 severity failure;
      assert a = "1100" severity failure;
      assert b = "0101" severity failure;
      wait;
    end process;
  end block swap;

  -- A port that shares the name of its actual, and drives the outer signal through another port
  drive : block is
    port (a : in bit_vector(3 downto 0); r : out bit_vector(3 downto 0));
    port map (a => a, r => p);
  begin
    r <= not a;
  end block drive;

  -- A generic actual is read in the enclosing scope, and a default reads an earlier generic
  shade : block is
    generic (w : integer; d : integer := w + 1);
    generic map (w => w + 2);
  begin
    check : process
    begin
      wait for 1 ns;
      assert w = 5 severity failure;
      assert d = 6 severity failure;
      wait;
    end process;
  end block shade;

  -- A generic and a port hide the outer signal and constant of the same name
  hide : block is
    generic (z : integer := 5);
    port (k : in bit);
    port map (k => one);
  begin
    check : process
    begin
      wait for 1 ns;
      assert z = 5 severity failure;
      assert k = '1' severity failure;
      wait;
    end process;
  end block hide;

  -- An unconstrained port takes the bounds of its actual
  uncons : block is
    port (u : in bit_vector);
    port map (u => a);
  begin
    check : process
    begin
      wait for 1 ns;
      assert u(3) = '0' severity failure;
      assert u(0) = '1' severity failure;
      wait;
    end process;
  end block uncons;

  check_outer : process
  begin
    wait for 2 ns;
    assert o = "1010" severity failure;
    assert p = "1010" severity failure;
    assert q = "0101" severity failure;
    report "pass" severity note;
    wait;
  end process;
end architecture rtl;
