#!/usr/bin/env python3
# DESCRIPTION: Verilator: reset randomization leaves integers beside a vector at their default
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('simulator')
test.top_filename = 't/t_vhdl_default_reset.vhdl'

test.compile(verilator_flags2=['--language', 'vhdl', '--binary'])

test.execute(all_run_flags=['+verilator+rand+reset+2', '+verilator+seed+22'])

test.file_grep(test.run_log_filename, r'All Finished')

test.passes()
