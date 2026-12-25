.. DESCRIPTION: Verilator: VHDL frontend architecture
   SPDX-FileCopyrightText: 2026-2026 Wilson Snyder
   SPDX-License-Identifier: CC0-1.0

==========================
VHDL frontend architecture
==========================

The VHDL frontend translates VHDL directly into the V3 AST that the rest of
Verilator consumes. No V3 AST node, pass or runtime primitive exists only for
VHDL, and the runtime library is unchanged.

Outside the frontend, file dispatch and ``V3LinkCells`` know about VHDL, and
four other files have small changes: ``V3Width`` scales a delay computed at run
time to the time unit, ``V3Number`` lets a two-state word be read from a
constant that has ``X`` bits in another word, ``V3LinkLevel`` renames a top
port that has its module's name, which a C++ class cannot have as a member, and
``V3Coalesce`` leaves an ``inout`` variable alone, as it is also driven from
outside.

The driver is ``V3VhdlParseImp::finish()``, which calls
``V3VhdlNative::emit(rootp, files)``. From there to the netlist:

.. code-block:: text

   files --> parse --> DesignLibrary --> lowerPackages --> createModules
         --> per-entity lower --> V3 AST --> V3 passes

---------------
Source layout
---------------

======================================================  ============================================
File                                                    Role
======================================================  ============================================
``src/V3VhdlParse.h``, ``.cpp``                         Frontend driver: collects design files
``src/V3VhdlNative.h``, ``.cpp``                        Frontend entry: parse, elaborate, lower
``src/V3VhdlNativeAst.h``                               The frontend's own syntax tree
``src/V3VhdlNativeLexer.cpp``                           Lexer: tokens, including VHDL literals
``src/V3VhdlNativeParse.cpp``                           Parser: design units to ``DesignLibrary``
``src/V3VhdlNativeLower.h``, ``.cpp``                   Public lowering entry point
``src/V3VhdlNativeLower*.cpp``                          Nine per-construct lowering units
``src/V3VhdlNativeLowerImpl.h``                         Shared declarations of the ``Lowering`` pass
``src/V3VhdlNativeTypes.h``                             Value types shared by the lowering units
``src/V3VhdlLink.h``, ``.cpp``                          Checks the emitted AST shape (debug builds)
======================================================  ============================================

The frontend is deliberately two trees rather than one. The parser builds a tree
that models VHDL as written -- design units, declarative parts, statements,
expressions -- and the lowering pass walks it into V3 nodes. Keeping them apart
is what lets a construct be refused with a diagnostic that names the source
before any V3 node exists, and what keeps the parser free of Verilator's
infrastructure.

------------------
The frontend's AST
------------------

``V3VhdlNativeAst.h`` declares the design units and the trees inside them.

Design units, in source order, all in one ``DesignLibrary``:

- ``EntityUnit`` -- ports, generics, and the declarative items every
  architecture of the entity sees.
- ``Architecture`` -- declarative items and concurrent statements.
- ``PackageUnit`` -- a specification or a body; ``isBody`` distinguishes them.
- ``PackageInstance`` -- ``package name is new base generic map (...)``.
- ``ConfigurationUnit`` with its ``ConfigBinding`` list -- what a configuration
  binds, checked against the architecture rather than lowered.
- ``ContextUnit`` -- the clauses of a context declaration.

Statements are ``Stmt``, concurrent statements are ``Concurrent``, and both
carry an ``Expr`` tree. An expression is a tagged node: literals, names,
``PAREN``, ``UNARY``, ``BINARY``, ``INDEX``, ``CALL``, ``SLICE``, ``ATTR``,
``QUAL``, ``SELECTED``, and the three aggregate forms.

One detail matters throughout the lowering: a name with arguments parses as an
``INDEX`` whose prefix is a name, and only becomes a ``CALL`` once the prefix is
known to name a subprogram. Code that looks for a call must therefore consult
the prefix as well as a folded ``CALL`` name.

