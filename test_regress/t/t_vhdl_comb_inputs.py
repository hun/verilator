#!/usr/bin/env python3
# DESCRIPTION: Verilator: VHDL process between an input port and a register, --vhdl-comb-inputs
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('vlt_all')
test.top_filename = 't/t_vhdl_comb_inputs.vhdl'
test.pli_filename = 't/t_vhdl_comb_inputs.cpp'

test.compile(make_top_shell=False,
             make_main=False,
             verilator_flags2=[
                 '--language', 'vhdl', '--exe', test.pli_filename, '--stats', '--vhdl-comb-inputs',
                 '-CFLAGS', '-DNEW_VALUE=1'
             ])

test.execute()

test.file_grep(test.stats, r'VHDL, processes made combinational\s+(\d+)', 1)

test.passes()
