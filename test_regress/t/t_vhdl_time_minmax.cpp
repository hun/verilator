// -*- mode: C++; c-file-style: "cc-mode" -*-
//
// DESCRIPTION: Verilator: VHDL minimum, maximum and arithmetic on time constants
//
// This program is free software; you can redistribute it and/or modify it
// under the terms of either the GNU Lesser General Public License Version 3,
// or the Perl Artistic License Version 2.0.
// SPDX-FileCopyrightText: 2026 Wilson Snyder
// SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

#include <verilated.h>

#include VM_PREFIX_INCLUDE

#include <cstdio>

int main(int argc, char** argv) {
    Verilated::commandArgs(argc, argv);
    VM_PREFIX* const topp = new VM_PREFIX;
    topp->eval();

    int fails = 0;
    const int got[5] = {static_cast<int>(topp->q_min), static_cast<int>(topp->q_max),
                        static_cast<int>(topp->q_diff), static_cast<int>(topp->q_span),
                        static_cast<int>(topp->q_neg)};
    const int exp[5] = {2000, 5000, 3000, 3000, -3000};
    const char* const name[5] = {"q_min", "q_max", "q_diff", "q_span", "q_neg"};
    for (int i = 0; i < 5; ++i) {
        if (got[i] != exp[i]) {
            std::printf("%%Error: %s=%d exp=%d\n", name[i], got[i], exp[i]);
            ++fails;
        }
    }

    topp->final();
    delete topp;

    if (fails) {
        std::printf("%%Error: %d failures\n", fails);
        return 1;
    }
    std::printf("*-* All Finished *-*\n");
    return 0;
}
