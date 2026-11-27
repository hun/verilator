-- DESCRIPTION: Verilator: VHDL report and assert severity in the output
--
-- This program is free software; you can redistribute it and/or modify it
-- under the terms of either the GNU Lesser General Public License Version 3
-- or the Perl Artistic License Version 2.0.
-- SPDX-FileCopyrightText: 2026 Wilson Snyder
-- SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0

-- A report prints its message with the severity it was given, so a note is not
-- mistaken for a warning (IEEE 1076-2008 10.4). An assertion without a `report`
-- clause still says why it failed. Only `severity failure` ends the run, so the
-- error below is printed and the process keeps going to the finish.

entity t_vhdl_report_severity is
end entity;

architecture sim of t_vhdl_report_severity is
begin
  process
  begin
    report "a note";
    report "a warning" severity warning;
    report "an error" severity error;
    assert false report "a failing note" severity note;
    assert false report "a failing warning" severity warning;
    assert false report "a failing error" severity error;
    assert false;
    report "*-* All Finished *-*";
    std.env.finish;
    wait;
  end process;
end architecture;
