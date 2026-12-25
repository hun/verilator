#!/usr/bin/env python3
# DESCRIPTION: Verilator: VHDL a combinational process becomes a combinational block
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('vlt')
test.top_filename = 't/t_vhdl_comb_process.vhdl'

test.compile(verilator_flags2=['--language', 'vhdl', '--top-module', 't', '--binary', '--stats'])

test.execute()

test.file_grep(test.stats, r'VHDL, processes made combinational\s+(\d+)', 11)
# No process compares the memory with its previous value
for filename in test.glob_some(test.obj_dir + "/" + test.vm_prefix + "*.cpp"):
    test.file_grep_not(filename, r'__Vtrigprevexpr\w*(mem|addr)')

test.passes()
