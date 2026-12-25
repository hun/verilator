// -*- mode: C++; c-file-style: "cc-mode" -*-
//*************************************************************************
// DESCRIPTION: Verilator: Self-contained VHDL frontend: lowering to the AST
//
// Code available from: https://verilator.org
//
//*************************************************************************
//
// This program is free software; you can redistribute it and/or modify it
// under the terms of either the GNU Lesser General Public License Version 3
// or the Perl Artistic License Version 2.0.
// SPDX-FileCopyrightText: 2026-2026 Wilson Snyder
// SPDX-License-Identifier: LGPL-3.0-only OR Artistic-2.0
//
//*************************************************************************
//
// Lowers VHDL processes, sensitivity lists and clocked idioms
//
//*************************************************************************

#include "V3PchAstNoMT.h"  // VL_MT_DISABLED_CODE_UNIT

#include "V3Container.h"
#include "V3Error.h"
#include "V3FileLine.h"
#include "V3Graph.h"
#include "V3Stats.h"
#include "V3VhdlNativeLower.h"
#include "V3VhdlNativeLowerImpl.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace vhdlnative {

void Lowering::lowerProcess(const Process& process) {
    m_edgeAsLevel = false;
    m_edgeAsPrev = false;
    m_edgePrevVars.clear();
    // Tracked variable values hold only within one process
    struct VarValsScope final {
        std::map<std::string, ExprP>& vals;  // Process variable values, cleared on entry
        explicit VarValsScope(std::map<std::string, ExprP>& vals_)
            : vals{vals_} {
            vals.clear();
        }
        ~VarValsScope() { vals.clear(); }
    } varValsScope{m_varVals};
    if (!process.hasSensitivity) {
        lowerWaitProcess(process);
        return;
    }
    // The process declarative part declares variables that hide module-level names
    const ScopeGuard scopeGuard{*this};
    emitProcessDecls(process);
    std::vector<AstVar*> sensVars;
    if (!resolveProcessSensitivity(process, sensVars)) return;
    // A process runs on every event of its sensitivity list, so an edge call must not
    // become a constant. A whole-signal edge is the signal's level when it is the only
    // sensitivity; a signal-element event and multi-sensitivity edges compare with the
    // previous value, which needs the previous-value variables maintained below.
    const bool hasEdges = stmtsContainEdge(process.body);
    const std::size_t sensCount = sensVars.size() + process.sensitivityElems.size();
    m_edgeAsLevel = hasEdges && sensCount == 1;
    m_edgeAsPrev = hasEdges && sensCount > 1;
    if (lowerFlopIdiom(process)) { return; }

    m_edges.clear();
    m_initial = false;
    m_varVals.clear();
    for (AstNodeExpr* const readp : m_externalReads) readp->deleteTree();
    m_externalReads.clear();
    m_recordExternals = true;
    m_prevTracked = true;
    AstNodeStmt* bodyp = lowerStmtList(process.body);
    m_prevTracked = false;
    m_recordExternals = false;
    const std::vector<Edge> edges = m_edges;
    m_edges.clear();
    // Record the current signal values for the next run's edge detection
    AstNodeStmt* initPrevsp = nullptr;
    for (const auto& entry : m_edgePrevVars) {
        AstNodeExpr* const lhsp = new AstVarRef{process.flp, entry.second, VAccess::WRITE};
        AstNodeExpr* const rhsp = new AstVarRef{process.flp, entry.first, VAccess::READ};
        initPrevsp = initPrevsp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(
                                      initPrevsp, new AstAssign{process.flp, lhsp, rhsp})
                                : new AstAssign{process.flp, lhsp, rhsp};
    }
    if (!m_edgePrevVars.empty() && bodyp && initPrevsp) {
        bodyp = AstNode::addNext(bodyp, initPrevsp->cloneTree(true));
    }
    m_initial = true;
    m_prevTracked = true;
    m_varVals.clear();
    AstNodeStmt* initp = lowerStmtList(process.body);
    m_prevTracked = false;
    m_initial = false;
    if (!m_edgePrevVars.empty() && initp && initPrevsp) {
        initp = AstNode::addNext(initp, initPrevsp);
        initPrevsp = nullptr;
    }
    if (initPrevsp) initPrevsp->deleteTree();

    if (process.sensitivityAll && bodyp) sensVars = bodySignals(bodyp);
    bool bad = false;
    for (const Edge& edge : edges) {
        if (std::find(sensVars.begin(), sensVars.end(), edge.varp) == sensVars.end()) {
            unsupportedError(process.flp, "clock edge on a signal outside the sensitivity list");
            bad = true;
        }
    }
    if (bad) {
        if (bodyp) bodyp->deleteTree();
        if (initp) initp->deleteTree();
        return;
    }

    AstSenItem* itemsp = nullptr;
    if (!buildProcessSensitivity(process, sensVars, edges, itemsp)) {
        if (bodyp) bodyp->deleteTree();
        if (initp) initp->deleteTree();
        return;
    }
    AstAlways* alwaysp = nullptr;
    if (bodyp && itemsp) {
        alwaysp = new AstAlways{process.flp, VAlwaysKwd::ALWAYS,
                                new AstSenTree{process.flp, itemsp}, bodyp};
        m_modp->addStmtsp(alwaysp);
    } else if (itemsp) {
        itemsp->deleteTree();
    } else if (bodyp) {
        bodyp->deleteTree();  // A process(all) that reads no signal never resumes
    }
    if (!initp) return;
    // VHDL executes a process once at time zero, before any sensitivity event, and the
    // initial combination is visible to the testbench after the first eval
    AstInitialStatic* const initialp = new AstInitialStatic{process.flp, initp};
    m_modp->addStmtsp(initialp);
    if (alwaysp && edges.empty()) { m_designp->levelProcesses.emplace(alwaysp, initialp); }
}

