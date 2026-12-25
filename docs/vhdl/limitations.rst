.. DESCRIPTION: Verilator: VHDL supported subset and known divergences
   SPDX-FileCopyrightText: 2026-2026 Wilson Snyder
   SPDX-License-Identifier: CC0-1.0

=============================================
VHDL supported subset and known divergences
=============================================

Verilator reads VHDL-2008 directly and lowers it to the same internal
representation as SystemVerilog. It accepts what that representation and the
runtime already express, not only what a synthesis tool accepts. It is not a VHDL simulator: the
runtime model is two-state, and constructs outside the supported subset are
refused with a diagnostic rather than silently ignored. See
:doc:`usage` for the command-line flow.

Supported subset
----------------

The subset covers entities and architectures, packages (including generic
package instantiations, deferred constants and signals declared in a package
specification), components and direct entity instantiation, constant and type
generics, logic and numeric types, records, arrays, processes and concurrent
assignments, generate statements (``for``, ``if`` and ``case``), static loops,
functions and procedures, ``std_logic_1164``, ``numeric_std``, the ``sfixed``
and ``ufixed`` types of ``fixed_pkg`` and the standard attributes.

``fixed_pkg`` supports ``sfixed`` and ``ufixed`` with descending ranges: ``+``, ``-``
and ``*`` with the package's result bounds, the comparisons, unary ``-`` and ``abs``,
``resize`` with saturate or wrap and round or truncate (the package defaults are
``fixed_saturate`` and ``fixed_round``), ``to_sfixed``, ``to_ufixed``, ``to_slv``,
``to_signed``, ``to_unsigned`` and ``to_integer``, and an integer or a real beside a
fixed-point operand. Division, ``mod``, ``rem``, shifts, ``to_real`` and arrays of
fixed-point elements are refused. The results of these operations were compared with
GHDL on every operand pair of small ranges.
A real converts as the package body does, with its ``guard_bits`` (static, 3 by default),
whether it is a constant or a run-time value.

A ``real`` variable, signal or port is a double: ``+``, ``-``, ``*``, ``/``, unary ``-``, the six
comparisons, and ``real`` of an integer. ``integer`` of a real rounds to the nearest integer,
halfway cases away from zero. A real subtype's range is not checked. ``uniform`` of
``ieee.math_real`` follows the IEEE 1076.2 generator, the same sequence as GHDL. A constant
array or record with real elements or fields is folded to its bit patterns.

The constants of ``ieee.math_real`` are doubles, read in constant and run-time expressions.
The functions ``sqrt``, ``exp``, ``log`` (also with a base), ``log2``, ``log10``, ``sin``,
``cos``, ``tan``, ``arcsin``, ``arccos``, ``arctan`` (also of two arguments), ``sinh``,
``cosh``, ``tanh``, ``arcsinh``, ``arccosh``, ``arctanh``, ``ceil``, ``floor``, ``round``,
``trunc``, ``sign``, ``realmax`` and ``realmin``, and the predefined ``abs`` of a real, are
supported in both. ``round`` and ``trunc`` follow the IEEE 1076.2 body, so ``round`` of the
largest double below one half is one. ``mod`` of two reals is ``x - y * floor(x / y)``; ``cbrt`` is not supported. A real raised to an integer power, ``x ** n``, is
supported; ``**`` of two reals folds only in a constant. The functions compute with the C library, which agrees with GHDL's
approximations within 1e-7 on the values tested. For a magnitude of ``2**31 - 1`` or more,
``ceil``, ``floor`` and ``round`` differ from the body, which returns its argument there.

A function call is expanded during elaboration, and folded where its arguments
are constant. A loop in its body whose conditions all fold to constants runs up
to 1048576 iterations under one call, so a constant function can fill a sine
table of 16384 entries; a constant wider than 1048576 bits is refused. A loop
whose condition depends on a signal is unrolled, up to 4096 iterations.

An enumeration subtype may carry a range, ``subtype mid is st range s1 to s3;``. Its
``'left``, ``'right``, ``'low``, ``'high``, ``'val``, ``'succ`` and ``'pred`` follow that range,
but a value outside it is not detected at run time. A ``for`` loop, a function loop or a
``for generate`` may run over an enumeration type or subtype, or over its ``'range``; the
loop parameter has that type, and the loop is unrolled like an integer one.

