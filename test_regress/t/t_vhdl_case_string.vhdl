-- DESCRIPTION: Verilator: VHDL case and selected assignment on a string
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

entity modes is
  generic (
    mode : string
  );
  port (
    y : out integer;
    z : out integer
  );
end entity;

architecture rtl of modes is
begin
  process
    variable c : string(1 to 3) := "10Z";
  begin
    -- Joined characters are a string, whose digits are characters too
    case c(1) & c(2) is
      when "10" => null;
      when others => report "characters" severity failure;
    end case;
    case '1' & c(2) is
      when "10" => null;
      when others => report "characters" severity failure;
    end case;
    assert c(1) & c(2) = "10" and '0' & c(2) = "00" and c(2) & c(3) /= "00"
      report "characters" severity failure;
    case mode is
      when "fast" => y <= 1;
      when "0101" | "slow" => y <= 2;
      when others => y <= 3;
    end case;
    wait;
  end process;
  with mode select z <=
    10 when "fast",
    20 when "0101" | "slow",
    30 when others;
end architecture;

entity t is
end entity;

architecture sim of t is
  subtype name_t is string(1 to 3);
  type chars_t is array (natural range <>) of character;
  type rec_t is record
    name : name_t;
    n    : integer;
  end record;
  type names_t is array (0 to 1) of name_t;
  constant ABC   : name_t  := "abc";
  constant NAMES : names_t := ("abc", "10Z");

  signal s         : string(5 to 7)    := "abc";
  signal long      : string(1 to 9)    := "long_name";
  signal chars     : chars_t(2 downto 0) := "abc";
  signal rec       : rec_t             := ("10Z", 0);
  signal bits      : bit_vector(2 downto 0) := "101";
  signal pick      : integer           := 0;
  signal held      : integer           := 0;
  signal sel       : integer;
  signal y1, y2, y3, z1, z2, z3 : integer;

  function code(name : string) return integer is
  begin
    case name is
      when "abc" => return 1;
      when "10Z" | "101" => return 2;
      when others => return 3;
    end case;
  end function;

  function code_var(name : string) return integer is
    variable r : integer := 0;
  begin
    case name is
      when "abc" => r := 1;
      when "10Z" | "101" => r := 2;
      when others => r := 3;
    end case;
    return r + 10;
  end function;

  -- Only the case statement of the actual's length runs
  function by_length(name : string) return integer is
  begin
    if name'length = 3 then
      case name is
        when "abc" => return 1;
        when others => return 2;
      end case;
    end if;
    case name is
      when "abcd" => return 3;
      when others => return 4;
    end case;
  end function;

  function count(name : string) return integer is
    variable n : integer := 0;
  begin
    for i in name'range loop
      case name(i to i) is
        when "0" => n := n + 1;
        when "1" | "a" => n := n + 10;
        when others => n := n + 100;
      end case;
    end loop;
    return n;
  end function;

  function name_of(k : integer) return string is
  begin
    if k = 0 then
      return "abc";
    end if;
    return "10Z";
  end function;

  procedure decode(name : string; result : out integer) is
  begin
    result := 3;
    case name is
      when "abc" => result := 1; return;
      when "10Z" => result := 2; return;
      when others => null;
    end case;
  end procedure;

  constant ELAB : integer := code("101") * 100 + code_var("abc");
begin
  u_fast  : entity work.modes generic map (mode => "fast") port map (y => y1, z => z1);
  u_bits  : entity work.modes generic map (mode => "0101") port map (y => y2, z => z2);
  u_other : entity work.modes generic map (mode => "none") port map (y => y3, z => z3);

  with s select sel <= 1 when "abc", 2 when "10Z" | "xyz", 3 when others;
  with s select held <= 1 when "10Z", unaffected when others;

  process
    variable v : string(1 to 3) := "abc";
    variable w : string(3 to 7) := "10Zab";
    variable i : integer        := 0;
    variable n : integer;

    -- Position of the alternative a process takes for v
    procedure check(expected : integer) is
    begin
      case v is
        when "abc" => n := 1;
        when "10Z" | "1" & "01" => n := 2;
        when ('x', 'y', 'z') => n := 3;
        when others => n := 4;
      end case;
      assert n = expected report "variable" severity failure;
      assert code(v) = expected or expected > 2 report "function" severity failure;
      assert code_var(v) = expected + 10 or expected > 2 report "function" severity failure;
      decode(v, n);
      assert n = expected or expected > 1 report "procedure" severity failure;
    end procedure;
  begin
    wait for 1 ns;
    assert y1 = 1 and y2 = 2 and y3 = 3 report "generic" severity failure;
    assert z1 = 10 and z2 = 20 and z3 = 30 report "generic" severity failure;
    assert ELAB = 211 report "elaboration" severity failure;

    check(1);
    v := "10Z";
    check(2);
    v := "101";
    check(2);
    v := "xyz";
    check(3);
    v := "10z";
    check(4);

    -- The selector's index range does not matter
    case s is
      when "abc" => null;
      when others => report "signal" severity failure;
    end case;
    case chars is
      when "abc" => null;
      when others => report "descending" severity failure;
    end case;
    case long is
      when "long_namf" | "kong_name" => report "long" severity failure;
      when "long_name" => null;
      when others => report "long" severity failure;
    end case;
    assert sel = 1 and held = 0 report "selected" severity failure;
    s <= "10Z";
    wait for 1 ns;
    assert sel = 2 and held = 1 report "selected" severity failure;
    s <= "10z";
    wait for 1 ns;
    assert sel = 3 and held = 1 report "selected" severity failure;

    -- Parts, with a static and a run-time position
    case w(3 to 5) is
      when "10Z" => null;
      when others => report "slice" severity failure;
    end case;
    i := pick + 2;
    case w(i + 2 to i + 4) is
      when "10Z" => report "slice" severity failure;
      when "0Za" => null;
      when others => report "slice" severity failure;
    end case;
    case rec.name is
      when "10Z" => null;
      when others => report "field" severity failure;
    end case;
    case NAMES(pick) is
      when "10Z" => report "element" severity failure;
      when "abc" => null;
      when others => report "element" severity failure;
    end case;

    -- Values that are not objects, and a nested case
    case string'("10Z") is
      when "abc" => report "qualified" severity failure;
      when "10Z" =>
        case ABC is
          when "10Z" => report "constant" severity failure;
          when "abc" => null;
          when others => report "constant" severity failure;
        end case;
      when others => report "qualified" severity failure;
    end case;
    case name_of(pick) is
      when "10Z" => report "function result" severity failure;
      when "abc" => null;
      when others => report "function result" severity failure;
    end case;
    case string'(name_of(pick + 1) & "1") is
      when "10Z1" => null;
      when others => report "concatenation" severity failure;
    end case;
    case to_string(bits) is
      when "101" => null;
      when others => report "to_string" severity failure;
    end case;

    assert by_length("abc") = 1 and by_length("xyz") = 2 and by_length("abcd") = 3
           and by_length("wxyz") = 4
      report "length" severity failure;
    assert count(w) = 221 and count("0a1") = 21 report "loop" severity failure;

    v := "abc";
    with v select n := 1 when "10Z", 2 when "abc", 3 when others;
    assert n = 2 report "sequential selected" severity failure;
    report "*-* All Finished *-*";
    std.env.finish;
  end process;
end architecture;
