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
// Lowers VHDL sequential and concurrent statements into the V3 AST
//
//*************************************************************************

#include "V3PchAstNoMT.h"  // VL_MT_DISABLED_CODE_UNIT

#include "V3Error.h"
#include "V3FileLine.h"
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
#include <utility>
#include <vector>

namespace vhdlnative {

bool Lowering::concHasEdge(const Concurrent& conc) const {
    for (const auto& alt : conc.alternatives) {
        if (alt.second && containsEdgeCall(*alt.second)) return true;
    }
    return false;
}

//! A conditional assignment gated by a clock edge is a register: if/elsif with
//! non-blocking assignments under the edge sensitivity
AstNodeStmt* Lowering::lowerClockedAlternatives(const Concurrent& conc, const VType& type,
                                                AstNodeExpr* lhsp) {
    FileLine* const flp = conc.flp;
    // Alternatives before the clocked one are level branches, e.g. an asynchronous
    // reset; they assign immediately, the clocked branches wait for the edge
    std::size_t firstEdged = conc.alternatives.size();
    for (std::size_t i = 0; i < conc.alternatives.size(); ++i) {
        const auto& alt = conc.alternatives[i];
        if (alt.second && containsEdgeCall(*alt.second)) {
            firstEdged = i;
            break;
        }
    }
    AstNodeStmt* restp = nullptr;
    for (std::size_t i = conc.alternatives.size(); i-- > 0;) {
        const auto& alt = conc.alternatives[i];
        AstNodeExpr* valuep = lowerExpr(*alt.first, &type);
        if (!valuep) {
            if (restp) restp->deleteTree();
            return nullptr;
        }
        if (alt.first->kind != Expr::UNAFFECTED
            && !valueConforms(type, *alt.first, "assignment value")) {
            valuep->deleteTree();
            if (restp) restp->deleteTree();
            return nullptr;
        }
        valuep = resizeExpr(valuep, type, flp);
        const bool level = i < firstEdged;
        AstNodeStmt* const assignp
            = level ? static_cast<AstNodeStmt*>(new AstAssign{flp, lhsp->cloneTree(false), valuep})
                    : static_cast<AstNodeStmt*>(
                          new AstAssignDly{flp, lhsp->cloneTree(false), valuep});
        if (!alt.second) {  // The final else
            if (restp) restp->deleteTree();
            restp = assignp;
            continue;
        }
        AstNodeExpr* const condp = lowerCond(*alt.second);
        if (!condp) {
            assignp->deleteTree();
            if (restp) restp->deleteTree();
            return nullptr;
        }
        restp = new AstIf{flp, condp, assignp, restp};
    }
    return restp;
}

//! A conditional signal assignment with no final `else` is a process that keeps the
//! target value when no condition holds. Emit it as a latch, so the hold is explicit
//! rather than feeding the target back into a continuous assignment.
AstNodeStmt* Lowering::lowerLatchedAlternatives(const Concurrent& conc, const VType& type,
                                                AstNodeExpr* lhsp) {
    FileLine* const flp = conc.flp;
    AstNodeStmt* restp = nullptr;
    for (std::size_t i = conc.alternatives.size(); i-- > 0;) {
        const auto& alt = conc.alternatives[i];
        if (alt.first->kind == Expr::UNAFFECTED) {
            // The branch holds the target: an empty statement under its condition
            AstNodeStmt* const holdp = new AstComment{flp, "unaffected"};
            if (!alt.second) {
                if (restp) restp->deleteTree();
                restp = holdp;
                continue;
            }
            AstNodeExpr* const condp = lowerCond(*alt.second);
            if (!condp) {
                holdp->deleteTree();
                if (restp) restp->deleteTree();
                return nullptr;
            }
            restp = new AstIf{flp, condp, holdp, restp};
            continue;
        }
        AstNodeExpr* valuep = lowerExpr(*alt.first, &type);
        if (!valuep) {
            if (restp) restp->deleteTree();
            return nullptr;
        }
        if (!valueConforms(type, *alt.first, "assignment value")) {
            valuep->deleteTree();
            if (restp) restp->deleteTree();
            return nullptr;
        }
        valuep = resizeExpr(valuep, type, flp);
        AstNodeStmt* const assignp = new AstAssign{flp, lhsp->cloneTree(false), valuep};
        if (!alt.second) {
            if (restp) restp->deleteTree();
            restp = assignp;
            continue;
        }
        AstNodeExpr* const condp = lowerCond(*alt.second);
        if (!condp) {
            assignp->deleteTree();
            if (restp) restp->deleteTree();
            return nullptr;
        }
        restp = new AstIf{flp, condp, assignp, restp};
    }
    return restp;
}

AstNodeExpr* Lowering::lowerAlternatives(const Concurrent& conc, const VType& type) {
    FileLine* const flp = conc.flp;
    if (conc.alternatives.empty()) return nullptr;
    if (containsEdgeCall(*conc.alternatives.front().first)) {
        unsupportedError(flp, "conditional signal assignment gated by a clock edge");
        return nullptr;
    }
    AstNodeExpr* restp = nullptr;  // Value when no alternative is taken
    for (std::size_t i = conc.alternatives.size(); i-- > 0;) {
        const auto& alt = conc.alternatives[i];
        if (alt.second && containsEdgeCall(*alt.second)) {
            unsupportedError(flp, "conditional signal assignment gated by a clock edge");
            if (restp) restp->deleteTree();
            return nullptr;
        }
        AstNodeExpr* valuep = lowerExpr(*alt.first, &type);
        if (!valuep) {
            if (restp) restp->deleteTree();
            return nullptr;
        }
        if (alt.first->kind != Expr::UNAFFECTED
            && !valueConforms(type, *alt.first, "assignment value")) {
            valuep->deleteTree();
            if (restp) restp->deleteTree();
            return nullptr;
        }
        valuep = resizeExpr(valuep, type, flp);
        if (!alt.second) {
            // The final else: it decides the value when no condition holds
            if (restp) restp->deleteTree();
            restp = valuep;
            continue;
        }
        AstNodeExpr* condp = lowerExpr(*alt.second, nullptr);
        if (!condp) {
            valuep->deleteTree();
            if (restp) restp->deleteTree();
            return nullptr;
        }
        if (condp->width() != 1) {
            condp->v3error("VHDL: condition is not a 1-bit value.");
            condp->deleteTree();
            valuep->deleteTree();
            if (restp) restp->deleteTree();
            return nullptr;
        }
        AstCond* const condexprp = new AstCond{flp, condp, valuep, restp};
        condexprp->dtypep(type.dtp);
        restp = condexprp;
    }
    return restp;
}

//! Index range an aggregate covers, for a vector mark with no constraint: the
//! lowest index becomes the left bound and the range is ascending
bool Lowering::aggregateBounds(const Expr& agg, int64_t& low, int64_t& high) const {
    bool any = false;
    const auto include = [&](int64_t first, int64_t last) {
        const int64_t lo = std::min(first, last);
        const int64_t hi = std::max(first, last);
        low = any ? std::min(low, lo) : lo;
        high = any ? std::max(high, hi) : hi;
        any = true;
    };
    if (agg.kind == Expr::AGG_POSITIONAL) {
        // Positional associations take consecutive indices from zero
        for (size_t i = 0; i < agg.args.size(); ++i) {
            if (i < agg.choices.size() && !agg.choices[i].empty()) return false;
            include(0, static_cast<int64_t>(i));
        }
        return any;
    }
    for (size_t i = 0; i < agg.args.size() && i < agg.choices.size(); ++i) {
        for (const ExprP& choicep : agg.choices[i]) {
            if (!choicep) continue;
            if (choicep->kind == Expr::NAME && choicep->text == "others") return false;
            if (choicep->kind == Expr::SLICE) {
                int64_t left = 0;
                int64_t right = 0;
                if (!staticIndexes(choicep->b, choicep->c, left, right)) return false;
                include(left, right);
                continue;
            }
            int64_t index = 0;
            if (!evalInt(*choicep, index)) return false;
            include(index, index);
        }
    }
    return any;
}

void Lowering::constrainAggregateType(const Expr& agg, VType& type) const {
    if (agg.kind != Expr::AGG_POSITIONAL && agg.kind != Expr::AGG_NAMED) return;
    if (type.kind != VType::ARRAY || type.width > 0 || !type.elemp) return;
    int64_t low = 0;
    int64_t high = 0;
    // An `others` association or a non-static choice leaves the length to the context
    if (!aggregateBounds(agg, low, high)) return;
    if (agg.kind == Expr::AGG_POSITIONAL) {
        // Positional associations start at the index subtype's low bound
        low += type.intLow;
        high += type.intLow;
    }
    type.left = static_cast<int>(low);
    type.right = static_cast<int>(high);
    // An unconstrained index subtype is ascending, so the choices give ascending bounds
    // (IEEE 1076-2008 9.3.3.3)
    type.ascending = true;
    type.width = type.elemWidth * (std::abs(type.left - type.right) + 1);
    type.dtp = findVectorWidth(agg.flp, type.kwd, type.signing, type.width);
}

bool Lowering::lowerChoiceConsts(const std::vector<ExprP>& choices, const AstNodeExpr* selectorp,
                                 const VType& selType, std::vector<AstConst*>& cops,
                                 WideRanges* wideOut) {
    AstNodeDType* const dtp = selectorp->dtypep();
    const bool stringSelector = isCharacterArray(selType);
    if (stringSelector && !choices.empty() && isPaddedString(selectorp)) {
        unsupportedError(choices.front()->flp,
                         "choice for a string whose length is only known at run time");
        return false;
    }
    VType choiceType;
    const bool choiceEnum = enumTypeOfDType(dtp, choiceType);
    if (!choiceEnum) {
        choiceType = stringSelector          ? stringType(selectorp->fileline(), dtp->width() / 8)
                     : isEnumArray(&selType) ? selType
                                             : typeOfDType(dtp);
    }
    // A source spelling for the choices of one item, so a value shared by two different
    // literals can be told apart from a choice written twice
    const auto choiceText = [](const Expr& expr) -> std::string {
        if (expr.kind == Expr::CHAR_LIT) return std::string{"'"} + expr.charValue + "'";
        if (expr.kind == Expr::NAME) return expr.text;
        if (expr.kind == Expr::INT_LIT) return std::to_string(expr.intValue);
        return std::string{};
    };
    std::map<int64_t, std::string> seenValues;  // Value -> the text that named it
    for (const ExprP& choicep : choices) {
        // A subtype name stands for all the values of the subtype
        const auto subtypeIt
            = choicep->kind == Expr::NAME ? m_types.find(choicep->text) : m_types.end();
        const bool subtypeChoice
            = subtypeIt != m_types.end()
              && (subtypeIt->second.kind == VType::INT || subtypeIt->second.kind == VType::ENUM);
        // A slice of an object has a prefix and is a value; a range has none
        const bool rangeChoice = choicep->kind == Expr::SLICE && !choicep->a;
        if (rangeChoice || subtypeChoice) {
            // A choice range expands to one case item per value
            int64_t left = 0;
            int64_t right = 0;
            int64_t step = 1;
            if (subtypeChoice) {
                const VType& subtype = subtypeIt->second;
                const bool isInt = subtype.kind == VType::INT;
                left = isInt ? subtype.intLow : std::min(subtype.left, subtype.right);
                right = isInt ? subtype.intHigh : std::max(subtype.left, subtype.right);
            } else {
                // A character literal bound is its position in the selector's type
                const auto bound = [&](const ExprP& exprp, int64_t& value) {
                    if (!choiceEnum || exprp->kind != Expr::CHAR_LIT) {
                        return staticInt(exprp, value);
                    }
                    value = choiceType.indexOf(std::string{"'"} + exprp->charValue + "'");
                    return value >= 0;
                };
                if (!bound(choicep->b, left) || !bound(choicep->c, right)) {
                    unsupportedError(choicep->flp, "non-static choice range");
                    return false;
                }
                step = choicep->text == "to" ? 1 : -1;
            }
            if ((right - left) * step < 0) {
                choicep->flp->v3error("VHDL: empty choice range.");
                return false;
            }
            const int64_t count = (right - left) * step + 1;
            if (count > MAX_EXPANDED_RANGE_VALUES && wideOut && choiceType.kind == VType::INT) {
                wideOut->emplace_back(std::min(left, right), std::max(left, right));
                continue;
            }
            if (count > MAX_CHOICE_RANGE_VALUES) {
                // Only an integer selector has a range this wide to choose
                choicep->flp->v3error("VHDL: a choice range of more than "
                                      + std::to_string(MAX_CHOICE_RANGE_VALUES)
                                      + " values needs a selector of an integer type.");
                return false;
            }
            for (int64_t value = left;; value += step) {
                AstNodeExpr* const exprp = makeVectorConst(choicep->flp, choiceType, value);
                AstConst* const constp = VN_CAST(exprp, Const);
                // A signed choice type reads each expanded value back as signed, as a
                // folded choice does; otherwise a negative value covers no subtype value
                constp->num().isSigned(constp->dtypep()->isSigned());
                cops.push_back(constp);
                if (value == right) break;
            }
            continue;
        }
        AstNodeExpr* const exprp = lowerExpr(*choicep, &choiceType);
        if (!exprp) return false;
        AstConst* constp = VN_CAST(exprp, Const);
        if (!constp) {
            // A choice may be an expression of constants: `f(6 downto 4) & f(2 downto 0)`
            AstConst* const foldedp = foldStatic(exprp);
            exprp->deleteTree();
            if (!foldedp) {
                unsupportedError(choicep->flp, "non-static selected-assignment choice");
                return false;
            }
            constp = foldedp;
        }
        if (constp->width() != dtp->width()) {
            // For a vector the width pass warns, as the case may be in an arm that never runs
            if (stringSelector) {
                choicep->flp->v3error("VHDL: a choice does not have the length of its selector "
                                      "(IEEE 1076-2008 10.9).");
                constp->deleteTree();
                return false;
            }
            constp->dtypep(dtp);
        }
        // A metavalue choice has no two-state ordinal and cannot be matched by a signal
        // in the cycle model; report it instead of asserting in toUInt()
        if (constp->num().isFourState()) {
            unsupportedError(choicep->flp, "metavalue in a case or selected choice");
            constp->deleteTree();
            return false;
        }
        // The nine-valued std_logic is modelled with two states, so two different literals
        // can name one value ('0' and 'L', '1' and 'H'): the pair is a single choice then,
        // not the duplicate the standard rejects (IEEE 1076-2008 10.9)
        if (constp->width() <= 32) {
            const int64_t value = constp->num().isSigned()
                                      ? static_cast<int64_t>(constp->num().toSInt())
                                      : static_cast<int64_t>(constp->num().toUInt());
            const std::string text = choiceText(*choicep);
            const auto seen = seenValues.find(value);
            if (seen != seenValues.end() && !seen->second.empty() && !text.empty()
                && seen->second != text) {
                constp->deleteTree();
                continue;
            }
            seenValues[value] = text;
        }
        cops.push_back(constp);
    }
    return true;
}

//! Whether a lowered value contains a high-impedance constant.
bool astHasZ(AstNode* nodep) {
    bool found = false;
    nodep->foreach([&](AstConst* constp) {
        if (constp->num().hasZ()) found = true;
    });
    return found;
}

//! Whether a string may be shorter than its packed value: joining strings of different
//! lengths, as a function returns them, pads the shorter ones on the left
bool Lowering::isPaddedString(const AstNodeExpr* valuep) const {
    if (const AstVarRef* const refp = VN_CAST(valuep, VarRef)) {
        return m_paddedVarps.count(refp->varp());
    }
    if (const AstCond* const condp = VN_CAST(valuep, Cond)) {
        return VN_IS(condp->thenp(), Extend) || VN_IS(condp->elsep(), Extend)
               || isPaddedString(condp->thenp()) || isPaddedString(condp->elsep());
    }
    if (const AstSel* const selp = VN_CAST(valuep, Sel)) return isPaddedString(selp->fromp());
    if (const AstConcat* const concatp = VN_CAST(valuep, Concat)) {
        return isPaddedString(concatp->lhsp()) || isPaddedString(concatp->rhsp());
    }
    return false;
}

//! Assign a variable, which unlike a signal is no tristate driver (see HighZVariables)
AstAssign* Lowering::newVariableAssign(FileLine* flp, AstNodeExpr* lhsp, AstNodeExpr* rhsp) {
    const bool padded = isPaddedString(rhsp);
    lhsp->foreach([&](const AstVarRef* refp) {
        if (!refp->access().isWriteOrRW()) return;
        m_designp->variableps.insert(refp->varp());
        if (padded) m_paddedVarps.insert(refp->varp());
    });
    return new AstAssign{flp, lhsp, rhsp};
}

bool Lowering::choiceListWide(const std::vector<ExprP>& choices) {
    for (const ExprP& choicep : choices) {
        int64_t low = 0;
        int64_t high = 0;
        if (choicep && choiceRangeBounds(*choicep, low, high)
            && high - low >= MAX_EXPANDED_RANGE_VALUES) {
            return true;
        }
    }
    return false;
}

AstNodeExpr* Lowering::choiceCond(FileLine* flp, const AstNodeExpr* selectorp,
                                  std::vector<AstConst*>& cops, const WideRanges& wide) {
    AstNodeDType* const logicp = findBasic(flp, VBasicDTypeKwd::LOGIC);
    AstNodeExpr* condp = nullptr;
    const auto orIn = [&](AstNodeExpr* termp) {
        termp->dtypep(logicp);
        if (!condp) {
            condp = termp;
            return;
        }
        condp = new AstOr{flp, condp, termp};
        condp->dtypep(logicp);
    };
    for (AstConst* const cop : cops) {
        orIn(new AstEq{flp, const_cast<AstNodeExpr*>(selectorp)->cloneTree(false), cop});
    }
    cops.clear();
    for (const auto& range : wide) {
        AstNodeExpr* const gep
            = new AstGteS{flp, const_cast<AstNodeExpr*>(selectorp)->cloneTree(false),
                          makeIntConst(flp, range.first)};
        gep->dtypep(logicp);
        AstNodeExpr* const lep
            = new AstLteS{flp, const_cast<AstNodeExpr*>(selectorp)->cloneTree(false),
                          makeIntConst(flp, range.second)};
        lep->dtypep(logicp);
        orIn(new AstAnd{flp, gep, lep});
    }
    return condp;
}

bool Lowering::wideContains(const WideRanges& wide, const AstConst* valuep) {
    if (valuep->width() > 32) return false;
    // Wide ranges belong to integer selectors, which are 32-bit signed
    const int64_t value = valuep->width() == 32 || valuep->num().isSigned()
                              ? static_cast<int64_t>(valuep->num().toSInt())
                              : static_cast<int64_t>(valuep->num().toUInt());
    for (const auto& range : wide) {
        if (value >= range.first && value <= range.second) return true;
    }
    return false;
}

bool Lowering::addWideChoices(FileLine* flp, const WideRanges& wide, ChoiceCover& covered,
                              const char* what) {
    bool ok = true;
    for (const auto& range : wide) {
        // Overlap with a value, or with a range seen before
        const auto valueIt = covered.values.lower_bound(range.first);
        bool overlap = valueIt != covered.values.end() && *valueIt <= range.second;
        for (const auto& other : covered.wide) {
            if (range.first <= other.second && other.first <= range.second) overlap = true;
        }
        if (overlap) {
            flp->v3error(std::string{"VHDL: duplicate choice in a "} + what
                         + " (IEEE 1076-2008 10.9).");
            ok = false;
        }
        covered.wide.push_back(range);
    }
    return ok;
}

bool Lowering::addChoiceValues(const std::vector<AstConst*>& cops, ChoiceCover& covered,
                               const char* what) {
    bool ok = true;
    for (AstConst* const cop : cops) {
        if (cop->width() > 32) {
            if (covered.longValues.insert(cop->num().ascii()).second) continue;
        } else {
            const int64_t value = cop->num().isSigned()
                                      ? static_cast<int64_t>(cop->num().toSInt())
                                      : static_cast<int64_t>(cop->num().toUInt());
            bool inWide = false;
            for (const auto& range : covered.wide) {
                if (value >= range.first && value <= range.second) inWide = true;
            }
            if (!inWide && covered.insert(value).second) continue;
        }
        cop->v3error(std::string{"VHDL: duplicate choice in a "} + what
                     + " (IEEE 1076-2008 10.9).");
        ok = false;
    }
    return ok;
}

//! Whether a type is std_logic or an array of it. Its values other than '0' and '1' are not
//! modelled, so only `others` can cover them in a choice list.
bool hasMetavalues(const VType& type) {
    if (type.kind == VType::ARRAY) return type.elemp && hasMetavalues(*type.elemp);
    if (type.typeName.empty()) return false;  // Only the packed form is known
    if (type.kind == VType::VECTOR) return type.width > 0 && type.kwd == VBasicDTypeKwd::LOGIC;
    return type.kind == VType::LOGIC && type.typeName != "boolean";
}

//! The type of a case or selected assignment's selector, without a name when only its packed
//! form is known, which does not tell a Boolean from std_logic
VType Lowering::selectorType(const Expr& selector, AstNodeDType* dtp) {
    VType type;
    if (!actualType(selector, type)) {
        type = typeOfDType(dtp);
        type.typeName.clear();
    }
    return type;
}

void errorCaseCoverage(FileLine* flp) {
    flp->v3error("VHDL: case statement does not cover every value of its selector "
                 "(IEEE 1076-2008 10.9).");
}

bool Lowering::choicesComplete(AstNodeDType* selDtp, const VType& selType,
                               const ChoiceCover& covered) const {
    VType enumType;
    if (enumTypeOfDType(selDtp, enumType)) {
        for (size_t i = 0; i < enumType.literals.size(); ++i) {
            if (!covered.count(static_cast<int64_t>(i))) return false;
        }
        return true;
    }
    VType type = typeOfDType(selDtp);
    if (selType.kind == VType::INT) {
        // An integer selector's choices must cover its subtype, not the base 32-bit
        // type (IEEE 1076-2008 10.9); a range too wide to enumerate needs `others`
        // Sweep the covered values and wide ranges, in order, for a gap
        std::vector<std::pair<int64_t, int64_t>> spans = covered.wide;
        for (const int64_t value : covered.values) spans.emplace_back(value, value);
        std::sort(spans.begin(), spans.end());
        int64_t next = selType.intLow;
        for (const auto& span : spans) {
            if (span.first > next) break;
            next = std::max(next, span.second + 1);
        }
        return next > selType.intHigh;
    }
    if (hasMetavalues(selType)) return false;
    if (selType.isVector() && selType.width > 0) type = selType;
    if (type.kind == VType::LOGIC || type.kind == VType::BIT) {
        return covered.count(0) && covered.count(1);
    }
    if (type.isVector() && type.width > 0 && type.width <= 16) {
        return covered.size() == (size_t{1} << type.width);
    }
    return false;
}
AstNodeStmt* Lowering::makeRuntimeErrorStmt(FileLine* flp, AstNodeExpr* condp,
                                            const std::string& message) {
    AstNodeStmt* bodyp
        = new AstDisplay{flp, VDisplayType::DT_ERROR, message, nullptr, nullptr, 'd'};
    bodyp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(bodyp, new AstFinish{flp});
    return new AstIf{flp, condp, bodyp, nullptr};
}

void Lowering::addRuntimeError(FileLine* flp, AstNodeExpr* condp, const std::string& message) {
    m_modp->addStmtsp(new AstAlways{flp, VAlwaysKwd::ALWAYS_COMB, nullptr,
                                    makeRuntimeErrorStmt(flp, condp, message)});
}

//! The bits of its variable a reference selects, composing the selects around it. False if an
//! index is not static, and the bits then cover everything it may select
bool selectedBits(AstVarRef* refp, int& lsb, int& width) {
    lsb = 0;
    width = refp->varp()->width();
    AstNode* nodep = refp;
    while (AstSel* const selp = VN_CAST(nodep->backp(), Sel)) {
        if (selp->fromp() != nodep) break;
        AstConst* const lsbp = Lowering::foldStatic(selp->lsbp());
        if (!lsbp) return false;
        lsb += static_cast<int>(lsbp->toUInt());
        lsbp->deleteTree();
        width = selp->widthConst();
        nodep = selp;
    }
    return true;
}

void checkDrivers(AstNetlist* rootp, const Design& design) {
    // A composite signal's scalar subelements are separate signals (IEEE 1076-2008
    // 6.4.2.3), so drivers are compared per bit position. Each emitted always/initial
    // statement and each bare continuous assignment is one driver; a write whose index
    // is not static is taken to cover the whole signal. A declared initial value is not
    // a driver. Every unit is counted, because a package signal is driven from several.
    struct Range final {
        int lsb = 0;  // Least significant bit of the driven range
        int width = 0;  // Bit width of the driven range
        int driver = 0;  // Driver that writes the range
    };
    std::map<AstVar*, std::vector<Range>> ranges;
    int driver = 0;
    for (AstNodeModule* const modp : rootp->modulespList()) {
        for (AstNode* stmtp = modp->stmtsp(); stmtp; stmtp = stmtp->nextp()) {
            if (VN_IS(stmtp, InitialStatic) || VN_IS(stmtp, Var) || VN_IS(stmtp, Cell)) continue;
            if (!VN_IS(stmtp, Always) && !VN_IS(stmtp, Initial) && !VN_IS(stmtp, AssignW)
                && !VN_IS(stmtp, AssignDly) && !VN_IS(stmtp, Assign)) {
                continue;
            }
            ++driver;
            stmtp->foreach([&](AstVarRef* refp) {
                if (refp->access() != VAccess::WRITE) return;
                // A force overlays the signal's drivers; it is not one (IEEE 1076-2008 10.5.2.1)
                for (AstNode* backp = refp; backp && backp != stmtp; backp = backp->backp()) {
                    if (VN_IS(backp, AssignForce) || VN_IS(backp, Release)) return;
                }
                AstVar* const varp = refp->varp();
                if (!design.unresolvedSignals.count(varp)) return;
                Range range;
                range.driver = driver;
                // A record element or array element covers only its own bits
                selectedBits(refp, range.lsb, range.width);
                ranges[varp].push_back(range);
            });
        }
    }
    for (const auto& entry : ranges) {
        const std::vector<Range>& vec = entry.second;
        bool reported = false;
        for (size_t i = 0; i < vec.size() && !reported; ++i) {
            for (size_t j = i + 1; j < vec.size(); ++j) {
                if (vec[i].driver == vec[j].driver) continue;
                if (vec[i].lsb >= vec[j].lsb + vec[j].width) continue;
                if (vec[j].lsb >= vec[i].lsb + vec[i].width) continue;
                entry.first->v3error("VHDL: unresolved signal " + entry.first->prettyNameQ()
                                     + " has more than one driver (IEEE 1076-2008 6.4.2.3).");
                reported = true;
                break;
            }
        }
    }
}

//! Whether an expression passes on a 'Z', of a constant or of one of the signals. A logical
//! operator or a comparison never gives one.
static bool mayBeHighZ(const AstNode* nodep, const std::unordered_set<const AstVar*>& signalps) {
    if (const AstConst* const constp = VN_CAST(nodep, Const)) return constp->num().hasZ();
    if (VN_IS(nodep, BufIf1)) return true;
    if (const AstVarRef* const refp = VN_CAST(nodep, VarRef)) return signalps.count(refp->varp());
    if (VN_IS(nodep, ParseRef)) {
        // An external name is not linked yet, so any signal of that name counts
        return std::any_of(signalps.begin(), signalps.end(),
                           [=](const AstVar* varp) { return varp->name() == nodep->name(); });
    }
    if (const AstCond* const condp = VN_CAST(nodep, Cond)) {
        return mayBeHighZ(condp->thenp(), signalps) || mayBeHighZ(condp->elsep(), signalps);
    }
    if (const AstSel* const selp = VN_CAST(nodep, Sel)) return mayBeHighZ(selp->fromp(), signalps);
    if (VN_IS(nodep, Concat) || VN_IS(nodep, Replicate) || VN_IS(nodep, Extend)
        || VN_IS(nodep, ExtendS) || VN_IS(nodep, Signed) || VN_IS(nodep, Unsigned)
        || VN_IS(nodep, ShiftL) || VN_IS(nodep, ShiftR) || VN_IS(nodep, ShiftRS)
        || !(VN_IS(nodep, NodeUniop) || VN_IS(nodep, NodeBiop))) {
        for (const AstNode* const operandp :
             {nodep->op1p(), nodep->op2p(), nodep->op3p(), nodep->op4p()}) {
            if (operandp && mayBeHighZ(operandp, signalps)) return true;
        }
    }
    return false;
}

//! Add to the signals that may be 'Z' the ones a 'Z' is assigned to, and what is assigned from
//! or connected to them
static void addHighZSignals(AstNetlist* rootp, std::unordered_set<const AstVar*>& signalps) {
    std::vector<AstPin*> pinps;
    std::vector<AstNodeAssign*> assignps;
    rootp->foreach([&](AstPin* pinp) {
        if (pinp->modVarp() && pinp->exprp()) pinps.push_back(pinp);
    });
    rootp->foreach([&](AstNodeAssign* assignp) { assignps.push_back(assignp); });
    const auto addWrites = [&](AstNode* nodep) {
        nodep->foreach([&](const AstVarRef* refp) {
            if (refp->access().isWriteOrRW()) signalps.insert(refp->varp());
        });
    };
    for (std::size_t before = SIZE_MAX; before != signalps.size();) {
        before = signalps.size();
        for (AstNodeAssign* const assignp : assignps) {
            if (mayBeHighZ(assignp->rhsp(), signalps)) addWrites(assignp->lhsp());
        }
        // A port is connected to its actual, so both are 'Z' together
        for (AstPin* const pinp : pinps) {
            AstVar* const portp = pinp->modVarp();
            if (portp->isWritable() && signalps.count(portp)) addWrites(pinp->exprp());
            if (portp->isNonOutput() && mayBeHighZ(pinp->exprp(), signalps)) {
                signalps.insert(portp);
            }
        }
    }
}

//! Fold the comparisons with a 'Z' constant whose other operand is never 'Z'. V3Tristate
//! compares the output enable of a signal, which is only driven for one that has a tristate
//! driver; any other signal, variable or value would read as 'Z' whenever it is 0.
void foldHighZCompares(AstNetlist* rootp) {
    std::set<std::string> unlinked;  // Entities that a SystemVerilog module instantiates
    rootp->foreach([&](const AstCell* cellp) {
        for (const AstPin* pinp = cellp->pinsp(); pinp; pinp = VN_AS(pinp->nextp(), Pin)) {
            if (!pinp->modVarp()) unlinked.insert(cellp->modName());
        }
    });
    std::unordered_set<const AstVar*> signalps;
    for (AstNodeModule* const modp : rootp->modulespList()) {
        if (!unlinked.count(modp->name())) continue;
        for (AstNode* nodep = modp->stmtsp(); nodep; nodep = nodep->nextp()) {
            const AstVar* const varp = VN_CAST(nodep, Var);
            if (varp && varp->isIO()) signalps.insert(varp);
        }
    }
    addHighZSignals(rootp, signalps);
    std::vector<AstNodeBiop*> comparisonps;
    rootp->foreach([&](AstNodeBiop* nodep) {
        // SystemVerilog has no data types yet
        if ((VN_IS(nodep, EqCase) || VN_IS(nodep, NeqCase)) && nodep->dtypep()
            && astHasZ(nodep->lhsp()) != astHasZ(nodep->rhsp())) {
            comparisonps.push_back(nodep);
        }
    });
    for (AstNodeBiop* const nodep : comparisonps) {
        const bool zLeft = astHasZ(nodep->lhsp());
        AstConst* const constp = Lowering::foldStatic(zLeft ? nodep->lhsp() : nodep->rhsp());
        if (constp && constp->num().hasZ()
            && !mayBeHighZ(zLeft ? nodep->rhsp() : nodep->lhsp(), signalps)) {
            AstConst* const resultp
                = new AstConst{nodep->fileline(),
                               V3Number{nodep, 1, static_cast<uint32_t>(VN_IS(nodep, NeqCase))}};
            resultp->dtypeFrom(nodep);
            nodep->replaceWith(resultp);
            VL_DO_DANGLING(nodep->deleteTree(), nodep);
        }
        if (constp) VL_DO_DANGLING(constp->deleteTree(), constp);
    }
}

//######################################################################
// Tristate drivers of processes

namespace {

//! V3Tristate gives an output enable to each statement that assigns a 'Z' to a signal. A
//! variable has no driver, so it stores '0' for 'Z'. Where its value reaches a signal or a
//! comparison with 'Z', a mask variable records which bits are 'Z'. The mask is assigned along
//! with the variable, and is the inverse of the output enable of the signal.
class HighZVariables final {
    // STATE
    AstNetlist* const m_rootp;  // The design
    const Design& m_design;  // Tells variables from signals
    std::vector<AstAssign*> m_variableAssigns;  // Assignments of variables
    std::vector<AstNodeAssign*> m_signalAssigns;  // Assignments of signals
    std::unordered_set<const AstVar*> m_highZps;  // Variables that may hold 'Z'
    std::unordered_map<const AstVar*, AstVar*> m_maskps;  // Mask of each variable that has one

