-- DESCRIPTION: Verilator: numeric_std operators over every operand of small widths
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- One checksum per operator; the expected values are what GHDL and NVC both print
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity t is
end entity t;

architecture sim of t is
  signal done_u, done_s : boolean := false;
begin
  unsigned_ops : block
    signal a : unsigned(2 downto 0);
    signal b : unsigned(1 downto 0);
    signal c : unsigned(4 downto 0);
    signal n : integer := 1;
    signal s : natural := 0;
    signal z : integer := 0;
    signal zero : integer := 0;
  begin
    process
      variable k_b_eq : integer := 0;
      variable k_b_ne : integer := 0;
      variable k_b_lt : integer := 0;
      variable k_b_le : integer := 0;
      variable k_b_gt : integer := 0;
      variable k_b_ge : integer := 0;
      variable k_b_add : integer := 0;
      variable k_b_sub : integer := 0;
      variable k_b_mul : integer := 0;
      variable k_b_div : integer := 0;
      variable k_b_mod : integer := 0;
      variable k_b_rem : integer := 0;
      variable k_b_div_len : integer := 0;
      variable k_b_mod_len : integer := 0;
      variable k_b_rem_len : integer := 0;
      variable k_c_eq : integer := 0;
      variable k_c_ne : integer := 0;
      variable k_c_lt : integer := 0;
      variable k_c_le : integer := 0;
      variable k_c_gt : integer := 0;
      variable k_c_ge : integer := 0;
      variable k_c_add : integer := 0;
      variable k_c_sub : integer := 0;
      variable k_c_mul : integer := 0;
      variable k_c_div : integer := 0;
      variable k_c_mod : integer := 0;
      variable k_c_rem : integer := 0;
      variable k_c_div_len : integer := 0;
      variable k_c_mod_len : integer := 0;
      variable k_c_rem_len : integer := 0;
      variable k_n_eq : integer := 0;
      variable k_n_ne : integer := 0;
      variable k_n_lt : integer := 0;
      variable k_n_le : integer := 0;
      variable k_n_gt : integer := 0;
      variable k_n_ge : integer := 0;
      variable k_rn_eq : integer := 0;
      variable k_rn_ne : integer := 0;
      variable k_rn_lt : integer := 0;
      variable k_rn_le : integer := 0;
      variable k_rn_gt : integer := 0;
      variable k_rn_ge : integer := 0;
      variable k_n_add : integer := 0;
      variable k_n_sub : integer := 0;
      variable k_n_mul : integer := 0;
      variable k_rn_add : integer := 0;
      variable k_rn_sub : integer := 0;
      variable k_rn_mul : integer := 0;
      variable k_n_meq : integer := 0;
      variable k_n_mne : integer := 0;
      variable k_n_mlt : integer := 0;
      variable k_n_mle : integer := 0;
      variable k_n_mgt : integer := 0;
      variable k_n_mge : integer := 0;
      variable k_rn_meq : integer := 0;
      variable k_rn_mne : integer := 0;
      variable k_rn_mlt : integer := 0;
      variable k_rn_mle : integer := 0;
      variable k_rn_mgt : integer := 0;
      variable k_rn_mge : integer := 0;
      variable k_n_minimum : integer := 0;
      variable k_rn_minimum : integer := 0;
      variable k_n_maximum : integer := 0;
      variable k_rn_maximum : integer := 0;
      variable k_n_div : integer := 0;
      variable k_n_mod : integer := 0;
      variable k_n_rem : integer := 0;
      variable k_rn_div : integer := 0;
      variable k_rn_mod : integer := 0;
      variable k_rn_rem : integer := 0;
      variable k_shift_left : integer := 0;
      variable k_shift_right : integer := 0;
      variable k_rotate_left : integer := 0;
      variable k_rotate_right : integer := 0;
      variable k_sll : integer := 0;
      variable k_srl : integer := 0;
      variable k_rol : integer := 0;
      variable k_ror : integer := 0;
      variable k_resize1 : integer := 0;
      variable k_resize2 : integer := 0;
      variable k_resize4 : integer := 0;
      variable k_resize5 : integer := 0;
      variable k_resize8 : integer := 0;
    begin
      for i in zero + (0) to 7 loop
      for j in zero + (0) to 3 loop
      a <= to_unsigned(i, 3);
      b <= to_unsigned(j, 2);
      wait for 1 ns;
      k_b_eq := (k_b_eq * 31 + boolean'pos(a = b) + 77) rem 1000003;
      k_b_ne := (k_b_ne * 31 + boolean'pos(a /= b) + 77) rem 1000003;
      k_b_lt := (k_b_lt * 31 + boolean'pos(a < b) + 77) rem 1000003;
      k_b_le := (k_b_le * 31 + boolean'pos(a <= b) + 77) rem 1000003;
      k_b_gt := (k_b_gt * 31 + boolean'pos(a > b) + 77) rem 1000003;
      k_b_ge := (k_b_ge * 31 + boolean'pos(a >= b) + 77) rem 1000003;
      k_b_add := (k_b_add * 31 + to_integer(a + b) + 77) rem 1000003;
      k_b_sub := (k_b_sub * 31 + to_integer(a - b) + 77) rem 1000003;
      k_b_mul := (k_b_mul * 31 + to_integer(a * b) + 77) rem 1000003;
      end loop;
      end loop;
      for i in zero + (0) to 7 loop
      for j in zero + (0) to 3 loop
      if j /= 0 then
      a <= to_unsigned(i, 3);
      b <= to_unsigned(j, 2);
      wait for 1 ns;
      k_b_div := (k_b_div * 31 + to_integer(a / b) + 77) rem 1000003;
      k_b_mod := (k_b_mod * 31 + to_integer(a mod b) + 77) rem 1000003;
      k_b_rem := (k_b_rem * 31 + to_integer(a rem b) + 77) rem 1000003;
      k_b_div_len := (k_b_div_len * 31 + to_integer((a / b) & "1") + 77) rem 1000003;
      k_b_mod_len := (k_b_mod_len * 31 + to_integer((a mod b) & "1") + 77) rem 1000003;
      k_b_rem_len := (k_b_rem_len * 31 + to_integer((a rem b) & "1") + 77) rem 1000003;
      end if;
      end loop;
      end loop;
      for i in zero + (0) to 7 loop
      for j in zero + (0) to 31 loop
      a <= to_unsigned(i, 3);
      c <= to_unsigned(j, 5);
      wait for 1 ns;
      k_c_eq := (k_c_eq * 31 + boolean'pos(a = c) + 77) rem 1000003;
      k_c_ne := (k_c_ne * 31 + boolean'pos(a /= c) + 77) rem 1000003;
      k_c_lt := (k_c_lt * 31 + boolean'pos(a < c) + 77) rem 1000003;
      k_c_le := (k_c_le * 31 + boolean'pos(a <= c) + 77) rem 1000003;
      k_c_gt := (k_c_gt * 31 + boolean'pos(a > c) + 77) rem 1000003;
      k_c_ge := (k_c_ge * 31 + boolean'pos(a >= c) + 77) rem 1000003;
      k_c_add := (k_c_add * 31 + to_integer(a + c) + 77) rem 1000003;
      k_c_sub := (k_c_sub * 31 + to_integer(a - c) + 77) rem 1000003;
      k_c_mul := (k_c_mul * 31 + to_integer(a * c) + 77) rem 1000003;
      end loop;
      end loop;
      for i in zero + (0) to 7 loop
      for j in zero + (0) to 31 loop
      if j /= 0 then
      a <= to_unsigned(i, 3);
      c <= to_unsigned(j, 5);
      wait for 1 ns;
      k_c_div := (k_c_div * 31 + to_integer(a / c) + 77) rem 1000003;
      k_c_mod := (k_c_mod * 31 + to_integer(a mod c) + 77) rem 1000003;
      k_c_rem := (k_c_rem * 31 + to_integer(a rem c) + 77) rem 1000003;
      k_c_div_len := (k_c_div_len * 31 + to_integer((a / c) & "1") + 77) rem 1000003;
      k_c_mod_len := (k_c_mod_len * 31 + to_integer((a mod c) & "1") + 77) rem 1000003;
      k_c_rem_len := (k_c_rem_len * 31 + to_integer((a rem c) & "1") + 77) rem 1000003;
      end if;
      end loop;
      end loop;
      for i in zero + (0) to 7 loop
      for j in zero + (0) to 40 loop
      a <= to_unsigned(i, 3);
      n <= j;
      wait for 1 ns;
      k_n_eq := (k_n_eq * 31 + boolean'pos(a = n) + 77) rem 1000003;
      k_n_ne := (k_n_ne * 31 + boolean'pos(a /= n) + 77) rem 1000003;
      k_n_lt := (k_n_lt * 31 + boolean'pos(a < n) + 77) rem 1000003;
      k_n_le := (k_n_le * 31 + boolean'pos(a <= n) + 77) rem 1000003;
      k_n_gt := (k_n_gt * 31 + boolean'pos(a > n) + 77) rem 1000003;
      k_n_ge := (k_n_ge * 31 + boolean'pos(a >= n) + 77) rem 1000003;
      k_rn_eq := (k_rn_eq * 31 + boolean'pos(n = a) + 77) rem 1000003;
      k_rn_ne := (k_rn_ne * 31 + boolean'pos(n /= a) + 77) rem 1000003;
      k_rn_lt := (k_rn_lt * 31 + boolean'pos(n < a) + 77) rem 1000003;
      k_rn_le := (k_rn_le * 31 + boolean'pos(n <= a) + 77) rem 1000003;
      k_rn_gt := (k_rn_gt * 31 + boolean'pos(n > a) + 77) rem 1000003;
      k_rn_ge := (k_rn_ge * 31 + boolean'pos(n >= a) + 77) rem 1000003;
      k_n_add := (k_n_add * 31 + to_integer(a + n) + 77) rem 1000003;
      k_n_sub := (k_n_sub * 31 + to_integer(a - n) + 77) rem 1000003;
      k_n_mul := (k_n_mul * 31 + to_integer(a * n) + 77) rem 1000003;
      k_rn_add := (k_rn_add * 31 + to_integer(n + a) + 77) rem 1000003;
      k_rn_sub := (k_rn_sub * 31 + to_integer(n - a) + 77) rem 1000003;
      k_rn_mul := (k_rn_mul * 31 + to_integer(n * a) + 77) rem 1000003;
      k_n_meq := (k_n_meq * 31 + boolean'pos((a ?= n) = '1') + 77) rem 1000003;
      k_n_mne := (k_n_mne * 31 + boolean'pos((a ?/= n) = '1') + 77) rem 1000003;
      k_n_mlt := (k_n_mlt * 31 + boolean'pos((a ?< n) = '1') + 77) rem 1000003;
      k_n_mle := (k_n_mle * 31 + boolean'pos((a ?<= n) = '1') + 77) rem 1000003;
      k_n_mgt := (k_n_mgt * 31 + boolean'pos((a ?> n) = '1') + 77) rem 1000003;
      k_n_mge := (k_n_mge * 31 + boolean'pos((a ?>= n) = '1') + 77) rem 1000003;
      k_rn_meq := (k_rn_meq * 31 + boolean'pos((n ?= a) = '1') + 77) rem 1000003;
      k_rn_mne := (k_rn_mne * 31 + boolean'pos((n ?/= a) = '1') + 77) rem 1000003;
      k_rn_mlt := (k_rn_mlt * 31 + boolean'pos((n ?< a) = '1') + 77) rem 1000003;
      k_rn_mle := (k_rn_mle * 31 + boolean'pos((n ?<= a) = '1') + 77) rem 1000003;
      k_rn_mgt := (k_rn_mgt * 31 + boolean'pos((n ?> a) = '1') + 77) rem 1000003;
      k_rn_mge := (k_rn_mge * 31 + boolean'pos((n ?>= a) = '1') + 77) rem 1000003;
      k_n_minimum := (k_n_minimum * 31 + to_integer(minimum(a, n)) + 77) rem 1000003;
      k_rn_minimum := (k_rn_minimum * 31 + to_integer(minimum(n, a)) + 77) rem 1000003;
      k_n_maximum := (k_n_maximum * 31 + to_integer(maximum(a, n)) + 77) rem 1000003;
      k_rn_maximum := (k_rn_maximum * 31 + to_integer(maximum(n, a)) + 77) rem 1000003;
      end loop;
      end loop;
      for i in zero + (0) to 7 loop
      for j in zero + (0) to 40 loop
      if j /= 0 then
      a <= to_unsigned(i, 3);
      n <= j;
      wait for 1 ns;
      k_n_div := (k_n_div * 31 + to_integer(a / n) + 77) rem 1000003;
      k_n_mod := (k_n_mod * 31 + to_integer(a mod n) + 77) rem 1000003;
      k_n_rem := (k_n_rem * 31 + to_integer(a rem n) + 77) rem 1000003;
      end if;
      end loop;
      end loop;
      for i in zero + (0) to 7 loop
      for j in zero + (0) to 40 loop
      if i /= 0 then
      a <= to_unsigned(i, 3);
      n <= j;
      wait for 1 ns;
      k_rn_div := (k_rn_div * 31 + to_integer(n / a) + 77) rem 1000003;
      k_rn_mod := (k_rn_mod * 31 + to_integer(n mod a) + 77) rem 1000003;
      end if;
      end loop;
      end loop;
      for i in zero + (0) to 7 loop
      for j in zero + (0) to 7 loop
      if i /= 0 then
      a <= to_unsigned(i, 3);
      n <= j;
      wait for 1 ns;
      k_rn_rem := (k_rn_rem * 31 + to_integer(n rem a) + 77) rem 1000003;
      end if;
      end loop;
      end loop;
      for i in zero + (0) to 31 loop
      for j in zero + (0) to 6 loop
      c <= to_unsigned(i, 5);
      s <= j;
      z <= j - 3;
      wait for 1 ns;
      k_shift_left := (k_shift_left * 31 + to_integer(shift_left(c, s)) + 77) rem 1000003;
      k_shift_right := (k_shift_right * 31 + to_integer(shift_right(c, s)) + 77) rem 1000003;
      k_rotate_left := (k_rotate_left * 31 + to_integer(rotate_left(c, s)) + 77) rem 1000003;
      k_rotate_right := (k_rotate_right * 31 + to_integer(rotate_right(c, s)) + 77) rem 1000003;
      k_sll := (k_sll * 31 + to_integer(c sll z) + 77) rem 1000003;
      k_srl := (k_srl * 31 + to_integer(c srl z) + 77) rem 1000003;
      k_rol := (k_rol * 31 + to_integer(c rol z) + 77) rem 1000003;
      k_ror := (k_ror * 31 + to_integer(c ror z) + 77) rem 1000003;
      k_resize1 := (k_resize1 * 31 + to_integer(resize(c, 1)) + 77) rem 1000003;
      k_resize2 := (k_resize2 * 31 + to_integer(resize(c, 2)) + 77) rem 1000003;
      k_resize4 := (k_resize4 * 31 + to_integer(resize(c, 4)) + 77) rem 1000003;
      k_resize5 := (k_resize5 * 31 + to_integer(resize(c, 5)) + 77) rem 1000003;
      k_resize8 := (k_resize8 * 31 + to_integer(resize(c, 8)) + 77) rem 1000003;
      end loop;
      end loop;
      assert k_b_eq = 964900 report "unsigned b_eq " & integer'image(k_b_eq) severity failure;
      assert k_b_ne = 155325 report "unsigned b_ne " & integer'image(k_b_ne) severity failure;
      assert k_b_lt = 965954 report "unsigned b_lt " & integer'image(k_b_lt) severity failure;
      assert k_b_le = 148545 report "unsigned b_le " & integer'image(k_b_le) severity failure;
      assert k_b_gt = 971680 report "unsigned b_gt " & integer'image(k_b_gt) severity failure;
      assert k_b_ge = 154271 report "unsigned b_ge " & integer'image(k_b_ge) severity failure;
      assert k_b_add = 139062 report "unsigned b_add " & integer'image(k_b_add) severity failure;
      assert k_b_sub = 393431 report "unsigned b_sub " & integer'image(k_b_sub) severity failure;
      assert k_b_mul = 89951 report "unsigned b_mul " & integer'image(k_b_mul) severity failure;
      assert k_b_div = 565429 report "unsigned b_div " & integer'image(k_b_div) severity failure;
      assert k_b_mod = 785866 report "unsigned b_mod " & integer'image(k_b_mod) severity failure;
      assert k_b_rem = 785866 report "unsigned b_rem " & integer'image(k_b_rem) severity failure;
      assert k_b_div_len = 193491 report "unsigned b_div_len " & integer'image(k_b_div_len) severity failure;
      assert k_b_mod_len = 634365 report "unsigned b_mod_len " & integer'image(k_b_mod_len) severity failure;
      assert k_b_rem_len = 634365 report "unsigned b_rem_len " & integer'image(k_b_rem_len) severity failure;
      assert k_c_eq = 336454 report "unsigned c_eq " & integer'image(k_c_eq) severity failure;
      assert k_c_ne = 917966 report "unsigned c_ne " & integer'image(k_c_ne) severity failure;
      assert k_c_lt = 983776 report "unsigned c_lt " & integer'image(k_c_lt) severity failure;
      assert k_c_le = 793841 report "unsigned c_le " & integer'image(k_c_le) severity failure;
      assert k_c_gt = 460579 report "unsigned c_gt " & integer'image(k_c_gt) severity failure;
      assert k_c_ge = 270644 report "unsigned c_ge " & integer'image(k_c_ge) severity failure;
      assert k_c_add = 808838 report "unsigned c_add " & integer'image(k_c_add) severity failure;
      assert k_c_sub = 20019 report "unsigned c_sub " & integer'image(k_c_sub) severity failure;
      assert k_c_mul = 503155 report "unsigned c_mul " & integer'image(k_c_mul) severity failure;
      assert k_c_div = 526239 report "unsigned c_div " & integer'image(k_c_div) severity failure;
      assert k_c_mod = 679353 report "unsigned c_mod " & integer'image(k_c_mod) severity failure;
      assert k_c_rem = 679353 report "unsigned c_rem " & integer'image(k_c_rem) severity failure;
      assert k_c_div_len = 36951 report "unsigned c_div_len " & integer'image(k_c_div_len) severity failure;
      assert k_c_mod_len = 343179 report "unsigned c_mod_len " & integer'image(k_c_mod_len) severity failure;
      assert k_c_rem_len = 343179 report "unsigned c_rem_len " & integer'image(k_c_rem_len) severity failure;
      assert k_n_eq = 925807 report "unsigned n_eq " & integer'image(k_n_eq) severity failure;
      assert k_n_ne = 606274 report "unsigned n_ne " & integer'image(k_n_ne) severity failure;
      assert k_n_lt = 598877 report "unsigned n_lt " & integer'image(k_n_lt) severity failure;
      assert k_n_le = 144229 report "unsigned n_le " & integer'image(k_n_le) severity failure;
      assert k_n_gt = 387849 report "unsigned n_gt " & integer'image(k_n_gt) severity failure;
      assert k_n_ge = 933204 report "unsigned n_ge " & integer'image(k_n_ge) severity failure;
      assert k_rn_eq = 925807 report "unsigned rn_eq " & integer'image(k_rn_eq) severity failure;
      assert k_rn_ne = 606274 report "unsigned rn_ne " & integer'image(k_rn_ne) severity failure;
      assert k_rn_lt = 387849 report "unsigned rn_lt " & integer'image(k_rn_lt) severity failure;
      assert k_rn_le = 933204 report "unsigned rn_le " & integer'image(k_rn_le) severity failure;
      assert k_rn_gt = 598877 report "unsigned rn_gt " & integer'image(k_rn_gt) severity failure;
      assert k_rn_ge = 144229 report "unsigned rn_ge " & integer'image(k_rn_ge) severity failure;
      assert k_n_add = 737907 report "unsigned n_add " & integer'image(k_n_add) severity failure;
      assert k_n_sub = 769161 report "unsigned n_sub " & integer'image(k_n_sub) severity failure;
      assert k_n_mul = 158978 report "unsigned n_mul " & integer'image(k_n_mul) severity failure;
      assert k_rn_add = 737907 report "unsigned rn_add " & integer'image(k_rn_add) severity failure;
      assert k_rn_sub = 895269 report "unsigned rn_sub " & integer'image(k_rn_sub) severity failure;
      assert k_rn_mul = 158978 report "unsigned rn_mul " & integer'image(k_rn_mul) severity failure;
      assert k_n_meq = 288686 report "unsigned n_meq " & integer'image(k_n_meq) severity failure;
      assert k_n_mne = 243392 report "unsigned n_mne " & integer'image(k_n_mne) severity failure;
      assert k_n_mlt = 717553 report "unsigned n_mlt " & integer'image(k_n_mlt) severity failure;
      assert k_n_mle = 625787 report "unsigned n_mle " & integer'image(k_n_mle) severity failure;
      assert k_n_mgt = 906294 report "unsigned n_mgt " & integer'image(k_n_mgt) severity failure;
      assert k_n_mge = 814528 report "unsigned n_mge " & integer'image(k_n_mge) severity failure;
      assert k_rn_meq = 288686 report "unsigned rn_meq " & integer'image(k_rn_meq) severity failure;
      assert k_rn_mne = 243392 report "unsigned rn_mne " & integer'image(k_rn_mne) severity failure;
      assert k_rn_mlt = 906294 report "unsigned rn_mlt " & integer'image(k_rn_mlt) severity failure;
      assert k_rn_mle = 814528 report "unsigned rn_mle " & integer'image(k_rn_mle) severity failure;
      assert k_rn_mgt = 717553 report "unsigned rn_mgt " & integer'image(k_rn_mgt) severity failure;
      assert k_rn_mge = 625787 report "unsigned rn_mge " & integer'image(k_rn_mge) severity failure;
      assert k_n_minimum = 97606 report "unsigned n_minimum " & integer'image(k_n_minimum) severity failure;
      assert k_rn_minimum = 97606 report "unsigned rn_minimum " & integer'image(k_rn_minimum) severity failure;
      assert k_n_maximum = 304230 report "unsigned n_maximum " & integer'image(k_n_maximum) severity failure;
      assert k_rn_maximum = 304230 report "unsigned rn_maximum " & integer'image(k_rn_maximum) severity failure;
      assert k_n_div = 662575 report "unsigned n_div " & integer'image(k_n_div) severity failure;
      assert k_n_mod = 593865 report "unsigned n_mod " & integer'image(k_n_mod) severity failure;
      assert k_n_rem = 593865 report "unsigned n_rem " & integer'image(k_n_rem) severity failure;
      assert k_rn_div = 98824 report "unsigned rn_div " & integer'image(k_rn_div) severity failure;
      assert k_rn_mod = 225140 report "unsigned rn_mod " & integer'image(k_rn_mod) severity failure;
      assert k_rn_rem = 847224 report "unsigned rn_rem " & integer'image(k_rn_rem) severity failure;
      assert k_shift_left = 845656 report "unsigned shift_left " & integer'image(k_shift_left) severity failure;
      assert k_shift_right = 246244 report "unsigned shift_right " & integer'image(k_shift_right) severity failure;
      assert k_rotate_left = 803752 report "unsigned rotate_left " & integer'image(k_rotate_left) severity failure;
      assert k_rotate_right = 325562 report "unsigned rotate_right " & integer'image(k_rotate_right) severity failure;
      assert k_sll = 222192 report "unsigned sll " & integer'image(k_sll) severity failure;
      assert k_srl = 924203 report "unsigned srl " & integer'image(k_srl) severity failure;
      assert k_rol = 879382 report "unsigned rol " & integer'image(k_rol) severity failure;
      assert k_ror = 370827 report "unsigned ror " & integer'image(k_ror) severity failure;
      assert k_resize1 = 225118 report "unsigned resize1 " & integer'image(k_resize1) severity failure;
      assert k_resize2 = 313479 report "unsigned resize2 " & integer'image(k_resize2) severity failure;
      assert k_resize4 = 81269 report "unsigned resize4 " & integer'image(k_resize4) severity failure;
      assert k_resize5 = 92768 report "unsigned resize5 " & integer'image(k_resize5) severity failure;
      assert k_resize8 = 92768 report "unsigned resize8 " & integer'image(k_resize8) severity failure;
      done_u <= true;
      wait;
    end process;
  end block;

  signed_ops : block
    signal a : signed(2 downto 0);
    signal b : signed(1 downto 0);
    signal c : signed(4 downto 0);
    signal n : integer := 1;
    signal s : natural := 0;
    signal z : integer := 0;
    signal zero : integer := 0;
  begin
    process
      variable k_b_eq : integer := 0;
      variable k_b_ne : integer := 0;
      variable k_b_lt : integer := 0;
      variable k_b_le : integer := 0;
      variable k_b_gt : integer := 0;
      variable k_b_ge : integer := 0;
      variable k_b_add : integer := 0;
      variable k_b_sub : integer := 0;
      variable k_b_mul : integer := 0;
      variable k_b_div : integer := 0;
      variable k_b_mod : integer := 0;
      variable k_b_rem : integer := 0;
      variable k_b_div_len : integer := 0;
      variable k_b_mod_len : integer := 0;
      variable k_b_rem_len : integer := 0;
      variable k_c_eq : integer := 0;
      variable k_c_ne : integer := 0;
      variable k_c_lt : integer := 0;
      variable k_c_le : integer := 0;
      variable k_c_gt : integer := 0;
      variable k_c_ge : integer := 0;
      variable k_c_add : integer := 0;
      variable k_c_sub : integer := 0;
      variable k_c_mul : integer := 0;
      variable k_c_div : integer := 0;
      variable k_c_mod : integer := 0;
      variable k_c_rem : integer := 0;
      variable k_c_div_len : integer := 0;
      variable k_c_mod_len : integer := 0;
      variable k_c_rem_len : integer := 0;
      variable k_n_eq : integer := 0;
      variable k_n_ne : integer := 0;
      variable k_n_lt : integer := 0;
      variable k_n_le : integer := 0;
      variable k_n_gt : integer := 0;
      variable k_n_ge : integer := 0;
      variable k_rn_eq : integer := 0;
      variable k_rn_ne : integer := 0;
      variable k_rn_lt : integer := 0;
      variable k_rn_le : integer := 0;
      variable k_rn_gt : integer := 0;
      variable k_rn_ge : integer := 0;
      variable k_n_add : integer := 0;
      variable k_n_sub : integer := 0;
      variable k_n_mul : integer := 0;
      variable k_rn_add : integer := 0;
      variable k_rn_sub : integer := 0;
      variable k_rn_mul : integer := 0;
      variable k_n_meq : integer := 0;
      variable k_n_mne : integer := 0;
      variable k_n_mlt : integer := 0;
      variable k_n_mle : integer := 0;
      variable k_n_mgt : integer := 0;
      variable k_n_mge : integer := 0;
      variable k_rn_meq : integer := 0;
      variable k_rn_mne : integer := 0;
      variable k_rn_mlt : integer := 0;
      variable k_rn_mle : integer := 0;
      variable k_rn_mgt : integer := 0;
      variable k_rn_mge : integer := 0;
      variable k_n_minimum : integer := 0;
      variable k_rn_minimum : integer := 0;
      variable k_n_maximum : integer := 0;
      variable k_rn_maximum : integer := 0;
      variable k_n_div : integer := 0;
      variable k_n_mod : integer := 0;
      variable k_n_rem : integer := 0;
      variable k_rn_div : integer := 0;
      variable k_rn_mod : integer := 0;
      variable k_rn_rem : integer := 0;
      variable k_shift_left : integer := 0;
      variable k_shift_right : integer := 0;
      variable k_rotate_left : integer := 0;
      variable k_rotate_right : integer := 0;
      variable k_sll : integer := 0;
      variable k_srl : integer := 0;
      variable k_rol : integer := 0;
      variable k_ror : integer := 0;
      variable k_resize1 : integer := 0;
      variable k_resize2 : integer := 0;
      variable k_resize4 : integer := 0;
      variable k_resize5 : integer := 0;
      variable k_resize8 : integer := 0;
    begin
      for i in zero + (-4) to 3 loop
      for j in zero + (-2) to 1 loop
      a <= to_signed(i, 3);
      b <= to_signed(j, 2);
      wait for 1 ns;
      k_b_eq := (k_b_eq * 31 + boolean'pos(a = b) + 77) rem 1000003;
      k_b_ne := (k_b_ne * 31 + boolean'pos(a /= b) + 77) rem 1000003;
      k_b_lt := (k_b_lt * 31 + boolean'pos(a < b) + 77) rem 1000003;
      k_b_le := (k_b_le * 31 + boolean'pos(a <= b) + 77) rem 1000003;
      k_b_gt := (k_b_gt * 31 + boolean'pos(a > b) + 77) rem 1000003;
      k_b_ge := (k_b_ge * 31 + boolean'pos(a >= b) + 77) rem 1000003;
      k_b_add := (k_b_add * 31 + to_integer(a + b) + 77) rem 1000003;
      k_b_sub := (k_b_sub * 31 + to_integer(a - b) + 77) rem 1000003;
      k_b_mul := (k_b_mul * 31 + to_integer(a * b) + 77) rem 1000003;
      end loop;
      end loop;
      for i in zero + (-4) to 3 loop
      for j in zero + (-2) to 1 loop
      if j /= 0 then
      a <= to_signed(i, 3);
      b <= to_signed(j, 2);
      wait for 1 ns;
      k_b_div := (k_b_div * 31 + to_integer(a / b) + 77) rem 1000003;
      k_b_mod := (k_b_mod * 31 + to_integer(a mod b) + 77) rem 1000003;
      k_b_rem := (k_b_rem * 31 + to_integer(a rem b) + 77) rem 1000003;
      k_b_div_len := (k_b_div_len * 31 + to_integer((a / b) & "1") + 77) rem 1000003;
      k_b_mod_len := (k_b_mod_len * 31 + to_integer((a mod b) & "1") + 77) rem 1000003;
      k_b_rem_len := (k_b_rem_len * 31 + to_integer((a rem b) & "1") + 77) rem 1000003;
      end if;
      end loop;
      end loop;
      for i in zero + (-4) to 3 loop
      for j in zero + (-16) to 15 loop
      a <= to_signed(i, 3);
      c <= to_signed(j, 5);
      wait for 1 ns;
      k_c_eq := (k_c_eq * 31 + boolean'pos(a = c) + 77) rem 1000003;
      k_c_ne := (k_c_ne * 31 + boolean'pos(a /= c) + 77) rem 1000003;
      k_c_lt := (k_c_lt * 31 + boolean'pos(a < c) + 77) rem 1000003;
      k_c_le := (k_c_le * 31 + boolean'pos(a <= c) + 77) rem 1000003;
      k_c_gt := (k_c_gt * 31 + boolean'pos(a > c) + 77) rem 1000003;
      k_c_ge := (k_c_ge * 31 + boolean'pos(a >= c) + 77) rem 1000003;
      k_c_add := (k_c_add * 31 + to_integer(a + c) + 77) rem 1000003;
      k_c_sub := (k_c_sub * 31 + to_integer(a - c) + 77) rem 1000003;
      k_c_mul := (k_c_mul * 31 + to_integer(a * c) + 77) rem 1000003;
      end loop;
      end loop;
      for i in zero + (-4) to 3 loop
      for j in zero + (-16) to 15 loop
      if j /= 0 then
      a <= to_signed(i, 3);
      c <= to_signed(j, 5);
      wait for 1 ns;
      k_c_div := (k_c_div * 31 + to_integer(a / c) + 77) rem 1000003;
      k_c_mod := (k_c_mod * 31 + to_integer(a mod c) + 77) rem 1000003;
      k_c_rem := (k_c_rem * 31 + to_integer(a rem c) + 77) rem 1000003;
      k_c_div_len := (k_c_div_len * 31 + to_integer((a / c) & "1") + 77) rem 1000003;
      k_c_mod_len := (k_c_mod_len * 31 + to_integer((a mod c) & "1") + 77) rem 1000003;
      k_c_rem_len := (k_c_rem_len * 31 + to_integer((a rem c) & "1") + 77) rem 1000003;
      end if;
      end loop;
      end loop;
      for i in zero + (-4) to 3 loop
      for j in zero + (-20) to 20 loop
      a <= to_signed(i, 3);
      n <= j;
      wait for 1 ns;
      k_n_eq := (k_n_eq * 31 + boolean'pos(a = n) + 77) rem 1000003;
      k_n_ne := (k_n_ne * 31 + boolean'pos(a /= n) + 77) rem 1000003;
      k_n_lt := (k_n_lt * 31 + boolean'pos(a < n) + 77) rem 1000003;
      k_n_le := (k_n_le * 31 + boolean'pos(a <= n) + 77) rem 1000003;
      k_n_gt := (k_n_gt * 31 + boolean'pos(a > n) + 77) rem 1000003;
      k_n_ge := (k_n_ge * 31 + boolean'pos(a >= n) + 77) rem 1000003;
      k_rn_eq := (k_rn_eq * 31 + boolean'pos(n = a) + 77) rem 1000003;
      k_rn_ne := (k_rn_ne * 31 + boolean'pos(n /= a) + 77) rem 1000003;
      k_rn_lt := (k_rn_lt * 31 + boolean'pos(n < a) + 77) rem 1000003;
      k_rn_le := (k_rn_le * 31 + boolean'pos(n <= a) + 77) rem 1000003;
      k_rn_gt := (k_rn_gt * 31 + boolean'pos(n > a) + 77) rem 1000003;
      k_rn_ge := (k_rn_ge * 31 + boolean'pos(n >= a) + 77) rem 1000003;
      k_n_add := (k_n_add * 31 + to_integer(a + n) + 77) rem 1000003;
      k_n_sub := (k_n_sub * 31 + to_integer(a - n) + 77) rem 1000003;
      k_n_mul := (k_n_mul * 31 + to_integer(a * n) + 77) rem 1000003;
      k_rn_add := (k_rn_add * 31 + to_integer(n + a) + 77) rem 1000003;
      k_rn_sub := (k_rn_sub * 31 + to_integer(n - a) + 77) rem 1000003;
      k_rn_mul := (k_rn_mul * 31 + to_integer(n * a) + 77) rem 1000003;
      k_n_meq := (k_n_meq * 31 + boolean'pos((a ?= n) = '1') + 77) rem 1000003;
      k_n_mne := (k_n_mne * 31 + boolean'pos((a ?/= n) = '1') + 77) rem 1000003;
      k_n_mlt := (k_n_mlt * 31 + boolean'pos((a ?< n) = '1') + 77) rem 1000003;
      k_n_mle := (k_n_mle * 31 + boolean'pos((a ?<= n) = '1') + 77) rem 1000003;
      k_n_mgt := (k_n_mgt * 31 + boolean'pos((a ?> n) = '1') + 77) rem 1000003;
      k_n_mge := (k_n_mge * 31 + boolean'pos((a ?>= n) = '1') + 77) rem 1000003;
      k_rn_meq := (k_rn_meq * 31 + boolean'pos((n ?= a) = '1') + 77) rem 1000003;
      k_rn_mne := (k_rn_mne * 31 + boolean'pos((n ?/= a) = '1') + 77) rem 1000003;
      k_rn_mlt := (k_rn_mlt * 31 + boolean'pos((n ?< a) = '1') + 77) rem 1000003;
      k_rn_mle := (k_rn_mle * 31 + boolean'pos((n ?<= a) = '1') + 77) rem 1000003;
      k_rn_mgt := (k_rn_mgt * 31 + boolean'pos((n ?> a) = '1') + 77) rem 1000003;
      k_rn_mge := (k_rn_mge * 31 + boolean'pos((n ?>= a) = '1') + 77) rem 1000003;
      k_n_minimum := (k_n_minimum * 31 + to_integer(minimum(a, n)) + 77) rem 1000003;
      k_rn_minimum := (k_rn_minimum * 31 + to_integer(minimum(n, a)) + 77) rem 1000003;
      k_n_maximum := (k_n_maximum * 31 + to_integer(maximum(a, n)) + 77) rem 1000003;
      k_rn_maximum := (k_rn_maximum * 31 + to_integer(maximum(n, a)) + 77) rem 1000003;
      end loop;
      end loop;
      for i in zero + (-4) to 3 loop
      for j in zero + (-20) to 20 loop
      if j /= 0 then
      a <= to_signed(i, 3);
      n <= j;
      wait for 1 ns;
      k_n_div := (k_n_div * 31 + to_integer(a / n) + 77) rem 1000003;
      k_n_mod := (k_n_mod * 31 + to_integer(a mod n) + 77) rem 1000003;
      k_n_rem := (k_n_rem * 31 + to_integer(a rem n) + 77) rem 1000003;
      end if;
      end loop;
      end loop;
      for i in zero + (-4) to 3 loop
      for j in zero + (-20) to 20 loop
      if i /= 0 then
      a <= to_signed(i, 3);
      n <= j;
      wait for 1 ns;
      k_rn_div := (k_rn_div * 31 + to_integer(n / a) + 77) rem 1000003;
      k_rn_mod := (k_rn_mod * 31 + to_integer(n mod a) + 77) rem 1000003;
      end if;
      end loop;
      end loop;
      for i in zero + (-4) to 3 loop
      for j in zero + (-20) to 20 loop
      if i /= 0 then
      a <= to_signed(i, 3);
      n <= j;
      wait for 1 ns;
      k_rn_rem := (k_rn_rem * 31 + to_integer(n rem a) + 77) rem 1000003;
      end if;
      end loop;
      end loop;
      for i in zero + (-16) to 15 loop
      for j in zero + (0) to 6 loop
      c <= to_signed(i, 5);
      s <= j;
      z <= j - 3;
      wait for 1 ns;
      k_shift_left := (k_shift_left * 31 + to_integer(shift_left(c, s)) + 77) rem 1000003;
      k_shift_right := (k_shift_right * 31 + to_integer(shift_right(c, s)) + 77) rem 1000003;
      k_rotate_left := (k_rotate_left * 31 + to_integer(rotate_left(c, s)) + 77) rem 1000003;
      k_rotate_right := (k_rotate_right * 31 + to_integer(rotate_right(c, s)) + 77) rem 1000003;
      k_sll := (k_sll * 31 + to_integer(c sll z) + 77) rem 1000003;
      k_srl := (k_srl * 31 + to_integer(c srl z) + 77) rem 1000003;
      k_rol := (k_rol * 31 + to_integer(c rol z) + 77) rem 1000003;
      k_ror := (k_ror * 31 + to_integer(c ror z) + 77) rem 1000003;
      k_resize1 := (k_resize1 * 31 + to_integer(resize(c, 1)) + 77) rem 1000003;
      k_resize2 := (k_resize2 * 31 + to_integer(resize(c, 2)) + 77) rem 1000003;
      k_resize4 := (k_resize4 * 31 + to_integer(resize(c, 4)) + 77) rem 1000003;
      k_resize5 := (k_resize5 * 31 + to_integer(resize(c, 5)) + 77) rem 1000003;
      k_resize8 := (k_resize8 * 31 + to_integer(resize(c, 8)) + 77) rem 1000003;
      end loop;
      end loop;
      assert k_b_eq = 372793 report "signed b_eq " & integer'image(k_b_eq) severity failure;
      assert k_b_ne = 747432 report "signed b_ne " & integer'image(k_b_ne) severity failure;
      assert k_b_lt = 427851 report "signed b_lt " & integer'image(k_b_lt) severity failure;
      assert k_b_le = 18338 report "signed b_le " & integer'image(k_b_le) severity failure;
      assert k_b_gt = 101884 report "signed b_gt " & integer'image(k_b_gt) severity failure;
      assert k_b_ge = 692374 report "signed b_ge " & integer'image(k_b_ge) severity failure;
      assert k_b_add = 900514 report "signed b_add " & integer'image(k_b_add) severity failure;
      assert k_b_sub = 688400 report "signed b_sub " & integer'image(k_b_sub) severity failure;
      assert k_b_mul = 830095 report "signed b_mul " & integer'image(k_b_mul) severity failure;
      assert k_b_div = 664581 report "signed b_div " & integer'image(k_b_div) severity failure;
      assert k_b_mod = 321848 report "signed b_mod " & integer'image(k_b_mod) severity failure;
      assert k_b_rem = 281321 report "signed b_rem " & integer'image(k_b_rem) severity failure;
      assert k_b_div_len = 391795 report "signed b_div_len " & integer'image(k_b_div_len) severity failure;
      assert k_b_mod_len = 706332 report "signed b_mod_len " & integer'image(k_b_mod_len) severity failure;
      assert k_b_rem_len = 625278 report "signed b_rem_len " & integer'image(k_b_rem_len) severity failure;
      assert k_c_eq = 366873 report "signed c_eq " & integer'image(k_c_eq) severity failure;
      assert k_c_ne = 887547 report "signed c_ne " & integer'image(k_c_ne) severity failure;
      assert k_c_lt = 218121 report "signed c_lt " & integer'image(k_c_lt) severity failure;
      assert k_c_le = 58605 report "signed c_le " & integer'image(k_c_le) severity failure;
      assert k_c_gt = 195812 report "signed c_gt " & integer'image(k_c_gt) severity failure;
      assert k_c_ge = 36296 report "signed c_ge " & integer'image(k_c_ge) severity failure;
      assert k_c_add = 870011 report "signed c_add " & integer'image(k_c_add) severity failure;
      assert k_c_sub = 147131 report "signed c_sub " & integer'image(k_c_sub) severity failure;
      assert k_c_mul = 445044 report "signed c_mul " & integer'image(k_c_mul) severity failure;
      assert k_c_div = 439340 report "signed c_div " & integer'image(k_c_div) severity failure;
      assert k_c_mod = 180018 report "signed c_mod " & integer'image(k_c_mod) severity failure;
      assert k_c_rem = 759950 report "signed c_rem " & integer'image(k_c_rem) severity failure;
      assert k_c_div_len = 863156 report "signed c_div_len " & integer'image(k_c_div_len) severity failure;
      assert k_c_mod_len = 344512 report "signed c_mod_len " & integer'image(k_c_mod_len) severity failure;
      assert k_c_rem_len = 504373 report "signed c_rem_len " & integer'image(k_c_rem_len) severity failure;
      assert k_n_eq = 490444 report "signed n_eq " & integer'image(k_n_eq) severity failure;
      assert k_n_ne = 41634 report "signed n_ne " & integer'image(k_n_ne) severity failure;
      assert k_n_lt = 284364 report "signed n_lt " & integer'image(k_n_lt) severity failure;
      assert k_n_le = 394356 report "signed n_le " & integer'image(k_n_le) severity failure;
      assert k_n_gt = 137722 report "signed n_gt " & integer'image(k_n_gt) severity failure;
      assert k_n_ge = 247714 report "signed n_ge " & integer'image(k_n_ge) severity failure;
      assert k_rn_eq = 490444 report "signed rn_eq " & integer'image(k_rn_eq) severity failure;
      assert k_rn_ne = 41634 report "signed rn_ne " & integer'image(k_rn_ne) severity failure;
      assert k_rn_lt = 137722 report "signed rn_lt " & integer'image(k_rn_lt) severity failure;
      assert k_rn_le = 247714 report "signed rn_le " & integer'image(k_rn_le) severity failure;
      assert k_rn_gt = 284364 report "signed rn_gt " & integer'image(k_rn_gt) severity failure;
      assert k_rn_ge = 394356 report "signed rn_ge " & integer'image(k_rn_ge) severity failure;
      assert k_n_add = 747611 report "signed n_add " & integer'image(k_n_add) severity failure;
      assert k_n_sub = 596437 report "signed n_sub " & integer'image(k_n_sub) severity failure;
      assert k_n_mul = 934043 report "signed n_mul " & integer'image(k_n_mul) severity failure;
      assert k_rn_add = 747611 report "signed rn_add " & integer'image(k_rn_add) severity failure;
      assert k_rn_sub = 664503 report "signed rn_sub " & integer'image(k_rn_sub) severity failure;
      assert k_rn_mul = 934043 report "signed rn_mul " & integer'image(k_rn_mul) severity failure;
      assert k_n_meq = 288686 report "signed n_meq " & integer'image(k_n_meq) severity failure;
      assert k_n_mne = 243392 report "signed n_mne " & integer'image(k_n_mne) severity failure;
      assert k_n_mlt = 717553 report "signed n_mlt " & integer'image(k_n_mlt) severity failure;
      assert k_n_mle = 625787 report "signed n_mle " & integer'image(k_n_mle) severity failure;
      assert k_n_mgt = 906294 report "signed n_mgt " & integer'image(k_n_mgt) severity failure;
      assert k_n_mge = 814528 report "signed n_mge " & integer'image(k_n_mge) severity failure;
      assert k_rn_meq = 288686 report "signed rn_meq " & integer'image(k_rn_meq) severity failure;
      assert k_rn_mne = 243392 report "signed rn_mne " & integer'image(k_rn_mne) severity failure;
      assert k_rn_mlt = 906294 report "signed rn_mlt " & integer'image(k_rn_mlt) severity failure;
      assert k_rn_mle = 814528 report "signed rn_mle " & integer'image(k_rn_mle) severity failure;
      assert k_rn_mgt = 717553 report "signed rn_mgt " & integer'image(k_rn_mgt) severity failure;
      assert k_rn_mge = 625787 report "signed rn_mge " & integer'image(k_rn_mge) severity failure;
      assert k_n_minimum = 12907 report "signed n_minimum " & integer'image(k_n_minimum) severity failure;
      assert k_rn_minimum = 12907 report "signed rn_minimum " & integer'image(k_rn_minimum) severity failure;
      assert k_n_maximum = 219531 report "signed n_maximum " & integer'image(k_n_maximum) severity failure;
      assert k_rn_maximum = 219531 report "signed rn_maximum " & integer'image(k_rn_maximum) severity failure;
      assert k_n_div = 628176 report "signed n_div " & integer'image(k_n_div) severity failure;
      assert k_n_mod = 636038 report "signed n_mod " & integer'image(k_n_mod) severity failure;
      assert k_n_rem = 492424 report "signed n_rem " & integer'image(k_n_rem) severity failure;
      assert k_rn_div = 869692 report "signed rn_div " & integer'image(k_rn_div) severity failure;
      assert k_rn_mod = 366996 report "signed rn_mod " & integer'image(k_rn_mod) severity failure;
      assert k_rn_rem = 881160 report "signed rn_rem " & integer'image(k_rn_rem) severity failure;
      assert k_shift_left = 772753 report "signed shift_left " & integer'image(k_shift_left) severity failure;
      assert k_shift_right = 411783 report "signed shift_right " & integer'image(k_shift_right) severity failure;
      assert k_rotate_left = 586768 report "signed rotate_left " & integer'image(k_rotate_left) severity failure;
      assert k_rotate_right = 483848 report "signed rotate_right " & integer'image(k_rotate_right) severity failure;
      assert k_sll = 647590 report "signed sll " & integer'image(k_sll) severity failure;
      assert k_srl = 901677 report "signed srl " & integer'image(k_srl) severity failure;
      assert k_rol = 150075 report "signed rol " & integer'image(k_rol) severity failure;
      assert k_ror = 615937 report "signed ror " & integer'image(k_ror) severity failure;
      assert k_resize1 = 471905 report "signed resize1 " & integer'image(k_resize1) severity failure;
      assert k_resize2 = 811197 report "signed resize2 " & integer'image(k_resize2) severity failure;
      assert k_resize4 = 827294 report "signed resize4 " & integer'image(k_resize4) severity failure;
      assert k_resize5 = 769889 report "signed resize5 " & integer'image(k_resize5) severity failure;
      assert k_resize8 = 769889 report "signed resize8 " & integer'image(k_resize8) severity failure;
      done_s <= true;
      wait;
    end process;
  end block;

  process
  begin
    wait until done_u and done_s;
    report "all operators matched";
    wait;
  end process;
end architecture sim;
