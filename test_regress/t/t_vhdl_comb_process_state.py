#!/usr/bin/env python3
# DESCRIPTION: Verilator: VHDL processes that are no function of their sensitivity list
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('vlt')
test.top_filename = 't/t_vhdl_comb_process_state.vhdl'

test.compile(verilator_flags2=['--language', 'vhdl', '--top-module', 't', '--binary', '--stats'])

test.execute()

test.file_grep(test.stats, r'VHDL, processes made combinational\s+(\d+)', 0)
test.file_grep_count(test.run_log_filename, r'ran with', 4)

test.passes()