    // METHODS
    static AstVar* targetp(const AstNodeAssign* assignp) {
        const AstNode* nodep = assignp->lhsp();
        while (const AstSel* const selp = VN_CAST(nodep, Sel)) nodep = selp->fromp();
        const AstVarRef* const refp = VN_CAST(nodep, VarRef);
        return refp ? refp->varp() : nullptr;
    }
    static AstConst* newBits(AstNodeExpr* nodep, bool highZ) {
        const AstConst* const constp = VN_CAST(nodep, Const);
        V3Number num{nodep, nodep->width(), 0};
        for (int bit = 0; highZ && constp && bit < nodep->width(); ++bit) {
            if (constp->num().bitIsZ(bit)) num.setBit(bit, 1);
        }
        return new AstConst{nodep->fileline(), num};
    }
    //! Which bits of a value are 'Z'. Only an operation that selects, joins or moves bits
    //! passes them on.
    AstNodeExpr* newMask(AstNodeExpr* nodep) const {
        FileLine* const flp = nodep->fileline();
        AstNodeExpr* maskp = nullptr;
        if (const AstVarRef* const refp = VN_CAST(nodep, VarRef)) {
            const auto it = m_maskps.find(refp->varp());
            if (it != m_maskps.end()) maskp = new AstVarRef{flp, it->second, VAccess::READ};
        } else if (const AstSel* const selp = VN_CAST(nodep, Sel)) {
            maskp = new AstSel{flp, newMask(selp->fromp()), selp->lsbp()->cloneTree(false),
                               selp->widthConst()};
        } else if (const AstCond* const condp = VN_CAST(nodep, Cond)) {
            maskp = new AstCond{flp, condp->condp()->cloneTree(false), newMask(condp->thenp()),
                                newMask(condp->elsep())};
        } else if (const AstConcat* const concatp = VN_CAST(nodep, Concat)) {
            maskp = new AstConcat{flp, newMask(concatp->lhsp()), newMask(concatp->rhsp())};
        } else if (const AstReplicate* const repp = VN_CAST(nodep, Replicate)) {
            maskp = new AstReplicate{flp, newMask(repp->srcp()), repp->countp()->cloneTree(false)};
        } else if (VN_IS(nodep, Extend) || VN_IS(nodep, ExtendS) || VN_IS(nodep, Signed)
                   || VN_IS(nodep, Unsigned)) {
            maskp = nodep->cloneTree(false);
            AstNodeUniop* const unaryp = VN_AS(maskp, NodeUniop);
            unaryp->lhsp()->unlinkFrBack()->deleteTree();
            unaryp->lhsp(newMask(VN_AS(nodep, NodeUniop)->lhsp()));
        } else if (VN_IS(nodep, ShiftL) || VN_IS(nodep, ShiftR) || VN_IS(nodep, ShiftRS)) {
            maskp = nodep->cloneTree(false);
            AstNodeBiop* const shiftp = VN_AS(maskp, NodeBiop);
            shiftp->lhsp()->unlinkFrBack()->deleteTree();
            shiftp->lhsp(newMask(VN_AS(nodep, NodeBiop)->lhsp()));
        }
        if (!maskp) maskp = newBits(nodep, true);
        maskp->dtypeFrom(nodep);
        return maskp;
    }
    //! Make each 'Z' of a value '0', except one that the value compares with
    static void clearHighZ(AstNodeExpr* exprp) {
        if (VN_IS(exprp, EqCase) || VN_IS(exprp, NeqCase)) return;
        if (AstConst* const constp = VN_CAST(exprp, Const)) {
            for (int bit = 0; bit < constp->width(); ++bit) {
                if (constp->num().bitIsZ(bit)) constp->num().setBit(bit, '0');
            }
        }
        for (AstNode* const operandp :
             {exprp->op1p(), exprp->op2p(), exprp->op3p(), exprp->op4p()}) {
            if (AstNodeExpr* const nodep = VN_CAST(operandp, NodeExpr)) clearHighZ(nodep);
        }
    }
    //! Give a mask to the variables whose 'Z' this value may pass on
    void addMasks(const AstNodeExpr* exprp) {
        if (!mayBeHighZ(exprp, m_highZps)) return;
        exprp->foreach([&](const AstVarRef* refp) {
            AstVar* const varp = refp->varp();
            if (!m_highZps.count(varp) || m_maskps.count(varp)) return;
            FileLine* const flp = varp->fileline();
            AstVar* const maskp
                = new AstVar{flp, VVarType::VAR, "__Vhighz_" + varp->name(), varp->dtypep()};
            AstVarRef* const lhsp = new AstVarRef{flp, maskp, VAccess::WRITE};
            AstConst* const zerop = newBits(lhsp, false);
            zerop->dtypeFrom(lhsp);
            varp->addNextHere(new AstInitialStatic{flp, new AstAssign{flp, lhsp, zerop}});
            varp->addNextHere(maskp);
            m_maskps.emplace(varp, maskp);
        });
    }
    bool readsMask(const AstNodeExpr* exprp) const {
        return exprp->exists(
            [&](const AstVarRef* refp) { return m_maskps.count(refp->varp()) != 0; });
    }

