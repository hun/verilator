-- DESCRIPTION: Verilator: characters that are also logic values, and string formals
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3,
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity t is
end entity t;

architecture sim of t is
  subtype str3 is string(1 to 3);
  type rec is record
    f : str3;
  end record;
  type strs is array (0 to 1) of str3;
  type chars3 is array (1 to 3) of character;
  type code is (none, '0', '1');
  type codes is array (0 to 2) of code;
  constant C_DASH : str3 := (others => '-');
  signal s : str3;

  function first_last(x : str3) return integer is
  begin
    return character'pos(x(1)) * 1000 + character'pos(x(3));
  end function;

  -- Each element of a string formal is a character, whatever the actual is
  procedure show(x : string) is
  begin
    for i in x'range loop
      case x(i) is
        when 'x' => report "case x" & x(i) & character'image(x(i));
        when others => report "other " & x(i) & character'image(x(i));
      end case;
    end loop;
  end procedure;
  procedure pass_on(x : string) is
  begin
    show(x(x'left to x'left + 1));
  end procedure;
  procedure echo(x : string) is
  begin
    report x;
  end procedure;
begin
  process
    variable two : string(1 to 2) := "ab";
    variable four : string(1 to 4);
    variable v : str3;
    variable r : rec;
    variable a : strs;
    variable chars : chars3;
    variable c : codes;
    variable w : string(1 to 1) := "x";
  begin
    v := (others => '0');
    assert v = "000" report "variable 0" severity failure;
    v(1 to 2) := (others => '0');
    s <= (others => '0');
    r.f := (others => '0');
    a := (others => (others => '0'));
    chars := (others => '0');
    v := (2 => 'd', others => '0');
    assert v(1) = '0' and v(2) = 'd' and v(3) = '0' report "named 0" severity failure;
    wait for 1 ns;
    assert s = "000" and r.f = "000" and a(1) = "000" and chars(2) = '0'
      report "signal, field, element 0" severity failure;
    assert first_last((others => '0')) = character'pos('0') * 1000 + character'pos('0')
      report "actual 0" severity failure;
    v := (others => '1');
    assert v = "111" report "variable 1" severity failure;
    v(1 to 2) := (others => '1');
    s <= (others => '1');
    r.f := (others => '1');
    a := (others => (others => '1'));
    chars := (others => '1');
    v := (2 => 'd', others => '1');
    assert v(1) = '1' and v(2) = 'd' and v(3) = '1' report "named 1" severity failure;
    wait for 1 ns;
    assert s = "111" and r.f = "111" and a(1) = "111" and chars(2) = '1'
      report "signal, field, element 1" severity failure;
    assert first_last((others => '1')) = character'pos('1') * 1000 + character'pos('1')
      report "actual 1" severity failure;
    v := (others => 'X');
    assert v = "XXX" report "variable X" severity failure;
    v(1 to 2) := (others => 'X');
    s <= (others => 'X');
    r.f := (others => 'X');
    a := (others => (others => 'X'));
    chars := (others => 'X');
    v := (2 => 'd', others => 'X');
    assert v(1) = 'X' and v(2) = 'd' and v(3) = 'X' report "named X" severity failure;
    wait for 1 ns;
    assert s = "XXX" and r.f = "XXX" and a(1) = "XXX" and chars(2) = 'X'
      report "signal, field, element X" severity failure;
    assert first_last((others => 'X')) = character'pos('X') * 1000 + character'pos('X')
      report "actual X" severity failure;
    v := (others => 'Z');
    assert v = "ZZZ" report "variable Z" severity failure;
    v(1 to 2) := (others => 'Z');
    s <= (others => 'Z');
    r.f := (others => 'Z');
    a := (others => (others => 'Z'));
    chars := (others => 'Z');
    v := (2 => 'd', others => 'Z');
    assert v(1) = 'Z' and v(2) = 'd' and v(3) = 'Z' report "named Z" severity failure;
    wait for 1 ns;
    assert s = "ZZZ" and r.f = "ZZZ" and a(1) = "ZZZ" and chars(2) = 'Z'
      report "signal, field, element Z" severity failure;
    assert first_last((others => 'Z')) = character'pos('Z') * 1000 + character'pos('Z')
      report "actual Z" severity failure;
    v := (others => 'L');
    assert v = "LLL" report "variable L" severity failure;
    v(1 to 2) := (others => 'L');
    s <= (others => 'L');
    r.f := (others => 'L');
    a := (others => (others => 'L'));
    chars := (others => 'L');
    v := (2 => 'd', others => 'L');
    assert v(1) = 'L' and v(2) = 'd' and v(3) = 'L' report "named L" severity failure;
    wait for 1 ns;
    assert s = "LLL" and r.f = "LLL" and a(1) = "LLL" and chars(2) = 'L'
      report "signal, field, element L" severity failure;
    assert first_last((others => 'L')) = character'pos('L') * 1000 + character'pos('L')
      report "actual L" severity failure;
    v := (others => 'H');
    assert v = "HHH" report "variable H" severity failure;
    v(1 to 2) := (others => 'H');
    s <= (others => 'H');
    r.f := (others => 'H');
    a := (others => (others => 'H'));
    chars := (others => 'H');
    v := (2 => 'd', others => 'H');
    assert v(1) = 'H' and v(2) = 'd' and v(3) = 'H' report "named H" severity failure;
    wait for 1 ns;
    assert s = "HHH" and r.f = "HHH" and a(1) = "HHH" and chars(2) = 'H'
      report "signal, field, element H" severity failure;
    assert first_last((others => 'H')) = character'pos('H') * 1000 + character'pos('H')
      report "actual H" severity failure;
    v := (others => 'W');
    assert v = "WWW" report "variable W" severity failure;
    v(1 to 2) := (others => 'W');
    s <= (others => 'W');
    r.f := (others => 'W');
    a := (others => (others => 'W'));
    chars := (others => 'W');
    v := (2 => 'd', others => 'W');
    assert v(1) = 'W' and v(2) = 'd' and v(3) = 'W' report "named W" severity failure;
    wait for 1 ns;
    assert s = "WWW" and r.f = "WWW" and a(1) = "WWW" and chars(2) = 'W'
      report "signal, field, element W" severity failure;
    assert first_last((others => 'W')) = character'pos('W') * 1000 + character'pos('W')
      report "actual W" severity failure;
    v := (others => 'U');
    assert v = "UUU" report "variable U" severity failure;
    v(1 to 2) := (others => 'U');
    s <= (others => 'U');
    r.f := (others => 'U');
    a := (others => (others => 'U'));
    chars := (others => 'U');
    v := (2 => 'd', others => 'U');
    assert v(1) = 'U' and v(2) = 'd' and v(3) = 'U' report "named U" severity failure;
    wait for 1 ns;
    assert s = "UUU" and r.f = "UUU" and a(1) = "UUU" and chars(2) = 'U'
      report "signal, field, element U" severity failure;
    assert first_last((others => 'U')) = character'pos('U') * 1000 + character'pos('U')
      report "actual U" severity failure;
    v := (others => '-');
    assert v = "---" report "variable -" severity failure;
    v(1 to 2) := (others => '-');
    s <= (others => '-');
    r.f := (others => '-');
    a := (others => (others => '-'));
    chars := (others => '-');
    v := (2 => 'd', others => '-');
    assert v(1) = '-' and v(2) = 'd' and v(3) = '-' report "named -" severity failure;
    wait for 1 ns;
    assert s = "---" and r.f = "---" and a(1) = "---" and chars(2) = '-'
      report "signal, field, element -" severity failure;
    assert first_last((others => '-')) = character'pos('-') * 1000 + character'pos('-')
      report "actual -" severity failure;
    assert C_DASH = "---" report "constant" severity failure;
    c := (others => '1');
    assert code'pos(c(0)) = 2 and code'pos(c(2)) = 2 report "enumeration" severity failure;
    show(w & "q");
    pass_on("ab");
    -- An aggregate beside "&" keeps its own bounds
    four := two & (1 to 2 => 'H');
    assert four = "abHH" report "assigned concatenation" severity failure;
    report two & (1 to 2 => 'H');
    report (1 to 2 => 'W') & two;
    report two & ('H', '0') & "z";
    echo((1 to 2 => 'L'));
    report "done";
    wait;
  end process;
end architecture sim;