The attributes of a function call, ``f(x)'range``, ``'length``, ``'left`` and ``'right``, take the bounds of the
returned value. This is an extension that GHDL accepts only with ``-frelaxed``, as an attribute prefix
should be an object or a type.

The attributes ``'pos``, ``'val``, ``'succ``, ``'pred``, ``'leftof`` and ``'rightof`` apply to
integer and enumeration types. The bound check of one of them on a run-time value is part of the
value, so it only runs where the value is read. ``'value`` of a run-time value is
refused. ``'image`` of a run-time value is printed in a ``report`` message for an integer, an
enumeration, a character, a Boolean, ``bit``, ``std_logic`` and ``std_ulogic``, and written to a
line for an enumeration and a character. Elsewhere, only a constant argument folds, and a
run-time one is refused. ``to_string`` of a run-time character is the character itself.

An external name, ``<< signal dut.accum : std_logic_vector(7 downto 0) >>``, reads an
object of an instance. The path starts at this unit, as ``dut.accum`` or ``.top.dut.accum``,
or climbs out of blocks with ``^``. Paths through an indexed generate, to a package object,
or up out of this unit are refused.

An entity may instantiate itself, or two entities may instantiate each other, under a generate
condition that stops the recursion. Each distinct set of generics is one specialized module, and
a chain of instances that keeps specializing the same entity 32 levels deep is refused. A cycle
with no entity outside it needs ``--top-module``, as it has no unique top.

A configuration specification in an architecture, ``for all|others|labels : comp use entity
work.comp(arch);``, selects the architecture of a component instance. A configuration declaration
does the same for the architecture it configures and overrides a specification. The entity must
have the component's name, and a generic map, a port map, ``use configuration`` and ``use open``
are refused, as are two configurations that select different architectures for one instance.

The choices of a ``case`` statement or a selected assignment on an integer may be ranges or subtype
names of any width, in a process, a function or a procedure: a range of a few values is expanded
to one case item per value, and a wider one lowers the statement to comparisons. A
sequential selected assignment, ``with sel select x <= ...`` or ``x := ...``, is a case
statement with one assignment per arm (IEEE 1076-2008 10.5.4, 10.6.4).

The selector may be a string. A choice that is not as long as a string selector is an error, also
in a statement or a call that never runs; for an unconstrained formal, each call is checked with
the length of its actual. A string whose length is only known at run time, such as the result of
a function that returns strings of different lengths, is refused as a selector with choices other
than ``others``, and so is a variable assigned one earlier in the source. The length is not checked
where such a string is assigned, so a signal assigned a shorter one matches no choice. Such a
``std_logic_vector`` is not refused: it has the longest length, with ``0`` elements added on the
left, so a wrong length is not detected.

An ``unaffected`` waveform holds its target. A bare ``x <= unaffected;`` never assigns ``x``. An
``unaffected`` alternative of a concurrent selected assignment holds the target while that
alternative is selected, as a latch; a selected assignment that also has a high-impedance value
is refused, and so is an ``unaffected`` in a clocked conditional assignment.

Library clauses, ``work`` as the default library, case-insensitive name lookup,
source locations in diagnostics, and ``.vhd``/``.vhdl`` extension detection are
supported. ``--top-module`` selects the top entity. ``-G`` does not set a VHDL
generic, so a top entity's generics need defaults; one without a default is
refused.

A context clause applies to one design unit and to that entity's architectures,
as in a VHDL analyzer. The IEEE library's predefined contexts
``ieee.ieee_std_context`` (``std_logic_1164`` and ``numeric_std``) and
``ieee.ieee_bit_context`` (``numeric_bit``) are recognized (IEEE 1076-2008 16.8).
The types of the IEEE packages ``std_logic_1164``,
``numeric_std``, ``numeric_bit`` and ``std_logic_arith`` are visible only where
a use clause, a use clause naming that one type, or a selected name such as
``ieee.std_logic_1164.std_logic`` makes them so; otherwise the type is refused
as not visible. A second entity in a file therefore needs its own context
clause.