bool Lowering::resolveProcessSensitivity(const Process& process, std::vector<AstVar*>& sensVars) {
    // process(all) is sensitive to every signal it reads, including any clock, so
    // a clock edge in the body cannot become an edge-triggered always block
    if (process.sensitivityAll && stmtsContainEdge(process.body)) {
        unsupportedError(process.flp, "clock edge in a process(all)");
        return false;
    }
    for (const std::string& name : process.sensitivity) {
        Expr nameExpr{Expr::NAME};
        nameExpr.flp = process.flp;
        nameExpr.text = name;
        nameExpr.spelling = name;
        AstVar* const varp = lookupVar(nameExpr);
        if (!varp) {
            process.flp->v3error("VHDL: unknown signal '" + name + "' in a sensitivity list.");
            return false;
        }
        // A variable is not a signal, so it never becomes a sensitivity item
        if (!m_variables.count(varp)) sensVars.push_back(varp);
    }
    return true;
}

std::vector<AstVar*> Lowering::bodySignals(AstNodeStmt* bodyp) const {
    // The body only assigns its own temporaries immediately, besides variables
    std::unordered_set<const AstVar*> seen;
    bodyp->foreachAndNext([&](AstAssign* assignp) {
        assignp->lhsp()->foreach([&](AstVarRef* refp) {
            if (refp->access().isWriteOrRW()) seen.insert(refp->varp());
        });
    });
    std::vector<AstVar*> signals;
    bodyp->foreachAndNext([&](AstVarRef* refp) {
        if (!refp->access().isReadOrRW() || m_variables.count(refp->varp())) return;
        if (seen.insert(refp->varp()).second) signals.push_back(refp->varp());
    });
    return signals;
}

bool Lowering::buildProcessSensitivity(const Process& process,
                                       const std::vector<AstVar*>& sensVars,
                                       const std::vector<Edge>& edges, AstSenItem*& itemsp) {
    for (AstVar* const varp : sensVars) {
        VEdgeType type = VEdgeType::ET_CHANGED;
        if (!m_edgeAsLevel && !m_edgeAsPrev) {
            for (const Edge& edge : edges) {
                if (edge.varp == varp) type = edge.type;
            }
        }
        AstSenItem* const itemp
            = new AstSenItem{process.flp, type, new AstVarRef{process.flp, varp, VAccess::READ}};
        itemsp = itemsp ? AstNode::addNext<AstSenItem, AstSenItem>(itemsp, itemp) : itemp;
    }
    // An element designator denotes a subelement signal: the process runs when that
    // element changes, so the element expression is its sensitivity item
    bool sensBad = false;
    for (const ExprP& elemp : process.sensitivityElems) {
        const Expr* namep = elemp.get();
        while (namep && namep->kind != Expr::NAME) namep = namep->a.get();
        if (namep && m_variables.count(lookupVar(*namep))) {
            process.flp->v3error("VHDL: sensitivity element '" + elemp->spelling
                                 + "' is not a signal.");
            sensBad = true;
            break;
        }
        AstNodeExpr* const exprp = lowerDesignator(*elemp, false);
        if (!exprp) {
            sensBad = true;
            break;
        }
        AstSenItem* const itemp = new AstSenItem{process.flp, VEdgeType::ET_CHANGED, exprp};
        itemsp = itemsp ? AstNode::addNext<AstSenItem, AstSenItem>(itemsp, itemp) : itemp;
    }
    // process(all) also runs when an object it reads in another unit changes
    for (AstNodeExpr* const readp : m_externalReads) {
        if (!process.sensitivityAll || sensBad) {
            readp->deleteTree();
            continue;
        }
        AstSenItem* const itemp = new AstSenItem{process.flp, VEdgeType::ET_CHANGED, readp};
        itemsp = itemsp ? AstNode::addNext<AstSenItem, AstSenItem>(itemsp, itemp) : itemp;
    }
    m_externalReads.clear();
    if (sensBad) {
        if (itemsp) itemsp->deleteTree();
        return false;
    }
    return true;
}