------------------
Parse
------------------

``parseFile(file, library)`` runs the lexer and the parser over one file and
appends its design units to the library. Context clauses (``library``, ``use``)
are collected per design unit, so each unit carries the packages it can see.

``parseDesignFile`` dispatches on the design-unit keyword: ``entity``,
``architecture``, ``package``, ``configuration``, ``context``, plus the PSL
directives that are skipped. Every construct the frontend does not model is
refused by the lexer, parser, or lowering pass with a diagnostic naming the
construct; most refusal sites are in lowering, so most unsupported features
surface during elaboration.

The parser also carries the checks that need the source form rather than a
lowered value:

- the lexer checks the basic identifier spelling of IEEE 1076-2008 15.4.2
  (leading, trailing and doubled underscores), and a declared name may not be a
  reserved word (15.10). A reserved word that the grammar itself uses -- an
  attribute name, `others` -- stays legal, so the name reader and the
  name-taking helper are separate;
- an association list is either all positional or all named (6.5.7.2), and a
  positional `open` is an unconnected actual like the named form;
- a chain of logical operators of one precedence level needs parentheses unless
  every operator is the same associative one (9.1);
- a use clause carries the one declaration it names, if any, so the lowering can
  import that declaration instead of the whole package (12.4);
- a sensitivity item may name a signal element (a selected, indexed or sliced
  name); the element designator is its own sensitivity item, so the process
  runs on that element's events and not on another element's (11.3).

``checkLibrary`` then walks the parsed units, as a subprogram that is never called is not
lowered: each subprogram declaration needs a body (4.3), the target of a signal assignment
in a subprogram is not a formal of another class (10.5.2.1), and a procedure outside a
process assigns only signal formals, its own or a parent's (10.5.2.2).

-----------
Elaboration
-----------

``V3VhdlNative::emit`` is the ordered part. Order is the design:

1. **Bind entities to architectures.** The last analyzed architecture of an
   entity is the default. A map from entity name to architecture is built once
   and shared.
2. **Elaborate packages.** ``lowerPackages`` fills a ``PackageTable``; a
   package body completes the constants its specification deferred, and a
   generic package is instantiated per binding.
3. **Create one module per entity.** ``createModules`` makes the base module
   before any instance is seen, so an instance can bind to any entity.
4. **Collect unconstrained record marks.** A record port whose element width
   comes from an actual needs the actual, so the marks are recorded before
   lowering.
5. **Lower each entity** into its module, then remove what cannot be
   elaborated: an entity whose generics have no defaults and no binding, or
   whose unconstrained ports no instance fixes, is dropped when its
   specializations exist, and reported otherwise.

The pass is one ``Lowering`` object per module, sharing a ``Design`` context:
the entity and architecture maps, the specialization cache, and the counters
that name specialized modules.

---------
Lowering
---------

``Lowering::emit`` lowers an entity and its architecture into an ``AstModule``.
Its state is what makes VHDL's declarative parts work:

======================================================  ============================================
Member                                                  Meaning
======================================================  ============================================
``m_scope``                                             Objects visible now, by name
``m_types``                                             Types visible now
``m_consts``, ``m_preConsts``                           Integer constants, folded and pre-scanned
``m_realConsts``, ``m_enumConsts``                      Real and enumeration constants
``m_subprograms``                                       Subprograms visible now, by name and frame
``m_moduleScope``                                       The scope of the unit's declarative part
``m_localParts``                                        The scopes of the enclosing nested parts
``m_packageScopes``                                     What the bodies of each package see
``m_loops``                                             Active loops, for ``exit`` and ``next``
``m_initial``                                           Lowering a time-zero prefix
``m_varVals``                                           Inline bindings of a called subprogram
======================================================  ============================================

