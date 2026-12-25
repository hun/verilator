#!/usr/bin/env python3
# DESCRIPTION: Verilator: vectors against integers, integers in real expressions and literals
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('simulator')
test.top_filename = 't/t_vhdl_numeric_static.vhdl'

test.compile(verilator_flags2=['--language', 'vhdl', '--binary', '--top-module', 't'])

test.execute()

test.file_grep(test.run_log_filename, r'len 4 3')
test.file_grep(test.run_log_filename, r': 4\n')
test.file_grep(test.run_log_filename, r'val 5 -3')
test.file_grep(test.run_log_filename, r'str 3 0110!')
test.file_grep(test.run_log_filename, r'neg -3 -3 -3')
test.file_grep(test.run_log_filename, r'hex 1100 1010----XXXX!')
test.file_grep(test.run_log_filename, r'done')

test.passes()
