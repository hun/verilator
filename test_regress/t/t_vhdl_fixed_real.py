#!/usr/bin/env python3
# DESCRIPTION: Verilator: a real converted to fixed point with fixed_pkg's guard bits
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('simulator')
test.top_filename = 't/t_vhdl_fixed_real.vhdl'

test.compile(verilator_flags2=['--language', 'vhdl', '--binary'])

test.execute()

test.file_grep(test.run_log_filename, r'conversions match')


test.passes()
