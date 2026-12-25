-- DESCRIPTION: Verilator: a deep chain of entities each passing a generic down
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity e39 is
  generic (W : integer);
  port (o : out integer);
end entity e39;

architecture rtl of e39 is
begin
  o <= W;
end architecture rtl;

entity e38 is
  generic (W : integer);
  port (o : out integer);
end entity e38;

architecture rtl of e38 is
begin
  u : entity work.e39 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e37 is
  generic (W : integer);
  port (o : out integer);
end entity e37;

architecture rtl of e37 is
begin
  u : entity work.e38 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e36 is
  generic (W : integer);
  port (o : out integer);
end entity e36;

architecture rtl of e36 is
begin
  u : entity work.e37 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e35 is
  generic (W : integer);
  port (o : out integer);
end entity e35;

architecture rtl of e35 is
begin
  u : entity work.e36 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e34 is
  generic (W : integer);
  port (o : out integer);
end entity e34;

architecture rtl of e34 is
begin
  u : entity work.e35 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e33 is
  generic (W : integer);
  port (o : out integer);
end entity e33;

architecture rtl of e33 is
begin
  u : entity work.e34 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e32 is
  generic (W : integer);
  port (o : out integer);
end entity e32;

architecture rtl of e32 is
begin
  u : entity work.e33 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e31 is
  generic (W : integer);
  port (o : out integer);
end entity e31;

architecture rtl of e31 is
begin
  u : entity work.e32 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e30 is
  generic (W : integer);
  port (o : out integer);
end entity e30;

architecture rtl of e30 is
begin
  u : entity work.e31 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e29 is
  generic (W : integer);
  port (o : out integer);
end entity e29;

architecture rtl of e29 is
begin
  u : entity work.e30 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e28 is
  generic (W : integer);
  port (o : out integer);
end entity e28;

architecture rtl of e28 is
begin
  u : entity work.e29 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e27 is
  generic (W : integer);
  port (o : out integer);
end entity e27;

architecture rtl of e27 is
begin
  u : entity work.e28 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e26 is
  generic (W : integer);
  port (o : out integer);
end entity e26;

architecture rtl of e26 is
begin
  u : entity work.e27 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e25 is
  generic (W : integer);
  port (o : out integer);
end entity e25;

architecture rtl of e25 is
begin
  u : entity work.e26 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e24 is
  generic (W : integer);
  port (o : out integer);
end entity e24;

architecture rtl of e24 is
begin
  u : entity work.e25 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e23 is
  generic (W : integer);
  port (o : out integer);
end entity e23;

architecture rtl of e23 is
begin
  u : entity work.e24 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e22 is
  generic (W : integer);
  port (o : out integer);
end entity e22;

architecture rtl of e22 is
begin
  u : entity work.e23 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e21 is
  generic (W : integer);
  port (o : out integer);
end entity e21;

architecture rtl of e21 is
begin
  u : entity work.e22 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e20 is
  generic (W : integer);
  port (o : out integer);
end entity e20;

architecture rtl of e20 is
begin
  u : entity work.e21 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e19 is
  generic (W : integer);
  port (o : out integer);
end entity e19;

architecture rtl of e19 is
begin
  u : entity work.e20 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e18 is
  generic (W : integer);
  port (o : out integer);
end entity e18;

architecture rtl of e18 is
begin
  u : entity work.e19 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e17 is
  generic (W : integer);
  port (o : out integer);
end entity e17;

architecture rtl of e17 is
begin
  u : entity work.e18 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e16 is
  generic (W : integer);
  port (o : out integer);
end entity e16;

architecture rtl of e16 is
begin
  u : entity work.e17 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e15 is
  generic (W : integer);
  port (o : out integer);
end entity e15;

architecture rtl of e15 is
begin
  u : entity work.e16 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e14 is
  generic (W : integer);
  port (o : out integer);
end entity e14;

architecture rtl of e14 is
begin
  u : entity work.e15 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e13 is
  generic (W : integer);
  port (o : out integer);
end entity e13;

architecture rtl of e13 is
begin
  u : entity work.e14 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e12 is
  generic (W : integer);
  port (o : out integer);
end entity e12;

architecture rtl of e12 is
begin
  u : entity work.e13 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e11 is
  generic (W : integer);
  port (o : out integer);
end entity e11;

architecture rtl of e11 is
begin
  u : entity work.e12 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e10 is
  generic (W : integer);
  port (o : out integer);
end entity e10;

architecture rtl of e10 is
begin
  u : entity work.e11 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e9 is
  generic (W : integer);
  port (o : out integer);
end entity e9;

architecture rtl of e9 is
begin
  u : entity work.e10 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e8 is
  generic (W : integer);
  port (o : out integer);
end entity e8;

architecture rtl of e8 is
begin
  u : entity work.e9 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e7 is
  generic (W : integer);
  port (o : out integer);
end entity e7;

architecture rtl of e7 is
begin
  u : entity work.e8 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e6 is
  generic (W : integer);
  port (o : out integer);
end entity e6;

architecture rtl of e6 is
begin
  u : entity work.e7 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e5 is
  generic (W : integer);
  port (o : out integer);
end entity e5;

architecture rtl of e5 is
begin
  u : entity work.e6 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e4 is
  generic (W : integer);
  port (o : out integer);
end entity e4;

architecture rtl of e4 is
begin
  u : entity work.e5 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e3 is
  generic (W : integer);
  port (o : out integer);
end entity e3;

architecture rtl of e3 is
begin
  u : entity work.e4 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e2 is
  generic (W : integer);
  port (o : out integer);
end entity e2;

architecture rtl of e2 is
begin
  u : entity work.e3 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e1 is
  generic (W : integer);
  port (o : out integer);
end entity e1;

architecture rtl of e1 is
begin
  u : entity work.e2 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity e0 is
  generic (W : integer);
  port (o : out integer);
end entity e0;

architecture rtl of e0 is
begin
  u : entity work.e1 generic map (W => W + 1) port map (o => o);
end architecture rtl;

entity t is
end entity t;

architecture sim of t is
  signal y : integer;
begin
  -- Each level increments W, so the bottom of the chain sees 1 + 39
  u : entity work.e0 generic map (W => 1) port map (o => y);

  check : process
  begin
    wait for 1 ns;
    assert y = 40 report "bottom of the chain should see W = 40" severity failure;
    report "deep chain passed";
    std.env.finish;
    wait;
  end process check;
end architecture sim;
