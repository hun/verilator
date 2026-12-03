#!/usr/bin/env python3
# DESCRIPTION: Verilator: VHDL a long operator chain verilates in linear time
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('vlt')
test.top_filename = test.obj_dir + "/t_vhdl_scale_expr_chain.vhdl"

# Lowering a binary node infers the type of its whole left operand, so a chain of N
# operators infers the types of 1 + 2 + ... + N nodes unless the results are kept.

TERMS = 20000


def gen(filename):
    with open(filename, 'w', encoding='utf8') as fh:
        fh.write("library ieee;\n")
        fh.write("use ieee.std_logic_1164.all;\n")
        fh.write("use ieee.numeric_std.all;\n")
        fh.write("entity t is\n")
        fh.write("  port (a : in unsigned(7 downto 0); y : out unsigned(7 downto 0));\n")
        fh.write("end entity;\n")
        fh.write("architecture rtl of t is\n")
        for i in range(TERMS):
            fh.write(f"  signal b{i} : unsigned(7 downto 0);\n")
        fh.write("begin\n")
        for i in range(TERMS):
            fh.write(f"  b{i} <= a + {i % 256};\n")
        fh.write(f"  y <= {' + '.join(f'b{i}' for i in range(TERMS))};\n")
        fh.write("end architecture;\n")


gen(test.top_filename)

# The chain nests one expression per term, so it needs the stack the wrapper gives by
# default. Re-inferring the left operand at every level takes minutes here; keeping the
# results takes seconds.
test.timeout(30)

test.lint(verilator_flags2=['--language', 'vhdl', '--top-module', 't', '--unlimited-stack'])

test.passes()