    void collect() {
        m_rootp->foreach([&](AstNodeAssign* assignp) {
            AstAssign* const variablep = VN_CAST(assignp, Assign);
            if (variablep && m_design.variableps.count(targetp(assignp))) {
                m_variableAssigns.push_back(variablep);
            } else {
                m_signalAssigns.push_back(assignp);
            }
        });
        for (std::size_t before = SIZE_MAX; before != m_highZps.size();) {
            before = m_highZps.size();
            for (const AstAssign* const assignp : m_variableAssigns) {
                if (mayBeHighZ(assignp->rhsp(), m_highZps)) m_highZps.insert(targetp(assignp));
            }
        }
    }
    void lowerVariables() {
        // What a time-zero run or an initial value drives is a second driver, which a release
        // would leave alone on the signal. Such a signal stays driven with '0'.
        std::unordered_set<const AstVar*> presetps;
        std::unordered_set<const AstNode*> replacedps;  // See replaceTimeZeroRuns
        for (const auto& entry : m_design.levelProcesses) replacedps.insert(entry.second);
        m_rootp->foreach([&](AstInitialStatic* initialp) {
            if (replacedps.count(initialp)) return;
            initialp->foreach([&](const AstNodeAssign* assignp) {
                if (!mayBeHighZ(assignp->rhsp(), {})) presetps.insert(targetp(assignp));
            });
        });
        std::vector<AstNodeAssign*> driverps;
        for (AstNodeAssign* const assignp : m_signalAssigns) {
            const AstVar* const varp = targetp(assignp);
            if (varp && !presetps.count(varp)) driverps.push_back(assignp);
        }
        // Only the variables that matter get a mask
        for (const AstNodeAssign* const assignp : driverps) addMasks(assignp->rhsp());
        std::vector<AstNodeBiop*> compareps;  // An inner one after the outer one
        m_rootp->foreach([&](AstNodeBiop* nodep) {
            // SystemVerilog has no data types yet
            if (!(VN_IS(nodep, EqCase) || VN_IS(nodep, NeqCase)) || !nodep->dtypep()) return;
            if (astHasZ(nodep->lhsp()) != astHasZ(nodep->rhsp())) {
                addMasks(nodep->lhsp());
                addMasks(nodep->rhsp());
            } else if (!nodep->forall([&](const AstVarRef* refp) {
                           return m_design.variableps.count(refp->varp()) != 0;
                       })) {
                return;  // Whether the signal is 'Z' has no mask to compare with
            }
            compareps.push_back(nodep);
        });
        for (std::size_t before = SIZE_MAX; before != m_maskps.size();) {
            before = m_maskps.size();
            for (const AstAssign* const assignp : m_variableAssigns) {
                if (m_maskps.count(targetp(assignp))) addMasks(assignp->rhsp());
            }
            for (const AstNodeBiop* const nodep : compareps) {
                if (!readsMask(nodep)) continue;
                addMasks(nodep->lhsp());
                addMasks(nodep->rhsp());
            }
        }

        // The conditions of a mask are copies, so what they compare is lowered first
        for (auto it = compareps.rbegin(); it != compareps.rend(); ++it) {
            if (!readsMask(*it)) continue;
            for (AstNodeExpr* const sidep : {(*it)->lhsp(), (*it)->rhsp()}) {
                AstNodeExpr* const maskp = newMask(sidep);
                clearHighZ(sidep);
                VNRelinker relinker;
                sidep->unlinkFrBack(&relinker);
                AstNodeExpr* const bothp = new AstConcat{sidep->fileline(), maskp, sidep};
                bothp->dtypeSetLogicUnsized(2 * sidep->width(), 2 * sidep->width(),
                                            VSigning::UNSIGNED);
                relinker.relink(bothp);
            }
        }
        for (AstAssign* const assignp : m_variableAssigns) {
            const auto it = m_maskps.find(targetp(assignp));
            if (it == m_maskps.end()) continue;
            AstNodeExpr* const lhsp = assignp->lhsp()->cloneTree(false);
            lhsp->foreach([&](AstVarRef* refp) {
                if (refp->access().isWriteOrRW()) refp->varp(it->second);
            });
            // Before the variable changes, as the mask may depend on its value
            assignp->addHereThisAsNext(
                new AstAssign{assignp->fileline(), lhsp, newMask(assignp->rhsp())});
        }
        for (AstNodeAssign* const assignp : driverps) {
            AstNodeExpr* const valuep = assignp->rhsp();
            if (!mayBeHighZ(valuep, m_highZps) || !readsMask(valuep)) continue;
            FileLine* const flp = valuep->fileline();
            AstNodeExpr* const enablep = new AstNot{flp, newMask(valuep)};
            enablep->dtypeFrom(valuep);
            clearHighZ(valuep);
            valuep->unlinkFrBack();
            assignp->rhsp(new AstBufIf1{flp, enablep, valuep});
        }
    }

public:
    // CONSTRUCTORS
    HighZVariables(AstNetlist* rootp, const Design& design)
        : m_rootp{rootp}
        , m_design{design} {
        collect();
        if (!m_highZps.empty()) lowerVariables();
        for (const AstAssign* const assignp : m_variableAssigns) clearHighZ(assignp->rhsp());
    }
    ~HighZVariables() = default;
};

}  // namespace

void lowerHighZVariables(AstNetlist* rootp, const Design& design) {
    HighZVariables{rootp, design};
}

//! The time-zero run of a process is a statement of its own, so on a signal that may be 'Z' it
//! would be a driver that never changes again. Such a process with a sensitivity list runs at
//! time zero on the event of a start signal instead.
void replaceTimeZeroRuns(AstNetlist* rootp, const Design& design) {
    std::unordered_set<const AstVar*> signalps;
    addHighZSignals(rootp, signalps);
    if (signalps.empty()) return;
    for (AstNodeModule* const modp : rootp->modulespList()) {
        AstVar* startp = nullptr;
        for (AstNode* nodep = modp->stmtsp(); nodep; nodep = nodep->nextp()) {
            const auto it = design.levelProcesses.find(nodep);
            if (it == design.levelProcesses.end()) continue;
            AstAlways* const alwaysp = VN_AS(nodep, Always);
            // One that was made combinational has no time-zero run
            if (!alwaysp->sentreep() || !alwaysp->exists([&](const AstVarRef* refp) {
                    return refp->access().isWriteOrRW() && signalps.count(refp->varp());
                })) {
                continue;
            }
            FileLine* const flp = alwaysp->fileline();
            if (!startp) {
                startp = new AstVar{flp, VVarType::VAR, "__Vstart",
                                    alwaysp->findBasicDType(VBasicDTypeKwd::LOGIC)};
                const auto newAssign = [=](bool value) {
                    return new AstAssign{flp, new AstVarRef{flp, startp, VAccess::WRITE},
                                         new AstConst{flp, AstConst::BitTrue{}, value}};
                };
                modp->addStmtsp(startp);
                modp->addStmtsp(new AstInitialStatic{flp, newAssign(false)});
                modp->addStmtsp(new AstInitial{flp, newAssign(true)});
            }
            alwaysp->sentreep()->addSensesp(new AstSenItem{
                flp, VEdgeType::ET_CHANGED, new AstVarRef{flp, startp, VAccess::READ}});
            it->second->unlinkFrBack()->deleteTree();
        }
    }
}

AstNodeStmt* Lowering::lowerSelected(const Concurrent& conc) {
    FileLine* const flp = conc.flp;
    SelectedLowering ctx;
    ctx.flp = flp;
    ctx.concp = &conc;
    ctx.selectorp = lowerExpr(*conc.selector, nullptr);
    if (!ctx.selectorp) return nullptr;
    ctx.lhsp = lowerDesignator(*conc.target, true);
    if (!ctx.lhsp) {
        ctx.selectorp->deleteTree();
        return nullptr;
    }
    ctx.targetType = typeOfTarget(*conc.target, ctx.lhsp);
    ctx.selDtp = ctx.selectorp->dtypep();
    ctx.selectorType = selectorType(*conc.selector, ctx.selDtp);
    for (const auto& choice : conc.choices) {
        for (const ExprP& choicep : choice.first) {
            if (choicep->kind == Expr::STRING_LIT || choicep->kind == Expr::BITS_LIT) {
                checkLiteralElements(choicep->flp, *choicep, &ctx.selectorType);
            }
        }
    }
    if (!discreteSelectorType(ctx.selectorType)) {
        flp->v3error("VHDL: selected assignment selector is not discrete "
                     "(IEEE 1076-2008 10.9).");
        ctx.lhsp->deleteTree();
        ctx.selectorp->deleteTree();
        return nullptr;
    }
    if (!lowerSelectedValues(ctx)) return nullptr;
    if (selectedHolds(conc)) {
        if (ctx.tristate) {
            unsupportedError(flp,
                             "'unaffected' with a high-impedance value in a selected assignment");
            ctx.deleteValues(0);
            ctx.lhsp->deleteTree();
            ctx.selectorp->deleteTree();
            return nullptr;
        }
        return lowerSelectedLatch(ctx);
    }
    return ctx.tristate ? lowerSelectedTristate(ctx) : lowerSelectedCase(ctx);
}

bool Lowering::selectedHolds(const Concurrent& conc) {
    return std::any_of(conc.choices.begin(), conc.choices.end(),
                       [](const auto& choice) { return choice.second->kind == Expr::UNAFFECTED; });
}

//! Lower each alternative's value once, checking it against the target's type
bool Lowering::lowerSelectedValues(SelectedLowering& ctx) {
    const Concurrent& conc = *ctx.concp;
    // Lower every value once. Checking the lowered value also catches a high-impedance
    // constant produced by a folded call, not only a literal in the source.
    ctx.values.reserve(conc.choices.size());
    for (const auto& alternative : conc.choices) {
        if (alternative.second->kind == Expr::UNAFFECTED) {  // Holds the target: no value
            ctx.values.push_back(nullptr);
            continue;
        }
        AstNodeExpr* valuep = lowerExpr(*alternative.second, &ctx.targetType);
        if (!valuep) {
            ctx.deleteValues(0);
            ctx.lhsp->deleteTree();
            ctx.selectorp->deleteTree();
            return false;
        }
        if (!valueConforms(ctx.targetType, *alternative.second, "selected assignment value")) {
            valuep->deleteTree();
            ctx.deleteValues(0);
            ctx.lhsp->deleteTree();
            ctx.selectorp->deleteTree();
            return false;
        }
        valuep = resizeExpr(valuep, ctx.targetType, ctx.flp);
        if (astHasZ(valuep)) ctx.tristate = true;
        ctx.values.push_back(valuep);
    }
    return true;
}

//! Lower a selected assignment with a high-impedance value as a conditional expression
AstNodeStmt* Lowering::lowerSelectedTristate(SelectedLowering& ctx) {
    FileLine* const flp = ctx.flp;
    const Concurrent& conc = *ctx.concp;
    std::vector<AstNodeExpr*>& values = ctx.values;
    // V3Tristate derives the output enable from a conditional expression, not from a
    // case item, so a selected assignment that releases the driver is lowered to the
    // equivalent if/elsif chain.
    AstNodeExpr* restp = nullptr;
    ChoiceCover covered;
    bool bad = false;
    for (std::size_t i = conc.choices.size(); i-- > 0;) {
        AstNodeExpr* const valuep = values[i];
        values[i] = nullptr;
        std::vector<AstConst*> cops;
        WideRanges wide;
        if (!lowerChoiceConsts(conc.choices[i].first, ctx.selectorp, ctx.selectorType, cops,
                               &wide)) {
            for (AstConst* const cop : cops) cop->deleteTree();
            valuep->deleteTree();
            ctx.deleteValues(0);
            if (restp) restp->deleteTree();
            ctx.lhsp->deleteTree();
            ctx.selectorp->deleteTree();
            return nullptr;
        }
        if (cops.empty() && wide.empty()) {  // The `others` alternative is the fall-through
            if (restp) {
                // A second `others` can never be selected (IEEE 1076-2008 10.5.4, 10.9)
                flp->v3error("VHDL: more than one 'others' choice in a selected "
                             "assignment.");
                bad = true;
                valuep->deleteTree();
            } else {
                restp = valuep;
            }
            continue;
        }
        if (!addChoiceValues(cops, covered, "selected assignment")) bad = true;
        if (!addWideChoices(flp, wide, covered, "selected assignment")) bad = true;
        AstNodeExpr* const condp = choiceCond(flp, ctx.selectorp, cops, wide);
        AstCond* const condexprp = new AstCond{flp, condp, valuep, restp};
        condexprp->dtypep(ctx.targetType.dtp);
        restp = condexprp;
    }
    ctx.selectorp->deleteTree();
    if (!restp) {
        // A selected assignment without `others` must be exhaustive; the
        // fall-through is then unreachable, but a conditional expression needs one.
        if (bad || !choicesComplete(ctx.selDtp, ctx.selectorType, covered)) {
            flp->v3error("VHDL: selected assignment does not cover every value of "
                         "its selector (IEEE 1076-2008 10.5.4, 10.9).");
            ctx.lhsp->deleteTree();
            return nullptr;
        }
        restp = makeRepeatedConst(flp, ctx.targetType, '0');
    } else if (bad) {
        restp->deleteTree();
        ctx.lhsp->deleteTree();
        return nullptr;
    }
    // The caller wraps this in the conditional-assignment always
    return new AstAssignW{flp, ctx.lhsp, restp};
}

//! Lower a selected assignment with a holding alternative as an if chain. Verilator reads
//! a chain whose last branch holds, or has none, as a latch. A case whose choices cover
//! the selector would have no latch, and always_latch would warn about it.
AstNodeStmt* Lowering::lowerSelectedLatch(SelectedLowering& ctx) {
    FileLine* const flp = ctx.flp;
    const Concurrent& conc = *ctx.concp;
    std::vector<AstNodeExpr*>& values = ctx.values;
    AstNodeStmt* restp = nullptr;  // The branch when no choice is selected
    bool hasOthers = false;
    ChoiceCover covered;
    bool bad = false;
    for (std::size_t i = conc.choices.size(); i-- > 0;) {
        AstNodeExpr* const valuep = values[i];
        values[i] = nullptr;
        AstNodeStmt* branchp;
        if (valuep) {
            branchp = new AstAssign{flp, ctx.lhsp->cloneTree(false), valuep};
        } else {
            branchp = new AstComment{flp, "unaffected"};
        }
        std::vector<AstConst*> cops;
        WideRanges wide;
        if (!lowerChoiceConsts(conc.choices[i].first, ctx.selectorp, ctx.selectorType, cops,
                               &wide)) {
            for (AstConst* const cop : cops) cop->deleteTree();
            branchp->deleteTree();
            if (restp) restp->deleteTree();
            ctx.deleteValues(0);
            ctx.lhsp->deleteTree();
            ctx.selectorp->deleteTree();
            return nullptr;
        }
        if (cops.empty() && wide.empty()) {  // The `others` alternative is the final branch
            if (hasOthers) {
                flp->v3error("VHDL: more than one 'others' choice in a selected assignment.");
                bad = true;
                branchp->deleteTree();
            } else {
                restp = branchp;
            }
            hasOthers = true;
            continue;
        }
        if (!addChoiceValues(cops, covered, "selected assignment")) bad = true;
        if (!addWideChoices(flp, wide, covered, "selected assignment")) bad = true;
        AstNodeExpr* const condp = choiceCond(flp, ctx.selectorp, cops, wide);
        restp = new AstIf{flp, condp, branchp, restp};
    }
    ctx.selectorp->deleteTree();
    ctx.lhsp->deleteTree();
    if (bad || (!hasOthers && !choicesComplete(ctx.selDtp, ctx.selectorType, covered))) {
        flp->v3error("VHDL: selected assignment does not cover every value of its selector "
                     "(IEEE 1076-2008 10.5.4, 10.9).");
        if (restp) restp->deleteTree();
        return nullptr;
    }
    return restp;
}

//! Lower a selected assignment without high-impedance values as a case statement
AstNodeStmt* Lowering::lowerSelectedCase(SelectedLowering& ctx) {
    FileLine* const flp = ctx.flp;
    const Concurrent& conc = *ctx.concp;
    // A choice range too wide to expand is a comparison, which the conditional-expression
    // form of a selected assignment holds
    if (ctx.selectorType.kind == VType::INT
        && std::any_of(conc.choices.begin(), conc.choices.end(),
                       [this](const auto& choice) { return choiceListWide(choice.first); })) {
        return lowerSelectedTristate(ctx);
    }
    std::vector<AstNodeExpr*>& values = ctx.values;
    AstCaseItem* itemsp = nullptr;
    AstCaseItem* currentp = nullptr;
    ChoiceCover covered;
    bool bad = false;
    for (std::size_t i = 0; i < conc.choices.size(); ++i) {
        AstNodeExpr* const valuep = values[i];
        values[i] = nullptr;
        AstNodeStmt* const assignp = new AstAssignW{flp, ctx.lhsp->cloneTree(false), valuep};
        std::vector<AstConst*> cops;
        if (!lowerChoiceConsts(conc.choices[i].first, ctx.selectorp, ctx.selectorType, cops)) {
            for (AstConst* const cop : cops) cop->deleteTree();
            assignp->deleteTree();
            ctx.deleteValues(i + 1);
            if (itemsp) itemsp->deleteTree();
            ctx.lhsp->deleteTree();
            ctx.selectorp->deleteTree();
            return nullptr;
        }
        if (cops.empty() && currentp) {
            // A second "others" alternative can never be selected (IEEE 1076-2008 10.5.4, 10.9)
            flp->v3error("VHDL: more than one 'others' choice in a selected assignment.");
            bad = true;
            assignp->deleteTree();
            continue;
        }
        if (!addChoiceValues(cops, covered, "selected assignment")) bad = true;
        AstCaseItem* const itemp = cops.empty() ? new AstCaseItem{flp, nullptr, assignp}
                                                : new AstCaseItem{flp, cops.front(), assignp};
        for (size_t j = 1; j < cops.size(); ++j) itemp->addCondsp(cops[j]);
        if (cops.empty()) currentp = itemp;
        itemsp = itemsp ? AstNode::addNext<AstCaseItem, AstCaseItem>(itemsp, itemp) : itemp;
    }
    ctx.lhsp->deleteTree();
    if (!itemsp) {
        ctx.selectorp->deleteTree();
        return nullptr;
    }
    if (!bad && !currentp && !choicesComplete(ctx.selDtp, ctx.selectorType, covered)) {
        flp->v3error("VHDL: selected assignment does not cover every value of its selector "
                     "(IEEE 1076-2008 10.5.4, 10.9).");
        bad = true;
    }
    if (bad) {
        itemsp->deleteTree();
        ctx.selectorp->deleteTree();
        return nullptr;
    }
    return makeCase(flp, ctx.selectorp, itemsp);
}

AstNodeStmt* Lowering::lowerAggregateAssign(FileLine* flp, const Expr& target, const Expr& value,
                                            bool variable, bool concurrentProc) {
    if (target.kind != Expr::AGG_POSITIONAL) {
        unsupportedError(flp, "aggregate assignment target with choices");
        return nullptr;
    }
    std::vector<AstNodeExpr*> lhsv;
    int totalWidth = 0;
    bool failed = false;
    for (const ExprP& elementp : target.args) {
        if (!elementp) continue;
        if (elementp->kind == Expr::AGG_POSITIONAL || elementp->kind == Expr::AGG_NAMED) {
            unsupportedError(flp, "nested aggregate assignment target");
            failed = true;
            break;
        }
        // A null-range array has no elements, so it takes no bits of the value and writes
        // nothing (IEEE 1076-2008 5.3.2, 10.5); its packed dtype would give it two bits
        VType elementType;
        if (typeOfDesignator(*elementp, elementType) && elementType.isVector()
            && elementType.width == 0) {
            continue;
        }
        AstNodeExpr* const lhsp = lowerDesignator(*elementp, true);
        if (!lhsp) {
            failed = true;
            break;
        }
        lhsv.push_back(lhsp);
        totalWidth += lhsp->width();
    }
    if (failed || lhsv.empty() || totalWidth == 0) {
        for (AstNodeExpr* const lhsp : lhsv) lhsp->deleteTree();
        return nullptr;
    }
    const VType totalType = vectorType(flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED, totalWidth);
    AstNodeExpr* valuep = lowerExpr(value, &totalType);
    if (!valuep) {
        for (AstNodeExpr* const lhsp : lhsv) lhsp->deleteTree();
        return nullptr;
    }
    valuep = resizeExpr(valuep, totalType, flp);
    AstNodeStmt* headp = nullptr;
    int offset = totalWidth;
    for (AstNodeExpr* const lhsp : lhsv) {
        const int width = lhsp->width();
        offset -= width;
        AstNodeExpr* partp = nullptr;
        if (width == totalWidth) {
            partp = valuep->cloneTree(false);
        } else {
            AstSel* const selp = new AstSel{flp, valuep->cloneTree(false), offset, width};
            selp->dtypep(lhsp->dtypep());
            partp = selp;
        }
        AstNodeStmt* assignp = nullptr;
        if (variable) {
            assignp = newVariableAssign(flp, lhsp, partp);
        } else if (concurrentProc) {
            assignp = new AstAssignW{flp, lhsp, partp};
        } else {
            assignp = new AstAssignDly{flp, lhsp, partp};
        }
        headp = headp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(headp, assignp) : assignp;
    }
    valuep->deleteTree();
    return headp;
}

AstNodeStmt* Lowering::lowerAssign(const Stmt& stmt, bool concurrent, bool variable) {
    if (m_passive) {
        stmt.flp->v3error("VHDL: assignment in the entity statement part.");
        return nullptr;
    }
    // A delay of zero is a delta, which a cycle model already has; a longer one needs a
    // scheduled update, which a process body has no notion of
    if (stmt.delay && !staticZeroDelay(stmt.delay)) {
        unsupportedError(stmt.flp, "signal assignment with a delay");
        return nullptr;
    }
    if (stmt.target->kind == Expr::AGG_POSITIONAL || stmt.target->kind == Expr::AGG_NAMED) {
        return lowerAggregateAssign(stmt.flp, *stmt.target, *stmt.value, variable,
                                    m_concurrentProc);
    }
    // A slice whose bounds cross is a null array (IEEE 1076-2008 8.5): a loop that
    // shifts a pipeline writes `p(2 to N)` and, with N=1, `p(2 to 1)`, which assigns
    // nothing
    if (stmt.target->kind == Expr::SLICE && stmt.target->b && stmt.target->c) {
        int64_t left = 0;
        int64_t right = 0;
        if (staticIndexesFold(stmt.target->b, stmt.target->c, left, right)) {
            const bool empty = stmt.target->text == "downto" ? left < right : left > right;
            if (empty) return nullptr;
        }
    }
    // A whole null array is likewise a no-op; skip it before its aggregate value is
    // lowered into a zero-width expression
    {
        VType targetType;
        if (actualType(*stmt.target, targetType) && targetType.isVector()
            && targetType.width == 0) {
            return nullptr;
        }
    }
    if (stmt.force == Stmt::FORCE_RELEASE) {
        AstNodeExpr* const releasep = lowerDesignator(*stmt.target, true);
        if (!releasep) return nullptr;
        v3Global.setHasForceableSignals();
        return new AstRelease{stmt.flp, releasep};
    }
    // A bare `x <= unaffected;` leaves the target unchanged, so emit nothing
    if (stmt.alternatives.empty() && stmt.value && stmt.value->kind == Expr::UNAFFECTED) {
        return nullptr;
    }
    // A slice whose width is only known at run time cannot be one selection node
    if (stmt.target->kind == Expr::SLICE && stmt.target->a && stmt.target->b && stmt.target->c
        && stmt.alternatives.empty()) {
        int64_t count = 0;
        if (!sliceWidth(*stmt.target->b, *stmt.target->c, stmt.target->text != "downto", count)) {
            return lowerDynamicSliceAssign(stmt, variable);
        }
    }
    AstNodeExpr* lhsp = lowerDesignator(*stmt.target, true);
    if (!lhsp) return nullptr;
    const VType ltype = typeOfTarget(*stmt.target, lhsp);
    AstNodeExpr* rhsp = nullptr;
    if (!stmt.alternatives.empty()) {
        // `unaffected` means the target's current value, so offer a read of the target
        AstNodeExpr* const targetReadp = lowerDesignator(*stmt.target, false);
        rhsp = lowerConditionalChain(stmt.flp, stmt.alternatives, ltype, targetReadp);
        if (targetReadp) targetReadp->deleteTree();
    } else {
        rhsp = lowerExpr(*stmt.value, &ltype);
        if (rhsp && stmt.value && !valueConforms(ltype, *stmt.value, "assignment value")) {
            rhsp->deleteTree();
            rhsp = nullptr;
        }
        if (rhsp) rhsp = resizeExpr(rhsp, ltype, stmt.flp);
    }
    if (!rhsp) {
        lhsp->deleteTree();
        return nullptr;
    }
    // A null array has no elements, so assigning to it is a no-op (IEEE 1076-2008
    // 5.3.2); emitting a zero-width assignment would fail in V3Width
    if (ltype.isVector() && ltype.width == 0) {
        lhsp->deleteTree();
        rhsp->deleteTree();
        return nullptr;
    }
    // Only variable assignments update immediately; a signal write waits for the
    // delta even in the time-zero activation (IEEE 1076-2008 10.5)
    if (variable) return newVariableAssign(stmt.flp, lhsp, rhsp);
    if (stmt.force == Stmt::FORCE_SET) {
        v3Global.setHasForceableSignals();
        // The force overlays the signal, so its drivers keep writing the variable, which
        // then holds their effective value; a release exposes that value rather than the
        // forced one (IEEE 1076-2008 10.5.2.1). An external name is not linked yet here,
        // so its release keeps the forced value
        if (AstVarRef* const refp = VN_CAST(lhsp->baseFromp(true), VarRef)) {
            refp->varp()->isContinuously(true);
        }
        return new AstAssignForce{stmt.flp, lhsp, rhsp};
    }
    // A concurrent procedure call drives its signal actuals as continuous assignments
    if (m_concurrentProc) return new AstAssignW{stmt.flp, lhsp, rhsp};
    return new AstAssignDly{stmt.flp, lhsp, rhsp};
}

AstNodeExpr*
Lowering::lowerConditionalChain(FileLine* flp,
                                const std::vector<std::pair<ExprP, ExprP>>& alternatives,
                                const VType& type, AstNodeExpr* targetReadp) {
    AstNodeExpr* restp = nullptr;  // Value when no condition holds
    for (std::size_t i = alternatives.size(); i-- > 0;) {
        const auto& alt = alternatives[i];
        AstNodeExpr* valuep = nullptr;
        if (alt.first->kind == Expr::UNAFFECTED) {
            if (!targetReadp) {
                unsupportedError(flp, "'unaffected' assignment to a variable");
                if (restp) restp->deleteTree();
                return nullptr;
            }
            valuep = static_cast<AstNodeExpr*>(targetReadp->cloneTree(false));
        } else {
            valuep = lowerExpr(*alt.first, &type);
            if (!valuep) {
                if (restp) restp->deleteTree();
                return nullptr;
            }
            if (!valueConforms(type, *alt.first, "assignment value")) {
                valuep->deleteTree();
                if (restp) restp->deleteTree();
                return nullptr;
            }
            valuep = resizeExpr(valuep, type, flp);
        }
        if (!alt.second) {
            if (restp) restp->deleteTree();
            restp = valuep;
            continue;
        }
        AstNodeExpr* const condp = lowerExpr(*alt.second, nullptr);
        if (!condp) {
            valuep->deleteTree();
            if (restp) restp->deleteTree();
            return nullptr;
        }
        if (condp->width() != 1) {
            condp->v3error("VHDL: condition is not a 1-bit value.");
            condp->deleteTree();
            valuep->deleteTree();
            if (restp) restp->deleteTree();
            return nullptr;
        }
        AstCond* const condexprp = new AstCond{flp, condp, valuep, restp};
        condexprp->dtypep(type.dtp);
        restp = condexprp;
    }
    return restp;
}

AstNodeStmt* Lowering::lowerIf(const Stmt& stmt) {
    AstNodeStmt* elsesp = nullptr;
    // A value tracked before the statement still holds inside each branch, which are
    // lowered in reverse, so each one starts from the same values
    const auto entryVals = saveVarVals();
    // A branch runs only if no earlier condition held, so an earlier condition over
    // constants that did not fold leaves it undecided as well
    std::vector<bool> unfolded(stmt.branches.size(), false);
    bool undecided = false;
    for (std::size_t i = 0; i < stmt.branches.size(); ++i) {
        const auto& cond = stmt.branches[i].first;
        bool staticValue = false;
        if (cond && !evalCond(*cond, staticValue)) {
            std::set<std::string> names;
            collectExprNames(*cond, names);
            undecided = undecided
                        || std::none_of(names.begin(), names.end(), [&](const std::string& name) {
                               return m_scope.count(name);
                           });
        }
        unfolded[i] = undecided;
    }
    for (std::size_t i = stmt.branches.size(); i-- > 0;) {
        const auto& branch = stmt.branches[i];
        // A static condition decides its branch before it is lowered: a branch that cannot
        // run may hold a null slice, which is legal but has no model form (IEEE 1076-2008
        // 8.5), or a conversion the model cannot represent
        bool staticValue = false;
        const bool isStatic = branch.first && evalCond(*branch.first, staticValue);
        restoreVarVals(entryVals);
        m_unfoldedBranch += unfolded[i];
        AstNodeStmt* bodyp = (isStatic && !staticValue) ? nullptr : lowerStmtList(branch.second);
        m_unfoldedBranch -= unfolded[i];
        if (!branch.first) {
            elsesp = bodyp;
            continue;
        }
        if (isStatic) {
            if (staticValue) {
                if (elsesp) elsesp->deleteTree();
                elsesp = bodyp;
            } else if (bodyp) {
                bodyp->deleteTree();
            }
            continue;
        }
        AstNodeExpr* const condp = lowerCond(*branch.first);
        if (!condp) {
            if (bodyp) bodyp->deleteTree();
            continue;
        }
        const AstConst* const constp = VN_CAST(condp, Const);
        if (constp && constp->num().width() == 1 && !constp->num().isFourState()) {
            const bool taken = constp->num().toUInt() != 0;
            condp->deleteTree();
            if (taken) {
                if (elsesp) elsesp->deleteTree();
                elsesp = bodyp;
            } else if (bodyp) {
                bodyp->deleteTree();
            }
            continue;
        }
        elsesp = new AstIf{stmt.flp, condp, bodyp, elsesp};
    }
    return elsesp;
}

AstNodeStmt* Lowering::lowerStmt(const Stmt& stmt) {
    if (stmt.kind == Stmt::ASSIGN) return lowerAssign(stmt, false);
    if (stmt.kind == Stmt::VAR_ASSIGN) return lowerAssign(stmt, false, true);
    if (stmt.kind == Stmt::IF) return lowerIf(stmt);
    if (stmt.kind == Stmt::CASE) return lowerCase(stmt);
    if (stmt.kind == Stmt::REPORT) return lowerReport(stmt);
    if (stmt.kind == Stmt::ASSERT) return lowerAssert(stmt);
    if (stmt.kind == Stmt::CALL) {
        // `finish` and `stop` of std.env both end the simulation, with or without a
        // status, and there is no interactive mode to stop into (IEEE 1076-2008 16.5)
        const Expr& callee
            = stmt.value->kind == Expr::INDEX && stmt.value->a ? *stmt.value->a : *stmt.value;
        if ((callee.text == "finish" || callee.text == "stop")
            && !m_subprograms.count(callee.text)) {
            return new AstFinish{stmt.flp};
        }
        if (isTextioProcedure(callee.text) && !m_subprograms.count(callee.text)) {
            return lowerTextioCall(stmt, callee.text);
        }
        return lowerProcedureCall(*stmt.value, m_concurrentProc > 0);
    }
    if (stmt.kind == Stmt::RETURN) return lowerReturn(stmt);
    if (stmt.kind == Stmt::FOR) return lowerFor(stmt);
    if (stmt.kind == Stmt::WHILE || stmt.kind == Stmt::LOOP) return lowerWhile(stmt);
    if (stmt.kind == Stmt::WAIT) {
        // A bare wait reached at run time suspends the process for good (IEEE
        // 1076-2008 10.2); any other wait inside a body has no model here
        if (stmt.waitForever && m_suspendFlagp) {
            return new AstAssign{stmt.flp, new AstVarRef{stmt.flp, m_suspendFlagp, VAccess::WRITE},
                                 bitConst(stmt.flp, '1')};
        }
        if (m_seqWait) return lowerSequentialWait(stmt);
        unsupportedError(stmt.flp, "wait statement inside a process body");
        return nullptr;
    }
    // exit/next are handled by lowerStmtList, which owns their flags
    return nullptr;
}

bool Lowering::choiceRangeBounds(const Expr& choice, int64_t& low, int64_t& high) {
    if (choice.kind == Expr::SLICE) {
        int64_t first = 0;
        int64_t last = 0;
        if (!staticInt(choice.b, first) || !staticInt(choice.c, last)) return false;
        low = std::min(first, last);
        high = std::max(first, last);
        return true;
    }
    const auto subtypeIt = choice.kind == Expr::NAME ? m_types.find(choice.text) : m_types.end();
    if (subtypeIt == m_types.end() || subtypeIt->second.kind != VType::INT) return false;
    low = subtypeIt->second.intLow;
    high = subtypeIt->second.intHigh;
    return true;
}

AstNodeStmt* Lowering::lowerCaseRanges(const Stmt& stmt, AstNodeExpr* selectorp,
                                       const VType& selType,
                                       const std::map<std::string, ExprP>& entryVals) {
    FileLine* const flp = stmt.flp;
    struct Alternative final {
        AstNodeExpr* condp = nullptr;  // Null for the others alternative
        AstNodeStmt* bodyp = nullptr;
    };
    std::vector<Alternative> alternatives;
    std::vector<std::pair<int64_t, int64_t>> intervals;
    bool hasOthers = false;
    bool bad = false;
    const auto logic = [this, flp] { return findBasic(flp, VBasicDTypeKwd::LOGIC); };
    for (const auto& item : stmt.caseItems) {
        restoreVarVals(entryVals);
        Alternative alt;
        alt.bodyp = lowerStmtList(item.second);
        const bool others
            = item.first.empty()
              || std::any_of(item.first.begin(), item.first.end(), [](const ExprP& c) {
                     return c && c->kind == Expr::NAME && c->text == "others";
                 });
        if (others) {
            if (hasOthers) {
                flp->v3error("VHDL: more than one 'others' choice in a case statement.");
                bad = true;
            }
            hasOthers = true;
        }
        for (const ExprP& choicep : item.first) {
            if (!choicep || (choicep->kind == Expr::NAME && choicep->text == "others")) continue;
            int64_t low = 0;
            int64_t high = 0;
            AstNodeExpr* condp = nullptr;
            if (choiceRangeBounds(*choicep, low, high)) {
                AstNodeExpr* const gep
                    = new AstGteS{flp, selectorp->cloneTree(false), makeIntConst(flp, low)};
                gep->dtypep(logic());
                AstNodeExpr* const lep
                    = new AstLteS{flp, selectorp->cloneTree(false), makeIntConst(flp, high)};
                lep->dtypep(logic());
                condp = new AstAnd{flp, gep, lep};
                condp->dtypep(logic());
            } else if (staticIntFold(choicep, low)) {
                high = low;
                condp = new AstEq{flp, selectorp->cloneTree(false), makeIntConst(flp, low)};
                condp->dtypep(logic());
            } else {
                unsupportedError(choicep->flp, "non-static case choice");
                bad = true;
                continue;
            }
            intervals.emplace_back(low, high);
            if (alt.condp) {
                AstNodeExpr* const orp = new AstOr{flp, alt.condp, condp};
                orp->dtypep(logic());
                condp = orp;
            }
            alt.condp = condp;
        }
        alternatives.push_back(alt);
    }
    // Choices must neither overlap nor, without others, leave a value of the selector out
    std::sort(intervals.begin(), intervals.end());
    for (size_t i = 1; i < intervals.size(); ++i) {
        if (intervals[i].first <= intervals[i - 1].second) {
            flp->v3error("VHDL: duplicate choice in a case statement (IEEE 1076-2008 10.9).");
            bad = true;
            break;
        }
    }
    if (!bad && !hasOthers) {
        int64_t next = selType.intLow;
        for (const auto& interval : intervals) {
            if (interval.first > next) break;
            next = std::max(next, interval.second + 1);
        }
        if (next <= selType.intHigh) {
            errorCaseCoverage(flp);
            bad = true;
        }
    }
    selectorp->deleteTree();
    AstNodeStmt* chainp = nullptr;
    for (size_t i = alternatives.size(); i-- > 0;) {
        Alternative& alt = alternatives[i];
        if (bad) {
            if (alt.condp) alt.condp->deleteTree();
            if (alt.bodyp) alt.bodyp->deleteTree();
        } else if (!alt.condp) {
            // The others alternative ends the chain
            if (chainp) chainp->deleteTree();
            chainp = alt.bodyp;
        } else {
            chainp = new AstIf{flp, alt.condp, alt.bodyp, chainp};
        }
    }
    return bad ? nullptr : chainp;
}

AstNodeStmt* Lowering::lowerCase(const Stmt& stmt) {
    FileLine* const flp = stmt.flp;
    // As in an if, an alternative starts from the values that held before the statement
    const auto entryVals = saveVarVals();
    AstNodeExpr* const selectorp = lowerExpr(*stmt.selector, nullptr);
    if (!selectorp) return nullptr;
    AstNodeDType* const selDtp = selectorp->dtypep();
    const VType selType = selectorType(*stmt.selector, selDtp);
    if (!discreteSelectorType(selType)) {
        flp->v3error("VHDL: case selector is not discrete (IEEE 1076-2008 10.9).");
        selectorp->deleteTree();
        return nullptr;
    }
    if (stmt.caseItems.empty()) {
        flp->v3error("VHDL: case statement has no alternatives.");
        selectorp->deleteTree();
        return nullptr;
    }
    // A choice range wider than can be expanded to one case item per value is a comparison
    if (selType.kind == VType::INT) {
        bool wide = false;
        for (const auto& item : stmt.caseItems) {
            for (const ExprP& choicep : item.first) {
                int64_t low = 0;
                int64_t high = 0;
                if (choicep && choiceRangeBounds(*choicep, low, high)
                    && high - low >= MAX_EXPANDED_RANGE_VALUES) {
                    wide = true;
                }
            }
        }
        if (wide) return lowerCaseRanges(stmt, selectorp, selType, entryVals);
    }
    AstCaseItem* itemsp = nullptr;
    AstCaseItem* currentp = nullptr;  // The "others" alternative, if seen
    ChoiceCover covered;
    bool bad = false;
    for (const auto& item : stmt.caseItems) {
        restoreVarVals(entryVals);
        AstNodeStmt* const bodyp = lowerStmtList(item.second);
        for (const ExprP& choicep : item.first) {
            if (choicep->kind == Expr::STRING_LIT || choicep->kind == Expr::BITS_LIT) {
                checkLiteralElements(choicep->flp, *choicep, &selType);
            }
        }
        std::vector<AstConst*> cops;
        if (!lowerChoiceConsts(item.first, selectorp, selType, cops)) {
            for (AstConst* const cop : cops) cop->deleteTree();
            if (bodyp) bodyp->deleteTree();
            if (itemsp) itemsp->deleteTree();
            selectorp->deleteTree();
            return nullptr;
        }
        if (cops.empty() && currentp) {
            // A second "others" alternative can never be selected (IEEE 1076-2008 10.9)
            flp->v3error("VHDL: more than one 'others' choice in a case statement.");
            bad = true;
            if (bodyp) bodyp->deleteTree();
            continue;
        }
        if (!addChoiceValues(cops, covered, "case statement")) bad = true;
        AstCaseItem* const caseItemp = cops.empty() ? new AstCaseItem{flp, nullptr, bodyp}
                                                    : new AstCaseItem{flp, cops.front(), bodyp};
        for (size_t i = 1; i < cops.size(); ++i) caseItemp->addCondsp(cops[i]);
        if (cops.empty()) currentp = caseItemp;
        itemsp
            = itemsp ? AstNode::addNext<AstCaseItem, AstCaseItem>(itemsp, caseItemp) : caseItemp;
    }
    if (!itemsp) {
        selectorp->deleteTree();
        return nullptr;
    }
    if (!bad && !currentp && !choicesComplete(selDtp, selType, covered)) {
        errorCaseCoverage(flp);
        bad = true;
    }
    if (bad) {
        itemsp->deleteTree();
        selectorp->deleteTree();
        return nullptr;
    }
    return makeCase(flp, selectorp, itemsp);
}

AstNodeStmt* Lowering::lowerStmtList(const std::vector<StmtP>& stmts) {
    return lowerStmtRange(stmts, 0, stmts.size());
}

AstNodeStmt* Lowering::lowerStmtRange(const std::vector<StmtP>& stmts, std::size_t begin,
                                      std::size_t end) {
    // A statement list is a sink, so a local array of an inlined function becomes a
    // variable here rather than a rebuilt expression
    const bool savedMaterialize = m_materializeLocals;
    m_materializeLocals = true;
    // Statements the enclosing statement's condition produced run before that statement,
    // not inside this list
    AstNodeStmt* const outerPendingp = takePendingStmts();
    AstNodeStmt* headp = nullptr;
    // Conditions that must hold for the following statements to run, set by exit/next
    AstNodeExpr* runCondp = nullptr;
    for (std::size_t index = begin; index < end; ++index) {
        const StmtP& stmtp = stmts[index];
        if (stmtp->kind == Stmt::EXIT || stmtp->kind == Stmt::NEXT) {
            const bool isExit = stmtp->kind == Stmt::EXIT;
            LoopFrame* const framep = findLoop(stmtp->loopLabel);
            if (!framep) stmtp->flp->v3fatalSrc("exit/next outside a loop passed the parser");
            AstVar* const flagp = isExit ? framep->exitp : framep->nextp;
            AstNodeExpr* condp = nullptr;
            if (stmtp->value) {
                condp = lowerCond(*stmtp->value);
                if (!condp) continue;
                // The condition's temporaries are assigned where it is evaluated
                if (AstNodeStmt* const pendingp = takePendingStmts()) {
                    headp = headp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(headp, pendingp)
                                  : pendingp;
                }
            }
            AstNodeStmt* const setp = setLoopFlag(stmtp->flp, flagp, condp);
            if (setp)
                headp = headp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(headp, setp) : setp;
            if (!condp) break;  // Unconditional: the rest of this body is unreachable
            AstNodeExpr* const clearp
                = new AstNot{stmtp->flp, new AstVarRef{stmtp->flp, flagp, VAccess::READ}};
            clearp->dtypep(findBasic(stmtp->flp, VBasicDTypeKwd::LOGIC));
            if (runCondp) {
                AstNodeExpr* const andp = new AstAnd{stmtp->flp, runCondp, clearp};
                andp->dtypep(clearp->dtypep());
                runCondp = andp;
            } else {
                runCondp = clearp;
            }
            continue;
        }
        AstNodeStmt* const stmtNodep = lowerStmt(*stmtp);
        // Statements the call's materialized locals produced run before this statement
        AstNodeStmt* const pendingp = takePendingStmts();
        AstNodeStmt* nodep = stmtNodep;
        if (pendingp) {
            nodep = stmtNodep ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(pendingp, stmtNodep)
                              : pendingp;
        }
        updateVarVals(*stmtp);
        if (!nodep) continue;
        // A failing assert latches a flag: the statements after it run only when it did not
        // fail, and its condition must not be read again after they change what it reads
        AstVar* assertFlagp = nullptr;
        if (stmtp->kind == Stmt::ASSERT && stmtp->severity == Stmt::SEV_FAILURE && !m_seqWait) {
            if (AstIf* const assertp = VN_CAST(stmtNodep, If)) {
                assertFlagp = newLoopFlag(stmtp->flp, "assert");
                assertp->addThensp(setLoopFlag(stmtp->flp, assertFlagp, nullptr));
                nodep = AstNode::addNext<AstNodeStmt, AstNodeStmt>(
                    clearLoopFlag(stmtp->flp, assertFlagp), nodep);
            }
        }
        // Statements after a conditional exit/next only run when it was not taken
        if (runCondp) nodep = new AstIf{stmtp->flp, runCondp->cloneTree(false), nodep, nullptr};
        if (AstNodeExpr* const guardp = loopGuard(stmtp->flp)) {
            nodep = new AstIf{stmtp->flp, guardp, nodep, nullptr};
        }
        headp = headp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(headp, nodep) : nodep;
        // A wait suspends the process at once: the rest of this list never runs
        if (stmtp->kind == Stmt::WAIT && !m_seqWait) break;
        if (stmtp->kind == Stmt::RETURN) break;
        // Severity failure ends the run at the statement (10.3 only has an implementation
        // continue after NOTE, WARNING or ERROR, IEEE 1076-2008 10.3, 10.4):
        // nothing after an unconditional report runs, and the statements after a
        // failing assert run only when it did not fail
        if (stmtp->severity != Stmt::SEV_FAILURE) continue;
        if (stmtp->kind == Stmt::REPORT) break;
        if (!assertFlagp) continue;
        AstNodeExpr* const passedp
            = new AstNot{stmtp->flp, new AstVarRef{stmtp->flp, assertFlagp, VAccess::READ}};
        passedp->dtypep(findBasic(stmtp->flp, VBasicDTypeKwd::LOGIC));
        if (runCondp) {
            AstNodeExpr* const andp = new AstAnd{stmtp->flp, runCondp, passedp};
            andp->dtypep(passedp->dtypep());
            runCondp = andp;
        } else {
            runCondp = passedp;
        }
    }
    if (runCondp) runCondp->deleteTree();
    m_materializeLocals = savedMaterialize;
    if (AstNodeStmt* const leftp = takePendingStmts()) {
        headp = headp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(leftp, headp) : leftp;
    }
    m_pendingStmtp = outerPendingp;
    return headp;
}

//! Innermost active loop, or the one with the given label
Lowering::LoopFrame* Lowering::findLoop(const std::string& label) {
    for (size_t i = m_loops.size(); i-- > 0;) {
        if (label.empty() || m_loops[i].label == label) return &m_loops[i];
    }
    return nullptr;
}

AstVar* Lowering::newLoopFlag(FileLine* flp, const char* what) {
    const std::string name = std::string{"__Vloop_"} + std::to_string(++m_loopSeq) + "__" + what;
    AstVar* const varp
        = new AstVar{flp, VVarType::VAR, name, findBasic(flp, VBasicDTypeKwd::LOGIC)};
    m_modp->addStmtsp(varp);
    return varp;
}

//! `if (cond) flag = 1`, or `flag = 1` when there is no condition
AstNodeStmt* Lowering::setLoopFlag(FileLine* flp, AstVar* flagp, AstNodeExpr* condp) {
    AstNodeExpr* const lhsp = new AstVarRef{flp, flagp, VAccess::WRITE};
    AstNodeExpr* const rhsp = bitConst(flp, '1');
    AstAssign* const assignp = new AstAssign{flp, lhsp, rhsp};
    if (!condp) return assignp;
    return new AstIf{flp, condp, assignp, nullptr};
}

//! Clear a loop flag before it is tested again
AstNodeStmt* Lowering::clearLoopFlag(FileLine* flp, AstVar* flagp) {
    AstNodeExpr* const lhsp = new AstVarRef{flp, flagp, VAccess::WRITE};
    AstNodeExpr* const rhsp = bitConst(flp, '0');
    return new AstAssign{flp, lhsp, rhsp};
}

//! Whether any expression in a statement list calls rising_edge or falling_edge
bool Lowering::stmtsContainEdge(const std::vector<StmtP>& stmts) const {
    for (const StmtP& stmtp : stmts) {
        if (!stmtp) continue;
        for (const ExprP* const exprp :
             {&stmtp->target, &stmtp->value, &stmtp->selector, &stmtp->b, &stmtp->c}) {
            if (*exprp && containsEdgeCall(**exprp)) return true;
        }
        for (const auto& branch : stmtp->branches) {
            if (branch.first && containsEdgeCall(*branch.first)) return true;
            if (stmtsContainEdge(branch.second)) return true;
        }
        for (const auto& item : stmtp->caseItems) {
            if (stmtsContainEdge(item.second)) return true;
        }
        if (stmtsContainEdge(stmtp->body)) return true;
    }
    return false;
}

//! Collect the names an expression mentions
void Lowering::collectExprNames(const Expr& expr, std::set<std::string>& names) {
    if (expr.kind == Expr::NAME) {
        names.insert(expr.text);
        return;
    }
    for (const ExprP& childp : expr.args) {
        if (childp) collectExprNames(*childp, names);
    }
    if (expr.a) collectExprNames(*expr.a, names);
    if (expr.b) collectExprNames(*expr.b, names);
    if (expr.c) collectExprNames(*expr.c, names);
    for (const std::vector<ExprP>& choiceList : expr.choices) {
        for (const ExprP& choicep : choiceList) {
            if (choicep) collectExprNames(*choicep, names);
        }
    }
}

//! Whether a statement list (recursively) contains an exit or next
bool Lowering::usesExitNext(const std::vector<StmtP>& stmts) {
    for (const StmtP& stmtp : stmts) {
        if (!stmtp) continue;
        if (stmtp->kind == Stmt::EXIT || stmtp->kind == Stmt::NEXT
            || stmtp->kind == Stmt::RETURN) {
            return true;
        }
        for (const auto& branch : stmtp->branches) {
            if (usesExitNext(branch.second)) return true;
        }
        for (const auto& item : stmtp->caseItems) {
            if (usesExitNext(item.second)) return true;
        }
        if (usesExitNext(stmtp->body)) return true;
    }
    return false;
}

//! Whether a statement list (recursively) contains a bare `wait;`
bool Lowering::usesBareWait(const std::vector<StmtP>& stmts) {
    for (const StmtP& stmtp : stmts) {
        if (!stmtp) continue;
        if (stmtp->kind == Stmt::WAIT && stmtp->waitForever) return true;
        for (const auto& branch : stmtp->branches) {
            if (usesBareWait(branch.second)) return true;
        }
        for (const auto& item : stmtp->caseItems) {
            if (usesBareWait(item.second)) return true;
        }
        if (usesBareWait(stmtp->body)) return true;
    }
    return false;
}

//! Whether a statement list (recursively) ends the run: a report or assert of
//! severity failure (IEEE 1076-2008 10.3, 10.4)
bool Lowering::usesSeverityFailure(const std::vector<StmtP>& stmts) {
    for (const StmtP& stmtp : stmts) {
        if (!stmtp) continue;
        if ((stmtp->kind == Stmt::REPORT || stmtp->kind == Stmt::ASSERT)
            && stmtp->severity == Stmt::SEV_FAILURE) {
            return true;
        }
        for (const auto& branch : stmtp->branches) {
            if (usesSeverityFailure(branch.second)) return true;
        }
        for (const auto& item : stmtp->caseItems) {
            if (usesSeverityFailure(item.second)) return true;
        }
        if (usesSeverityFailure(stmtp->body)) return true;
    }
    return false;
}

//! Condition under which the rest of the enclosing loops may still run
AstNodeExpr* Lowering::loopGuard(FileLine* flp) const {
    AstNodeExpr* guardp = nullptr;
    for (const LoopFrame& frame : m_loops) {
        if (!frame.guard) continue;
        for (AstVar* const flagp : {frame.exitp, frame.nextp}) {
            AstNodeExpr* const notp = new AstNot{flp, new AstVarRef{flp, flagp, VAccess::READ}};
            notp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
            if (!guardp) {
                guardp = notp;
                continue;
            }
            AstNodeExpr* const andp = new AstAnd{flp, guardp, notp};
            andp->dtypep(notp->dtypep());
            guardp = andp;
        }
    }
    return guardp;
}

//! Lower a process that suspends on a wait statement instead of a sensitivity list
void Lowering::lowerWaitProcess(const Process& process) {
    FileLine* const flp = process.flp;
    LocalPart part{*this};
    WaitEvents events;
    VL_RESTORER(m_waitEvents);
    m_waitEvents = &events;
    emitProcessDecls(part, process);
    WaitProcessLowering ctx;
    ctx.processp = &process;
    ctx.flp = flp;
    m_deltaTogglep = nullptr;
    ctx.waitIndex = process.body.size();
    ctx.stopIndex = process.body.size();
    if (needsSequentialWaits(process)) {
        lowerSequentialWaitProcess(process);
        return;
    }
    ctx.waitp = findProcessWait(process, ctx.waitIndex);
    if (!ctx.waitp) {
        lowerWaitWithoutWait(process, flp);
        return;
    }
    if (!findTrailingWait(process, ctx)) return;
    const std::vector<StmtP>& bodyStmts = process.body;
    // A bare `wait;` in the body, other than the process's own first wait, suspends
    // the process when reached (IEEE 1076-2008 10.2): a flag gates every later
    // activation, and the reached wait sets it
    m_suspendFlagp = nullptr;
    ctx.bareWaitInBody = !ctx.waitp->waitForever && usesBareWait(bodyStmts);
    if (ctx.waitp->delay) {
        lowerTimedWaitProcess(ctx);
        if (!events.flags.empty()) unsupportedError(flp, "'event after 'wait for'");
        return;
    }
    // The statements before the wait run once at time zero
    m_initial = true;
    AstNodeStmt* const preInitp = lowerStmtRange(bodyStmts, 0, ctx.waitIndex);
    m_initial = false;
    if (preInitp) m_firstRuns.push_back(new AstInitialStatic{flp, preInitp});
    if (ctx.waitp->waitForever) {
        // A bare wait suspends the process forever
        return;
    }
    UASSERT(ctx.waitp->value, "A wait on a signal list is lowered as a sequential wait");
    m_edges.clear();
    m_inWaitCond = true;
    AstNodeExpr* const condp = lowerCond(*ctx.waitp->value);
    m_inWaitCond = false;
    if (!condp) return;
    AstNodeStmt* condPendingp = takePendingStmts();  // Temporaries of the condition
    const std::vector<Edge> edges = m_edges;
    m_edges.clear();
    AstSenItem* const itemsp = makeWaitSensitivity(*ctx.waitp->value, edges, flp,
                                                   containsEdgeCall(*ctx.waitp->value, true));
    if (!itemsp) {
        unsupportedError(flp, "wait statement without a sensitivity item");
        condp->deleteTree();
        if (condPendingp) condPendingp->deleteTree();
        return;
    }
    // Each activation runs the statements after the wait, then those before it
    m_initial = false;
    if (ctx.bareWaitInBody && !ctx.singleShot) makeWaitSuspendFlag(flp);
    AstNodeStmt* bodyp = makeWaitActivationBody(ctx, condp);
    checkConditionEvent(flp, itemsp);
    // 'event is true only of the one signal that can have resumed the process
    for (const auto& entry : events.flags) {
        if (itemsp->nextp() || VN_AS(itemsp->sensp(), VarRef)->varp() != entry.first) {
            unsupportedError(flp, "'event of a signal the wait is not solely sensitive to");
            break;
        }
    }
    if (condPendingp) {
        bodyp = bodyp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(condPendingp, bodyp)
                      : condPendingp;
    }
    if (bodyp) {
        m_modp->addStmtsp(
            new AstAlways{flp, VAlwaysKwd::ALWAYS, new AstSenTree{flp, itemsp}, bodyp});
    } else {
        itemsp->deleteTree();
    }
    m_suspendFlagp = nullptr;
}

//! First wait in a process body, whose surrounding statements bracket each activation
const Stmt* Lowering::findProcessWait(const Process& process, std::size_t& waitIndex) const {
    // Find the first wait; statements around it run at time zero and per activation
    for (std::size_t i = 0; i < process.body.size(); ++i) {
        if (process.body[i] && process.body[i]->kind == Stmt::WAIT) {
            waitIndex = i;
            return process.body[i].get();
        }
    }
    return nullptr;
}

//! Lower a process with no wait, which runs once unless it ends the run itself
void Lowering::lowerWaitWithoutWait(const Process& process, FileLine* flp) {
    // A severity-failure report or assert, when the process reaches it, ends
    // the run (IEEE 1076-2008 10.3, 10.4), which is a valid process stopper: the body
    // runs once, at time zero, and the run ends at the failure
    if (!usesSeverityFailure(process.body)) {
        unsupportedError(flp, "process without a sensitivity list or wait statement");
        return;
    }
    m_initial = true;
    m_varVals.clear();
    AstNodeStmt* const initp = lowerStmtList(process.body);
    m_initial = false;
    if (initp) m_firstRuns.push_back(new AstInitialStatic{flp, initp});
}

//! Find a trailing bare wait, which makes the process single-shot
bool Lowering::findTrailingWait(const Process& process, WaitProcessLowering& ctx) const {
    // A trailing bare wait makes the process single-shot: it suspends forever after
    // the first activation
    for (std::size_t i = ctx.waitIndex + 1; i < process.body.size(); ++i) {
        if (!process.body[i] || process.body[i]->kind != Stmt::WAIT) continue;
        const Stmt* const laterp = process.body[i].get();
        const bool last = i + 1 == process.body.size();
        if (!last || !laterp->waitForever) {
            unsupportedError(ctx.flp, "process with more than one wait statement");
            return false;
        }
        ctx.singleShot = true;
        ctx.stopIndex = i;
        break;
    }
    return true;
}

//! Count the waits of a statement list that are not a bare `wait;`, in nested statements and
//! in the bodies of the procedures it calls. `seen` stops a recursive procedure
void Lowering::countTimedWaits(const std::vector<StmtP>& stmts,
                               std::set<const SubprogramDecl*>& seen, std::size_t& count) const {
    for (const StmtP& stmtp : stmts) {
        if (!stmtp) continue;
        if (stmtp->kind == Stmt::WAIT && !stmtp->waitForever) ++count;
        if (stmtp->kind == Stmt::CALL) {
            const Expr& callExpr = *stmtp->value;
            const std::string name
                = callExpr.kind == Expr::INDEX && callExpr.a ? callExpr.a->text : callExpr.text;
            const auto it = m_subprograms.find(name);
            if (it == m_subprograms.end()) continue;
            for (const SubprogramRef& ref : it->second) {
                if (ref.declp && ref.declp->hasBody && seen.insert(ref.declp).second)
                    countTimedWaits(ref.declp->body, seen, count);
            }
        }
        for (const auto& branch : stmtp->branches) countTimedWaits(branch.second, seen, count);
        for (const auto& item : stmtp->caseItems) countTimedWaits(item.second, seen, count);
        countTimedWaits(stmtp->body, seen, count);
    }
}

//! Whether a process has waits that need to suspend it in the middle of its body
bool Lowering::needsSequentialWaits(const Process& process) {
    std::set<const SubprogramDecl*> seen;
    std::size_t count = 0;
    countTimedWaits(process.body, seen, count);
    if (count > 1) return true;
    if (count == 0) return false;
    // A wait on a signal list takes the sequential path, as the activation scheme
    // derives its sensitivity from a condition
    if (std::any_of(process.body.begin(), process.body.end(), [](const StmtP& stmtp) {
            return stmtp && stmtp->kind == Stmt::WAIT && !stmtp->waitNames.empty();
        }))
        return true;
    // One wait is handled by the activation scheme only at the top level of the body
    const auto waitIt
        = std::find_if(process.body.begin(), process.body.end(), [](const StmtP& stmtp) {
              return stmtp && stmtp->kind == Stmt::WAIT && !stmtp->waitForever;
          });
    if (waitIt == process.body.end()) return true;
    // The activation scheme cannot test which signal had an event
    return (*waitIt)->value && mixedEventCondition(*(*waitIt)->value);
}

//! Lower a process with several waits as one timed block that repeats its whole body
void Lowering::lowerSequentialWaitProcess(const Process& process) {
    FileLine* const flp = process.flp;
    m_suspendFlagp = nullptr;
    m_seqWait = true;
    AstNodeStmt* const bodyp = lowerStmtList(process.body);
    m_seqWait = false;
    if (!bodyp) return;
    AstLoop* const loopp = new AstLoop{flp};
    loopp->addStmtsp(new AstLoopTest{flp, loopp, bitConst(flp, '1')});
    loopp->addStmtsp(bodyp);
    if (!emitEventFlags(flp, *m_waitEvents, loopp)) {
        loopp->deleteTree();
        return;
    }
    m_modp->addStmtsp(new AstInitial{flp, loopp});
}

//! An 'event a condition reads from a function it calls is lowered to true, which holds
//! only when one signal resumes the wait
bool Lowering::checkConditionEvent(FileLine* flp, const AstSenItem* itemsp) {
    const bool reads = m_waitEvents->inCondition;
    m_waitEvents->inCondition = false;
    if (!reads || !itemsp->nextp()) return true;
    unsupportedError(flp, "'event in a wait condition that other signals resume");
    return false;
}

//! The terms of an `and` chain
static void collectConjuncts(const Expr& expr, std::vector<const Expr*>& terms) {
    if (expr.kind == Expr::PAREN) {
        collectConjuncts(*expr.a, terms);
    } else if (expr.kind == Expr::BINARY && expr.text == "and") {
        collectConjuncts(*expr.a, terms);
        collectConjuncts(*expr.b, terms);
    } else {
        terms.push_back(&expr);
    }
}

//! Whether a condition tests an edge or 'event and reads more than one signal, so which
//! of them resumed the wait is only known at run time. An `and` with one event is not
//! mixed: only that event can make it true
bool Lowering::mixedEventCondition(const Expr& condition) const {
    if (!containsEdgeCall(condition, true)) return false;
    std::vector<const Expr*> terms;
    collectConjuncts(condition, terms);
    size_t events = 0;
    bool direct = true;  // Each event term is the event itself
    for (const Expr* const termp : terms) {
        if (!containsEdgeCall(*termp, true)) continue;
        ++events;
        direct = direct
                 && ((termp->kind == Expr::ATTR && termp->text == "event")
                     || (termp->kind == Expr::INDEX && containsEdgeCall(*termp)));
    }
    if (events == 1 && direct) return false;
    std::set<std::string> names;
    collectExprNames(condition, names);
    return std::count_if(names.begin(), names.end(),
                         [this](const std::string& name) { return visibleVar(name); })
           > 1;
}

//! For each variable read, the waits that can be the last one run before a read of it.
//! `exit` and `next` set a flag that guards every statement they cut, so a skipped guard
//! carries the waits that were last where a flag was set
class EventReach final {
    using Waits = std::set<const AstNode*>;
    const Waits& m_controls;  // Timing control of each wait
    Waits* m_exitsp = nullptr;  // Where the enclosing loop's exits collect their waits
    Waits m_jumps;  // Waits last where an `exit` or `next` flag was set

