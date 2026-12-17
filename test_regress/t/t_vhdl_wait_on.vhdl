-- DESCRIPTION: Verilator: a VHDL wait on a signal list, with and without until
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

library ieee;
use ieee.std_logic_1164.all;

entity t is
end entity t;

architecture sim of t is
  signal clk    : std_logic := '0';
  signal any_n  : integer := 0;
  signal rise_n : integer := 0;
begin
  clk <= not clk after 5 ns;

  -- Every change of clk resumes the process
  any_p : process
  begin
    wait on clk;
    any_n <= any_n + 1;
  end process any_p;

  -- Only the changes after which the condition holds resume it
  rise_p : process
  begin
    wait on clk until clk = '1';
    rise_n <= rise_n + 1;
  end process rise_p;

  check : process
  begin
    wait for 52 ns;
    assert any_n = 10 report "wait on count" severity failure;
    assert rise_n = 5 report "wait on until count" severity failure;
    report "done";
    std.env.finish;
  end process check;
end architecture sim;