//! The asynchronous-reset flip-flop idiom a process writes:
//! `if rst = <active> then <reset values> elsif rising_edge(clk) then <clocked> end if`.
//! Emitting it as an edge-triggered always puts the clock in the block's sensitivity,
//! where the scheduler keeps it, and the level test inside the body cannot be folded away.
bool Lowering::lowerFlopIdiom(const Process& process) {
    if (process.body.size() != 1 || !process.body[0]) return false;
    const Stmt& ifStmt = *process.body[0];
    if (ifStmt.kind != Stmt::IF || ifStmt.branches.size() != 2) return false;
    // The test and the edge are usually written in parentheses: `if (rst = '0') then`
    const auto unwrap = [](const Expr* exprp) {
        while (exprp && exprp->kind == Expr::PAREN && exprp->a) exprp = exprp->a.get();
        return exprp;
    };
    const Expr* const testp = unwrap(ifStmt.branches[0].first.get());  // `rst = '0'`
    const Expr* const edgep = unwrap(ifStmt.branches[1].first.get());  // `rising_edge(clk)`
    if (!testp || !edgep) return false;
    if (edgep->kind != Expr::INDEX || !edgep->a || edgep->a->kind != Expr::NAME
        || edgep->args.size() != 1 || !edgep->args[0] || edgep->args[0]->kind != Expr::NAME) {
        return false;
    }
    const bool rising = edgep->a->text == "rising_edge";
    if (!rising && edgep->a->text != "falling_edge") return false;
    if (testp->kind != Expr::BINARY || (testp->text != "=" && testp->text != "/=") || !testp->a
        || !testp->b) {
        return false;
    }
    const Expr* namep = nullptr;
    const Expr* levelp = nullptr;
    if (unwrap(testp->a.get())->kind == Expr::NAME) {
        namep = unwrap(testp->a.get());
        levelp = unwrap(testp->b.get());
    } else if (unwrap(testp->b.get())->kind == Expr::NAME) {
        namep = unwrap(testp->b.get());
        levelp = unwrap(testp->a.get());
    } else {
        return false;
    }
    if (levelp->kind != Expr::CHAR_LIT || (levelp->charValue != '0' && levelp->charValue != '1')) {
        return false;
    }
    // The process must be sensitive to exactly the reset and the clock, so that those two
    // edges are all it can be woken by
    const std::string& resetName = namep->text;
    const std::string& clockName = edgep->args[0]->text;
    if (process.sensitivity.size() != 2 || resetName == clockName
        || std::find(process.sensitivity.begin(), process.sensitivity.end(), resetName)
               == process.sensitivity.end()
        || std::find(process.sensitivity.begin(), process.sensitivity.end(), clockName)
               == process.sensitivity.end()) {
        return false;
    }
    Expr resetNameExpr{Expr::NAME};
    resetNameExpr.flp = process.flp;
    resetNameExpr.text = resetName;
    resetNameExpr.spelling = namep->spelling;
    AstVar* const resetVarp = lookupVar(resetNameExpr);
    Expr clockNameExpr{Expr::NAME};
    clockNameExpr.flp = process.flp;
    clockNameExpr.text = clockName;
    clockNameExpr.spelling = edgep->args[0]->spelling;
    AstVar* const clockVarp = lookupVar(clockNameExpr);
    if (!resetVarp || !clockVarp) return false;
    // `rst = '0'` and `rst /= '1'` test the active level, `rst = '1'` and `rst /= '0'` the
    // other one
    const bool activeLow = (levelp->charValue == '0') == (testp->text == "=");
    // The edge test is the sensitivity now, so the branches never see it; an edge call
    // that remains in a branch is that signal's level on the edge
    m_edgeAsLevel = true;
    m_edgeAsPrev = false;
    m_initial = false;
    m_varVals.clear();
    AstNodeStmt* const clockedp = lowerStmtList(ifStmt.branches[1].second);
    AstNodeStmt* const resetp = lowerStmtList(ifStmt.branches[0].second);
    AstNodeExpr* const condp = lowerCond(*testp);
    if (!clockedp || !resetp || !condp) {
        if (clockedp) clockedp->deleteTree();
        if (resetp) resetp->deleteTree();
        if (condp) condp->deleteTree();
        return true;  // The failure is reported; the caller must not lower the body again
    }
    AstSenItem* itemsp
        = new AstSenItem{process.flp, rising ? VEdgeType::ET_POSEDGE : VEdgeType::ET_NEGEDGE,
                         new AstVarRef{process.flp, clockVarp, VAccess::READ}};
    itemsp = AstNode::addNext<AstSenItem, AstSenItem>(
        itemsp,
        new AstSenItem{process.flp, activeLow ? VEdgeType::ET_NEGEDGE : VEdgeType::ET_POSEDGE,
                       new AstVarRef{process.flp, resetVarp, VAccess::READ}});
    AstNodeStmt* const bodyp = new AstIf{process.flp, condp, resetp, clockedp};
    m_modp->addStmtsp(new AstAlways{process.flp, VAlwaysKwd::ALWAYS,
                                    new AstSenTree{process.flp, itemsp}, bodyp});
    // A VHDL process runs once at time zero, when the clock has not had an edge: only a
    // reset that is already active assigns anything
    m_initial = true;
    m_varVals.clear();
    AstNodeStmt* const initp = lowerStmtList(process.body);
    m_initial = false;
    if (initp) m_modp->addStmtsp(new AstInitialStatic{process.flp, initp});
    return true;
}

Lowering::ScopeSave Lowering::saveScope() {
    ScopeSave saved;
    saved.scope = m_scope.snapshot();
    saved.consts = m_consts.snapshot();
    saved.preConsts = m_preConsts.snapshot();
    saved.types = m_types.snapshot();
    saved.ambiguousTypes = m_ambiguousTypes.snapshot();
    saved.ambiguousObjects = m_ambiguousObjects.snapshot();
    saved.ambiguousLiterals = m_ambiguousLiterals.snapshot();
    saved.useImported = m_useImported.snapshot();
    saved.objectFrom = m_objectFrom.snapshot();
    saved.constValues = m_constValues.snapshot();
    saved.constTypes = m_constTypes.snapshot();
    saved.enumConsts = m_enumConsts.snapshot();
    saved.subprograms = m_subprograms.snapshot();
    saved.components = m_components.snapshot();
    saved.stdUses = m_stdUses.snapshot();
    return saved;
}