    static bool isLoopFlag(const AstNode* nodep) {
        const AstVarRef* const refp = VN_CAST(nodep, VarRef);
        return refp && refp->varp()->name().compare(0, 8, "__Vloop_") == 0;
    }
    //! Whether a condition is only `not flag` terms
    static bool isFlagGuard(const AstNode* condp) {
        if (const AstAnd* const andp = VN_CAST(condp, And)) {
            return isFlagGuard(andp->lhsp()) && isFlagGuard(andp->rhsp());
        }
        const AstNot* const notp = VN_CAST(condp, Not);
        return notp && isLoopFlag(notp->lhsp());
    }

    void reads(const AstNode* nodep, const Waits& last) {
        if (!nodep) return;
        nodep->foreach([&](const AstVarRef* refp) {
            if (refp->access().isReadOnly())
                m_reads[refp->varp()].insert(last.begin(), last.end());
        });
    }
    Waits list(const AstNode* nodep, Waits last) {
        for (; nodep; nodep = nodep->nextp()) last = statement(nodep, last);
        return last;
    }

public:
    std::map<const AstVar*, Waits> m_reads;
    explicit EventReach(const Waits& controls)
        : m_controls{controls} {}

    //! The waits that can be last after `nodep`, given those that can be last before it
    Waits statement(const AstNode* nodep, const Waits& last) {
        if (m_controls.count(nodep)) return {nodep};
        if (VN_IS(nodep, Wait)) return {};  // `wait;` never resumes
        if (const AstIf* const ifp = VN_CAST(nodep, If)) {
            if (!ifp->elsesp() && isFlagGuard(ifp->condp())) {
                Waits out = list(ifp->thensp(), last);
                out.insert(m_jumps.begin(), m_jumps.end());
                return out;
            }
            reads(ifp->condp(), last);
            Waits out = list(ifp->thensp(), last);
            const Waits other = list(ifp->elsesp(), last);
            out.insert(other.begin(), other.end());
            return out;
        }
        if (const AstCase* const casep = VN_CAST(nodep, Case)) {
            reads(casep->exprp(), last);
            Waits out = last;
            for (const AstCaseItem* itemp = casep->itemsp(); itemp;
                 itemp = VN_AS(itemp->nextp(), CaseItem)) {
                const Waits after = list(itemp->stmtsp(), last);
                out.insert(after.begin(), after.end());
            }
            return out;
        }
        if (const AstLoop* const loopp = VN_CAST(nodep, Loop)) {
            Waits exits;
            VL_RESTORER(m_exitsp);
            m_exitsp = &exits;
            Waits entry = last;
            while (true) {
                const size_t size = entry.size() + m_jumps.size();
                const Waits end = list(loopp->stmtsp(), entry);
                entry.insert(end.begin(), end.end());
                if (entry.size() + m_jumps.size() == size) return exits;
            }
        }
        if (const AstLoopTest* const testp = VN_CAST(nodep, LoopTest)) {
            reads(testp->condp(), last);
            m_exitsp->insert(last.begin(), last.end());
            return last;
        }
        // Any other statement holds no wait
        const AstAssign* const assignp = VN_CAST(nodep, Assign);
        const AstConst* const constp = assignp ? VN_CAST(assignp->rhsp(), Const) : nullptr;
        if (constp && !constp->num().isEqZero() && isLoopFlag(assignp->lhsp())) {
            m_jumps.insert(last.begin(), last.end());
        }
        reads(nodep, last);
        return last;
    }
};

//! A signal has an event in the delta that resumes a wait sensitive to it when its value
//! differs from the one before the wait
bool Lowering::emitEventFlags(FileLine* flp, const WaitEvents& events, const AstNode* rootp) {
    if (events.flags.empty()) return true;
    std::set<const AstNode*> controls;
    for (const auto& wait : events.waits) controls.insert(wait.first);
    EventReach reach{controls};
    reach.statement(rootp, {});
    for (const auto& entry : events.flags) {
        AstVar* const varp = entry.first;
        AstVar* const flagp = entry.second;
        AstVar* prevp = nullptr;
        // Only a wait some read follows, with no other wait between, has to set the flag
        const std::set<const AstNode*>& readAfter = reach.m_reads[flagp];
        for (const auto& wait : events.waits) {
            if (!readAfter.count(wait.first)) continue;
            bool changed = wait.second;  // Any change in the delta of `wait for 0` counts
            bool only = false;  // Every item is an edge of this signal
            if (const AstEventControl* const eventp = VN_CAST(wait.first, EventControl)) {
                only = true;
                for (const AstSenItem* itemp = eventp->sentreep()->sensesp(); itemp;
                     itemp = VN_AS(itemp->nextp(), SenItem)) {
                    const bool own = VN_AS(itemp->sensp(), VarRef)->varp() == varp;
                    if (own && itemp->edgeType() == VEdgeType::ET_CHANGED) changed = true;
                    if (!own) only = false;
                }
            }
            if (!changed && !only) {
                unsupportedError(wait.first->fileline(),
                                 "'event after a wait that is not sensitive to the signal");
                return false;
            }
            AstNodeExpr* valuep = nullptr;
            if (changed) {
                if (!prevp) {
                    prevp
                        = new AstVar{flp, VVarType::VAR, flagp->name() + "__prev", varp->dtypep()};
                    m_modp->addStmtsp(prevp);
                }
                wait.first->addHereThisAsNext(
                    new AstAssign{flp, new AstVarRef{flp, prevp, VAccess::WRITE},
                                  new AstVarRef{flp, varp, VAccess::READ}});
                valuep = new AstNeq{flp, new AstVarRef{flp, varp, VAccess::READ},
                                    new AstVarRef{flp, prevp, VAccess::READ}};
                valuep->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
            } else {
                valuep = bitConst(flp, '1');
            }
            wait.first->addNextHere(
                new AstAssign{flp, new AstVarRef{flp, flagp, VAccess::WRITE}, valuep});
        }
        // No event before the first wait
        m_modp->addStmtsp(
            new AstInitialStatic{flp, new AstAssign{flp, new AstVarRef{flp, flagp, VAccess::WRITE},
                                                    bitConst(flp, '0')}});
    }
    return true;
}

//! Lower one wait of a process with several waits to the timing control it stands for
AstNodeStmt* Lowering::lowerSequentialWait(const Stmt& stmt) {
    FileLine* const flp = stmt.flp;
    if (stmt.waitForever) return new AstWait{flp, bitConst(flp, '0'), nullptr};
    if (stmt.delay) {
        AstNodeStmt* const delayp = lowerDelay(*stmt.delay, flp, true);
        if (!delayp) return nullptr;
        // A zero wait is the toggle of its helper and then the wait on that
        const bool delta = staticZeroDelay(stmt.delay);
        m_waitEvents->waits.emplace_back(delta ? delayp->nextp() : delayp, delta);
        return delayp;
    }
    AstSenItem* itemsp = nullptr;
    AstNodeExpr* condp = nullptr;
    AstNodeStmt* condPendingp = nullptr;  // Temporaries of the condition
    // Events the condition tests itself, which only this wait has to set
    WaitEvents condEvents;
    const bool mixed = stmt.value && mixedEventCondition(*stmt.value);
    const bool tested = stmt.value && (mixed || !stmt.waitNames.empty());
    if (stmt.value) {
        VL_RESTORER(m_waitEvents);
        if (tested) m_waitEvents = &condEvents;
        m_edges.clear();
        m_inWaitCond = !tested;
        condp = lowerCond(*stmt.value);
        m_inWaitCond = false;
        condPendingp = takePendingStmts();
        // A mixed condition resumes on any signal it reads
        std::vector<Edge> edges = m_edges;
        if (mixed) edges.clear();
        m_edges.clear();
        if (!condp) return nullptr;
        // `wait on` names the sensitivity; a bare `wait until` takes it from the condition
        if (stmt.waitNames.empty()) itemsp = makeWaitSensitivity(*stmt.value, edges, flp, true);
        if (stmt.waitNames.empty() && !itemsp) {
            unsupportedError(flp, "wait statement without a sensitivity item");
            condp->deleteTree();
            return nullptr;
        }
    }
    if (!stmt.waitNames.empty()) {
        for (const std::string& name : stmt.waitNames) {
            AstVar* const varp = visibleVar(name);
            if (!varp) {
                unsupportedError(flp, "wait on '" + name + "', which is not a signal");
                if (itemsp) itemsp->deleteTree();
                return nullptr;
            }
            AstSenItem* const itemp = new AstSenItem{flp, VEdgeType::ET_CHANGED,
                                                     new AstVarRef{flp, varp, VAccess::READ}};
            itemsp = itemsp ? AstNode::addNext<AstSenItem, AstSenItem>(itemsp, itemp) : itemp;
        }
    }
    if (condp && !tested && !checkConditionEvent(flp, itemsp)) {
        condp->deleteTree();
        itemsp->deleteTree();
        return nullptr;
    }
    AstNodeStmt* const eventp = new AstEventControl{flp, new AstSenTree{flp, itemsp}, nullptr};
    m_waitEvents->waits.emplace_back(eventp, false);
    if (!condp) return eventp;
    // `wait until` resumes at the first event after which the condition holds
    AstLoop* const loopp = new AstLoop{flp};
    loopp->addStmtsp(eventp);
    // The condition is evaluated again after every event
    if (condPendingp) loopp->addStmtsp(condPendingp);
    AstNodeExpr* const notp = new AstNot{flp, condp};
    notp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    loopp->addStmtsp(new AstLoopTest{flp, loopp, notp});
    condEvents.waits.emplace_back(eventp, false);
    if (!emitEventFlags(flp, condEvents, loopp)) {
        loopp->deleteTree();
        return nullptr;
    }
    return loopp;
}

//! Create the flag a reached bare wait sets to gate later activations
void Lowering::makeWaitSuspendFlag(FileLine* flp) {
    m_suspendFlagp
        = new AstVar{flp, VVarType::VAR, "__Vwait_" + std::to_string(++m_loopSeq) + "__done",
                     findBasic(flp, VBasicDTypeKwd::LOGIC)};
    m_modp->addStmtsp(m_suspendFlagp);
}

//! Lower a process whose first wait is a delay, repeating its whole body each time
void Lowering::lowerTimedWaitProcess(const WaitProcessLowering& ctx) {
    FileLine* const flp = ctx.flp;
    const Process& process = *ctx.processp;
    if (ctx.bareWaitInBody) makeWaitSuspendFlag(flp);
    // A timed wait suspends the process until the delay expires and the process then
    // runs again from the top, so its whole body repeats
    AstNodeStmt* bodyp = lowerStmtRange(process.body, 0, ctx.waitIndex);
    AstNodeStmt* const delayp = lowerDelay(*ctx.waitp->delay, flp, true);
    if (!delayp) {
        m_suspendFlagp = nullptr;
        return;
    }
    bodyp = bodyp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(bodyp, delayp) : delayp;
    if (AstNodeStmt* const postp
        = lowerStmtRange(process.body, ctx.waitIndex + 1, process.body.size())) {
        bodyp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(bodyp, postp);
    }
    AstLoop* const loopp = new AstLoop{flp};
    // The repeated body stops for good when it reaches a bare wait
    AstNodeExpr* runp = bitConst(flp, '1');
    if (m_suspendFlagp) {
        runp = new AstNot{flp, new AstVarRef{flp, m_suspendFlagp, VAccess::READ}};
        runp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    }
    loopp->addStmtsp(new AstLoopTest{flp, loopp, runp});
    if (bodyp) loopp->addStmtsp(bodyp);
    m_modp->addStmtsp(new AstInitial{flp, loopp});
    m_suspendFlagp = nullptr;
}

//! Sensitivity of a wait condition: its named edges and the levels it reads
AstSenItem* Lowering::makeWaitSensitivity(const Expr& waitValue, const std::vector<Edge>& edges,
                                          FileLine* flp, bool edgesOnly) const {
    // Sensitivity: the clock edges the condition names, plus the levels it tests
    AstSenItem* itemsp = nullptr;
    for (const Edge& edge : edges) {
        AstSenItem* const itemp
            = new AstSenItem{flp, edge.type, new AstVarRef{flp, edge.varp, VAccess::READ}};
        itemsp = itemsp ? AstNode::addNext<AstSenItem, AstSenItem>(itemsp, itemp) : itemp;
    }
    // A condition that names an edge only changes with that edge
    if (edgesOnly && itemsp) return itemsp;
    std::set<std::string> levelNames;
    collectExprNames(waitValue, levelNames);
    for (const std::string& name : levelNames) {
        AstVar* const varp = visibleVar(name);
        if (!varp) continue;
        if (std::any_of(edges.begin(), edges.end(),
                        [&](const Edge& edge) { return edge.varp == varp; })) {
            continue;  // Already an edge item
        }
        AstSenItem* const itemp
            = new AstSenItem{flp, VEdgeType::ET_CHANGED, new AstVarRef{flp, varp, VAccess::READ}};
        itemsp = itemsp ? AstNode::addNext<AstSenItem, AstSenItem>(itemsp, itemp) : itemp;
    }
    return itemsp;
}

AstVar* Lowering::visibleVar(const std::string& name) const {
    const InlineEnv& env = activeEnv();
    const auto bindingIt = env.find(name);
    if (bindingIt != env.end()) {
        const AstVarRef* const refp = VN_CAST(bindingIt->second.exprp, VarRef);
        return refp ? refp->varp() : nullptr;
    }
    const auto it = m_scope.find(name);
    return it == m_scope.end() ? nullptr : it->second.varp;
}

//! Body run on each activation, with single-shot and bare-wait gating applied
AstNodeStmt* Lowering::makeWaitActivationBody(const WaitProcessLowering& ctx, AstNodeExpr* condp) {
    FileLine* const flp = ctx.flp;
    const Process& process = *ctx.processp;
    const std::vector<StmtP>& bodyStmts = process.body;
    AstNodeStmt* const afterp = lowerStmtRange(bodyStmts, ctx.waitIndex + 1, ctx.stopIndex);
    AstNodeStmt* const preActp
        = ctx.singleShot ? nullptr : lowerStmtRange(bodyStmts, 0, ctx.waitIndex);
    AstNodeStmt* bodyp = afterp;
    if (preActp) {
        bodyp = bodyp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(bodyp, preActp) : preActp;
    }
    if (ctx.singleShot) {
        // Latch that the single activation has happened
        const std::string name = "__Vloop_" + std::to_string(++m_loopSeq) + "__once";
        AstVar* const oncep
            = new AstVar{flp, VVarType::VAR, name, findBasic(flp, VBasicDTypeKwd::LOGIC)};
        m_modp->addStmtsp(oncep);
        AstNodeExpr* const onceReadp = new AstVarRef{flp, oncep, VAccess::READ};
        AstNodeExpr* const notOncep = new AstNot{flp, onceReadp};
        notOncep->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        AstNodeStmt* innerp = nullptr;
        if (bodyp) {
            AstNodeStmt* const setp = new AstAssign{flp, new AstVarRef{flp, oncep, VAccess::WRITE},
                                                    bitConst(flp, '1')};
            innerp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(setp, bodyp);
        } else {
            innerp = new AstAssign{flp, new AstVarRef{flp, oncep, VAccess::WRITE},
                                   bitConst(flp, '1')};
        }
        AstNodeStmt* const gatedp = new AstIf{flp, condp, innerp, nullptr};
        bodyp = new AstIf{flp, notOncep, gatedp, nullptr};
    } else if (m_suspendFlagp && bodyp) {
        // A reached bare wait set the flag: every later activation is gated off
        AstNodeExpr* const notDonep
            = new AstNot{flp, new AstVarRef{flp, m_suspendFlagp, VAccess::READ}};
        notDonep->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        bodyp = new AstIf{flp, condp, new AstIf{flp, notDonep, bodyp, nullptr}, nullptr};
    } else if (bodyp) {
        bodyp = new AstIf{flp, condp, bodyp, nullptr};
    } else {
        condp->deleteTree();
    }
    return bodyp;
}

AstNodeStmt* Lowering::lowerFor(const Stmt& stmt) {
    m_varVals.clear();
    FileLine* const flp = stmt.flp;
    int64_t left = 0;
    int64_t right = 0;
    bool up = stmt.rangeAscending;
    if (!stmt.c) {
        // `for i in subtype loop`: a discrete subtype is its own range
        if (stmt.b && discreteTypeRange(*stmt.b, left, right, up)) {
            // The bounds of the type mark
        } else {
            // `for i in name'range loop`: the bounds come from the prefix's type
            if (!stmt.b || stmt.b->kind != Expr::ATTR
                || (stmt.b->text != "range" && stmt.b->text != "reverse_range") || !stmt.b->a
                || (stmt.b->a->kind != Expr::NAME && stmt.b->a->kind != Expr::SELECTED)) {
                unsupportedError(flp, "loop range without 'to' or 'downto'");
                return nullptr;
            }
            VType designatorType;
            const VType* typep = typeOfName(*stmt.b->a);
            if (!typep && typeOfDesignator(*stmt.b->a, designatorType)) typep = &designatorType;
            if (!typep) {
                unsupportedError(flp, "loop range of an unresolved name");
                return nullptr;
            }
            const VType* const levelp = indexRangeLevel(*stmt.b, *typep);
            if (!levelp) {
                unsupportedError(flp, "loop range of an unknown index");
                return nullptr;
            }
            left = levelp->left;
            right = levelp->right;
            up = levelp->ascending;
            if (stmt.b->text == "reverse_range") {
                std::swap(left, right);
                up = !up;
            }
        }
    } else if (!staticIndexes(stmt.b, stmt.c, left, right)) {
        // A sequential loop evaluates its bounds when it is reached, so they may read a
        // signal: run the loop at run time instead of unrolling it
        return lowerForRuntime(stmt);
    }
    if (up ? right < left : right > left) {
        // An empty range: the loop body never runs
        return nullptr;
    }
    if (std::llabs(right - left) > MAX_FOLD_ITERATIONS) {
        // Unrolling a long range would bloat the netlist, so it runs as a loop
        if (stmt.c) return lowerForRuntime(stmt);
        unsupportedError(flp, "loop range with more than " + std::to_string(MAX_FOLD_ITERATIONS)
                                  + " iterations");
        return nullptr;
    }
    LoopFrame frame;
    frame.label = stmt.loopLabel;
    frame.exitp = newLoopFlag(flp, "exit");
    frame.nextp = newLoopFlag(flp, "next");
    frame.guard = usesExitNext(stmt.body);
    m_loops.push_back(frame);
    AstNodeStmt* headp = clearLoopFlag(flp, frame.exitp);
    AstNodeStmt* const initp = clearLoopFlag(flp, frame.nextp);
    headp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(headp, initp);

    // The loop variable is a static constant, so each iteration can be unrolled
    // An inline binding of the loop variable's name, e.g. a procedure formal, must not
    // shadow the iteration constant
    const InlineEnv& bindings = activeEnv();
    const auto boundIt = bindings.find(stmt.loopVar);
    std::unique_ptr<InlineBinding> boundSavep
        = boundIt != bindings.end() ? std::make_unique<InlineBinding>(boundIt->second) : nullptr;
    activeEnv().erase(stmt.loopVar);
    const auto savedConst = m_consts.find(stmt.loopVar);
    const bool hadConst = savedConst != m_consts.end();
    const int64_t savedValue = hadConst ? savedConst->second : 0;
    // An enumeration parameter is a constant of that type, so it compares and assigns as one
    const auto savedType = m_constTypes.find(stmt.loopVar);
    const bool hadType = savedType != m_constTypes.end();
    const VType savedTypeValue = hadType ? savedType->second : VType{};
    VType enumType;
    if (loopEnumType(stmt, enumType)) {
        m_actualTypes.clear();
        m_constTypes[stmt.loopVar] = enumType;
    } else {
        m_constTypes.erase(stmt.loopVar);
    }
    AstNodeExpr* const exitNotp = [&]() -> AstNodeExpr* {
        AstNodeExpr* const notp = new AstNot{flp, new AstVarRef{flp, frame.exitp, VAccess::READ}};
        notp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        return notp;
    }();
    for (int64_t value = left;; value += up ? 1 : -1) {
        m_actualTypes.clear();
        m_consts[stmt.loopVar] = value;
        // An exit ends every later iteration; a next only resets per iteration
        if (frame.guard) {
            AstNodeStmt* const clearNextp = clearLoopFlag(flp, frame.nextp);
            headp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(headp, clearNextp);
        }
        m_varVals.clear();
        AstNodeStmt* bodyp = lowerStmtList(stmt.body);
        if (bodyp) {
            if (frame.guard) bodyp = new AstIf{flp, exitNotp->cloneTree(false), bodyp, nullptr};
            headp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(headp, bodyp);
        }
        if (value == right) break;
    }
    exitNotp->deleteTree();
    if (hadConst) {
        m_consts[stmt.loopVar] = savedValue;
    } else {
        m_actualTypes.clear();
        m_consts.erase(stmt.loopVar);
    }
    if (hadType) {
        m_actualTypes.clear();
        m_constTypes[stmt.loopVar] = savedTypeValue;
    } else {
        m_constTypes.erase(stmt.loopVar);
    }
    if (boundSavep) activeEnv()[stmt.loopVar] = *boundSavep;
    m_loops.pop_back();
    return headp;
}

AstNodeStmt* Lowering::lowerForRuntime(const Stmt& stmt) {
    FileLine* const flp = stmt.flp;
    const bool up = stmt.rangeAscending;
    VType intT = intType(flp);
    int64_t left = 0;
    int64_t right = 0;
    AstNodeExpr* const initp
        = staticInt(stmt.b, left) ? makeIntConst(flp, left) : lowerExpr(*stmt.b, &intT);
    AstNodeExpr* boundp
        = staticInt(stmt.c, right) ? makeIntConst(flp, right) : lowerExpr(*stmt.c, &intT);
    if (!initp || !boundp) return nullptr;
    // The loop variable is an ordinary variable: the body reads and writes it through the
    // scope, so its references lower to variable references rather than to constants
    AstVar* const varp
        = new AstVar{flp, VVarType::VAR, "__Vfor_" + std::to_string(++m_loopSeq), intT.dtp};
    m_modp->addStmtsp(varp);
    const ScopeSave savedScope = saveScope();
    m_actualTypes.clear();
    hideOuterName(stmt.loopVar);
    m_scope[stmt.loopVar] = VarInfo{varp, intT};
    InlineEnv& env = activeEnv();
    const auto hiddenIt = env.find(stmt.loopVar);
    InlineBinding hidden;  // Binding of an enclosing body that the loop variable hides
    if (hiddenIt != env.end()) {
        hidden = hiddenIt->second;
        env.erase(hiddenIt);
    }
    // The discrete range is evaluated once, at loop entry (IEEE 1076-2008 10.10), so a
    // bound the body writes must not re-read on every test: capture it first
    AstNodeStmt* capturep = nullptr;
    if (!VN_CAST(boundp, Const)) {
        AstVar* const boundVarp
            = new AstVar{flp, VVarType::VAR, "__Vbound_" + std::to_string(++m_loopSeq), intT.dtp};
        m_modp->addStmtsp(boundVarp);
        capturep = new AstAssign{flp, new AstVarRef{flp, boundVarp, VAccess::WRITE}, boundp};
        boundp = new AstVarRef{flp, boundVarp, VAccess::READ};
    }
    // `exit` and `next` latch the same per-loop flags the unrolled path uses: the exit
    // flag joins the loop test, so the loop stops after the iteration that set it, and
    // the statements after an exit or next are guarded by their flag
    LoopFrame frame;
    frame.label = stmt.loopLabel;
    frame.exitp = newLoopFlag(flp, "exit");
    frame.nextp = newLoopFlag(flp, "next");
    frame.guard = usesExitNext(stmt.body);
    m_loops.push_back(frame);
    AstLoop* const loopp = new AstLoop{flp};
    AstNodeExpr* const rangep
        = up ? static_cast<AstNodeExpr*>(
                   new AstLte{flp, new AstVarRef{flp, varp, VAccess::READ}, boundp})
             : static_cast<AstNodeExpr*>(
                   new AstGte{flp, new AstVarRef{flp, varp, VAccess::READ}, boundp});
    rangep->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    AstNodeExpr* const exitNotp = new AstNot{flp, new AstVarRef{flp, frame.exitp, VAccess::READ}};
    exitNotp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    AstNodeExpr* const testp = new AstAnd{flp, rangep, exitNotp};
    testp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    loopp->addStmtsp(new AstLoopTest{flp, loopp, testp});
    // The next flag only skips the rest of one iteration
    if (frame.guard) loopp->addStmtsp(clearLoopFlag(flp, frame.nextp));
    AstNodeStmt* const bodyp = lowerStmtList(stmt.body);
    m_loops.pop_back();
    if (bodyp) loopp->addStmtsp(bodyp);
    AstNodeExpr* const stepp
        = up ? static_cast<AstNodeExpr*>(
                   new AstAdd{flp, new AstVarRef{flp, varp, VAccess::READ}, new AstConst{flp, 1}})
             : static_cast<AstNodeExpr*>(
                   new AstSub{flp, new AstVarRef{flp, varp, VAccess::READ}, new AstConst{flp, 1}});
    stepp->dtypep(intT.dtp);
    loopp->addStmtsp(new AstAssign{flp, new AstVarRef{flp, varp, VAccess::WRITE}, stepp});
    restoreScope(savedScope);
    if (hidden.exprp) activeEnv()[stmt.loopVar] = hidden;
    AstNodeStmt* resultp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(
        clearLoopFlag(flp, frame.exitp),
        AstNode::addNext<AstNodeStmt, AstNodeStmt>(
            new AstAssign{flp, new AstVarRef{flp, varp, VAccess::WRITE}, initp}, loopp));
    if (capturep) resultp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(capturep, resultp);
    return resultp;
}

//! The literal of an enumeration or character value as a string, picked by position. The
//! literals are chained as SystemVerilog strings, so the differing lengths need no padding.
AstNodeExpr* Lowering::lowerEnumImage(const Expr& expr, const VType& type) {
    FileLine* const flp = expr.flp;
    AstNodeExpr* const valuep = lowerExpr(*expr.args[0], &type);
    if (!valuep) return nullptr;
    AstNodeExpr* const argp = resizeExpr(valuep, type, flp);
    if (type.kind != VType::ENUM) {
        // Too many characters for a chain: an entry of a table of all images, each with NULs
        // in front that a conversion to a string leaves out
        std::string table;
        for (int code = 255; code >= 0; --code) {
            const std::string image = characterImage(code);
            table += std::string(4 - image.size(), '\0') + image;
        }
        AstNodeExpr* const offsetp
            = new AstConcat{flp, argp, new AstConst{flp, AstConst::WidthedValue{}, 5, 0}};
        AstNodeExpr* const imagep
            = new AstCvtPackString{flp, new AstSel{flp, makeStringConst(flp, table), offsetp, 32}};
        imagep->dtypep(findBasic(flp, VBasicDTypeKwd::STRING));
        return imagep;
    }
    auto textOf = [&](size_t position) -> AstNodeExpr* {
        AstNodeExpr* const stringp
            = new AstCvtPackString{flp, makeStringConst(flp, type.literals[position])};
        stringp->dtypep(findBasic(flp, VBasicDTypeKwd::STRING));
        return stringp;
    };
    AstNodeExpr* resultp = textOf(0);
    for (size_t position = 1; position < type.literals.size(); ++position) {
        AstConst* const posp
            = new AstConst{flp, V3Number{flp, type.width, static_cast<uint32_t>(position)}};
        posp->dtypep(type.dtp);
        AstNodeExpr* const eqp = new AstEq{flp, argp->cloneTree(false), posp};
        eqp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        AstCond* const condp = new AstCond{flp, eqp, textOf(position), resultp};
        condp->dtypep(resultp->dtypep());
        resultp = condp;
    }
    argp->deleteTree();
    return resultp;
}

//! Append characters to a format string, doubling a '%' so it prints literally
static void appendFormatText(std::string& fmt, const std::string& text) {
    for (const char c : text) {
        if (c == '%') {
            fmt += "%%";
        } else {
            fmt += c;
        }
    }
}

//! The text of a name whose characters are fixed at elaboration: a string constant or
//! generic, or a character constant
bool Lowering::staticReportNameText(const std::string& name, std::string& text) const {
    // A variable or signal hides a constant of the same name
    if (m_scope.count(name)) return false;
    if (stringConstText(name, text)) return true;
    const auto typeIt = m_constTypes.find(name);
    const auto valueIt = m_constValues.find(name);
    // A control character named by its ISO 646 name, such as LF, is a literal of type character
    if (typeIt == m_constTypes.end()) {
        const int code = controlCharacterCode(name);
        if (code < 0) return false;
        text = std::string(1, static_cast<char>(code));
        return true;
    }
    if (valueIt == m_constValues.end() || typeIt->second.typeName != "character"
        || typeIt->second.width != 8) {
        return false;
    }
    text = stringTextOfConst(valueIt->second);
    return text.size() == 1;
}

//! Whether an expression joins two parts, rather than calling a user-defined `&`
bool Lowering::isPredefinedConcat(const Expr& expr) const {
    return expr.kind == Expr::BINARY && expr.text == "&" && expr.a && expr.b
           && userOperators(expr, nullptr).empty();
}

//! Append the text of a message part fixed at elaboration; false when the part is not a
//! string or is not fixed then, so the caller can refuse it
bool Lowering::appendStaticReportText(const Expr& expr, std::string& fmt) {
    switch (expr.kind) {
    case Expr::STRING_LIT: {
        std::string text = expr.spelling;
        if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
            text = text.substr(1, text.size() - 2);
        }
        appendFormatText(fmt, text);
        return true;
    }
    case Expr::BITS_LIT: appendFormatText(fmt, expr.spelling); return true;
    case Expr::CHAR_LIT: appendFormatText(fmt, std::string(1, expr.charValue)); return true;
    case Expr::PAREN: return expr.a && appendStaticReportText(*expr.a, fmt);
    case Expr::BINARY:
        if (isPredefinedConcat(expr)) {
            return appendStaticReportText(*expr.a, fmt) && appendStaticReportText(*expr.b, fmt);
        }
        break;
    case Expr::NAME: {
        if (isNullObject(expr)) return true;
        std::string text;
        if (!staticReportNameText(expr.text, text)) return false;
        appendFormatText(fmt, text);
        return true;
    }
    case Expr::SLICE: {
        if (!expr.a || expr.a->kind != Expr::NAME || !expr.b || !expr.c) return false;
        std::string baseText;
        if (!staticReportNameText(expr.a->text, baseText)) return false;
        VType baseType;
        if (!typeOfDesignator(*expr.a, baseType) || baseType.kind != VType::ARRAY) return false;
        int64_t left = 0;
        int64_t right = 0;
        if (!staticInt(expr.b, left) || !staticInt(expr.c, right)) return false;
        // The slice's characters come from the base's indices, which an ascending or
        // descending range maps onto the text in opposite directions
        const bool down = expr.text == "downto";
        std::string text;
        for (int64_t index = left; down ? index >= right : index <= right;
             index += down ? -1 : 1) {
            const int64_t position
                = baseType.ascending ? index - baseType.left : baseType.left - index;
            if (position < 0 || position >= static_cast<int64_t>(baseText.size())) return false;
            text += baseText[static_cast<size_t>(position)];
        }
        appendFormatText(fmt, text);
        return true;
    }
    case Expr::ATTR: {
        if (expr.text != "image" || expr.args.size() != 1 || !expr.a
            || expr.a->kind != Expr::NAME) {
            break;
        }
        TypeSpec spec;
        spec.flp = expr.flp;
        spec.mark = expr.a->text;
        VType type;
        if (!formalType(spec, type)) break;
        // The value as written: the decimal of an integer, the literal of an enumeration
        // value (IEEE 1076-2008 16.2.2). A folded name still names what it would when
        // lowered, so an ambiguous one is reported here too
        if (expr.args[0]->kind == Expr::NAME
            && rejectAmbiguous(expr.args[0]->flp, expr.args[0]->text, expr.args[0]->spelling)) {
            appendFormatText(fmt, "0");
            return true;
        }
        int64_t value = 0;
        if (!evalInt(*expr.args[0], value)) break;
        if (type.kind == VType::INT) {
            appendFormatText(fmt, std::to_string(value));
            return true;
        }
        if (type.kind == VType::ENUM && value >= 0
            && static_cast<size_t>(value) < type.literals.size()) {
            appendFormatText(fmt, type.literals[static_cast<size_t>(value)]);
            return true;
        }
        break;
    }
    case Expr::AGG_POSITIONAL:
    case Expr::AGG_NAMED:
    case Expr::CALL:
    case Expr::INDEX: {
        // A function of constant actuals folds to its characters, as a constant
        // initialized from it does; an aggregate in a message is a string
        const bool aggregate = expr.kind == Expr::AGG_POSITIONAL || expr.kind == Expr::AGG_NAMED;
        const VType anyLength = stringType(expr.flp, 0);
        VType type;
        if (!aggregate && (!actualType(expr, type) || type.elemWidth != 8)) return false;
        if (readsObject(expr)) return false;
        AstNodeExpr* const valuep = lowerExpr(expr, aggregate ? &anyLength : nullptr);
        if (!valuep) {
            discardPendingStmts();
            return false;
        }
        AstConst* const constp = foldStatic(valuep);
        if (constp != valuep) valuep->deleteTree();
        if (!constp) {
            discardPendingStmts();
            return false;
        }
        // The null string has no whole character, and its text is empty
        const bool characters = constp->width() < 8 || constp->width() % 8 == 0;
        const std::string text = stringTextOfConst(constp);
        constp->deleteTree();
        if (!characters) return false;
        appendFormatText(fmt, text);
        return true;
    }
    default: break;
    }
    return false;
}