Mixed-language designs are partially supported: a SystemVerilog top may
instantiate a VHDL entity in one invocation, and a VHDL hierarchy can be built
as a ``--lib-create`` library and instantiated from SystemVerilog. A VHDL design
cannot directly instantiate a SystemVerilog module; instantiate the VHDL design
from a SystemVerilog top instead. No types, packages or hierarchical references cross that boundary.

Model divergences
-----------------

Value model
~~~~~~~~~~~

``std_logic`` is collapsed at elaboration because the runtime is two-state:
``'0'``/``'L'`` become 0, ``'1'``/``'H'`` become 1, and ``'X'``/``'U'``/``'W'``/
``'-'`` become X in constants but 0 or 1 at run time. A ``'Z'`` constant is
preserved for a tristate driver and resolves to 0 elsewhere. There is no
nine-state resolution: two enabled drivers with different values resolve to 1,
where VHDL produces ``'X'``.

A variable or a function result that is ``'Z'`` releases the signal it is assigned to, bit
by bit, and compares with a ``'Z'`` literal as in VHDL. Its ``'Z'`` is lost, and the signal
driven to 0, when the signal also has an initial value other than ``'Z'`` or a clocked
process assigns it in an asynchronous reset, and when the value is rotated. ``to_string``,
``'image`` and ``write`` print such a value as ``0``.

A comparison with ``'Z'`` is exact for a signal that a driver releases, directly or through
the ports it is connected to, and false for everything that is never ``'Z'``. A signal or
variable assigned from a released signal holds 0 for ``'Z'``, so it compares equal to
``'Z'`` whenever it is 0, or never if it is a variable that is also assigned a ``'Z'``
literal. Inside an entity an ``inout`` port that something outside releases
compares by what the entity itself drives, and an ``in`` port whose actual may be ``'Z'``
cannot be compared with ``'Z'``. A released signal reads as ``'0'``, so ``s = '0'`` is true
of it too.

A signal driven with ``'Z'`` keeps an initial value as one more driver, so one of ``'1'`` is
never released. So does the value that a clocked process gives it at time zero, as in an
asynchronous reset, or a process gives it before its only ``wait``. A process with a
sensitivity list that drives such a signal runs once for its start and the events of the
first delta cycle together, which a report or a counter in it can show.

An integer, enumeration or real object with no initializer starts at ``T'left`` (IEEE
1076-2008 6.4.2.3 and 6.4.2.4): ``integer`` at -2147483648, ``integer range 3 to 9`` at 3. The
same holds for each such element of an array or record, an ``out`` port and an ``out`` variable
parameter. ``std_logic`` and its vectors start at 0 by default, where VHDL starts them at
``'U'``. An index is not checked, so one that still holds ``integer'left`` stops a VHDL
simulation, while the model reads or writes some element of the array, or none.

A subprogram called with a slice such as ``v(i to i + 3)``, where ``i`` is a signal or a
variable, sees the bounds the slice has at run time, so ``s(2)``, ``s(k)`` and ``s'left`` of
its formal give what VHDL gives. The length of the slice has to be static. Elements of a
formal cannot be selected when the slice has more than 16384 of them.
In a design unit with such a call, a named integer constant from 1713467232 up to 65536 times
the number of different slice positions above that is misread, without a diagnostic.

A signal that a concurrent assignment or an instance drives gets its first value when the model
settles. A process that reads it at time zero, before any ``wait``, may read 0 instead of
``T'left``.

The matching operators ``?=`` and ``?/=`` on two ``std_logic`` character literals fold from
the table of IEEE 1076-2008 9.2.3, so ``'1' ?= 'W'`` is ``'X'``. At run time they compare the
collapsed values, so an operand that is ``'X'``, ``'U'``, ``'W'`` or ``'Z'`` gives 0 or 1
where VHDL gives ``'X'``. A scalar constant ``'Z'`` gives ``'X'`` there too.

