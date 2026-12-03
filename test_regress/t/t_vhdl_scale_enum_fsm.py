#!/usr/bin/env python3
# DESCRIPTION: Verilator: VHDL scaling: enumeration literal lookup
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import time

import vltest_bootstrap

test.scenarios('vlt')
test.top_filename = test.obj_dir + "/t_vhdl_scale_enum_fsm.vhd"

# An FSM with N states: every case arm names a literal of the N-literal enumeration.
# A literal lookup that scans the literal list makes this quadratic.
N_STATES = 12000
MAX_COMPILE_SECS = 8  # --debug-check builds take about twice as long; quadratic is 17s


def gen(filename, n):
    states = ", ".join("s{}".format(i) for i in range(n))
    arms = "\n".join("when s{i} => st <= s{next_i};".format(i=i, next_i=(i + 1) % n)
                     for i in range(n))
    text = """library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
  port (clk : in std_logic; a : in unsigned(7 downto 0); y : out unsigned(7 downto 0));
end entity;

architecture rtl of t is
  type st_t is ({states});
  signal st : st_t := s0;
begin
  process (clk) begin
    if rising_edge(clk) then
      case st is
{arms}
      end case;
    end if;
  end process;
  y <= to_unsigned(st_t'pos(st), 8);
end architecture;
""".format(states=states, arms=arms)
    with open(filename, 'w', encoding="utf8") as fh:
        fh.write(text)


gen(test.top_filename, N_STATES)

test.timeout(MAX_COMPILE_SECS)

t0 = time.time()
test.lint(verilator_flags2=['--language', 'vhdl', '--top-module', 't'])
elapsed = time.time() - t0

print("t_vhdl_scale_enum_fsm: {} states compiled in {:.2f}s (limit {}s)".format(
    N_STATES, elapsed, MAX_COMPILE_SECS))

test.passes()