//! Append the format text of one part of a report message; false when the part has no
//! modelled text, with `failp` set to where the refusal points
bool Lowering::appendReportText(const Expr& expr, std::string& fmt, AstNodeExpr*& argsp,
                                FileLine*& failp) {
    // A part whose characters are fixed at elaboration, such as a string constant,
    // prints that text. A whole part is tried before its operands, so nothing appends
    // twice when only some of it is fixed.
    {
        std::string staticFmt;
        if (appendStaticReportText(expr, staticFmt)) {
            fmt += staticFmt;
            return true;
        }
    }
    switch (expr.kind) {
    case Expr::PAREN:
        if (expr.a) return appendReportText(*expr.a, fmt, argsp, failp);
        break;
    case Expr::BINARY:
        if (isPredefinedConcat(expr)) {
            return appendReportText(*expr.a, fmt, argsp, failp)
                   && appendReportText(*expr.b, fmt, argsp, failp);
        }
        break;
    case Expr::ATTR: {
        if (expr.text != "image" || expr.args.size() != 1 || !expr.a
            || expr.a->kind != Expr::NAME) {
            break;
        }
        TypeSpec spec;
        spec.flp = expr.flp;
        spec.mark = expr.a->text;
        VType type;
        if (!formalType(spec, type)) break;
        // The value as written: the decimal of an integer, the literal of a Boolean,
        // enumeration, logic or character value, IEEE 1076-2008 16.2.2
        if (type.kind == VType::INT) {
            // A time images in the resolution unit, which it names (IEEE 1076-2008 5.7)
            const bool isTime = spec.mark == "time";
            VType intT = isTime ? timeType(expr.flp) : intType(expr.flp);
            AstNodeExpr* const valuep = lowerExpr(*expr.args[0], &intT);
            if (!valuep) break;
            fmt += isTime ? "%0d fs" : "%0d";
            argsp = AstNode::addNext<AstNodeExpr, AstNodeExpr>(argsp, valuep);
            return true;
        }
        if (type.kind == VType::ENUM || type.typeName == "character") {
            AstNodeExpr* const textp = lowerEnumImage(expr, type);
            if (!textp) break;
            fmt += "%s";
            argsp = AstNode::addNext<AstNodeExpr, AstNodeExpr>(argsp, textp);
            return true;
        }
        // A one-bit logic value images as its literal in apostrophes, a Boolean as its name
        if ((type.kind == VType::LOGIC || type.kind == VType::BIT) && type.width == 1) {
            AstNodeExpr* const valuep = lowerExpr(*expr.args[0], &type);
            if (!valuep) break;
            const bool boolean = type.typeName == "boolean";
            AstConst* const constp = boolean ? nullptr : foldStatic(valuep);
            if (constp) {
                valuep->deleteTree();
                fmt += "'" + logicTextOfConst(constp) + "'";
                constp->deleteTree();
                return true;
            }
            const auto textOf = [&](const char* text) -> AstNodeExpr* {
                AstNodeExpr* const stringp
                    = new AstCvtPackString{expr.flp, makeStringConst(expr.flp, text)};
                stringp->dtypep(findBasic(expr.flp, VBasicDTypeKwd::STRING));
                return stringp;
            };
            AstNodeExpr* const truep = textOf(boolean ? "true" : "'1'");
            AstNodeExpr* const falsep = textOf(boolean ? "false" : "'0'");
            AstConst* const onep
                = new AstConst{expr.flp, V3Number{expr.flp, 1, static_cast<uint32_t>(1)}};
            onep->dtypep(type.dtp);
            AstNodeExpr* const eqp
                = new AstEqCase{expr.flp, resizeExpr(valuep, type, expr.flp), onep};
            eqp->dtypep(findBasic(expr.flp, VBasicDTypeKwd::LOGIC));
            AstNodeExpr* const imagep = new AstCond{expr.flp, eqp, truep, falsep};
            imagep->dtypep(truep->dtypep());
            fmt += "%s";
            argsp = AstNode::addNext<AstNodeExpr, AstNodeExpr>(argsp, imagep);
            return true;
        }
        // Refuse rather than print a placeholder
        unsupportedError(expr.flp, "attribute 'image' of this type in a report message");
        return true;
    } break;
    case Expr::INDEX: {
        // The decimal digits of an integer, as integer'image gives them, unless a user
        // subprogram of that name is called
        if (!expr.a || expr.a->kind != Expr::NAME || expr.a->text != "to_string"
            || expr.args.size() != 1 || !expr.args[0] || userDeclarationShadows(expr)) {
            break;
        }
        VType type;
        if (!actualType(*expr.args[0], type) || !type.isInt()) break;
        VType intT = intType(expr.flp);
        AstNodeExpr* const valuep = lowerExpr(*expr.args[0], &intT);
        if (!valuep) break;
        fmt += "%0d";
        argsp = AstNode::addNext<AstNodeExpr, AstNodeExpr>(argsp, valuep);
        return true;
    }
    default: break;
    }
    // Any other part prints the text a textio write of it gives
    if (appendWriteValue(expr, fmt, argsp, 0, false)) return true;
    if (!failp) failp = expr.flp;
    return false;
}