void Lowering::restoreScope(const ScopeSave& saved) {
    m_actualTypes.clear();
    m_scope = saved.scope;
    m_consts = saved.consts;
    m_preConsts = saved.preConsts;
    m_types = saved.types;
    m_ambiguousTypes = saved.ambiguousTypes;
    m_ambiguousObjects = saved.ambiguousObjects;
    m_ambiguousLiterals = saved.ambiguousLiterals;
    m_useImported = saved.useImported;
    m_objectFrom = saved.objectFrom;
    m_constValues = saved.constValues;
    m_constTypes = saved.constTypes;
    m_enumConsts = saved.enumConsts;
    m_subprograms = saved.subprograms;
    m_components = saved.components;
    m_stdUses = saved.stdUses;
}

//! Declare the types, constants and variables of a process declarative part
void Lowering::emitProcessDecls(const Process& process) {
    // A type or subtype in the same declarative part may name a constant declared there
    preScanIntConstants(process.decls);
    registerTypes(process.types, process.decls);
    registerSubprograms(process.subprograms, -1, true);
    // An alias names a designator, which may be a signal the loop below declares
    for (const AliasDecl& alias : process.aliases) {
        if (!alias.hasSignature) registerAlias(alias);
    }
    for (const Decl& decl : process.decls) {
        if (decl.kind == Decl::CONSTANT) {
            emitConstant(decl.names, decl.type, decl.init.get(), decl.flp, false);
            continue;
        }
        VType type;
        if (!resolveType(decl.type, type)) continue;
        if (rejectUnmodelledObject(type, decl.flp)) continue;
        for (const auto& name : decl.names) {
            if (!reserveName(name.first, name.second, decl.flp)) continue;
            // Mangle so the same variable name in two processes stays distinct
            const std::string mangled = "__Vvar_" + std::to_string(++m_varSeq) + "__" + name.first;
            AstVar* const varp = new AstVar{decl.flp, VVarType::VAR, mangled, type.dtp};
            traceDeclared(varp);
            m_modp->addStmtsp(varp);
            m_actualTypes.clear();
            m_scope[name.first] = VarInfo{varp, type};
            m_variables.insert(varp);
            if (decl.kind == Decl::FILE) {
                // `open mode is name` opens the file when the process starts
                if (decl.init) {
                    if (AstNodeStmt* const openp
                        = makeFileOpen(decl.flp, varp, *decl.init, decl.fileMode)) {
                        m_modp->addStmtsp(new AstInitialStatic{decl.flp, openp});
                    }
                }
                continue;
            }
            if (!decl.init) continue;
            AstNodeExpr* const lhsp = new AstVarRef{decl.flp, varp, VAccess::WRITE};
            AstNodeExpr* rhsp = lowerExpr(*decl.init, &type);
            if (!rhsp) {
                lhsp->deleteTree();
                continue;
            }
            if (!valueConforms(type, *decl.init, "initial value")) {
                rhsp->deleteTree();
                lhsp->deleteTree();
                continue;
            }
            rhsp = resizeExpr(rhsp, type, decl.flp);
            m_modp->addStmtsp(new AstInitialStatic{decl.flp, new AstAssign{decl.flp, lhsp, rhsp}});
        }
    }
    finishDeferredTypes();
}

//! Register a declared name; a local declaration hides a name from a used package
bool Lowering::reserveName(const std::string& folded, const std::string& spelling, FileLine* flp) {
    m_actualTypes.clear();
    // A local declaration hides the use-visible names, and an ambiguity between them goes
    // with them (IEEE 1076-2008 12.4)
    declareName(folded);
    if (m_imported.erase(folded)) {  // The local declaration shadows the package member
        m_consts.erase(folded);
        m_constValues.erase(folded);
        m_constTypes.erase(folded);
        m_enumConsts.erase(folded);
        m_ambiguousLiterals.erase(folded);
        m_realConsts.erase(folded);
        m_types.erase(folded);
        return true;
    }
    if (m_scope.count(folded) || m_consts.count(folded) || m_constValues.count(folded)
        || m_enumConsts.count(folded) || m_realConsts.count(folded) || m_types.count(folded)) {
        flp->v3error("VHDL: duplicate declaration of '" + spelling + "'.");
        return false;
    }
    return true;
}

//######################################################################
// Combinational processes
//
// A process that is a pure function of the signals it is sensitive to can be a combinational
// block, which the scheduler orders and runs without comparing each signal with its previous
// value. Its outputs then change together with its inputs rather than one delta later, so it
// also must not matter to the rest of the design when, within a time step, they change.

namespace {

using VarBits = std::unordered_map<AstVar*, VIntervalSet<uint64_t>>;

//! Bits of its variable a reference selects; `exact` is false when that is an upper bound
VIntervalSet<uint64_t> refBits(AstVarRef* refp, bool& exact) {
    int lsb = 0;
    int width = 0;
    exact = selectedBits(refp, lsb, width);
    return {static_cast<uint64_t>(lsb), static_cast<uint64_t>(lsb) + std::max(width, 1)};
}

//######################################################################
// Follow a process body in execution order, to find what it reads before assigning it and what
// some path leaves unassigned

class CombBodyVisitor final : public VNVisitorConst {
    // STATE
    bool m_pure = true;  // The body only computes and assigns
    bool m_inTarget = false;  // Under the target of an assignment
    std::vector<AstVarRef*> m_targetps;  // References the current assignment writes
    std::vector<VarBits> m_assigned;  // Bits assigned on the current path, by enclosing branch
    std::unordered_set<AstVar*> m_signalps;  // Signals the body drives
    std::unordered_set<AstVar*> m_variableps;  // Variables and temporaries the body assigns
    std::unordered_set<AstVar*> m_readps;  // Everything the body reads
    VarBits m_written;  // Bits the body may assign
    VarBits m_early;  // Bits the body may read before assigning them

