#!/usr/bin/env python3
# DESCRIPTION: Verilator: characters that are also logic values, and string formals
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('simulator')
test.top_filename = 't/t_vhdl_string_chars.vhdl'

test.compile(verilator_flags2=['--language', 'vhdl', '--binary'])

test.execute()

test.file_grep(test.run_log_filename, r"case xx'x'")
test.file_grep(test.run_log_filename, r"other q'q'")
test.file_grep(test.run_log_filename, r"other a'a'")
test.file_grep(test.run_log_filename, r"other b'b'")
test.file_grep(test.run_log_filename, r'abHH')
test.file_grep(test.run_log_filename, r'WWab')
test.file_grep(test.run_log_filename, r'abH0z')
test.file_grep(test.run_log_filename, r': LL')
test.file_grep(test.run_log_filename, r'done')

test.passes()
