#!/usr/bin/env python3
# DESCRIPTION: Verilator: VHDL enumeration 'image of a run-time value in a report
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('vlt_all')
test.top_filename = 't/t_vhdl_enum_image_report.vhdl'

test.compile(make_top_shell=False,
             make_main=False,
             verilator_flags2=['--language', 'vhdl', '--exe', test.pli_filename])

test.execute()

test.file_grep(test.run_log_filename, r'-Info: .*: state idle$')
test.file_grep(test.run_log_filename, r'-Info: .*: state run$')
test.file_grep(test.run_log_filename, r'-Info: .*: state done$')

test.passes()