    // METHODS
    //! Bits every branch assigns are assigned after the statement
    void mergeBranches(std::vector<VarBits>& branches) {
        for (const auto& entry : branches.front()) {
            VIntervalSet<uint64_t> common = entry.second;
            for (std::size_t i = 1; i < branches.size(); ++i) {
                const auto it = branches[i].find(entry.first);
                if (it == branches[i].end()) {
                    common = {};
                    break;
                }
                common = common.minus(common.minus(it->second));
            }
            if (!common.empty()) m_assigned.back()[entry.first].add(common);
        }
    }
    VarBits iterateBranch(AstNode* nodep) {
        m_assigned.emplace_back();
        iterateAndNextConstNull(nodep);
        VarBits result = std::move(m_assigned.back());
        m_assigned.pop_back();
        return result;
    }

    // VISITORS
    void visit(AstVarRef* nodep) override {
        if (nodep->access().isWriteOrRW()) {
            if (!m_inTarget) m_pure = false;
            m_targetps.push_back(nodep);
            return;
        }
        m_readps.insert(nodep->varp());
        bool exact = false;
        VIntervalSet<uint64_t> bits = refBits(nodep, exact);
        for (const VarBits& assigned : m_assigned) {
            const auto it = assigned.find(nodep->varp());
            if (it != assigned.end()) bits = bits.minus(it->second);
        }
        if (!bits.empty()) m_early[nodep->varp()].add(bits);
    }
    void visit(AstNodeAssign* nodep) override {
        if (nodep->timingControlp() || !(VN_IS(nodep, Assign) || VN_IS(nodep, AssignDly))) {
            m_pure = false;
            return;
        }
        iterateConst(nodep->rhsp());
        {
            VL_RESTORER(m_inTarget);
            m_inTarget = true;
            iterateConst(nodep->lhsp());
        }
        for (AstVarRef* const refp : m_targetps) {
            AstVar* const varp = refp->varp();
            (VN_IS(nodep, AssignDly) ? m_signalps : m_variableps).insert(varp);
            bool exact = false;
            const VIntervalSet<uint64_t> bits = refBits(refp, exact);
            m_written[varp].add(bits);
            if (exact) m_assigned.back()[varp].add(bits);
        }
        m_targetps.clear();
    }
    void visit(AstIf* nodep) override {
        iterateConst(nodep->condp());
        std::vector<VarBits> branches;
        branches.push_back(iterateBranch(nodep->thensp()));
        branches.push_back(iterateBranch(nodep->elsesp()));
        mergeBranches(branches);
    }
    void visit(AstCase* nodep) override {
        iterateConst(nodep->exprp());
        // The choices cover every value of the selector (IEEE 1076-2008 10.9)
        std::vector<VarBits> branches;
        for (AstCaseItem* itemp = nodep->itemsp(); itemp;
             itemp = VN_AS(itemp->nextp(), CaseItem)) {
            branches.push_back(iterateBranch(itemp->stmtsp()));
        }
        mergeBranches(branches);
    }
    void visit(AstLoop* nodep) override {
        iterateBranch(nodep->stmtsp());  // May run no iteration
    }
    void visit(AstLoopTest* nodep) override { iterateConst(nodep->condp()); }
    void visit(AstNodeStmt*) override { m_pure = false; }
    void visit(AstConst* nodep) override {
        if (nodep->num().hasZ()) m_pure = false;  // Tristate driver
    }
    void visit(AstNode* nodep) override {
        // The signal an external name denotes is not known yet
        if (!nodep->isPure() || !nodep->isPredictOptimizable() || VN_IS(nodep, ParseRef)) {
            m_pure = false;
        }
        iterateChildrenConst(nodep);
    }

public:
    // CONSTRUCTORS
    explicit CombBodyVisitor(AstAlways* nodep) {
        m_assigned.emplace_back();
        iterateAndNextConstNull(nodep->stmtsp());
    }
    ~CombBodyVisitor() override = default;

    // ACCESSORS
    const std::unordered_set<AstVar*>& signalps() const { return m_signalps; }
    const std::unordered_set<AstVar*>& variableps() const { return m_variableps; }
    const VarBits& written() const { return m_written; }
    const VarBits& early() const { return m_early; }

