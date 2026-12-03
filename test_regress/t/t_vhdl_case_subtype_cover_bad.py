#!/usr/bin/env python3
# DESCRIPTION: Verilator: VHDL case over an integer subtype that misses a value
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('vlt')
test.top_filename = 't/t_vhdl_case_subtype_cover_bad.vhdl'

# IEEE 1076-2008 10.9: without `others`, the choices must cover every value of the
# selector's subtype, so a case that misses one is still reported

test.lint(verilator_flags2=['--language', 'vhdl', '--top-module', 't'],
          fails=True,
          expect_filename=test.golden_filename)

test.passes()
