#!/usr/bin/env python3
# DESCRIPTION: Verilator: a VHDL wait for a static zero time is a delta cycle
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('vlt')
test.top_filename = 't/t_vhdl_wait_delta.vhdl'

test.compile(verilator_flags2=['--binary', '--top-module', 't_vhdl_wait_delta'])

test.execute()

test.file_grep(test.run_log_filename, r'deltas done')
test.file_grep(test.run_log_filename, r'\$finish at 1ns')

test.passes()