//! Whether a message is built from `&` parts, rather than being one value
static bool isReportConcat(const Expr& expr) {
    const Expr* partsp = &expr;
    while (partsp->kind == Expr::PAREN && partsp->a) partsp = partsp->a.get();
    return partsp->kind == Expr::BINARY && partsp->text == "&";
}

AstDisplay* Lowering::reportDisplay(FileLine* flp, VDisplayType type, const Expr* messagep,
                                    const char* fallback) {
    // A report or assertion with no message prints the default text
    if (!messagep) return new AstDisplay{flp, type, fallback, nullptr, nullptr, 'd'};
    std::string fmt;
    AstNodeExpr* argsp = nullptr;
    FileLine* failp = nullptr;
    if (appendReportText(*messagep, fmt, argsp, failp)) {
        return new AstDisplay{flp, type, fmt, nullptr, argsp, 'd'};
    }
    if (argsp) argsp->deleteTree();
    // A message built from parts must print each part's text; one the frontend cannot is
    // refused rather than printed shortened. A whole message that is one run-time value
    // falls back to the default text, and the statement still executes (IEEE 1076-2008 10.4)
    if (isReportConcat(*messagep)) {
        unsupportedError(failp ? failp : flp, "run-time text in a report message");
    }
    return new AstDisplay{flp, type, fallback, nullptr, nullptr, 'd'};
}