Verilator's reset randomization applies as for SystemVerilog. With
:vlopt:`--x-initial` ``unique``, its default, running the model with
``+verilator+rand+reset+2`` starts vectors and ``std_logic`` signals that have
no initializer at random values, chosen by ``+verilator+seed+<value>``, which
exposes a missing reset. An object with an explicit initializer keeps it, and
so does a part of an object whose ``T'left`` is not 0. ``integer`` objects are
not randomized; an enumeration, or an array or record element, whose ``T'left``
is encoded as 0 is.

Signals, variables and scheduling
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Signal assignment is a non-blocking update lowered to a delayed or continuous
assignment; variable assignment is immediate. Verilator's settle scheduling
approximates VHDL delta cycles, but ordering between independent processes is
not guaranteed to match a simulator cycle for cycle. ``process(all)`` infers
sensitivity from the signals read by the lowered body, including the subprograms it
calls (IEEE 1076-2008 11.3); explicit sensitivity lists are honored as written. A concurrent assignment is
combinational, so its target changes together with its inputs rather than a delta later,
and a clock gated or buffered by one has no delta delay; a process keeps the delta where
the VHDL design can observe it. A SystemVerilog module or C++ code around the design is
not examined, so an output port it uses as a clock may lack the delta. ``postponed`` on
a process or an assertion is accepted and ignored: the statement runs with the others,
not at the end of the time step.

``wait for 0 ns`` is a delta cycle: the process resumes after the signal updates
that are due (IEEE 1076-2008 14.7.5.3), so after ``s <= 7; wait for 0 ns;`` it
reads 7. The same holds for a delay computed at run time while it is zero. A
register clocked by such an update changes one delta later, as in VHDL.
Combinational logic does not take a delta of its own: with a concurrent
``w <= s + 1``, ``w`` is already 8 when the process resumes, where VHDL shows it
after one more ``wait for 0 ns``. A ``force`` and a ``release`` apply at once, not a
delta later. A nonzero delay that rounds to zero at the time precision, such as
``1 fs`` at the default 1 ps, is not a delta: the process resumes before the
updates.

A shared variable of a type that is not protected, as VHDL-93 allows and memory
inference uses, is accepted in an entity, architecture or block, although
VHDL-2008 requires a protected type (IEEE 1076-2008 6.4.2.4).

A signal declared in a package specification is one signal that every unit using
the package reads and drives, through a use clause, an alias or a qualified name.
An unresolved one may have one driver across the design; an entity that is
instantiated more than once and drives it from one process is counted once. A
signal in a package body is refused.

Integers, ranges and packing
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``integer`` is 32-bit signed, with ``natural`` and ``positive`` as subtypes.
Subtype bounds are checked statically; runtime range violations are not
detected. Enumeration encoding follows declaration order. Arrays and records
are packed into one wide vector: indexing becomes a bit select and a dynamic
index becomes a variable part-select, so model and compile cost grow with total
packed width. There is no independent V3 variable or type per element.

Waveform tracing
~~~~~~~~~~~~~~~~

Tracing with :vlopt:`--trace-vcd`, :vlopt:`--trace-fst` and the other trace
formats keeps the design hierarchy and the VHDL signal names, but the types
are those of the packed model. An enumeration signal appears as its integer
encoding, in declaration order, without the literal names, in FST as well as
VCD. A record signal appears as one vector with the fields concatenated, the
first declared field in the high bits, and :vlopt:`--trace-structs` does not
split it into fields. An array is one vector in the same way.

Assertions and reports
~~~~~~~~~~~~~~~~~~~~~~

