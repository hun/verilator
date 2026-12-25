// DESCRIPTION: Verilator: VHDL comparison with 'Z' of an input port that may be 'Z'
//
// This program is free software; you can redistribute it and/or modify it
// under the terms of either the GNU Lesser General Public License Version 3,
// or the Perl Artistic License Version 2.0.
// SPDX-FileCopyrightText: 2026 Wilson Snyder
// SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

module t (
    input logic en,
    input logic d,
    output logic free,
    output logic free2
);
  wire b = en ? d : 1'bz;
  is_free sub (
      .b(b),
      .free(free)
  );
  outer sub2 (
      .en(en),
      .free(free2)
  );
endmodule