VDisplayType Lowering::severityDisplayType(Stmt::Severity severity) {
    // V3Assert turns these into the usual time, file and line prefix; only a failure
    // ends the run, so an error prints as one and the process goes on (IEEE 1076-2008 10.3)
    switch (severity) {
    case Stmt::SEV_WARNING: return VDisplayType::DT_WARNING;
    case Stmt::SEV_ERROR: return VDisplayType::DT_ERROR;
    case Stmt::SEV_FAILURE: return VDisplayType::DT_FATAL;
    case Stmt::SEV_NOTE: break;
    }
    return VDisplayType::DT_INFO;
}

AstNodeStmt* Lowering::lowerReport(const Stmt& stmt) {
    // A computed message is not modelled, but the statement still executes: dropping it
    // would also drop a `severity failure` termination (IEEE 1076-2008 10.4)
    // `report ... severity failure` fails the run like `$fatal` (IEEE 1076-2008 10.4); the
    // other severities only report
    const bool failure = stmt.severity == Stmt::SEV_FAILURE;
    AstNodeStmt* const displayp
        = reportDisplay(stmt.flp, severityDisplayType(stmt.severity), stmt.value.get(), "report");
    if (failure) {
        return AstNode::addNext<AstNodeStmt, AstNodeStmt>(displayp, new AstStop{stmt.flp, true});
    }
    return displayp;
}