``assert`` and ``report`` are accepted. Static assertions may be evaluated
during elaboration. A report always lowers to a display. A message built from
``&`` prints each part's text: literals, ``'image`` of an integer, an
enumeration value, a character, a control character such as ``HT``, or a
Boolean, and any part whose characters are fixed at elaboration, such as a
string constant or generic, a character constant, a slice of a string constant
and a call of a function of constants returning a string. A part whose text is
only known at run time, such as a string variable or signal, a character or a
call of a function returning a string, prints its text too, and the decimal
digits of an integer's ``to_string`` do as well, and ``true`` or ``false`` for
a Boolean's. An enumeration's ``to_string`` of a run-time value is refused.
A ``std_logic`` or a vector of it that is constant at elaboration prints its ``'Z'``
elements as ``Z``, and ``'X'``, ``'U'``, ``'W'`` and ``'-'`` all as ``X``; ``'L'`` and
``'H'`` print as ``0`` and ``1``. A signal or variable has only 0 and 1 to print, so one
that VHDL holds at ``'Z'`` or ``'L'`` prints ``0``, with no diagnostic: whether it can be
``'Z'`` there is not known at elaboration. This holds for ``to_string``, ``to_hstring``,
``to_ostring``, ``'image`` and ``write`` alike. The
severity picks the printed prefix: a note is ``-Info``, a warning ``%Warning``
and an error ``%Error``, each with the time, file and line, as for a
SystemVerilog ``$info``, ``$warning`` and ``$error``. An error does not stop
the run, as a VHDL implementation continues after it. A report or failing
assertion of ``severity failure`` stops the run there like ``$fatal``, so the
simulation exits with a non-zero status. ``std.env.finish`` and
``std.env.stop`` both end the run with status zero; a status argument is
ignored.

A function whose call is folded, such as one that gives a constant its value,
prints nothing: its reports, its assertions and the lines it writes are dropped.

Text output and files
~~~~~~~~~~~~~~~~~~~~~

``std.textio`` works in a process, and in a procedure it calls. A ``line`` variable is a
run-time string and a ``text`` file declared in the process is the descriptor of an
open file. ``write(l, v)`` appends the text ``std.textio`` prints for ``v``:
an integer, a ``character``, a ``string``, a ``boolean`` (printed ``true`` or ``false``), a
``bit`` or ``std_logic`` (its value) or a ``bit_vector`` or ``std_logic_vector``
(its bits). The ``justified`` and ``field`` arguments are supported for everything
but a bit or a vector. ``writeline`` prints a line to ``output`` or to a file and
empties it.

``file f : text open read_mode is "name";``, ``file_open(f, "name", mode)`` with
``read_mode``, ``write_mode`` or ``append_mode``, ``file_close``, ``readline`` and
``endfile`` read and write real files, relative to the directory the model runs in.
``read`` takes an integer, a ``bit``, a ``std_logic`` or a vector from the front of
a line after skipping blanks, and ``hread`` a vector whose width is a multiple of
four. A character that is not ``1`` or ``H`` reads as 0, and the ``good`` argument is
not supported. A file declared in an architecture or a package, a file passed to a
subprogram, ``file_open`` with a status, ``read`` of a real or a string, ``hwrite``,
``owrite``, ``oread`` and ``bwrite`` are refused. A ``std_logic`` value other than ``'0'`` and
``'1'`` prints as in a report message (see above).

Timing
~~~~~~

``wait for`` is supported: a timed process lowers to an initial block that
repeats after the wait. A nonzero ``after`` on a concurrent signal assignment
is also supported: it lowers to a delayed continuous assignment, so the target
takes each change of the value one delay later, and a pulse shorter than the
delay never reaches it (the inertial delay of IEEE 1076-2008 10.5.2.1). A
concurrent conditional assignment may give each alternative its own delay; a
clocked condition or a run-time indexed target is refused, and a selected
assignment takes no ``after``. ``now`` reads the current time. All delays keep
their absolute VHDL time whatever :vlopt:`--timescale` says. A delay may be
computed at run time, such as ``wait for n * 10 ns`` with ``n`` a signal.

A zero ``after`` in a process body is a delta; a nonzero one there is refused,
as is any ``after`` in a conditional assignment in a process, and as are
``transport``, ``inertial`` and ``reject``. A process with more than one
``wait``, or a ``wait`` inside an ``if``, ``case``, ``for``, ``while`` or bare
``loop``, or inside a procedure the process calls, lowers to one timed block
that repeats its body: ``wait for`` is a delay, or a delta when it is zero,
``wait on`` and ``wait until`` are an event control, and a bare ``wait;``
suspends the process for good. This needs a timing build such as ``--binary``.
A ``wait until`` that names an edge resumes on that edge only. A ``while`` or
bare ``loop`` in a process body runs at run time, with ``exit`` and ``next``,
and its condition is tested before each iteration.