    //! Whether each run computes every signal it drives anew from what other statements drive
    bool isFunction() const {
        if (!m_pure) return false;
        const VarBits& assigned = m_assigned.back();
        for (AstVar* const varp : m_signalps) {
            if (varp->direction().isInout() || m_variableps.count(varp) || m_readps.count(varp)) {
                return false;
            }
            const auto it = assigned.find(varp);
            if (it == assigned.end()) return false;
            if (!m_written.at(varp).minus(it->second).empty()) return false;  // Latch
        }
        return std::none_of(m_variableps.begin(), m_variableps.end(),
                            [this](AstVar* varp) { return m_early.count(varp); });
    }
};

//######################################################################
// Find and convert the combinational processes of the whole design

class CombProcesses final {
    // TYPES
    //! A statement of a module, or a port association, which connects like an assignment
    struct Block final {
        AstNode* nodep;  // The statement or pin
        AstInitialStatic* initp = nullptr;  // The time-zero run of a level-sensitive process
        std::unique_ptr<CombBodyVisitor> bodyp;  // Set while the process is a candidate
        bool comb = false;  // Combinational as emitted
        bool event = false;  // An event resumes it
        bool timed = false;  // A delay resumes it, or it runs once after time zero starts
        bool delta = false;  // A delay that may be zero resumes it
        bool observer = false;  // Every event of what it reads matters
        std::vector<AstVar*> triggerps;  // Signals whose events resume it
        std::vector<AstVar*> readps;  // Variables it reads
        std::vector<AstVar*> writeps;  // Variables it writes
        explicit Block(AstNode* nodep_)
            : nodep{nodep_} {}
        bool isComb() const { return comb || bodyp; }
    };
    //! One reference that writes a variable
    struct Write final {
        std::size_t block;  // Index of the writing block
        VIntervalSet<uint64_t> bits;  // Bits it may write
        bool immediate;  // By a variable assignment, unless a delay applies
    };
    //! What a variable is connected to through combinational logic
    enum Mark : uint8_t {
        FROM_EVENT = 1,  // Driven by a statement that an event resumes
        FROM_TIME = 2,  // Driven from outside the design, or by a statement a delay resumes
        TO_TRIGGER = 4,  // Its events matter
        TO_SAMPLE = 8,  // Read by a statement that an event resumes
        TO_LATE_SAMPLE = 16  // Read by a statement that a signal driven on an event resumes
    };

    // STATE
    const Design& m_design;  // Records the level-sensitive processes
    std::vector<Block> m_blocks;  // Statements of the design
    std::unordered_map<AstVar*, std::vector<Write>> m_writes;  // Writes of each variable
    std::unordered_map<AstVar*, std::size_t> m_userBlock;  // The first block using a variable
    std::unordered_set<AstVar*> m_sharedps;  // Variables several blocks use
    std::unordered_set<AstVar*> m_initializedps;  // Variables with a declared initial value
    std::unordered_set<AstVar*> m_inputps;  // Input ports no instance in the design drives
    std::unordered_set<std::string> m_externalNames;  // Objects that external names denote
    std::vector<AstVar*> m_externalps;  // Variables with such a name
    V3Graph m_graph;  // Combinational connections of the variables
    std::unordered_map<AstVar*, V3GraphVertex*> m_vertexps;  // Vertex of each variable
    std::size_t m_converted = 0;  // Statistic

    // METHODS
    void addRef(AstVarRef* refp, bool write, bool immediate) {
        AstVar* const varp = refp->varp();
        const std::size_t index = m_blocks.size() - 1;
        if (m_userBlock.emplace(varp, index).first->second != index) m_sharedps.insert(varp);
        if (!write) {
            m_blocks.back().readps.push_back(varp);
            return;
        }
        m_blocks.back().writeps.push_back(varp);
        bool exact = false;
        m_writes[varp].push_back({index, refBits(refp, exact), immediate});
    }
    void addPin(AstPin* pinp) {
        AstVar* const portp = pinp->modVarp();
        if (!portp || !pinp->exprp()) return;
        const bool in = portp->isNonOutput();
        const bool out = portp->isWritable();
        m_blocks.emplace_back(pinp);
        Block& block = m_blocks.back();
        // Any statement may drive either side of an inout, at any time
        block.comb = !(in && out);
        block.event = block.timed = block.observer = in && out;
        if (in) {
            m_inputps.erase(portp);
            block.writeps.push_back(portp);
            const uint64_t width = std::max(portp->width(), 1);
            m_writes[portp].push_back({m_blocks.size() - 1, {0, width}, false});
        }
        if (out) block.readps.push_back(portp);
        pinp->exprp()->foreach([&](AstVarRef* refp) {
            if (in) addRef(refp, false, false);
            if (out) addRef(refp, true, false);
        });
    }
    void addDelay(Block& block, const AstDelay* delayp) const {
        const AstTimeImport* const timep = VN_CAST(delayp->lhsp(), TimeImport);
        const AstConst* const constp = timep ? VN_CAST(timep->lhsp(), Const) : nullptr;
        block.timed = true;
        if (!constp || constp->num().toDouble() <= 0) block.event = block.delta = true;
    }
    void addStmt(AstNode* nodep) {
        m_blocks.emplace_back(nodep);
        Block& block = m_blocks.back();
        const auto it = m_design.levelProcesses.find(nodep);
        if (it != m_design.levelProcesses.end()) block.initp = it->second;
        bool pure = true;
        bool immediate = false;  // Under a variable assignment
        nodep->foreach([&](AstNode* subp) {
            if (VN_IS(subp, NodeStmt)) immediate = VN_IS(subp, Assign);
            if (AstVarRef* const refp = VN_CAST(subp, VarRef)) {
                if (refp->access().isReadOrRW()) addRef(refp, false, false);
                if (refp->access().isWriteOrRW()) addRef(refp, true, immediate);
            } else if (AstSenItem* const itemp = VN_CAST(subp, SenItem)) {
                block.event = true;
                itemp->foreach([&](AstVarRef* refp) { block.triggerps.push_back(refp->varp()); });
            } else if (const AstDelay* const delayp = VN_CAST(subp, Delay)) {
                addDelay(block, delayp);
            } else if (subp->dtypep() && (VN_IS(subp, Dot) || VN_IS(subp, ParseRef))) {
                // Only an external name already has its type before linking
                const AstDot* const dotp = VN_CAST(subp, Dot);
                m_externalNames.insert((dotp ? dotp->rhsp() : subp)->name());
            } else if (!subp->isPure()) {
                pure = false;
            }
        });
        const AstAlways* const alwaysp = VN_CAST(nodep, Always);
        block.comb = alwaysp && !block.event && !block.timed;
        block.observer = block.comb && (!pure || alwaysp->keyword() == VAlwaysKwd::ALWAYS_LATCH);
        // A time-zero run is over before the first event
        if (!block.comb && !block.event && !VN_IS(nodep, InitialStatic)) block.timed = true;
    }
    void collect(AstNetlist* rootp) {
        std::unordered_set<const AstNode*> initps;
        for (const auto& entry : m_design.levelProcesses) initps.insert(entry.second);
        const auto isInitialValue = [](const AstNode* nodep) {
            return VN_IS(nodep, InitialStatic)
                   && !nodep->exists([](const AstAssignDly*) { return true; });
        };
        rootp->foreach([this](AstVar* varp) {
            if (varp->isNonOutput()) m_inputps.insert(varp);
        });
        for (AstNodeModule* const modp : rootp->modulespList()) {
            for (AstNode* nodep = modp->stmtsp(); nodep; nodep = nodep->nextp()) {
                if (AstCell* const cellp = VN_CAST(nodep, Cell)) {
                    for (AstPin* pinp = cellp->pinsp(); pinp; pinp = VN_AS(pinp->nextp(), Pin)) {
                        addPin(pinp);
                    }
                } else if (VN_IS(nodep, Var) || initps.count(nodep)) {
                    continue;
                } else if (isInitialValue(nodep)) {
                    nodep->foreach(
                        [this](AstVarRef* refp) { m_initializedps.insert(refp->varp()); });
                } else {
                    addStmt(nodep);
                }
            }
        }
        if (m_externalNames.empty()) return;
        rootp->foreach([this](AstVar* varp) {
            if (m_externalNames.count(varp->name())) m_externalps.push_back(varp);
        });
    }

