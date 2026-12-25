-- DESCRIPTION: Verilator: a real converted to fixed point with fixed_pkg's guard bits
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- The expected values are what GHDL and NVC both give

library ieee;
use ieee.std_logic_1164.all;
use ieee.fixed_pkg.all;
use ieee.fixed_float_types.all;

entity t is
end entity t;

architecture sim of t is
  constant C_U : ufixed(1 downto -5) := (others => '0');
  constant C_S : sfixed(1 downto -5) := (others => '0');
  constant C_U5 : ufixed(1 downto -5) := "0100000";
  constant C_S5 : sfixed(1 downto -5) := "0100000";
  constant C_REF : ufixed(1 downto -5) := to_ufixed(0.017452406, 1, -5);
  constant C_L : integer := 1;
  constant C_R : integer := -5;
  constant C_X : sfixed(3 downto -8) := "001100110011";
  signal x : real := 0.0;
  signal y : std_logic_vector(6 downto 0);
begin
  y <= to_slv(to_ufixed(x, 1, -5));

  process
  begin
    assert to_slv(to_ufixed((0.017452406), 1, -5)) = "0000000"
      report "v0" severity failure;
    assert to_slv(to_ufixed((-0.017452406), 1, -5, fixed_wrap, fixed_round)) = "0000000"
      report "v1" severity failure;
    assert to_slv(to_ufixed((4.0), 1, -5, fixed_saturate, fixed_truncate)) = "1111111"
      report "v2" severity failure;
    assert to_slv(to_ufixed((-4.0), 1, -5, fixed_wrap, fixed_truncate)) = "0000000"
      report "v3" severity failure;
    assert to_slv(to_ufixed((3.998046875), 1, -5)) = "1111111"
      report "v4" severity failure;
    assert to_slv(to_ufixed((-4.001953125), 1, -5, fixed_wrap, fixed_round)) = "0000000"
      report "v5" severity failure;
    assert to_slv(to_ufixed((12.078125), 1, -5, fixed_saturate, fixed_truncate)) = "1111111"
      report "v6" severity failure;
    assert to_slv(to_ufixed((0.013671875), 1, -5, fixed_wrap, fixed_truncate)) = "0000000"
      report "v7" severity failure;
    assert to_slv(to_ufixed((-0.013671875), 1, -5)) = "0000000"
      report "v8" severity failure;
    assert to_slv(to_ufixed((0.017578125), 1, -5, fixed_wrap, fixed_round)) = "0000000"
      report "v9" severity failure;
    assert to_slv(to_ufixed((-0.017578125), 1, -5, fixed_saturate, fixed_truncate)) = "0000000"
      report "v10" severity failure;
    assert to_slv(to_ufixed((0.046875), 1, -5, fixed_wrap, fixed_truncate)) = "0000001"
      report "v11" severity failure;
    assert to_slv(to_ufixed((-0.046875), 1, -5)) = "0000000"
      report "v12" severity failure;
    assert to_slv(to_ufixed((-0.0625), 1, -5, fixed_wrap, fixed_round)) = "0000000"
      report "v13" severity failure;
    assert to_slv(to_ufixed((0.185546875), 1, -5, fixed_saturate, fixed_truncate)) = "0000101"
      report "v14" severity failure;
    assert to_slv(to_ufixed((-0.14257049560546875), 1, -5, fixed_wrap, fixed_truncate)) = "0000000"
      report "v15" severity failure;
    assert to_slv(to_ufixed((0.04882049560546875), 1, -5)) = "0000010"
      report "v16" severity failure;
    assert to_slv(to_ufixed((0.08007049560546875), 1, -5, fixed_wrap, fixed_round)) = "0000010"
      report "v17" severity failure;
    assert to_slv(to_ufixed((-12.078125), 1, -5, fixed_saturate, fixed_truncate)) = "0000000"
      report "v18" severity failure;
    assert to_slv(to_ufixed((0.111328125), 1, -5, fixed_wrap, fixed_truncate)) = "0000011"
      report "v19" severity failure;
    assert to_slv(to_sfixed((0.017452406), 1, -5)) = "0000000"
      report "v20" severity failure;
    assert to_slv(to_sfixed((-0.017452406), 1, -5, fixed_wrap, fixed_round)) = "0000000"
      report "v21" severity failure;
    assert to_slv(to_sfixed((2.0), 1, -5, fixed_saturate, fixed_truncate)) = "0111111"
      report "v22" severity failure;
    assert to_slv(to_sfixed((-2.0), 1, -5, fixed_wrap, fixed_truncate)) = "1000000"
      report "v23" severity failure;
    assert to_slv(to_sfixed((1.998046875), 1, -5)) = "0111111"
      report "v24" severity failure;
    assert to_slv(to_sfixed((-2.001953125), 1, -5, fixed_wrap, fixed_round)) = "1000000"
      report "v25" severity failure;
    assert to_slv(to_sfixed((6.078125), 1, -5, fixed_saturate, fixed_truncate)) = "0111111"
      report "v26" severity failure;
    assert to_slv(to_sfixed((0.013671875), 1, -5, fixed_wrap, fixed_truncate)) = "0000000"
      report "v27" severity failure;
    assert to_slv(to_sfixed((-0.013671875), 1, -5)) = "0000000"
      report "v28" severity failure;
    assert to_slv(to_sfixed((0.017578125), 1, -5, fixed_wrap, fixed_round)) = "0000000"
      report "v29" severity failure;
    assert to_slv(to_sfixed((-0.017578125), 1, -5, fixed_saturate, fixed_truncate)) = "1111111"
      report "v30" severity failure;
    assert to_slv(to_sfixed((0.046875), 1, -5, fixed_wrap, fixed_truncate)) = "0000001"
      report "v31" severity failure;
    assert to_slv(to_sfixed((-0.046875), 1, -5)) = "1111110"
      report "v32" severity failure;
    assert to_slv(to_sfixed((-0.111328125), 1, -5, fixed_wrap, fixed_round)) = "1111100"
      report "v33" severity failure;
    assert to_slv(to_sfixed((0.064453125), 1, -5, fixed_saturate, fixed_truncate)) = "0000010"
      report "v34" severity failure;
    assert to_slv(to_sfixed((-1.001953125), 1, -5, fixed_wrap, fixed_truncate)) = "1100000"
      report "v35" severity failure;
    assert to_slv(to_sfixed((1.919921875), 1, -5)) = "0111101"
      report "v36" severity failure;
    assert to_slv(to_sfixed((0.046875), 1, -5, fixed_wrap, fixed_round)) = "0000010"
      report "v37" severity failure;
    assert to_slv(to_sfixed((0.107421875), 1, -5, fixed_saturate, fixed_truncate)) = "0000011"
      report "v38" severity failure;
    assert to_slv(to_sfixed((-1.982421875), 1, -5, fixed_wrap, fixed_truncate)) = "1000000"
      report "v39" severity failure;
    assert to_slv(to_sfixed((0.017452406), -1, -6)) = "000001"
      report "v40" severity failure;
    assert to_slv(to_sfixed((-0.017452406), -1, -6, fixed_wrap, fixed_round)) = "111111"
      report "v41" severity failure;
    assert to_slv(to_sfixed((0.5), -1, -6, fixed_saturate, fixed_truncate)) = "011111"
      report "v42" severity failure;
    assert to_slv(to_sfixed((-0.5), -1, -6, fixed_wrap, fixed_truncate)) = "100000"
      report "v43" severity failure;
    assert to_slv(to_sfixed((0.4990234375), -1, -6)) = "011111"
      report "v44" severity failure;
    assert to_slv(to_sfixed((-0.5009765625), -1, -6, fixed_wrap, fixed_round)) = "100000"
      report "v45" severity failure;
    assert to_slv(to_sfixed((1.5390625), -1, -6, fixed_saturate, fixed_truncate)) = "011111"
      report "v46" severity failure;
    assert to_slv(to_sfixed((0.0068359375), -1, -6, fixed_wrap, fixed_truncate)) = "000000"
      report "v47" severity failure;
    assert to_slv(to_sfixed((-0.0068359375), -1, -6)) = "000000"
      report "v48" severity failure;
    assert to_slv(to_sfixed((0.0087890625), -1, -6, fixed_wrap, fixed_round)) = "000000"
      report "v49" severity failure;
    assert to_slv(to_sfixed((-0.0087890625), -1, -6, fixed_saturate, fixed_truncate)) = "111111"
      report "v50" severity failure;
    assert to_slv(to_sfixed((0.0234375), -1, -6, fixed_wrap, fixed_truncate)) = "000001"
      report "v51" severity failure;
    assert to_slv(to_sfixed((-0.0234375), -1, -6)) = "111110"
      report "v52" severity failure;
    assert to_slv(to_sfixed((-0.08691787719726562), -1, -6, fixed_wrap, fixed_round)) = "111010"
      report "v53" severity failure;
    assert to_slv(to_sfixed((0.0400390625), -1, -6, fixed_saturate, fixed_truncate)) = "000010"
      report "v54" severity failure;
    assert to_slv(to_sfixed((0.2578125), -1, -6, fixed_wrap, fixed_truncate)) = "010000"
      report "v55" severity failure;
    assert to_slv(to_sfixed((0.054691314697265625), -1, -6)) = "000100"
      report "v56" severity failure;
    assert to_slv(to_sfixed((-0.484375), -1, -6, fixed_wrap, fixed_round)) = "100001"
      report "v57" severity failure;
    assert to_slv(to_sfixed((0.033203125), -1, -6, fixed_saturate, fixed_truncate)) = "000010"
      report "v58" severity failure;
    assert to_slv(to_sfixed((0.07128524780273438), -1, -6, fixed_wrap, fixed_truncate)) = "000100"
      report "v59" severity failure;
    assert to_slv(to_ufixed((0.017452406), -2, -7)) = "000010"
      report "v60" severity failure;
    assert to_slv(to_ufixed((-0.017452406), -2, -7, fixed_wrap, fixed_round)) = "000000"
      report "v61" severity failure;
    assert to_slv(to_ufixed((0.5), -2, -7, fixed_saturate, fixed_truncate)) = "111111"
      report "v62" severity failure;
    assert to_slv(to_ufixed((-0.5), -2, -7, fixed_wrap, fixed_truncate)) = "000000"
      report "v63" severity failure;
    assert to_slv(to_ufixed((0.49951171875), -2, -7)) = "111111"
      report "v64" severity failure;
    assert to_slv(to_ufixed((-0.50048828125), -2, -7, fixed_wrap, fixed_round)) = "000000"
      report "v65" severity failure;
    assert to_slv(to_ufixed((1.51953125), -2, -7, fixed_saturate, fixed_truncate)) = "111111"
      report "v66" severity failure;
    assert to_slv(to_ufixed((0.00341796875), -2, -7, fixed_wrap, fixed_truncate)) = "000000"
      report "v67" severity failure;
    assert to_slv(to_ufixed((-0.00341796875), -2, -7)) = "000000"
      report "v68" severity failure;
    assert to_slv(to_ufixed((0.00439453125), -2, -7, fixed_wrap, fixed_round)) = "000000"
      report "v69" severity failure;
    assert to_slv(to_ufixed((-0.00439453125), -2, -7, fixed_saturate, fixed_truncate)) = "000000"
      report "v70" severity failure;
    assert to_slv(to_ufixed((0.01171875), -2, -7, fixed_wrap, fixed_truncate)) = "000001"
      report "v71" severity failure;
    assert to_slv(to_ufixed((-0.01171875), -2, -7)) = "000000"
      report "v72" severity failure;
    assert to_slv(to_ufixed((0.4809589385986328), -2, -7, fixed_wrap, fixed_round)) = "111110"
      report "v73" severity failure;
    assert to_slv(to_ufixed((0.01904296875), -2, -7, fixed_saturate, fixed_truncate)) = "000010"
      report "v74" severity failure;
    assert to_slv(to_ufixed((-0.03857421875), -2, -7, fixed_wrap, fixed_truncate)) = "000000"
      report "v75" severity failure;
    assert to_slv(to_ufixed((0.01513671875), -2, -7)) = "000010"
      report "v76" severity failure;
    assert to_slv(to_ufixed((0.48095703125), -2, -7, fixed_wrap, fixed_round)) = "111110"
      report "v77" severity failure;
    assert to_slv(to_ufixed((0.012208938598632812), -2, -7, fixed_saturate, fixed_truncate)) = "000001"
      report "v78" severity failure;
    assert to_slv(to_ufixed((0.03955078125), -2, -7, fixed_wrap, fixed_truncate)) = "000101"
      report "v79" severity failure;
    assert to_slv(to_ufixed((0.017452406), 6, 2)) = "00000"
      report "v80" severity failure;
    assert to_slv(to_ufixed((-0.017452406), 6, 2, fixed_wrap, fixed_round)) = "00000"
      report "v81" severity failure;
    assert to_slv(to_ufixed((128.0), 6, 2, fixed_saturate, fixed_truncate)) = "11111"
      report "v82" severity failure;
    assert to_slv(to_ufixed((-128.0), 6, 2, fixed_wrap, fixed_truncate)) = "00000"
      report "v83" severity failure;
    assert to_slv(to_ufixed((127.75), 6, 2)) = "11111"
      report "v84" severity failure;
    assert to_slv(to_ufixed((-128.25), 6, 2, fixed_wrap, fixed_round)) = "00000"
      report "v85" severity failure;
    assert to_slv(to_ufixed((394.0), 6, 2, fixed_saturate, fixed_truncate)) = "11111"
      report "v86" severity failure;
    assert to_slv(to_ufixed((1.75), 6, 2, fixed_wrap, fixed_truncate)) = "00000"
      report "v87" severity failure;
    assert to_slv(to_ufixed((-1.75), 6, 2)) = "00000"
      report "v88" severity failure;
    assert to_slv(to_ufixed((2.25), 6, 2, fixed_wrap, fixed_round)) = "00000"
      report "v89" severity failure;
    assert to_slv(to_ufixed((-2.25), 6, 2, fixed_saturate, fixed_truncate)) = "00000"
      report "v90" severity failure;
    assert to_slv(to_ufixed((6.0), 6, 2, fixed_wrap, fixed_truncate)) = "00001"
      report "v91" severity failure;
    assert to_slv(to_ufixed((-6.0), 6, 2)) = "00000"
      report "v92" severity failure;
    assert to_slv(to_ufixed((-2.25), 6, 2, fixed_wrap, fixed_round)) = "00000"
      report "v93" severity failure;
    assert to_slv(to_ufixed((-22.2509765625), 6, 2, fixed_saturate, fixed_truncate)) = "00000"
      report "v94" severity failure;
    assert to_slv(to_ufixed((21.9990234375), 6, 2, fixed_wrap, fixed_truncate)) = "00101"
      report "v95" severity failure;
    assert to_slv(to_ufixed((-1.3333333333333333), 6, 2)) = "00000"
      report "v96" severity failure;
    assert to_slv(to_ufixed((17.9990234375), 6, 2, fixed_wrap, fixed_round)) = "00100"
      report "v97" severity failure;
    assert to_slv(to_ufixed((-5.75), 6, 2, fixed_saturate, fixed_truncate)) = "00000"
      report "v98" severity failure;
    assert to_slv(to_ufixed((120.0009765625), 6, 2, fixed_wrap, fixed_truncate)) = "11110"
      report "v99" severity failure;
    assert to_slv(to_sfixed((0.017452406), 5, 1)) = "00000"
      report "v100" severity failure;
    assert to_slv(to_sfixed((-0.017452406), 5, 1, fixed_wrap, fixed_round)) = "00000"
      report "v101" severity failure;
    assert to_slv(to_sfixed((32.0), 5, 1, fixed_saturate, fixed_truncate)) = "01111"
      report "v102" severity failure;
    assert to_slv(to_sfixed((-32.0), 5, 1, fixed_wrap, fixed_truncate)) = "10000"
      report "v103" severity failure;
    assert to_slv(to_sfixed((31.875), 5, 1)) = "01111"
      report "v104" severity failure;
    assert to_slv(to_sfixed((-32.125), 5, 1, fixed_wrap, fixed_round)) = "10000"
      report "v105" severity failure;
    assert to_slv(to_sfixed((101.0), 5, 1, fixed_saturate, fixed_truncate)) = "01111"
      report "v106" severity failure;
    assert to_slv(to_sfixed((0.875), 5, 1, fixed_wrap, fixed_truncate)) = "00000"
      report "v107" severity failure;
    assert to_slv(to_sfixed((-0.875), 5, 1)) = "00000"
      report "v108" severity failure;
    assert to_slv(to_sfixed((1.125), 5, 1, fixed_wrap, fixed_round)) = "00000"
      report "v109" severity failure;
    assert to_slv(to_sfixed((-1.125), 5, 1, fixed_saturate, fixed_truncate)) = "11111"
      report "v110" severity failure;
    assert to_slv(to_sfixed((3.0), 5, 1, fixed_wrap, fixed_truncate)) = "00001"
      report "v111" severity failure;
    assert to_slv(to_sfixed((-3.0), 5, 1)) = "11110"
      report "v112" severity failure;
    assert to_slv(to_sfixed((8.0), 5, 1, fixed_wrap, fixed_round)) = "00100"
      report "v113" severity failure;
    assert to_slv(to_sfixed((28.875), 5, 1, fixed_saturate, fixed_truncate)) = "01110"
      report "v114" severity failure;
    assert to_slv(to_sfixed((-7.875), 5, 1, fixed_wrap, fixed_truncate)) = "11100"
      report "v115" severity failure;
    assert to_slv(to_sfixed((7.12548828125), 5, 1)) = "00100"
      report "v116" severity failure;
    assert to_slv(to_sfixed((5.0), 5, 1, fixed_wrap, fixed_round)) = "00010"
      report "v117" severity failure;
    assert to_slv(to_sfixed((4.25), 5, 1, fixed_saturate, fixed_truncate)) = "00010"
      report "v118" severity failure;
    assert to_slv(to_sfixed((26.00048828125), 5, 1, fixed_wrap, fixed_truncate)) = "01101"
      report "v119" severity failure;
    assert to_slv(to_sfixed((0.017452406), 7, -70)) = "000000000000010001110111110000101100100100000001101010101110100111000000000000"
      report "v120" severity failure;
    assert to_slv(to_sfixed((-0.017452406), 7, -70, fixed_wrap, fixed_round)) = "111111111111101110001000001111010011011011111110010101010001011001000000000000"
      report "v121" severity failure;
    assert to_slv(to_sfixed((128.0), 7, -70, fixed_saturate, fixed_truncate)) = "011111111111111111111111111111111111111111111111111111111111111111111111111111"
      report "v122" severity failure;
    assert to_slv(to_sfixed((-128.0), 7, -70, fixed_wrap, fixed_truncate)) = "100000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v123" severity failure;
    assert to_slv(to_sfixed((128.0), 7, -70)) = "011111111111111111111111111111111111111111111111111111111111111111111111111111"
      report "v124" severity failure;
    assert to_slv(to_sfixed((-128.0), 7, -70, fixed_wrap, fixed_round)) = "100000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v125" severity failure;
    assert to_slv(to_sfixed((384.0), 7, -70, fixed_saturate, fixed_truncate)) = "011111111111111111111111111111111111111111111111111111111111111111111111111111"
      report "v126" severity failure;
    assert to_slv(to_sfixed((3.705769144237564e-22), 7, -70, fixed_wrap, fixed_truncate)) = "000000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v127" severity failure;
    assert to_slv(to_sfixed((-3.705769144237564e-22), 7, -70)) = "000000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v128" severity failure;
    assert to_slv(to_sfixed((4.764560328305439e-22), 7, -70, fixed_wrap, fixed_round)) = "000000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v129" severity failure;
    assert to_slv(to_sfixed((-4.764560328305439e-22), 7, -70, fixed_saturate, fixed_truncate)) = "111111111111111111111111111111111111111111111111111111111111111111111111111111"
      report "v130" severity failure;
    assert to_slv(to_sfixed((1.2705494208814505e-21), 7, -70, fixed_wrap, fixed_truncate)) = "000000000000000000000000000000000000000000000000000000000000000000000000000001"
      report "v131" severity failure;
    assert to_slv(to_sfixed((-1.2705494208814505e-21), 7, -70)) = "111111111111111111111111111111111111111111111111111111111111111111111111111110"
      report "v132" severity failure;
    assert to_slv(to_sfixed((-128.0), 7, -70, fixed_wrap, fixed_round)) = "100000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v133" severity failure;
    assert to_slv(to_sfixed((-128.0), 7, -70, fixed_saturate, fixed_truncate)) = "100000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v134" severity failure;
    assert to_slv(to_sfixed((-128.0), 7, -70, fixed_wrap, fixed_truncate)) = "100000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v135" severity failure;
    assert to_slv(to_sfixed((-1.2703426257283123e-21), 7, -70)) = "111111111111111111111111111111111111111111111111111111111111111111111111111111"
      report "v136" severity failure;
    assert to_slv(to_sfixed((-128.0), 7, -70, fixed_wrap, fixed_round)) = "100000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v137" severity failure;
    assert to_slv(to_sfixed((-128.0), 7, -70, fixed_saturate, fixed_truncate)) = "100000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v138" severity failure;
    assert to_slv(to_sfixed((-2.9648221105431894e-21), 7, -70, fixed_wrap, fixed_truncate)) = "111111111111111111111111111111111111111111111111111111111111111111111111111100"
      report "v139" severity failure;
    assert to_slv(to_ufixed((0.017452406), 40, -30)) = "00000000000000000000000000000000000000000000001000111011111000010110010"
      report "v140" severity failure;
    assert to_slv(to_ufixed((-0.017452406), 40, -30, fixed_wrap, fixed_round)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v141" severity failure;
    assert to_slv(to_ufixed((2199023255552.0), 40, -30, fixed_saturate, fixed_truncate)) = "11111111111111111111111111111111111111111111111111111111111111111111111"
      report "v142" severity failure;
    assert to_slv(to_ufixed((-2199023255552.0), 40, -30, fixed_wrap, fixed_truncate)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v143" severity failure;
    assert to_slv(to_ufixed((2199023255552.0), 40, -30)) = "11111111111111111111111111111111111111111111111111111111111111111111111"
      report "v144" severity failure;
    assert to_slv(to_ufixed((-2199023255552.0), 40, -30, fixed_wrap, fixed_round)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v145" severity failure;
    assert to_slv(to_ufixed((6597069766656.0), 40, -30, fixed_saturate, fixed_truncate)) = "11111111111111111111111111111111111111111111111111111111111111111111111"
      report "v146" severity failure;
    assert to_slv(to_ufixed((4.0745362639427185e-10), 40, -30, fixed_wrap, fixed_truncate)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v147" severity failure;
    assert to_slv(to_ufixed((-4.0745362639427185e-10), 40, -30)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v148" severity failure;
    assert to_slv(to_ufixed((5.238689482212067e-10), 40, -30, fixed_wrap, fixed_round)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v149" severity failure;
    assert to_slv(to_ufixed((-5.238689482212067e-10), 40, -30, fixed_saturate, fixed_truncate)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v150" severity failure;
    assert to_slv(to_ufixed((1.3969838619232178e-09), 40, -30, fixed_wrap, fixed_truncate)) = "00000000000000000000000000000000000000000000000000000000000000000000001"
      report "v151" severity failure;
    assert to_slv(to_ufixed((-1.3969838619232178e-09), 40, -30)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v152" severity failure;
    assert to_slv(to_ufixed((-9.315499482909217e-10), 40, -30, fixed_wrap, fixed_round)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v153" severity failure;
    assert to_slv(to_ufixed((1099511627776.0), 40, -30, fixed_saturate, fixed_truncate)) = "10000000000000000000000000000000000000000000000000000000000000000000000"
      report "v154" severity failure;
    assert to_slv(to_ufixed((2199023255552.0), 40, -30, fixed_wrap, fixed_truncate)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v155" severity failure;
    assert to_slv(to_ufixed((1099511627776.0), 40, -30)) = "10000000000000000000000000000000000000000000000000000000000000000000000"
      report "v156" severity failure;
    assert to_slv(to_ufixed((2.7937403501709923e-09), 40, -30, fixed_wrap, fixed_round)) = "00000000000000000000000000000000000000000000000000000000000000000000011"
      report "v157" severity failure;
    assert to_slv(to_ufixed((-1099511627776.0), 40, -30, fixed_saturate, fixed_truncate)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v158" severity failure;
    assert to_slv(to_ufixed((-2199023255552.0), 40, -30, fixed_wrap, fixed_truncate)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v159" severity failure;
    assert to_slv(to_ufixed(0.017452406, 1, -5, guard_bits => 0)) = "0000000"
      report "v160" severity failure;
    assert to_slv(to_ufixed(0.017452406, 1, -5, fixed_saturate, fixed_round, 0)) = "0000000"
      report "v161" severity failure;
    assert to_slv(to_ufixed(0.017452406, C_U, fixed_saturate, fixed_round, 8)) = "0000001"
      report "v162" severity failure;
    assert to_slv(to_sfixed(-0.017452406, C_S)) = "0000000"
      report "v163" severity failure;
    assert to_slv(to_ufixed(0.3, right_index => -5, left_index => 1)) = "0001010"
      report "v164" severity failure;
    assert to_slv(C_REF) = "0000000"
      report "v165" severity failure;
    assert to_slv(resize(to_sfixed(-0.55, 2, -8), 1, -3)) = "11100"
      report "v166" severity failure;
    assert to_slv(to_sfixed(0.3, C_L, C_R, fixed_saturate, fixed_round)) = "0001010"
      report "v167" severity failure;
    assert to_slv(resize(C_X, C_L, C_R, fixed_saturate, fixed_round)) = "0111111"
      report "v168" severity failure;
    assert to_slv(to_sfixed(0.3, C_L, C_R, fixed_saturate, fixed_round, 0)) = "0001001"
      report "v169" severity failure;
    assert to_slv(resize(C_X, C_L, C_R, fixed_wrap, fixed_truncate)) = "1100110"
      report "v170" severity failure;
    assert to_slv(to_ufixed(0.3, 1, -5) + C_U5) = "00101010"
      report "v171" severity failure;
    assert to_slv(C_U5 + to_ufixed(0.3, 1, -5)) = "00101010"
      report "v172" severity failure;
    assert to_slv(resize(C_U5 * 0.5, 1, -5) + C_U5) = "00110000"
      report "v173" severity failure;
    assert to_slv(to_sfixed(to_ufixed(0.3, 1, -5))) = "00001010"
      report "v174" severity failure;
    assert to_slv(C_U5 + 0.017452406) = "00100000"
      report "v175" severity failure;
    assert to_slv(C_U5 - 0.3) = "00010110"
      report "v176" severity failure;
    assert to_slv(0.7 * C_U5) = "00001011000000"
      report "v177" severity failure;
    assert to_slv(C_S5 + (-0.017452406)) = "00100000"
      report "v178" severity failure;
    assert to_ufixed(0.3, 1, -5) < C_U5 report "compare" severity failure;
    x <= (0.017452406);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 1, -5)) = "0000000"
      report "v179" severity failure;
    x <= (-4.0);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 1, -5, fixed_wrap, fixed_truncate)) = "0000000"
      report "v180" severity failure;
    x <= (12.078125);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 1, -5, fixed_saturate, fixed_truncate)) = "1111111"
      report "v181" severity failure;
    x <= (0.017578125);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 1, -5, fixed_wrap, fixed_round)) = "0000000"
      report "v182" severity failure;
    x <= (-0.046875);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 1, -5)) = "0000000"
      report "v183" severity failure;
    x <= (-0.14257049560546875);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 1, -5, fixed_wrap, fixed_truncate)) = "0000000"
      report "v184" severity failure;
    x <= (-12.078125);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 1, -5, fixed_saturate, fixed_truncate)) = "0000000"
      report "v185" severity failure;
    x <= (0.017452406);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 1, -5)) = "0000000"
      report "v186" severity failure;
    x <= (-2.0);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 1, -5, fixed_wrap, fixed_truncate)) = "1000000"
      report "v187" severity failure;
    x <= (6.078125);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 1, -5, fixed_saturate, fixed_truncate)) = "0111111"
      report "v188" severity failure;
    x <= (0.017578125);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 1, -5, fixed_wrap, fixed_round)) = "0000000"
      report "v189" severity failure;
    x <= (-0.046875);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 1, -5)) = "1111110"
      report "v190" severity failure;
    x <= (-1.001953125);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 1, -5, fixed_wrap, fixed_truncate)) = "1100000"
      report "v191" severity failure;
    x <= (0.107421875);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 1, -5, fixed_saturate, fixed_truncate)) = "0000011"
      report "v192" severity failure;
    x <= (0.017452406);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, -1, -6)) = "000001"
      report "v193" severity failure;
    x <= (-0.5);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, -1, -6, fixed_wrap, fixed_truncate)) = "100000"
      report "v194" severity failure;
    x <= (1.5390625);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, -1, -6, fixed_saturate, fixed_truncate)) = "011111"
      report "v195" severity failure;
    x <= (0.0087890625);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, -1, -6, fixed_wrap, fixed_round)) = "000000"
      report "v196" severity failure;
    x <= (-0.0234375);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, -1, -6)) = "111110"
      report "v197" severity failure;
    x <= (0.2578125);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, -1, -6, fixed_wrap, fixed_truncate)) = "010000"
      report "v198" severity failure;
    x <= (0.033203125);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, -1, -6, fixed_saturate, fixed_truncate)) = "000010"
      report "v199" severity failure;
    x <= (0.017452406);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, -2, -7)) = "000010"
      report "v200" severity failure;
    x <= (-0.5);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, -2, -7, fixed_wrap, fixed_truncate)) = "000000"
      report "v201" severity failure;
    x <= (1.51953125);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, -2, -7, fixed_saturate, fixed_truncate)) = "111111"
      report "v202" severity failure;
    x <= (0.00439453125);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, -2, -7, fixed_wrap, fixed_round)) = "000000"
      report "v203" severity failure;
    x <= (-0.01171875);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, -2, -7)) = "000000"
      report "v204" severity failure;
    x <= (-0.03857421875);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, -2, -7, fixed_wrap, fixed_truncate)) = "000000"
      report "v205" severity failure;
    x <= (0.012208938598632812);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, -2, -7, fixed_saturate, fixed_truncate)) = "000001"
      report "v206" severity failure;
    x <= (0.017452406);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 6, 2)) = "00000"
      report "v207" severity failure;
    x <= (-128.0);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 6, 2, fixed_wrap, fixed_truncate)) = "00000"
      report "v208" severity failure;
    x <= (394.0);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 6, 2, fixed_saturate, fixed_truncate)) = "11111"
      report "v209" severity failure;
    x <= (2.25);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 6, 2, fixed_wrap, fixed_round)) = "00000"
      report "v210" severity failure;
    x <= (-6.0);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 6, 2)) = "00000"
      report "v211" severity failure;
    x <= (21.9990234375);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 6, 2, fixed_wrap, fixed_truncate)) = "00101"
      report "v212" severity failure;
    x <= (-5.75);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 6, 2, fixed_saturate, fixed_truncate)) = "00000"
      report "v213" severity failure;
    x <= (0.017452406);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 5, 1)) = "00000"
      report "v214" severity failure;
    x <= (-32.0);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 5, 1, fixed_wrap, fixed_truncate)) = "10000"
      report "v215" severity failure;
    x <= (101.0);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 5, 1, fixed_saturate, fixed_truncate)) = "01111"
      report "v216" severity failure;
    x <= (1.125);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 5, 1, fixed_wrap, fixed_round)) = "00000"
      report "v217" severity failure;
    x <= (-3.0);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 5, 1)) = "11110"
      report "v218" severity failure;
    x <= (-7.875);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 5, 1, fixed_wrap, fixed_truncate)) = "11100"
      report "v219" severity failure;
    x <= (4.25);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 5, 1, fixed_saturate, fixed_truncate)) = "00010"
      report "v220" severity failure;
    x <= (0.017452406);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 7, -70)) = "000000000000010001110111110000101100100100000001101010101110100111000000000000"
      report "v221" severity failure;
    x <= (-128.0);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 7, -70, fixed_wrap, fixed_truncate)) = "100000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v222" severity failure;
    x <= (384.0);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 7, -70, fixed_saturate, fixed_truncate)) = "011111111111111111111111111111111111111111111111111111111111111111111111111111"
      report "v223" severity failure;
    x <= (4.764560328305439e-22);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 7, -70, fixed_wrap, fixed_round)) = "000000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v224" severity failure;
    x <= (-1.2705494208814505e-21);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 7, -70)) = "111111111111111111111111111111111111111111111111111111111111111111111111111110"
      report "v225" severity failure;
    x <= (-128.0);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 7, -70, fixed_wrap, fixed_truncate)) = "100000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v226" severity failure;
    x <= (-128.0);
    wait for 1 ns;
    assert to_slv(to_sfixed(x, 7, -70, fixed_saturate, fixed_truncate)) = "100000000000000000000000000000000000000000000000000000000000000000000000000000"
      report "v227" severity failure;
    x <= (0.017452406);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 40, -30)) = "00000000000000000000000000000000000000000000001000111011111000010110010"
      report "v228" severity failure;
    x <= (-2199023255552.0);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 40, -30, fixed_wrap, fixed_truncate)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v229" severity failure;
    x <= (6597069766656.0);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 40, -30, fixed_saturate, fixed_truncate)) = "11111111111111111111111111111111111111111111111111111111111111111111111"
      report "v230" severity failure;
    x <= (5.238689482212067e-10);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 40, -30, fixed_wrap, fixed_round)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v231" severity failure;
    x <= (-1.3969838619232178e-09);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 40, -30)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v232" severity failure;
    x <= (2199023255552.0);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 40, -30, fixed_wrap, fixed_truncate)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v233" severity failure;
    x <= (-1099511627776.0);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 40, -30, fixed_saturate, fixed_truncate)) = "00000000000000000000000000000000000000000000000000000000000000000000000"
      report "v234" severity failure;
    x <= (0.3);
    wait for 1 ns;
    assert to_slv(resize(to_ufixed(x, 1, -5) + C_U5, 1, -5)) = "0101010"
      report "v235" severity failure;
    x <= (0.017452406);
    wait for 1 ns;
    assert to_slv(C_U5 + x) = "00100000"
      report "v236" severity failure;
    x <= (-0.3);
    wait for 1 ns;
    assert to_slv(to_sfixed(x / 2.0, C_S)) = "1111011"
      report "v237" severity failure;
    x <= (0.9);
    wait for 1 ns;
    assert to_slv(to_ufixed(x, 1, -5, guard_bits => 0)) = "0011100"
      report "v238" severity failure;
    x <= (3.0);
    wait for 1 ns;
    assert to_slv(to_ufixed(real(integer(x)) / 8.0, 1, -5)) = "0001100"
      report "v239" severity failure;
    x <= 0.017452406;
    wait for 1 ns;
    assert y = "0000000" report "concurrent" severity failure;
    report "conversions match";
    wait;
  end process;
end architecture sim;