In a process with ``wait`` statements, ``x'event`` is refused where a test of it
can follow, with no other wait between, a wait that does not determine it: a
nonzero ``wait for``, or a wait that is not sensitive to ``x``. It is also
refused where only a subprogram reads it and other signals also resume the
single wait, and on an element of a signal. ``rising_edge`` and ``falling_edge``
there follow the same rules.

Inout and tristate
~~~~~~~~~~~~~~~~~~

A top-level ``inout`` with :vlopt:`--pins-inout-enables` is exposed as an input
plus ``name__en`` and ``name__out``; use this when an external driver exists.
Without it the port is one two-state field: the testbench writes the externally
resolved value and reads inside the design see that value. There is no
IEEE 1164-1993 resolution and no guaranteed OR of an external and an internal
driver. ``V3Tristate`` combines output enables only.

Not supported
-------------

These constructs are refused with a diagnostic: access and protected types, the
``textio`` forms listed above as refused; runtime ``'value`` and string
parsing; signals and variables of a physical type such as ``time``; arrays and
records with real elements that are variables or signals; and the
floating-point package ``float_pkg``; user-defined resolution functions;
allocators; ``linkage`` ports, ``disconnect`` and ``guarded`` signals; and
embedded other-language source. VHDL-2019 is outside the baseline except for
mode views of a record (see below). A zero-width array is modeled as an empty
value: whole-array assignments to one are a no-op, it takes no bits as an
aggregate assignment target, a null string literal has a zero length and the
bounds its index subtype gives it, and two null arrays compare by their
lengths, so two of the same type are equal. A null ``unsigned`` or ``signed``
compares like its numeric_std body, which reports false for ``=``. A slice with
a static null range converted by ``to_integer`` gives 0 as numeric_std does.
``to_integer`` of a value outside the range of ``integer`` gives its low 32
bits, where a VHDL simulator stops with an error. Using a zero-width value as a
bit vector, such as indexing or slicing it, is not modeled.

These are parsed and then refused: a resolution function in a subtype
indication (only ``resolved`` on ``std_ulogic`` is known), a ``wait`` with a
timeout, a ``wait on`` part of a signal, several waveform elements in a
sequential assignment, a delay in a conditional signal assignment in a process,
a block generic that is not an integer, a block port that is not associated
with a whole signal, a generic subprogram, a generic package parameter, a
package declared in a package, an incomplete type declaration and an allocator.
A package declared in an architecture, other than an instantiation of a generic
package, is refused as well.

A block header may declare integer generics, each with a generic map actual or a default, and
ports. A block port is the signal its actual names. A port whose subtype has a written range, or
names a constrained subtype, must have the length and the index range of its actual, and is refused
otherwise. An unconstrained port takes the bounds of its actual. Port modes are not enforced inside
a block, so a block may assign to an ``in`` port.

A sequential signal assignment may ``force`` a value onto a signal and ``release`` it
again, ``s <= force '1';`` and ``s <= release;``. The forced value is the signal's value
until the release, which returns the signal to the value its drivers give it, including a
driver that wrote while the signal was forced (IEEE 1076-2008 10.5.2.1).
``force out`` and ``release out`` do the same, as the two-state model has one value per signal. The
concurrent forms and a force with a condition are not supported.

Mode views
----------

A port may be declared ``p : view v``, ``p : view v of rec_t``,
``p : view v'converse`` or ``p : view (v) of array_type``, where ``v`` is a
``view v of rec_t is ... end view`` declared in a package, or an alias of one or of
its ``'converse``. An element of a view may itself be a view (``r : view w``,
``w'converse``) or an array of views (``r : view (w)``). The element modes are
``in``, ``out`` and ``buffer``, which is an ``out`` whose converse is an ``in``.
An association of the whole port or of one element in an instance
port map is split into one association per leaf of the view. Verilator does not
check that the design only drives the ``out`` elements and only reads the ``in`` ones.

