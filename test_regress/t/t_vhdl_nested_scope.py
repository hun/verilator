#!/usr/bin/env python3
# DESCRIPTION: Verilator: a VHDL subprogram sees the names of the part that declares it
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('vlt')
test.top_filename = 't/t_vhdl_nested_scope.vhdl'

test.compile(verilator_flags2=['--language', 'vhdl', '--top-module', 'top', '--binary'])

test.execute()

test.file_grep(test.run_log_filename, r'scopes done')

test.passes()