**Names.** ``lowerExpr`` resolves a ``NAME`` against the inline bindings, the
integer, real and enumeration constants, and then ``m_scope``. Anything else is
an alias, a subprogram call with no parentheses, or an unknown identifier. The
same order is used by the type resolver, so a name means one thing everywhere.
A selected name whose prefix is a package is looked up in that package alone.
``lowerExpr`` returns null only with a diagnostic, as its caller then drops the
statement: it reports the expression itself when nothing else was reported.

**Types.** ``registerTypes`` walks a declarative part and models each type as a
``VType``: ``LOGIC``, ``BIT``, ``BOOLEAN``, ``INT``, ``VECTOR``, ``ARRAY``,
``RECORD``, ``ENUM``, ``REAL``. Registration is deferred per part when a type's
range names a constant the part declares later, and retried when that constant
is elaborated. ``resolveType`` retries a first use the same way, so a type is
never resolved against a half-built part.

**Constants.** A constant is folded at elaboration time. Integer constants go
through ``evalInt``, reals through ``evalReal``, and a constant declared in a
package specification but initialized by a subprogram whose body is in the
package body is deferred to the body's pass. One that reads a signal does not
fold: it becomes a variable set in an ``AstInitialStatic`` at its place among the
declarations. The time-zero run of every process is emitted after all of them.

**Scopes.** A ``ScopeSave`` holds every name table, so ``restoreScope`` changes
what all names mean at once. A subprogram body, the types and defaults of its
formals, and the designator of an alias see what is visible at their declaration,
whoever uses them: ``declaredScope`` gives that scope for a visible subprogram. For
one of a package it is ``packageScope``, built from empty tables out of the
package's own declarations and its ``use`` clauses, once for all calls. A
``SubprogramRef`` names the package or the package instance it came from, as the
instances of a generic package share their declarations. ``PackageInfo`` keeps
what only the body declares apart, so no ``use`` clause imports it.
The interface of an instantiated entity is read in its ``entityScope`` likewise.

**Subprograms.** ``registerSubprograms`` records each declaration with the frame or
the nested part it belongs to; ``visibleSubprograms`` leaves out a declaration that
a homograph in an inner region hides. A pure function with a
body is inlined by ``pushPureCall``: its formals are bound to the actuals and
the body is folded by the statement evaluator, which is how a function call ends
up in a constant, a range or a generate condition. A body holding a ``report``
or ``assert``, or writing a line, is not folded, since its statement has to run once per call: a
call from a process or a concurrent statement expands it as statements instead.
Selection among several declarations of the same name is by the types of the
actuals and then by the type the context expects, and only to choose: a
candidate is excluded only when more than one is visible, so a single candidate
is never validated by the filter.

**Run-time bounds.** The body of a subprogram folds the bounds of its formals, unrolls loops
over them and sizes its locals by them, but those of the actual ``v(i to i + 3)`` are not
static. ``takeOrigin`` therefore records the low bound as an origin and gives the formal
bounds near a large placeholder of that origin. ``evalIndex`` folds sums and differences of
such integers, so an index relative to the formal's own bounds selects a static element, and
two indexes of one origin compare. ``evalInt``, which everything else uses, does not fold a
value that is relative to an origin: ``lowerExpr`` then adds the origin's run-time value.

**Statements.** ``lowerStmt`` dispatches to the lowering for each form. A
process with a sensitivity list becomes a V3 always block that runs on a change
of each listed signal, plus an ``AstInitialStatic`` copy of the body for its
run at time zero; a process that suspends on a wait is split at the wait, with
the statements before it emitted as a time-zero prefix and the rest as the
repeated body. A process with several waits, or a wait inside a compound
statement or a called procedure, is instead one timed block that repeats the
whole body. A bare ``wait;`` reached at run time sets a flag that gates every
later activation, so the process suspends for good. A ``for`` loop whose range
folds is unrolled with the index as a compile-time constant; a range that does
not fold becomes a runtime loop over a fresh integer variable that the body
reads and writes through the scope, with the bound captured into a temporary at
entry so the trip count cannot change. A ``wait for`` becomes an ``AstDelay``
scaled to the module's time unit, defaulting to one picosecond when the design
has no timescale. A ``wait for`` of zero is instead a toggle of a one-bit
helper variable of the process with an ``AstAssignDly``, and an
``AstEventControl`` on its change, so the process resumes once the pending
signal updates are applied; a delay only known at run time selects between the
two with an ``AstIf``. A zero ``after`` in a process body is a delta, and a
longer one there is refused.