These are refused with an ``Unsupported:`` diagnostic: an ``inout`` element, a
``linkage`` element, an element with an unconstrained type, a
view with a constraint, a view on a signal or a subprogram parameter, an
association of part of a view port. A port finds only a view declared in a
package.

Known limitations
-----------------

- Dynamic-index driver counts and ``std_logic_vector`` ``MULTIDRIVEN``
  diagnostics are still imprecise.
- ``std_logic_signed`` and ``std_logic_unsigned`` treat a ``std_logic_vector`` as a
  number in ``+``, ``-``, ``*``, unary ``-``, ``abs`` and the comparisons, and ``+`` and
  ``-`` also take a ``std_logic``. ``numeric_std_unsigned`` does the same for
  ``+``, ``-`` and the comparisons, and its ``to_integer``, ``to_stdlogicvector``,
  ``to_stdulogicvector`` and their ``to_slv``/``to_sulv`` aliases take a
  ``std_logic_vector`` or a natural.
- PSL directives are skipped rather than checked.
- Not every rule of the language is checked, so some illegal VHDL is accepted: a ``case?``
  statement on ``std_logic`` that leaves out metavalues, a ``case?`` statement
  on a string, a choice that is not locally static or, unless the selector of a ``case`` is a
  string, not as long as the selector, an attribute of a scalar object such as ``count'high``
  (legal only since VHDL-2019), a
  component or subprogram with the name of a signal of the same region, and an attribute
  specification of a name that does not exist. A slice against the direction of its array
  is reported for a signal or variable, but not in a subprogram, for a constant, or in an
  entity with a port or a generic whose index range is that of the actual: the direction may
  be another one there, with the slice in a branch that does not run. The body of a
  subprogram that is not called is only checked for its syntax and the targets of its signal
  assignments.
- Visibility is enforced for the types of the IEEE packages only. The
  subprograms of those packages are not checked, so ``to_integer`` is
  accepted without ``use ieee.numeric_std.all``, and a missing
  ``library ieee;`` clause is not reported, where a VHDL analyzer rejects both.
  A type conversion such as ``unsigned(v)`` is not checked either.
  A unit that calls these subprograms almost always declares a signal or port of
  the matching type, and that type is checked, so the gap shows only in a unit
  that uses the functions on ``integer`` or ``std_logic`` alone. The frontend
  resolves these subprograms by name rather than through the package, which
  makes a precise check hard.
- Library namespace handling is simplified; library names can come from a
  libmap even for a VHDL ``work`` file in a mixed run.
- Some legal constructs are rejected as ``BLKANDNBLK`` or ``ASSIGNIN``.
- A process with a sensitivity list becomes a combinational block when it provably
  behaves like one (see :doc:`architecture`): 8000 ``process(all)`` bodies then verilate
  in about 1 s, and one that reads a memory of 16K words simulates as fast as SystemVerilog.
  Any other keeps the previous value of each signal in its list and compares it in every
  evaluation, all of a memory included, and gets a time-zero initial block (IEEE
  1076-2008 14.7.5.2). A few hundred of them, or one that reads a large memory, simulate
  slowly, and 8000 with a latch each take about 45 s to verilate, 32 s of it in
  ``V3Delayed``, which is quadratic in initial blocks that hold nonblocking assignments.
  The usual reasons are a signal not assigned on every path, a signal the process both
  reads and drives, and an output that depends on an input port of the top and is read by
  a clocked process, unless :vlopt:`--vhdl-comb-inputs` is given. ``--stats`` counts the
  processes made combinational.
- Large memories and some whole-core elaborations can exhaust memory.
- Verilation time also grows with the square of the number of arms in one
  ``case`` statement, or of ``elsif`` alternatives in one chain, in ``V3Const``
  and ``V3Case``. SystemVerilog shows the same growth with the same shapes.
- A top-level ``inout`` read back inside the design depends on a change outside
  the frontend: ``V3Coalesce`` merges an inout with its internal driver, so a
  value driven from outside is lost (``t_tri_inout_top``, a SystemVerilog test,
  fails the same way upstream). This branch keeps inout variables out of
  ``V3Coalesce``; that change needs an upstream fix before the frontend can rely
  on it.
