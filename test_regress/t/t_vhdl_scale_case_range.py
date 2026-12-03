#!/usr/bin/env python3
# DESCRIPTION: Verilator: VHDL many case statements over a wide integer range
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('vlt')

if test.have_dev_gcov:
    test.skip("Too slow with code coverage")

# Each case covers 60001 values. Expanding every range to one case item per
# value costs seconds and gigabytes for a few dozen statements; lowering a
# range to comparisons is O(number of choices).
N_CASES = 40
MAX_COMPILE_SECS = 4 if test.have_dev_asan else 2

test.top_filename = test.obj_dir + "/t_vhdl_scale_case_range.vhdl"

with open(test.top_filename, 'w', encoding="utf8") as f:
    f.write("library ieee;\n")
    f.write("use ieee.std_logic_1164.all;\n")
    f.write("entity top is\n")
    f.write("  port (sel : in integer; y : out std_logic_vector(%d downto 0));\n" % (N_CASES - 1))
    f.write("end entity;\n")
    f.write("architecture rtl of top is\n")
    for i in range(N_CASES):
        f.write("  signal s%d : std_logic;\n" % i)
    f.write("begin\n")
    for i in range(N_CASES):
        f.write("  p%d : process (all)\n" % i)
        f.write("  begin\n")
        f.write("    case sel is\n")
        f.write("      when 0 to 60000 => s%d <= '0';\n" % i)
        f.write("      when others => s%d <= '1';\n" % i)
        f.write("    end case;\n")
        f.write("  end process;\n")
    f.write("  y <= " + " & ".join("s%d" % i for i in range(N_CASES - 1, -1, -1)) + ";\n")
    f.write("end architecture;\n")

test.timeout(MAX_COMPILE_SECS)

test.compile(verilator_make_gmake=False,
             verilator_flags2=['--language', 'vhdl', '--top-module', 'top'])

test.passes()
