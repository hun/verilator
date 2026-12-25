#!/usr/bin/env python3
# DESCRIPTION: Verilator: VHDL elements of a function result that is a nested array
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import vltest_bootstrap

test.scenarios('simulator')
test.top_filename = 't/t_vhdl_call_elements.vhdl'

test.compile(verilator_flags2=['--binary', '--language', 'vhdl', '--top-module', 't'])

test.execute()

test.passes()
