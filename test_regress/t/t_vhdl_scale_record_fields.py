#!/usr/bin/env python3
# DESCRIPTION: Verilator: VHDL scaling: record field lookup
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of either the GNU Lesser General Public License Version 3
# or the Perl Artistic License Version 2.0.
# SPDX-FileCopyrightText: 2026 Wilson Snyder
# SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

import time

import vltest_bootstrap

test.scenarios('vlt')
test.top_filename = test.obj_dir + "/t_vhdl_scale_record_fields.vhd"

# One record with N elements, each driven once: every selected name resolves a field.
# A field lookup that scans the record, or a type query that copies all its elements,
# makes this quadratic.
N_FIELDS = 32000
MAX_COMPILE_SECS = 8  # --debug-check builds take about twice as long; a quadratic lookup is 20s


def gen(filename, n):
    fields = "\n".join("f{} : unsigned(7 downto 0);".format(i) for i in range(n))
    assigns = "\n".join("r.f{i} <= a;".format(i=i) for i in range(n))
    text = """library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
  port (clk : in std_logic; a : in unsigned(7 downto 0); y : out unsigned(7 downto 0));
end entity;

architecture rtl of t is
  type r_t is record
{fields}
  end record;
  signal r : r_t;
begin
{assigns}
  y <= r.f{n};
end architecture;
""".format(fields=fields, assigns=assigns, n=n - 1)
    with open(filename, 'w', encoding="utf8") as fh:
        fh.write(text)


gen(test.top_filename, N_FIELDS)

test.timeout(MAX_COMPILE_SECS)

t0 = time.time()
test.lint(verilator_flags2=['--language', 'vhdl', '--top-module', 't'])
elapsed = time.time() - t0

print("t_vhdl_scale_record_fields: {} elements compiled in {:.2f}s (limit {}s)".format(
    N_FIELDS, elapsed, MAX_COMPILE_SECS))

test.passes()
