// -*- mode: C++; c-file-style: "cc-mode" -*-
//
// DESCRIPTION: Verilator: user operators over record types
//
// This program is free software; you can redistribute it and/or modify it
// under the terms of either the GNU Lesser General Public License Version 3
// or the Perl Artistic License Version 2.0.
// SPDX-FileCopyrightText: 2026 Wilson Snyder
// SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

#include <verilated.h>

#include VM_PREFIX_INCLUDE

#include <cstdio>

namespace {
int check(VM_PREFIX* topp, int a, int b) {
    topp->a = a;
    topp->b = b;
    topp->eval();
    const int wantAddA = a + b + 100;
    const int wantAddB = a + b + 200;
    const int wantNegA = 0 - a;
    const int wantNegB = 0 - a;  // b1 is loaded from a
    int fails = 0;
    if (topp->o_add_a != wantAddA) {
        std::printf("%%Error: a=%d b=%d o_add_a=%d, expected %d\n", a, b,
                    static_cast<int>(topp->o_add_a), wantAddA);
        ++fails;
    }
    if (topp->o_add_b != wantAddB) {
        std::printf("%%Error: a=%d b=%d o_add_b=%d, expected %d\n", a, b,
                    static_cast<int>(topp->o_add_b), wantAddB);
        ++fails;
    }
    if (topp->o_neg_a != wantNegA) {
        std::printf("%%Error: a=%d o_neg_a=%d, expected %d\n", a,
                    static_cast<int>(topp->o_neg_a), wantNegA);
        ++fails;
    }
    if (topp->o_neg_b != wantNegB) {
        std::printf("%%Error: b=%d o_neg_b=%d, expected %d\n", b,
                    static_cast<int>(topp->o_neg_b), wantNegB);
        ++fails;
    }
    const int wantEqA = a == b;
    const int wantEqB = a == b;
    if (static_cast<int>(topp->o_eq_a) != wantEqA) {
        std::printf("%%Error: a=%d b=%d o_eq_a=%d, expected %d\n", a, b,
                    static_cast<int>(topp->o_eq_a), wantEqA);
        ++fails;
    }
    if (static_cast<int>(topp->o_eq_b) != wantEqB) {
        std::printf("%%Error: a=%d b=%d o_eq_b=%d, expected %d\n", a, b,
                    static_cast<int>(topp->o_eq_b), wantEqB);
        ++fails;
    }
    return fails;
}
}  // namespace

int main(int argc, char** argv) {
    Verilated::commandArgs(argc, argv);
    VM_PREFIX* const topp = new VM_PREFIX;
    int fails = 0;
    fails += check(topp, 1, 2);
    fails += check(topp, 7, 3);
    fails += check(topp, 12, 42);
    fails += check(topp, -5, 5);
    topp->final();
    delete topp;
    if (fails) return 1;
    std::printf("*-* All Finished *-*\n");
    return 0;
}