    //! Whether a variable never changes after time zero
    bool isConstant(AstVar* varp) const {
        if (m_inputps.count(varp)) return false;
        if (std::count(m_externalps.begin(), m_externalps.end(), varp)) return false;
        const auto it = m_writes.find(varp);
        return it == m_writes.end()
               || std::all_of(it->second.begin(), it->second.end(), [this](const Write& write) {
                      const Block& writer = m_blocks[write.block];
                      return writer.comb && writer.readps.empty();
                  });
    }
    //! Whether the process alone is a function of the signals it is sensitive to
    bool isCandidate(const Block& block) const {
        const CombBodyVisitor& body = *block.bodyp;
        if (!body.isFunction()) return false;
        for (AstVar* const varp : body.variableps()) {
            if (m_sharedps.count(varp)) return false;
        }
        VarBits listed;  // Bits whose events the sensitivity list names
        VN_AS(block.nodep, Always)->sentreep()->foreach([&](AstVarRef* refp) {
            bool exact = false;
            const VIntervalSet<uint64_t> bits = refBits(refp, exact);
            if (exact) listed[refp->varp()].add(bits);
        });
        for (const auto& entry : body.early()) {
            const auto it = m_writes.find(entry.first);
            // A shared variable has no events
            if (it != m_writes.end()
                && std::any_of(it->second.begin(), it->second.end(), [this](const Write& write) {
                       return write.immediate && !m_blocks[write.block].comb;
                   })) {
                return false;
            }
            if (!entry.second.minus(listed[entry.first]).empty() && !isConstant(entry.first)) {
                return false;
            }
        }
        return true;
    }