**Choice lists.** Every case and selected-assignment choice list is validated
as it lowers: a value covered twice (an overlapping range is one), a second
``others`` arm, and a list without ``others`` that does not cover every value
the selector can take are reported (IEEE 1076-2008 10.9, 10.5.4). Coverage is
computed from the lowered constants: an enumeration's literals, both values of
a bit, or every combination of a bit vector up to 16 bits. A ``std_logic`` selector,
or an array of it, always needs ``others``, as its metavalues are not modelled as
choices.

**Concurrent statements.** ``emitConcurrent`` lowers each statement into the
module. An instantiation either drives the entity's base module or, when it
binds generics or fixes unconstrained ports, a specialization cloned per
binding. A concurrent assignment is a continuous assignment, delayed if it has
an ``after`` clause; a list of waveform elements becomes a timed block that
waits and drives each in turn. A conditional assignment with delays is a process that keeps the pending
transaction of the inertial model and forks its drive. A conversion on the formal side of a port map drives a temporary
that a concurrent assignment converts onto the actual. A whole-port association compares the actual's type with the formal's
before connecting it, and an unassociated or ``open`` input takes the port's
declared default.

**Combinational processes.** A change-sensitive always makes the scheduler keep the
previous value of every signal in the list and compare it in each evaluation, which
for a memory means copying all of it. Once every unit is lowered,
``makeCombProcesses`` therefore turns each process that is provably combinational into
an ``ALWAYS_STAR`` block with blocking assignments and no sensitivity, and drops its
time-zero copy, as the block settles at time zero. The process on its own must be a
function of its sensitivity list, which ``CombBodyVisitor`` checks on the lowered body,
where calls and aliases are already resolved:

- the list covers every bit the body reads, and the body tests no edge or event;
- the body only computes and assigns: no report, file, ``force``, external name or
  ``'Z'``, and no variable that another process uses;
- every variable is assigned before it is read, and every bit of a signal the process
  may drive is assigned on every path, so there is no state and no latch. An element
  written at a run-time index counts as assigned only after a default for the whole;
  the body of a loop that is not unrolled may not run at all;
- the process reads no signal it drives.

The outputs of a combinational block change together with its inputs, where those of a
process change one delta later. ``CombProcesses`` keeps the always where the design can
tell, following signals through combinational logic and port maps, for an entity and not
for each of its instances:

- an output reaches something that reacts to its events: an edge, a sensitivity list, a
  ``wait``, a latch, or a concurrent statement with a side effect such as an assertion;
- an output reaches a register or another event-driven statement, and either comes from
  an input port of the top or from a timed process, which may change in the same delta
  as the clock, or the statement runs on a signal that is itself driven on an event,
  such as a divided clock. A register's asynchronous reset does not count, and
  :vlopt:`--vhdl-comb-inputs` leaves out the input ports of the top;
- an output is on a combinational loop, or another statement drives the same bits, or a
  clocked process drives other bits of the same signal.

**Comparisons with 'Z'.** ``V3Tristate`` compares a signal with ``'Z'`` through its output
enable, which it only drives for a signal that has a tristate driver in the module. Once every
unit is lowered, ``foldHighZCompares`` finds the signals that may be ``'Z'``: the ones a
``'Z'`` constant is assigned to, and what is assigned from or connected to them. A
comparison of anything else with a ``'Z'`` constant folds to false.