AstNodeStmt* Lowering::lowerAssert(const Stmt& stmt) {
    // A concurrent procedure call is already one combinational process, so its
    // assertions run inside it
    return assertBody(stmt.flp, *stmt.value, stmt.message.get(), stmt.severity);
}

AstNodeStmt* Lowering::assertBody(FileLine* flp, const Expr& condition, const Expr* messagep,
                                  Stmt::Severity severity) {
    AstNodeExpr* const condp = lowerCond(condition);
    if (!condp) return nullptr;
    // A failing assertion reports, and `severity failure` fails the run like `$fatal`
    // (IEEE 1076-2008 10.3)
    AstNodeExpr* const failp = new AstNot{flp, condp};
    failp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    const bool failure = severity == Stmt::SEV_FAILURE;
    // The message is evaluated only when the condition fails, so what its calls execute
    // stays apart from what those of the condition did
    AstNodeStmt* const condPendingp = takePendingStmts();
    AstNodeStmt* bodyp = takePendingFor(
        reportDisplay(flp, severityDisplayType(severity), messagep, "Assertion violation."));
    m_pendingStmtp = condPendingp;
    if (failure) bodyp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(bodyp, new AstStop{flp, true});
    return new AstIf{flp, failp, bodyp, nullptr};
}

//! Suspend the process until the signal updates that are due have been applied
AstNodeStmt* Lowering::makeDeltaWait(FileLine* flp) {
    // The toggle is applied together with those updates, so its change resumes the process
    // after them. Each process has its own, so it wakes no other one
    if (!m_deltaTogglep) {
        m_deltaTogglep
            = new AstVar{flp, VVarType::VAR, "__Vwait_" + std::to_string(++m_loopSeq) + "__delta",
                         findBasic(flp, VBasicDTypeKwd::BIT)};
        m_modp->addStmtsp(m_deltaTogglep);
    }
    AstNodeExpr* const notp = new AstNot{flp, new AstVarRef{flp, m_deltaTogglep, VAccess::READ}};
    notp->dtypep(m_deltaTogglep->dtypep());
    AstNodeStmt* const togglep
        = new AstAssignDly{flp, new AstVarRef{flp, m_deltaTogglep, VAccess::WRITE}, notp};
    AstSenItem* const itemp = new AstSenItem{flp, VEdgeType::ET_CHANGED,
                                             new AstVarRef{flp, m_deltaTogglep, VAccess::READ}};
    return AstNode::addNext<AstNodeStmt, AstNodeStmt>(
        togglep, new AstEventControl{flp, new AstSenTree{flp, itemp}, nullptr});
}

//! Lower a delay; `zeroIsDelta` makes a zero time a delta cycle, as a `wait for` needs
AstNodeStmt* Lowering::lowerDelay(const Expr& expr, FileLine* flp, bool zeroIsDelta) {
    // Like an SV time literal: V3Width scales the seconds to the module's timeunit, which
    // is only known after the frontend has run
    int64_t fs = 0;
    AstNodeExpr* secondsp = nullptr;
    AstNodeExpr* zerop = nullptr;  // Whether a run-time delay is zero
    if (evalInt(expr, fs)) {
        if (zeroIsDelta && fs == 0) return makeDeltaWait(flp);
        secondsp = new AstConst{flp, AstConst::RealDouble{}, static_cast<double>(fs) * 1e-15};
    } else {
        // A run-time delay is a 64-bit count of femtoseconds
        const VType type = timeType(flp);
        AstNodeExpr* countp = lowerExpr(expr, &type);
        if (!countp) return nullptr;
        countp = resizeExpr(countp, type, flp);
        if (zeroIsDelta) {
            zerop = new AstEq{flp, countp->cloneTree(false), makeTimeConst(flp, 0)};
            zerop->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        }
        secondsp = new AstMulD{flp, new AstIToRD{flp, countp},
                               new AstConst{flp, AstConst::RealDouble{}, 1e-15}};
    }
    AstTimeImport* const timep = new AstTimeImport{flp, secondsp};
    timep->dtypeSetDouble();
    AstNodeStmt* const delayp = new AstDelay{flp, timep, false};
    if (!zerop) return delayp;
    return takePendingFor(new AstIf{flp, zerop, makeDeltaWait(flp), delayp});
}

AstNodeStmt* Lowering::lowerWhile(const Stmt& stmt) {
    FileLine* const flp = stmt.flp;
    // The test runs again before every iteration, so no value tracked before the loop holds
    m_varVals.clear();
    AstNodeStmt* condPendingp = nullptr;
    AstNodeExpr* testp = nullptr;  // The condition; a bare loop has none
    if (stmt.value) {
        AstNodeExpr* const condp = lowerCond(*stmt.value);
        if (!condp) return nullptr;
        condPendingp = takePendingStmts();
        testp = condp;
    }
    // `exit` and `next` latch the same per-loop flags as a for loop
    LoopFrame frame;
    frame.label = stmt.loopLabel;
    frame.exitp = newLoopFlag(flp, "exit");
    frame.nextp = newLoopFlag(flp, "next");
    frame.guard = usesExitNext(stmt.body);
    m_loops.push_back(frame);
    AstNodeExpr* const exitNotp = new AstNot{flp, new AstVarRef{flp, frame.exitp, VAccess::READ}};
    exitNotp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    if (testp) {
        AstNodeExpr* const andp = new AstAnd{flp, testp, exitNotp};
        andp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        testp = andp;
    } else {
        testp = exitNotp;
    }
    AstLoop* const loopp = new AstLoop{flp};
    if (condPendingp) loopp->addStmtsp(condPendingp);
    loopp->addStmtsp(new AstLoopTest{flp, loopp, testp});
    // The next flag only skips the rest of one iteration
    if (frame.guard) loopp->addStmtsp(clearLoopFlag(flp, frame.nextp));
    AstNodeStmt* const bodyp = lowerStmtList(stmt.body);
    m_loops.pop_back();
    if (bodyp) loopp->addStmtsp(bodyp);
    return AstNode::addNext<AstNodeStmt, AstNodeStmt>(clearLoopFlag(flp, frame.exitp), loopp);
}

//######################################################################
// Subprograms: lookup, function inlining, procedure expansion

}  // namespace vhdlnative