    V3GraphVertex* vertexp(AstVar* varp) {
        V3GraphVertex*& vtxp = m_vertexps[varp];
        if (!vtxp) vtxp = new V3GraphVertex{&m_graph};
        return vtxp;
    }
    //! Mark the variables, and all they connect to in the given direction
    template <GraphWay::en N_Way>
    void mark(const std::vector<AstVar*>& varps, Mark bit) {
        std::vector<V3GraphVertex*> todo;
        const auto visit = [&](V3GraphVertex* vtxp) {
            if (vtxp->user() & bit) return;
            vtxp->user(vtxp->user() | bit);
            todo.push_back(vtxp);
        };
        for (AstVar* const varp : varps) visit(vertexp(varp));
        while (!todo.empty()) {
            V3GraphVertex* const vtxp = todo.back();
            todo.pop_back();
            for (V3GraphEdge& edge : vtxp->edges<N_Way>()) visit(edge.furtherp<N_Way>());
        }
    }
    void makeGraph() {
        m_graph.clear();
        m_vertexps.clear();
        for (const Block& block : m_blocks) {
            if (!block.isComb()) continue;
            V3GraphVertex* const blockVtxp = new V3GraphVertex{&m_graph};
            for (AstVar* const varp : block.readps) {
                new V3GraphEdge{&m_graph, vertexp(varp), blockVtxp, 1};
            }
            for (AstVar* const varp : block.writeps) {
                new V3GraphEdge{&m_graph, blockVtxp, vertexp(varp), 1};
            }
        }
        m_graph.stronglyConnected(&V3GraphEdge::followAlwaysTrue);  // Colors the loops
        for (V3GraphVertex& vtx : m_graph.vertices()) vtx.user(0);
    }
    //! What the block reads when this signal resumes it: an asynchronous reset selects the
    //! reset values, so what the clocked branch reads is not sampled on it
    static std::vector<AstVar*> sampledOn(const Block& block, const AstVar* triggerp) {
        const AstAlways* const alwaysp = VN_CAST(block.nodep, Always);
        AstIf* const ifp = alwaysp ? VN_CAST(alwaysp->stmtsp(), If) : nullptr;
        if (!ifp || ifp->nextp() || !ifp->condp()->forall([&](const AstVarRef* refp) {
                return refp->varp() == triggerp;
            })
            || alwaysp->sentreep()->exists([&](const AstSenItem* itemp) {
                   return itemp->edgeType() == VEdgeType::ET_CHANGED;
               })) {
            return block.readps;
        }
        std::vector<AstVar*> varps;
        for (AstNode* stmtp = ifp->thensp(); stmtp; stmtp = stmtp->nextp()) {
            stmtp->foreach([&](AstVarRef* refp) { varps.push_back(refp->varp()); });
        }
        return varps;
    }
    void markGraph() {
        mark<GraphWay::FORWARD>({m_inputps.begin(), m_inputps.end()}, FROM_TIME);
        for (const Block& block : m_blocks) {
            if (block.isComb()) continue;
            if (block.event) mark<GraphWay::FORWARD>(block.writeps, FROM_EVENT);
            if (block.timed) mark<GraphWay::FORWARD>(block.writeps, FROM_TIME);
        }
        mark<GraphWay::REVERSE>(m_externalps, TO_TRIGGER);
        for (const Block& block : m_blocks) {
            if (block.observer) mark<GraphWay::REVERSE>(block.readps, TO_TRIGGER);
            if (block.isComb() || !block.event) continue;
            mark<GraphWay::REVERSE>(block.triggerps, TO_TRIGGER);
            mark<GraphWay::REVERSE>(block.readps, TO_SAMPLE);
            if (block.delta) mark<GraphWay::REVERSE>(block.readps, TO_LATE_SAMPLE);
            for (AstVar* const varp : block.triggerps) {
                if (!(vertexp(varp)->user() & FROM_EVENT)) continue;
                mark<GraphWay::REVERSE>(sampledOn(block, varp), TO_LATE_SAMPLE);
            }
        }
    }
    //! Whether the design can tell the process from a combinational block
    bool isObservable(std::size_t index) {
        for (const auto& entry : m_blocks[index].bodyp->written()) {
            if (!m_blocks[index].bodyp->signalps().count(entry.first)) continue;
            const V3GraphVertex* const vtxp = vertexp(entry.first);
            const uint32_t marks = vtxp->user();
            if (vtxp->color()) return true;  // Loops settle by deltas
            if (marks & (TO_TRIGGER | TO_LATE_SAMPLE)) return true;
            if ((marks & TO_SAMPLE) && (marks & FROM_TIME)) return true;
            // Another driver of the same bits, or one that a clock updates
            for (const Write& write : m_writes[entry.first]) {
                if (write.block == index) continue;
                if (!m_blocks[write.block].isComb()) return true;
                if (!(write.bits.minus(entry.second) == write.bits)) return true;
            }
        }
        return false;
    }
    bool dropObservable() {
        makeGraph();
        markGraph();
        std::vector<Block*> dropps;
        for (std::size_t i = 0; i < m_blocks.size(); ++i) {
            if (m_blocks[i].bodyp && isObservable(i)) dropps.push_back(&m_blocks[i]);
        }
        for (Block* const blockp : dropps) blockp->bodyp.reset();
        return !dropps.empty();
    }

    void convert(const Block& block) {
        ++m_converted;
        AstAlways* const alwaysp = VN_AS(block.nodep, Always);
        std::vector<AstAssignDly*> assignps;
        alwaysp->foreach([&](AstAssignDly* assignp) { assignps.push_back(assignp); });
        for (AstAssignDly* const assignp : assignps) {
            assignp->replaceWith(new AstAssign{assignp->fileline(),
                                               assignp->lhsp()->unlinkFrBack(),
                                               assignp->rhsp()->unlinkFrBack()});
            assignp->deleteTree();
        }
        alwaysp->keyword(VAlwaysKwd::ALWAYS_STAR);
        alwaysp->sentreep()->unlinkFrBack()->deleteTree();
        // The block settles at time zero, so its time-zero run goes, with its temporaries
        std::set<AstVar*> tempps;
        block.initp->foreach([&](AstVarRef* refp) {
            if (!m_userBlock.count(refp->varp()) && !m_initializedps.count(refp->varp())) {
                tempps.insert(refp->varp());
            }
        });
        block.initp->unlinkFrBack()->deleteTree();
        for (AstVar* const varp : tempps) varp->unlinkFrBack()->deleteTree();
    }

public:
    // CONSTRUCTORS
    CombProcesses(AstNetlist* rootp, const Design& design)
        : m_design{design} {
        collect(rootp);
        for (Block& block : m_blocks) {
            if (!block.initp) continue;
            block.bodyp.reset(new CombBodyVisitor{VN_AS(block.nodep, Always)});
            if (!isCandidate(block)) block.bodyp.reset();
        }
        while (dropObservable()) {}
        for (const Block& block : m_blocks) {
            if (block.bodyp) convert(block);
        }
        V3Stats::addStat("VHDL, processes made combinational", m_converted);
    }
    ~CombProcesses() = default;
};

}  // namespace

void makeCombProcesses(AstNetlist* rootp, const Design& design) {
    if (!design.levelProcesses.empty()) CombProcesses{rootp, design};
}

}  // namespace vhdlnative