**Tristate drivers.** ``V3Tristate`` gives every statement that assigns a ``'Z'`` to a
signal an output enable. Two steps make that fit VHDL processes, and neither touches a
design without such a statement:

- A variable stores 0 for ``'Z'``. ``lowerHighZVariables`` follows the ``'Z'`` constants
  through the variables; one whose value reaches a signal or a comparison with ``'Z'`` gets
  a mask variable, assigned along with it, that tells which bits are ``'Z'``. The signal
  assignment becomes an ``AstBufIf1`` enabled by the inverse of the mask.
- The time-zero run of a process would be a second driver that never changes again.
  ``replaceTimeZeroRuns`` removes it from a process with a sensitivity list that drives a
  signal that may be ``'Z'``, and adds a start signal to the list, which has its only event
  at time zero.

**Driver count.** Once every statement has been emitted, ``checkDrivers`` walks
the module and counts, per bit position, which statement drives each bit of a
signal whose type has no resolution function: two statements on the same bit are
reported (IEEE 1076-2008 6.4.2.3). Bit positions matter because a composite
signal's scalar subelements are separate signals, so element and record-member
writes do not collide; a static element index is folded for the comparison,
while a dynamic one conservatively covers the whole signal. `std_logic` and the
arrays built from it are resolved and exempt.

**Reports and termination.** ``report`` and ``assert`` lower to a display;
``std.env.finish`` and ``std.env.stop`` both lower to ``$finish``, by either
the full or the bare name, and a status argument is ignored: there is no
interactive mode to stop into (IEEE 1076-2008 16.5). A literal message is kept
whole as a string, whatever its characters are -- the parser does not retype it
as a bit string. Any other message is printed part by part: a part fixed at
elaboration is folded into the format, and a run-time one is a display
argument. The severity selects the display type: ``DT_INFO`` for a note,
``DT_WARNING`` and ``DT_ERROR`` for a warning and an error, which ``V3Assert``
turns into the usual time, file and line prefix, and ``DT_FATAL`` for a
failure. Only a failure ends the run: it lowers like ``$fatal``, a ``DT_FATAL``
display and a fatal ``AstStop`` at the statement. A process whose only stopper
is such a failure runs once, at time zero.

--------------------------
The pre-width AST contract
--------------------------

The frontend emits the V3 AST already in the shape ``V3Width`` leaves alone:
data types are canonical, no ``AstParseRef`` or ``childDTypep`` remains, and
every expression and variable has a data type. ``V3VhdlLink`` asserts this
after ``V3LinkCells`` and before ``V3Width``, on the VHDL modules only, since
a mixed design also holds SystemVerilog modules still in parse shape. The
check runs in every debug build and is compiled out of release builds.

---------------------
What it may not do
---------------------

The frontend may not add a V3 AST node, a V3 pass or a runtime primitive. Every
construct is expressed with nodes the middle end already has: ``AstAlways``,
``AstAssign``, ``AstAssignDly``, ``AstIf``, ``AstCase``, ``AstLoop`` with
``AstLoopTest``, ``AstDelay``, ``AstEventControl``, ``AstInitial``, ``AstInitialStatic``,
``AstDisplay``, ``AstStop`` and ``AstFinish``. Where a construct has no such expression, the
frontend refuses it with a diagnostic rather than extending the middle end, and
the finding is recorded instead.

Two consequences follow, and both have caused bugs worth knowing about:

- ``AstInitialStatic`` is the time-zero form and must not contain a delay; a
  timed body needs ``AstInitial``.
- ``AstNode::addNext`` requires its first node, so an empty statement list is a
  head, not a gap to be linked into.

---------------
Testing
---------------

Every construct the frontend supports is pinned by a test in ``test_regress/t``
that fails without it. The tests check themselves, in VHDL or in a C++ harness,
and invoke no external simulator; ``nodist/vhdl_cross_check.py`` compares them
with GHDL and NVC. The supported subset and its known divergences
are documented in :doc:`limitations`.
