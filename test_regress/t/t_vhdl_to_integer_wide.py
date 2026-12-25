#!/usr/bin/env python3
# DESCRIPTION: Verilator: VHDL to_integer of a vector wider than an integer
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('vlt')
test.top_filename = 't/t_vhdl_to_integer_wide.vhdl'

test.compile(verilator_flags2=['--language', 'vhdl', '--top-module', 'top', '--binary'])

test.execute()

test.file_grep(test.run_log_filename, r'wide done')

test.passes()
