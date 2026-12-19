#!/usr/bin/env python3
# DESCRIPTION: Verilator: VHDL nested calls of an overloaded function verilate in linear time
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('vlt')
test.top_filename = test.obj_dir + "/t_vhdl_scale_overload_nest.vhdl"

# Each call of g has three visible overloads, so checking an actual against every
# candidate of a call at one level already asks for the inner call's type three times.
# Inferring it again at every level is ~3^depth.

DEPTH = 24


def gen(filename):
    with open(filename, 'w', encoding='utf8') as fh:
        fh.write("library ieee;\n")
        fh.write("use ieee.std_logic_1164.all;\n")
        fh.write("use ieee.numeric_std.all;\n")
        fh.write("entity t is\n")
        fh.write("  port (a : in unsigned(7 downto 0); y : out unsigned(7 downto 0));\n")
        fh.write("end entity;\n")
        fh.write("architecture rtl of t is\n")
        fh.write("  function g(x : unsigned(7 downto 0)) return unsigned is\n")
        fh.write("  begin\n    return x + 1;\n  end function;\n")
        fh.write("  function g(x : signed(7 downto 0)) return signed is\n")
        fh.write("  begin\n    return x - 1;\n  end function;\n")
        fh.write("  function g(x : integer) return integer is\n")
        fh.write("  begin\n    return x + 2;\n  end function;\n")
        fh.write("begin\n")
        expr = "a"
        for _ in range(DEPTH):
            expr = f"g({expr})"
        fh.write(f"  y <= {expr};\n")
        fh.write("end architecture;\n")


gen(test.top_filename)

# Inferring the actual's type again for every candidate at every level takes minutes at
# this depth; a linear inference takes well under a second
test.timeout(10)

test.lint(verilator_flags2=['--language', 'vhdl', '--top-module', 't'])

test.passes()
