#!/usr/bin/env python3
# DESCRIPTION: Verilator: a procedure's out variable is a copy, so the body reads the actual unchanged
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('simulator')
test.top_filename = 't/t_vhdl_proc_out_copy.vhdl'

test.compile(verilator_flags2=['--language', 'vhdl', '--binary'])

test.execute()

test.file_grep(test.run_log_filename, r'All Finished')

test.passes()
