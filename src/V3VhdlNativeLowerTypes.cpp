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
// Registers VHDL types and folds elaboration-time type and constant expressions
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
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace vhdlnative {

//! term is scope-independent. An index callee is not a value reference: the folders only
//! compute the builtin conversions and real functions, so anything else there fails to
//! fold instead of being guessed at.
bool Lowering::closedOverFormals(const Expr& expr,
                                 const std::map<std::string, ExprP>& args) const {
    switch (expr.kind) {
    case Expr::INT_LIT:
    case Expr::PHYS_LIT:
    case Expr::REAL_LIT:
    case Expr::BITS_LIT:
    case Expr::CHAR_LIT:
    case Expr::STRING_LIT: return true;
    case Expr::NAME:
        return args.count(expr.text) || m_consts.count(expr.text) || isRealConst(expr.text);
    case Expr::PAREN:
    case Expr::UNARY: return expr.a && closedOverFormals(*expr.a, args);
    case Expr::BINARY:
        return expr.a && expr.b && closedOverFormals(*expr.a, args)
               && closedOverFormals(*expr.b, args);
    case Expr::INDEX:
        for (const ExprP& argp : expr.args) {
            if (!argp || !closedOverFormals(*argp, args)) return false;
        }
        return true;
    case Expr::ATTR:
        // An attribute of a type mark is closed over the formals; one of an object is
        // not, because the folders take an object's bounds from the scope
        if (!expr.a || expr.a->kind != Expr::NAME) return false;
        if (args.count(expr.a->text)) return false;
        if (typeOfName(*expr.a)) return false;
        return m_types.count(expr.a->text) || isPredefinedIntegerMark(expr.a->text);
    default: return false;
    }
}

//! Whether an attribute names one index range of an array, which a bracketed index selects:
//! A'LEFT(N), A'RIGHT(N), A'HIGH(N), A'LOW(N), A'RANGE(N), A'REVERSE_RANGE(N), A'LENGTH(N)
//! and A'ASCENDING(N) of IEEE 1076-2008 16.2.3. The attributes that take a *value*, like
//! `T'pos(red)`, are not among them.
bool isIndexRangeAttribute(const std::string& attribute) {
    return attribute == "range" || attribute == "reverse_range" || attribute == "left"
           || attribute == "right" || attribute == "high" || attribute == "low"
           || attribute == "length" || attribute == "ascending";
}

//! Whether an expression has type universal_integer: only literals, and the results of
//! 'pos and 'length, combine into one; a named constant or generic is an integer
static bool isUniversalInteger(const Expr& expr) {
    switch (expr.kind) {
    case Expr::INT_LIT: return true;
    case Expr::PAREN:
    case Expr::UNARY: return isUniversalInteger(*expr.a);
    case Expr::BINARY: return isUniversalInteger(*expr.a) && isUniversalInteger(*expr.b);
    case Expr::ATTR: return expr.text == "pos" || expr.text == "length";
    default: return false;
    }
}

//! The index range an array attribute refers to: one element level per unit above the index
//! it names. Null when the index is not static or exceeds the type's dimensionality.
const VType* Lowering::indexRangeLevel(const Expr& expr, const VType& type) const {
    const VType* levelp = &type;
    if (!isIndexRangeAttribute(expr.text)) return levelp;
    if (!expr.args.empty() && !isUniversalInteger(*expr.args[0])) {
        expr.flp->v3error("VHDL: the index of attribute '" + expr.text
                          + "' must be a universal integer expression (IEEE 1076-2008 16.2.3).");
    }
    int64_t index = 1;
    if (!expr.args.empty() && (!staticInt(expr.args[0], index) || index < 1)) return nullptr;
    for (int64_t i = 1; i < index; ++i) {
        if (levelp->kind != VType::ARRAY || !levelp->elemp) return nullptr;
        levelp = levelp->elemp.get();
    }
    return levelp;
}

bool Lowering::evalIndex(const Expr& expr, int64_t& value) const {
    switch (expr.kind) {
    case Expr::INT_LIT: value = expr.intValue; return true;
    case Expr::PHYS_LIT: return physicalValue(*m_designp, expr, value);
    case Expr::REAL_LIT:
        // An integral real literal folded to an integer value
        if (std::isfinite(expr.realValue) && expr.realValue == std::floor(expr.realValue)) {
            value = static_cast<int64_t>(expr.realValue);
            return true;
        }
        return false;
    case Expr::NAME: return evalIntName(expr, value);
    case Expr::ATTR: return evalIntAttribute(expr, value);
    case Expr::PAREN: return evalIndex(*expr.a, value);
    case Expr::UNARY: {
        int64_t operand = 0;
        if (!evalIndex(*expr.a, operand)) return false;
        if (expr.text == "+") {
            value = operand;
            return true;
        }
        if (originOf(operand) >= 0) return false;
        if (expr.text == "-") {
            value = -operand;
            return true;
        }
        if (expr.text == "abs") {
            value = operand < 0 ? -operand : operand;
            return true;
        }
        return false;
    }
    case Expr::BINARY: return evalIntBinary(expr, value);
    case Expr::INDEX: return evalIntIndex(expr, value);
    default: return false;
    }
}

//! Integer value of a name: a bound pure-call formal, a constant, or a foldable call
bool Lowering::evalIntName(const Expr& expr, int64_t& value) const {
    if (!m_pureCalls.empty()) {
        const std::map<std::string, ExprP>& args = m_pureCalls.back().args;
        const auto argIt = args.find(expr.text);
        if (argIt != args.end()) return evalIndex(*argIt->second, value);
    }
    const InlineEnv& bindings = activeEnv();
    const auto bindIt = bindings.find(expr.text);
    if (bindIt != bindings.end() && !isAggregateType(bindIt->second.type)) {
        // A fold is speculative and reports nothing, so a value that does not fit an
        // integer is simply not folded (a string, or more than 64 bits)
        if (const AstConst* const boundp = VN_CAST(bindIt->second.exprp, Const)) {
            if (boundp->num().isFourState() || boundp->num().isDouble() || boundp->width() > 64) {
                return false;
            }
            // The constant's data type carries its sign; a loop parameter's number does not
            const bool isSigned = boundp->dtypep() && boundp->dtypep()->isSigned();
            value = isSigned ? boundp->num().toSQuad()
                             : static_cast<int64_t>(boundp->num().toUQuad());
            return true;
        }
    }
    const auto it = m_consts.find(expr.text);
    if (it != m_consts.end()) {
        value = it->second;
        return true;
    }
    const auto preIt = m_preConsts.find(expr.text);
    if (preIt != m_preConsts.end()) {
        value = preIt->second;
        return true;
    }
    if (m_ambiguousLiterals.count(expr.text)) return false;
    const auto enumIt = m_enumConsts.find(expr.text);
    if (enumIt != m_enumConsts.end()) {
        value = static_cast<int64_t>(enumIt->second->num().toUInt());
        return true;
    }
    const auto valueIt = m_constValues.find(expr.text);
    if (valueIt != m_constValues.end()) {
        const auto constTypeIt = m_constTypes.find(expr.text);
        if (constTypeIt != m_constTypes.end()) {
            // An integer is 32-bit signed, so a negative value is not zero-extended; a
            // 64-bit time keeps its full value
            if (constTypeIt->second.kind == VType::INT) {
                value = constTypeIt->second.width == 64
                            ? valueIt->second->num().toSQuad()
                            : static_cast<int32_t>(valueIt->second->num().toUInt());
                return true;
            }
            if (constTypeIt->second.kind == VType::ENUM) {
                value = static_cast<int64_t>(valueIt->second->num().toUInt());
                return true;
            }
        }
    }
    // A function without a formal may be named without parentheses
    const Expr* returnp = nullptr;
    if (pushPureCall(expr, VType::INT, returnp)) {
        const bool folded = evalIndex(*returnp, value);
        popPureCall();
        return folded;
    }
    return false;
}

//! Position of the argument of an attribute such as `e'pos(red)`. All but 'val take a value
//! of the prefix type, which picks its own literal among the visible ones of that name
bool Lowering::evalAttrArgument(const Expr& expr, const VType& type, int64_t& value) const {
    const Expr& arg = *expr.args[0];
    if (type.kind == VType::ENUM && expr.text != "val" && arg.kind == Expr::NAME
        && m_enumConsts.count(arg.text) && type.declares(arg.text)) {
        value = type.indexOf(arg.text);
        return true;
    }
    return evalInt(arg, value);
}

//! Integer value of an attribute of a type mark, including its position attributes
bool Lowering::evalIntAttribute(const Expr& expr, int64_t& value) const {
    // The bounds of a slice with static bounds are the ones it names, and its length follows
    if (expr.a && expr.a->kind == Expr::SLICE && expr.a->b && expr.a->c && expr.args.empty()
        && (expr.text == "length" || expr.text == "left" || expr.text == "right"
            || expr.text == "low" || expr.text == "high")) {
        int64_t left = 0;
        int64_t right = 0;
        if (!staticIndexes(expr.a->b, expr.a->c, left, right)) return false;
        const bool descending = expr.a->text == "downto";
        if (expr.text == "length") {
            value = descending ? std::max<int64_t>(left - right + 1, 0)
                               : std::max<int64_t>(right - left + 1, 0);
        } else if (expr.text == "left") {
            value = left;
        } else if (expr.text == "right") {
            value = right;
        } else {
            value = expr.text == "low" ? std::min(left, right) : std::max(left, right);
        }
        return true;
    }
    // Attributes of a type mark or name whose value is known statically
    if (!expr.a || expr.a->kind != Expr::NAME) return false;
    const VType* typep = typeOfName(*expr.a);
    VType predefined;
    if (!typep) {
        const auto typeIt = m_types.find(expr.a->text);
        if (typeIt != m_types.end()) {
            typep = &typeIt->second;
        } else if (predefinedIntegerType(expr.flp, expr.a->text, predefined)) {
            typep = &predefined;
        } else {
            return false;
        }
    }
    const std::string& attribute = expr.text;
    // Fold to the index range the attribute names, which a bracketed index selects
    typep = indexRangeLevel(expr, *typep);
    if (!typep) return false;
    if (attribute == "length") {
        value = typep->length();
        return true;
    }
    if (attribute == "left") {
        value = typep->left;
        return true;
    }
    if (attribute == "right") {
        value = typep->right;
        return true;
    }
    if (attribute == "low") {
        value = std::min(typep->left, typep->right);
        return true;
    }
    if (attribute == "high") {
        value = std::max(typep->left, typep->right);
        return true;
    }
    if (expr.args.size() != 1) return false;
    int64_t position = 0;
    if (!evalAttrArgument(expr, *typep, position)) return false;
    if (attribute == "pos") {
        value = position;
        return true;
    }
    if (attribute == "val") {
        // IEEE 1076-2008 16.2.2: 'val outside the type's range is an error
        if (typep->kind == VType::ENUM) {
            if (position < typep->left || position > typep->right) {
                expr.flp->v3error("VHDL: 'val outside the range of the type.");
                return false;
            }
        }
        value = position;
        return true;
    }
    const bool stepAttr = attribute == "succ" || attribute == "pred" || attribute == "leftof"
                          || attribute == "rightof";
    if (!stepAttr || (typep->kind != VType::ENUM && typep->kind != VType::INT)) return false;
    // Neighbouring value in the type's order; an enumeration ascends, an integer type
    // follows its declared direction (IEEE 1076-2008 16.2.2)
    const bool ascending = typep->ascending;
    const int64_t low = std::min(typep->left, typep->right);
    const int64_t high = std::max(typep->left, typep->right);
    const bool up = attribute == "succ" || (attribute == "rightof" && ascending)
                    || (attribute == "leftof" && !ascending);
    const int64_t next = up ? position + 1 : position - 1;
    const bool isEnum = typep->kind == VType::ENUM;
    if (position < low || position > high) {
        expr.flp->v3error("VHDL: '" + std::string{attribute} + "' value is outside the "
                          + (isEnum ? "enumeration type." : "type."));
        return false;
    }
    if (next < low || next > high) {
        expr.flp->v3error("VHDL: '" + std::string{attribute} + "' of the "
                          + (up ? "last " : "first ") + (isEnum ? "enumeration literal" : "value")
                          + " is outside the type.");
        return false;
    }
    value = next;
    return true;
}

//! Integer value of a binary operation on two constant operands
bool Lowering::evalIntBinary(const Expr& expr, int64_t& value) const {
    // An expression with a real operand is a real expression: dividing two integers
    // here would truncate each step instead of the result
    if (hasRealLiteral(expr)) {
        double realValue = 0.0;
        if (!evalReal(expr, realValue)) return false;
        // The value is consumed as an integer, so it rounds like a conversion
        value = static_cast<int64_t>(std::llround(realValue));
        return true;
    }
    int64_t lhs = 0;
    int64_t rhs = 0;
    if (!evalIndex(*expr.a, lhs) || !evalIndex(*expr.b, rhs)) return false;
    const std::string& op = expr.text;
    const int lhsOrigin = originOf(lhs);
    const int rhsOrigin = originOf(rhs);
    if (lhsOrigin >= 0 || rhsOrigin >= 0) {
        // A sum with one origin, or the distance of two indexes that have the same one
        const bool distance = op == "-" && lhsOrigin == rhsOrigin;
        if (!distance && !(op == "+" && (lhsOrigin < 0 || rhsOrigin < 0))
            && !(op == "-" && rhsOrigin < 0)) {
            return false;
        }
        value = op == "+" ? lhs + rhs : lhs - rhs;
        return distance || originOf(value) == std::max(lhsOrigin, rhsOrigin);
    }
    if (op == "+") {
        value = lhs + rhs;
    } else if (op == "-") {
        value = lhs - rhs;
    } else if (op == "*") {
        value = lhs * rhs;
    } else if (op == "/") {
        if (rhs == 0) return false;
        value = lhs / rhs;
    } else if (op == "rem") {
        if (rhs == 0) return false;
        value = lhs - (lhs / rhs) * rhs;
    } else if (op == "mod") {
        if (rhs == 0) return false;
        value = lhs - (lhs / rhs) * rhs;
        if (value != 0 && ((value < 0) != (rhs < 0))) value += rhs;
    } else if (op == "**") {
        // Integer exponentiation with a non-negative exponent
        if (rhs < 0) return false;
        int64_t result = 1;
        int64_t base = lhs;
        int64_t exponent = rhs;
        while (exponent > 0) {
            if (exponent & 1) {
                if (__builtin_mul_overflow(result, base, &result)) return false;
            }
            exponent >>= 1;
            if (exponent && __builtin_mul_overflow(base, base, &base)) return false;
        }
        value = result;
    } else {
        return false;
    }
    return true;
}

//! Integer value of an indexed call, either an inlined pure function or a builtin
bool Lowering::evalIntIndex(const Expr& expr, int64_t& value) const {
    // The callee may be qualified (`ieee.math_real.round(...)`), whose selected name
    // is the function itself
    if (!expr.a || (expr.a->kind != Expr::NAME && expr.a->kind != Expr::SELECTED)) return false;
    const Expr* returnp = nullptr;
    if (pushPureCall(expr, VType::INT, returnp)) {
        const bool folded = evalInt(*returnp, value);
        popPureCall();
        if (folded) return true;
    }
    const std::string& fn = expr.a->text;
    if (expr.args.size() == 2) {
        int64_t lhs = 0;
        int64_t rhs = 0;
        if ((fn != "min" && fn != "max") || !evalInt(*expr.args[0], lhs)
            || !evalInt(*expr.args[1], rhs))
            return false;
        value = fn == "min" ? std::min(lhs, rhs) : std::max(lhs, rhs);
        return true;
    }
    if (expr.args.size() != 1) return false;
    // real(integer) is integral, so it folds as an integer and the real expression
    // around it stays inside the constant folders
    if (fn == "real") return evalInt(*expr.args[0], value);
    double real = 0.0;
    if (!evalReal(*expr.args[0], real)) return false;
    if (fn == "ceil") {
        value = static_cast<int64_t>(std::ceil(real));
    } else if (fn == "floor") {
        value = static_cast<int64_t>(std::floor(real));
    } else if (fn == "trunc") {
        value = static_cast<int64_t>(std::trunc(real));
    } else if (fn == "round" || fn == "natural" || fn == "positive" || fn == "integer") {
        // A conversion to an integer type rounds to nearest, as IEEE 1076-2008 9.3.6
        // says; only trunc() truncates
        value = static_cast<int64_t>(std::llround(real));
    } else {
        return false;
    }
    return true;
}

bool Lowering::staticIntFold(const ExprP& exprp, int64_t& value) {
    if (!exprp) return false;
    if (evalInt(*exprp, value)) return true;
    // A pure function call is static too; inline and fold it
    AstNodeExpr* valuep = lowerIntExpr(*exprp);
    if (!valuep) return false;
    AstConst* const constp = foldStatic(valuep);
    valuep->deleteTree();
    if (!constp) return false;
    value = constp->num().toSInt();
    constp->deleteTree();
    return true;
}

bool Lowering::staticIndexesFold(const ExprP& leftp, const ExprP& rightp, int64_t& left,
                                 int64_t& right) {
    if (!leftp || !rightp) return false;
    return (evalIndex(*leftp, left) || staticIntFold(leftp, left))
           && (evalIndex(*rightp, right) || staticIntFold(rightp, right))
           && originOf(left) == originOf(right);
}

AstNodeExpr* Lowering::makeIndex(FileLine* flp, int64_t value) const {
    const int origin = originOf(value);
    if (origin < 0) return makeIntConst(flp, value);
    AstNodeExpr* const addp
        = new AstAdd{flp, m_origins[origin]->cloneTree(false),
                     makeIntConst(flp, value - FIRST_ORIGIN - origin * ORIGIN_SPAN)};
    addp->dtypep(findBasic(flp, VBasicDTypeKwd::INT));
    return addp;
}

AstConst* Lowering::relativeIndex(const Expr& expr) const {
    int64_t value = 0;
    if (m_origins.empty() || !evalIndex(expr, value) || originOf(value) < 0) return nullptr;
    return makeIntConst(expr.flp, value);
}

//! Give the type of a formal the bounds of its actual, a slice whose bounds are only known at
//! run time. False after an error.
bool Lowering::takeOrigin(const Expr& actual, VType& type) {
    // A conversion or qualification keeps the bounds of its operand (IEEE 1076-2008 9.3.6)
    const Expr* slicep = &actual;
    while (true) {
        if ((slicep->kind == Expr::PAREN || slicep->kind == Expr::QUAL) && slicep->a) {
            slicep = slicep->a.get();
        } else if (slicep->kind == Expr::INDEX && slicep->args.size() == 1 && slicep->args[0]
                   && slicep->a && slicep->a->kind == Expr::NAME && isConversion(slicep->a->text)
                   && !m_subprograms.count(slicep->a->text)) {
            slicep = slicep->args[0].get();
        } else {
            break;
        }
    }
    if (slicep->kind != Expr::SLICE || !slicep->c || !type.isVector() || isFixedType(type)) {
        return true;
    }
    const bool ascending = slicep->text != "downto";
    const int span = type.length() - 1;
    int64_t left = 0;
    int64_t right = 0;
    if (staticIndexesFold(substVars(*slicep->b), substVars(*slicep->c), left, right)) {
        if (std::llabs(left - right) != span) return true;  // A null slice has a placeholder
        type.ascending = ascending;
        type.left = static_cast<int>(left);
        type.right = static_cast<int>(right);
        type.runtimeBounds = false;
        return true;
    }
    if (span >= ORIGIN_SPAN / 4) return true;
    AstNodeExpr* const originp = lowerIntExpr(ascending ? *slicep->b : *slicep->c);
    if (!originp) return false;
    std::size_t origin = 0;
    while (origin < m_origins.size() && !m_origins[origin]->sameTree(originp)) ++origin;
    const int64_t low = FIRST_ORIGIN + static_cast<int64_t>(origin) * ORIGIN_SPAN;
    if (origin < m_origins.size() || low + ORIGIN_SPAN > std::numeric_limits<int>::max()) {
        originp->deleteTree();
        if (origin == m_origins.size()) return true;
    } else {
        m_origins.push_back(originp);
    }
    type.ascending = ascending;
    type.left = static_cast<int>(ascending ? low : low + span);
    type.right = static_cast<int>(ascending ? low + span : low);
    type.runtimeBounds = false;
    return true;
}

//! Bind `call`'s actuals to the formals of a pure function whose returned expression the
//! folders can evaluate, so that expression becomes a closed term. Only a body that is a
//! single return qualifies: anything else may compute effects the folders cannot model.
//! `kind` is what the folder computes, which picks among overloads as a context does.
//! A call is left unfolded when no single visible declaration fits, rather than guessing
//! between overloads. On success the caller pops with popPureCall().
bool Lowering::pushPureCall(const Expr& call, VType::Kind kind, const Expr*& returnp) const {
    returnp = nullptr;
    // A call is written `name(...)`, except a function without a formal, which may also
    // be written as the bare name
    const std::string* namep = nullptr;
    if (call.kind == Expr::NAME) {
        namep = &call.text;
    } else if (call.a && call.a->kind == Expr::NAME) {
        namep = &call.a->text;
    } else {
        return false;
    }
    std::vector<const SubprogramRef*> candidates;
    for (const SubprogramRef* const refp : visibleSubprograms(*namep)) {
        const SubprogramDecl* const subp = refp->declp;
        if (subp->kind != SubprogramDecl::FUNCTION || !subp->hasBody) continue;
        std::size_t slots = 0;
        for (const FormalDecl& formal : subp->formals) slots += formal.names.size();
        if (slots != call.args.size()) continue;
        bool positional = true;
        for (std::size_t i = 0; i < call.args.size(); ++i) {
            if (!call.args[i]) positional = false;
            if (i < call.formalNames.size() && !call.formalNames[i].empty()) positional = false;
        }
        if (!positional) continue;
        if (formalsAccept(call, *refp)) candidates.push_back(refp);
    }
    const auto keepIf = [&](const std::function<bool(const SubprogramRef&)>& wanted) {
        std::vector<const SubprogramRef*> kept;
        std::copy_if(candidates.begin(), candidates.end(), std::back_inserter(kept),
                     [&](const SubprogramRef* const refp) { return wanted(*refp); });
        if (!kept.empty()) candidates = std::move(kept);
    };
    // The choice is the one resolveCall makes, with the kind the folder needs as context
    if (candidates.size() > 1) {
        keepIf([&](const SubprogramRef& ref) { return formalsExact(call, ref); });
    }
    if (candidates.size() > 1) {
        keepIf([&](const SubprogramRef& ref) {
            VType type;
            return formalType(ref.declp->returnType, type, &declaredScope(ref))
                   && (type.kind == kind || (kind == VType::INT && type.kind == VType::ENUM));
        });
    }
    if (candidates.size() != 1) return false;
    const SubprogramDecl* const candidatep = candidates.front()->declp;
    // Only a body that is a single return folds, and not from within its own evaluation
    if (candidatep->impure || candidatep->body.size() != 1 || !candidatep->body[0]
        || candidatep->body[0]->kind != Stmt::RETURN || !candidatep->body[0]->value
        || std::any_of(m_pureCalls.cbegin(), m_pureCalls.cend(),
                       [=](const PureCall& frame) { return frame.subp == candidatep; })) {
        return false;
    }
    PureCall frame;
    std::size_t slot = 0;
    for (const FormalDecl& formal : candidatep->formals) {
        for (const auto& name : formal.names) {
            // Value the actual here, in the caller's scope
            const Expr& actual = *call.args[slot++];
            auto valuep = std::make_unique<Expr>(Expr::INT_LIT);
            valuep->flp = actual.flp;
            int64_t intValue = 0;
            double realValue = 0.0;
            if (evalInt(actual, intValue)) {
                valuep->intValue = intValue;
            } else if (evalReal(actual, realValue)) {
                valuep->kind = Expr::REAL_LIT;
                valuep->realValue = realValue;
            } else {
                return false;
            }
            frame.args[name.first] = std::move(valuep);
        }
    }
    frame.subp = candidatep;
    // The body sees what its declaration sees and none of the caller's names. popPureCall
    // makes the tables the caller's again, so the folders stay const.
    Lowering& self = const_cast<Lowering&>(*this);
    const ScopeSave calleeScope = declaredScope(*candidates.front());
    frame.callerScope = self.saveScope();
    frame.callerInlinep = m_inlinep;
    self.restoreScope(calleeScope);
    self.hideFormals(*candidatep);
    self.m_inlinep = &self.m_ownEnv;
    m_pureCalls.push_back(std::move(frame));
    // Constants of the body's declarative part are folded on top of the formals, which a
    // helper such as `constant log2_value : natural := floor_log2(value);` needs
    for (const Decl& decl : candidatep->decls) {
        auto valuep = std::make_unique<Expr>(Expr::INT_LIT);
        valuep->flp = decl.flp;
        int64_t intValue = 0;
        double realValue = 0.0;
        if (decl.kind == Decl::CONSTANT && decl.init && evalInt(*decl.init, intValue)) {
            valuep->intValue = intValue;
        } else if (decl.kind == Decl::CONSTANT && decl.init && evalReal(*decl.init, realValue)) {
            valuep->kind = Expr::REAL_LIT;
            valuep->realValue = realValue;
        } else {
            popPureCall();
            return false;
        }
        for (const auto& name : decl.names) {
            self.hideOuterName(name.first);
            auto binding = std::make_unique<Expr>(valuep->kind);
            binding->flp = valuep->flp;
            binding->intValue = valuep->intValue;
            binding->realValue = valuep->realValue;
            m_pureCalls.back().args[name.first] = std::move(binding);
        }
    }
    if (!closedOverFormals(*candidatep->body[0]->value, m_pureCalls.back().args)) {
        popPureCall();
        return false;
    }
    returnp = candidatep->body[0]->value.get();
    return true;
}

void Lowering::popPureCall() const {
    Lowering& self = const_cast<Lowering&>(*this);
    self.restoreScope(m_pureCalls.back().callerScope);
    self.m_inlinep = m_pureCalls.back().callerInlinep;
    m_pureCalls.pop_back();
}

bool isMathRealFunction(const std::string& name) {
    static const std::set<std::string> names
        = {"arccos", "arccosh", "arcsin", "arcsinh", "arctan", "arctanh", "ceil",    "cos",
           "cosh",   "exp",     "floor",  "log",     "log10",  "log2",    "realmax", "realmin",
           "round",  "sign",    "sin",    "sinh",    "sqrt",   "tan",     "tanh",    "trunc"};
    return names.count(name) != 0;
}

//! Whether a name is a real constant visible here, with its value when `value` is given.
//! The constants of ieee.math_real (IEEE 1076.2-1996 5.1) count unless a declaration of
//! the same name is visible.
bool Lowering::isRealConst(const std::string& name, double* value) const {
    const auto realIt = m_realConsts.find(name);
    if (realIt != m_realConsts.end()) {
        if (value) *value = realIt->second;
        return true;
    }
    static const std::map<std::string, double> mathRealConsts
        = {{"math_e", 2.71828182845904523536},
           {"math_1_over_e", 0.36787944117144232160},
           {"math_pi", 3.14159265358979323846},
           {"math_2_pi", 6.28318530717958647693},
           {"math_1_over_pi", 0.31830988618379067154},
           {"math_pi_over_2", 1.57079632679489661923},
           {"math_pi_over_3", 1.04719755119659774615},
           {"math_pi_over_4", 0.78539816339744830962},
           {"math_3_pi_over_2", 4.71238898038468985769},
           {"math_log_of_2", 0.69314718055994530942},
           {"math_log_of_10", 2.30258509299404568402},
           {"math_log2_of_e", 1.4426950408889634074},
           {"math_log10_of_e", 0.43429448190325182765},
           {"math_sqrt_2", 1.41421356237309504880},
           {"math_1_over_sqrt_2", 0.70710678118654752440},
           {"math_sqrt_pi", 1.77245385090551602730},
           {"math_deg_to_rad", 0.01745329251994329577},
           {"math_rad_to_deg", 57.29577951308232087680}};
    const auto mathIt = mathRealConsts.find(name);
    if (mathIt == mathRealConsts.end() || m_scope.count(name) || m_consts.count(name)
        || m_constValues.count(name)) {
        return false;
    }
    if (value) *value = mathIt->second;
    return true;
}

bool Lowering::evalReal(const Expr& expr, double& value) const {
    switch (expr.kind) {
    case Expr::SELECTED: {
        std::string pkgName;
        if (!expr.a || !packageNameOf(*expr.a, pkgName)) return false;
        const std::map<std::string, double>& consts = m_packagesp->packages.at(pkgName).realConsts;
        const auto constIt = consts.find(expr.text);
        if (constIt == consts.end()) return false;
        value = constIt->second;
        return true;
    }
    case Expr::INT_LIT: value = static_cast<double>(expr.intValue); return true;
    case Expr::PHYS_LIT: {
        int64_t scaled = 0;
        if (!physicalValue(*m_designp, expr, scaled)) return false;
        value = static_cast<double>(scaled);
        return true;
    }
    case Expr::REAL_LIT: value = expr.realValue; return true;
    case Expr::NAME: {
        if (!m_pureCalls.empty()) {
            const std::map<std::string, ExprP>& args = m_pureCalls.back().args;
            const auto argIt = args.find(expr.text);
            if (argIt != args.end()) return evalReal(*argIt->second, value);
        }
        const InlineEnv& bindings = activeEnv();
        const auto bindIt = bindings.find(expr.text);
        if (bindIt != bindings.end()) {
            // A real local bound to a constant holds that value
            const AstConst* const boundp = VN_CAST(bindIt->second.exprp, Const);
            if (boundp && boundp->num().isDouble()) {
                value = boundp->num().toDouble();
                return true;
            }
        }
        if (isRealConst(expr.text, &value)) return true;
        int64_t intValue = 0;
        if (!evalInt(expr, intValue)) return false;
        value = static_cast<double>(intValue);
        return true;
    }
    case Expr::ATTR: {
        // An attribute of a discrete type or name is an integer
        int64_t intValue = 0;
        if (!evalInt(expr, intValue)) return false;
        value = static_cast<double>(intValue);
        return true;
    }
    case Expr::PAREN: return evalReal(*expr.a, value);
    case Expr::UNARY: {
        double operand = 0.0;
        if (!evalReal(*expr.a, operand)) return false;
        if (expr.text == "+") {
            value = operand;
        } else if (expr.text == "-") {
            value = -operand;
        } else if (expr.text == "abs") {
            value = std::fabs(operand);
        } else {
            return false;
        }
        return true;
    }
    case Expr::BINARY: {
        double lhs = 0.0;
        double rhs = 0.0;
        if (!evalReal(*expr.a, lhs) || !evalReal(*expr.b, rhs)) return false;
        const std::string& op = expr.text;
        // Two integers divide as integers inside a real expression too, as in `real(7/2)`.
        // A physical literal counts: its value here is the integer number of base units
        const auto isInteger = [this](const Expr& operand, const auto& self) -> bool {
            if (operand.kind == Expr::PHYS_LIT) return true;
            if (operand.kind == Expr::PAREN || operand.kind == Expr::UNARY) {
                return self(*operand.a, self);
            }
            if (operand.kind == Expr::BINARY) {
                return self(*operand.a, self) && self(*operand.b, self);
            }
            VType type;
            return actualType(operand, type) && type.isInt();
        };
        const auto integers
            = [&] { return isInteger(*expr.a, isInteger) && isInteger(*expr.b, isInteger); };
        if (op == "+") {
            value = lhs + rhs;
        } else if (op == "-") {
            value = lhs - rhs;
        } else if (op == "*") {
            value = lhs * rhs;
        } else if (op == "/") {
            if (rhs == 0.0) return false;
            value = integers() ? std::trunc(lhs / rhs) : lhs / rhs;
        } else if (op == "mod") {
            if (rhs == 0.0) return false;
            value = lhs - rhs * std::floor(lhs / rhs);
        } else if (op == "rem" && integers()) {
            if (rhs == 0.0) return false;
            value = std::fmod(lhs, rhs);
        } else if (op == "**") {
            value = std::pow(lhs, rhs);
        } else {
            return false;
        }
        return true;
    }
    case Expr::INDEX: {
        // The callee may be qualified (`ieee.math_real.round(...)`), whose selected name
        // is the function itself
        if (!expr.a || (expr.a->kind != Expr::NAME && expr.a->kind != Expr::SELECTED))
            return false;
        const Expr* returnp = nullptr;
        if (pushPureCall(expr, VType::REAL, returnp)) {
            const bool folded = evalReal(*returnp, value);
            popPureCall();
            if (folded) return true;
        }
        const std::string& fn = expr.a->text;
        if (expr.args.size() == 2) {
            double lhs = 0.0;
            double rhs = 0.0;
            if (!evalReal(*expr.args[0], lhs) || !evalReal(*expr.args[1], rhs)) return false;
            if (fn == "min") {
                value = std::min(lhs, rhs);
            } else if (fn == "max") {
                value = std::max(lhs, rhs);
            } else if (fn == "realmax") {
                value = lhs >= rhs ? lhs : rhs;
            } else if (fn == "realmin") {
                value = lhs <= rhs ? lhs : rhs;
            } else if (fn == "arctan") {
                value = std::atan2(lhs, rhs);
            } else if (fn == "log") {
                if (lhs <= 0.0 || rhs <= 0.0 || rhs == 1.0) return false;
                value = std::log(lhs) / std::log(rhs);
            } else {
                return false;
            }
            return true;
        }
        if (expr.args.size() != 1) return false;
        double operand = 0.0;
        if (!evalReal(*expr.args[0], operand)) return false;
        if (fn == "real") {
            value = operand;
        } else if (fn == "ceil") {
            value = std::ceil(operand);
        } else if (fn == "floor") {
            value = std::floor(operand);
        } else if (fn == "round") {
            // IEEE 1076.2's body rounds halfway cases away from zero as floor(x + 0.5)
            value = operand > 0.0   ? std::floor(operand + 0.5)
                    : operand < 0.0 ? std::ceil(operand - 0.5)
                                    : 0.0;
        } else if (fn == "sign") {
            value = operand > 0.0 ? 1.0 : (operand < 0.0 ? -1.0 : 0.0);
        } else if (fn == "trunc") {
            value = std::trunc(operand);
        } else if (fn == "log2") {
            if (operand <= 0.0) return false;
            value = std::log2(operand);
        } else if (fn == "log") {
            if (operand <= 0.0) return false;
            value = std::log(operand);
        } else if (fn == "exp") {
            value = std::exp(operand);
        } else if (fn == "sqrt") {
            if (operand < 0.0) return false;
            value = std::sqrt(operand);
        } else if (fn == "sin") {
            value = std::sin(operand);
        } else if (fn == "cos") {
            value = std::cos(operand);
        } else if (fn == "tan") {
            value = std::tan(operand);
        } else if (fn == "arcsin") {
            if (operand < -1.0 || operand > 1.0) return false;
            value = std::asin(operand);
        } else if (fn == "arccos") {
            if (operand < -1.0 || operand > 1.0) return false;
            value = std::acos(operand);
        } else if (fn == "arctan") {
            value = std::atan(operand);
        } else if (fn == "sinh") {
            value = std::sinh(operand);
        } else if (fn == "cosh") {
            value = std::cosh(operand);
        } else if (fn == "tanh") {
            value = std::tanh(operand);
        } else if (fn == "arcsinh") {
            value = std::asinh(operand);
        } else if (fn == "arccosh") {
            if (operand < 1.0) return false;
            value = std::acosh(operand);
        } else if (fn == "arctanh") {
            if (operand <= -1.0 || operand >= 1.0) return false;
            value = std::atanh(operand);
        } else if (fn == "log10") {
            if (operand <= 0.0) return false;
            value = std::log10(operand);
        } else if (fn == "integer" || fn == "natural" || fn == "positive") {
            value = static_cast<double>(static_cast<int64_t>(std::llround(operand)));
        } else {
            return false;
        }
        return true;
    }
    default: return false;
    }
}

//! Text of a string literal or of a string generic visible here
bool Lowering::stringOperandText(const Expr& expr, std::string& out) const {
    switch (expr.kind) {
    case Expr::STRING_LIT:
    case Expr::BITS_LIT: out = expr.spelling; return true;
    case Expr::PAREN: return expr.a && stringOperandText(*expr.a, out);
    case Expr::NAME: {
        return stringConstText(expr.text, out);
    }
    default: return false;
    }
}

bool Lowering::stringConstText(const std::string& name, std::string& out) const {
    const auto typeIt = m_constTypes.find(name);
    if (!typeIt || typeIt->second.kind != VType::ARRAY || typeIt->second.elemWidth != 8) {
        return false;
    }
    const auto valueIt = m_constValues.find(name);
    if (!valueIt) return false;
    // The value of the null string is a placeholder
    out = typeIt->second.width == 0 ? "" : stringTextOfConst(valueIt->second);
    return true;
}

bool Lowering::evalCond(const Expr& expr, bool& value) const {
    switch (expr.kind) {
    case Expr::PAREN: return evalCond(*expr.a, value);
    case Expr::TRUE_LIT: value = true; return true;
    case Expr::FALSE_LIT: value = false; return true;
    case Expr::NAME: {
        if (expr.text == "true" || expr.text == "false") {
            value = expr.text == "true";
            return true;
        }
        // A function without a formal may be written as the bare name
        const Expr* returnp = nullptr;
        if (!pushPureCall(expr, VType::LOGIC, returnp)) return false;
        const bool folded = evalCond(*returnp, value);
        popPureCall();
        return folded;
    }
    case Expr::INDEX: {
        if (!expr.a || expr.a->kind != Expr::NAME) return false;
        const Expr* returnp = nullptr;
        if (!pushPureCall(expr, VType::LOGIC, returnp)) return false;
        const bool folded = evalCond(*returnp, value);
        popPureCall();
        return folded;
    }
    case Expr::UNARY: {
        bool operand = false;
        if (expr.text != "not" || !evalCond(*expr.a, operand)) return false;
        value = !operand;
        return true;
    }
    case Expr::BINARY: {
        const std::string& op = expr.text;
        if (op == "and" || op == "or" || op == "xor" || op == "nand" || op == "nor") {
            bool lhs = false;
            bool rhs = false;
            if (!evalCond(*expr.a, lhs) || !evalCond(*expr.b, rhs)) return false;
            if (op == "and")
                value = lhs && rhs;
            else if (op == "or")
                value = lhs || rhs;
            else if (op == "xor")
                value = lhs != rhs;
            else if (op == "nand")
                value = !(lhs && rhs);
            else
                value = !(lhs || rhs);
            return true;
        }
        if (op != "=" && op != "/=" && op != "<" && op != "<=" && op != ">" && op != ">=") {
            return false;
        }
        if (op == "=" || op == "/=") {
            // A string generic's text is fixed at elaboration, so comparing it with a
            // literal folds even when it is empty and therefore has no packed value
            std::string lhsText;
            std::string rhsText;
            if (stringOperandText(*expr.a, lhsText) && stringOperandText(*expr.b, rhsText)) {
                value = (lhsText == rhsText) == (op == "=");
                return true;
            }
        }
        // The lowering picks the overload of an operand, or reports that none can be picked
        if (!overloadedTypes(*expr.a).empty() || !overloadedTypes(*expr.b).empty()) return false;
        // A real never compares with an integer; the lowered operator reports it. How vectors
        // compare depends on their type and the packages in use, which the lowering knows.
        VType lhsType;
        VType rhsType;
        if (actualType(*expr.a, lhsType) && actualType(*expr.b, rhsType)
            && (lhsType.isVector() || rhsType.isVector()
                || (lhsType.kind == VType::REAL) != (rhsType.kind == VType::REAL))) {
            return false;
        }
        double lhs = 0.0;
        double rhs = 0.0;
        int64_t lhsInt = 0;
        int64_t rhsInt = 0;
        if (evalIndex(*expr.a, lhsInt) && evalIndex(*expr.b, rhsInt)) {
            // An index relative to an origin compares with one relative to the same
            if (originOf(lhsInt) != originOf(rhsInt)) return false;
            lhs = static_cast<double>(lhsInt);
            rhs = static_cast<double>(rhsInt);
        } else if (!evalReal(*expr.a, lhs) || !evalReal(*expr.b, rhs)) {
            return false;
        }
        if (op == "=")
            value = lhs == rhs;
        else if (op == "/=")
            value = lhs != rhs;
        else if (op == "<")
            value = lhs < rhs;
        else if (op == "<=")
            value = lhs <= rhs;
        else if (op == ">")
            value = lhs > rhs;
        else
            value = lhs >= rhs;
        return true;
    }
    default: return false;
    }
}

//! True when the expression tree has a real operand: a real literal or a name bound to
//! an elaboration-time real constant. Gates the real comparison fold so integer-only
//! comparisons are never routed through it.
bool Lowering::mentionsReal(const Expr& expr) const {
    switch (expr.kind) {
    case Expr::REAL_LIT: return true;
    case Expr::NAME: return isRealConst(expr.text);
    case Expr::PAREN: return expr.a && mentionsReal(*expr.a);
    case Expr::UNARY: return expr.a && mentionsReal(*expr.a);
    case Expr::BINARY:
        return (expr.a && mentionsReal(*expr.a)) || (expr.b && mentionsReal(*expr.b));
    case Expr::INDEX:
        for (const ExprP& argp : expr.args)
            if (argp && mentionsReal(*argp)) return true;
        return false;
    default: return false;
    }
}

bool Lowering::readsObject(const Expr& expr) const {
    // `now` changes like an object
    if (expr.kind == Expr::NAME && (m_scope.count(expr.text) || expr.text == "now")) return true;
    const auto readsPtr = [&](const ExprP& exprp) { return exprp && readsObject(*exprp); };
    return readsPtr(expr.a) || readsPtr(expr.b) || readsPtr(expr.c)
           || std::any_of(expr.args.begin(), expr.args.end(), readsPtr);
}

//! Reject an object the model cannot hold so it reports as unsupported instead of emitting a
//! variable with no data type. An object whose type stayed unconstrained (null data type) is
//! rejected too; ports defer their width to a binding, so they opt out.
bool Lowering::rejectUnmodelledObject(const VType& type, FileLine* flp, bool allowUnconstrained) {
    // A physical value is a count of its step unit only while elaborating: the subset
    // has no run-time physical object (5.14)
    if (type.kind == VType::INT && type.kwd == VBasicDTypeKwd::LONGINT) {
        unsupportedError(flp, "physical value at run time");
        return true;
    }
    if (!allowUnconstrained && !type.dtp) {
        unsupportedError(flp, "object of an unconstrained array type");
        return true;
    }
    // An array or record whose element or member is real or physical has the same
    // missing run-time model, but the checks above see only the object's own type.
    // Walk the element and member types so a later conversion or comparison cannot
    // dereference the element's null dtype.
    static constexpr int MAX_NESTING = 32;
    const auto rejectNested = [&](const VType& nested, const auto& self, int depth) -> bool {
        if (depth > MAX_NESTING) v3fatalSrc("VHDL type nesting exceeds the supported depth");
        if (nested.kind == VType::REAL && depth > 0) {
            unsupportedError(flp, "real object element");
            return true;
        }
        if (nested.kind == VType::INT && nested.kwd == VBasicDTypeKwd::LONGINT) {
            unsupportedError(flp, "physical object at run time");
            return true;
        }
        if (nested.isVector() && nested.elemp) return self(*nested.elemp, self, depth + 1);
        if (nested.kind == VType::RECORD) {
            for (const VField& field : nested.fields.data()) {
                if (field.type && self(*field.type, self, depth + 1)) return true;
            }
        }
        return false;
    };
    return rejectNested(type, rejectNested, 0);
}

//! How many of a type's scalars start at a value other than 0
enum class NonzeroDefaults : uint8_t { NONE, SOME, ALL };
static NonzeroDefaults nonzeroDefaults(const VType& type) {
    if (type.kind == VType::ARRAY) {
        return type.elemp && type.width > 0 ? nonzeroDefaults(*type.elemp) : NonzeroDefaults::NONE;
    }
    if (type.kind != VType::RECORD) {
        return type.leftValue != 0 ? NonzeroDefaults::ALL : NonzeroDefaults::NONE;
    }
    bool any = false;
    bool all = true;
    for (const VField& field : type.fields.data()) {
        const NonzeroDefaults member = nonzeroDefaults(*field.type);
        any |= member != NonzeroDefaults::NONE;
        all &= member == NonzeroDefaults::ALL;
    }
    return !any ? NonzeroDefaults::NONE : all ? NonzeroDefaults::ALL : NonzeroDefaults::SOME;
}

//! Set the bits of `num` from `lsb` up to the default value of `type`; they are 0 before
static void fillDefault(V3Number& num, int lsb, const VType& type) {
    if (nonzeroDefaults(type) == NonzeroDefaults::NONE) return;
    if (type.kind == VType::RECORD) {
        for (const VField& field : type.fields.data()) {
            fillDefault(num, lsb + field.offset, *field.type);
        }
    } else if (type.kind == VType::ARRAY) {
        V3Number elem{num.fileline(), type.elemWidth, 0u};
        fillDefault(elem, 0, *type.elemp);
        for (int offset = 0; offset < type.width; offset += type.elemWidth) {
            num.opSelInto(elem, lsb + offset, type.elemWidth);
        }
    } else {
        const V3Number value{num.fileline(), type.width,
                             static_cast<uint32_t>(static_cast<int32_t>(type.leftValue))};
        num.opSelInto(value, lsb, type.width);
    }
}

AstNodeExpr* Lowering::makeDefaultValue(FileLine* flp, const VType& type) const {
    if (type.kind == VType::REAL) {
        AstConst* const constp = new AstConst{flp, AstConst::RealDouble{}, type.leftValue};
        constp->dtypep(type.dtp);
        return constp;
    }
    V3Number num{flp, type.width, 0u};
    fillDefault(num, 0, type);
    AstConst* const constp = new AstConst{flp, num};
    constp->dtypep(type.dtp);
    return signedConst(constp);
}

void Lowering::addDefaults(AstNodeModule* modp, AstVar* varp, const VType& type, AstVar* basep,
                           int offset, const Drivers* driversp, AstNodeStmt*& stmtsp) {
    // A larger array is filled by a loop, which costs no constant of its size
    static constexpr int MAX_CONST_WIDTH = 4096;
    const NonzeroDefaults nonzero = nonzeroDefaults(type);
    // A part that starts at 0 is left alone, so that reset randomization still applies to it
    if (nonzero == NonzeroDefaults::NONE) return;
    const auto isDriven = [&](int lsb, int width) {
        if (!driversp || driversp->continuous.empty()) return false;
        const auto beginIt = driversp->continuous.begin() + lsb;
        return std::find(beginIt, beginIt + width, true) != beginIt + width;
    };
    const bool driven = isDriven(offset, type.width);
    if (driven && type.kind != VType::ARRAY && type.kind != VType::RECORD) return;
    // checkDrivers takes a continuous assignment with an index to drive the whole variable
    const bool noLoop = driversp && driversp->continuousOnly();
    FileLine* const flp = varp->fileline();
    const VType intT = intType(flp);
    const auto lsbAt = [&](int lsb) -> AstNodeExpr* {
        AstConst* const constp = makeIntConst(flp, lsb);
        if (!basep) return constp;
        AstNodeExpr* const addp
            = new AstAdd{flp, new AstVarRef{flp, basep, VAccess::READ}, constp};
        addp->dtypep(intT.dtp);
        return addp;
    };
    const auto add = [&stmtsp](AstNodeStmt* stmtp) {
        stmtsp = stmtsp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(stmtsp, stmtp) : stmtp;
    };
    if (nonzero == NonzeroDefaults::ALL && !driven
        && (type.kind != VType::ARRAY || type.width <= MAX_CONST_WIDTH || noLoop)) {
        AstNodeExpr* lhsp = new AstVarRef{flp, varp, VAccess::WRITE};
        if (type.width != varp->width()) {
            lhsp = new AstSel{flp, lhsp, lsbAt(offset), type.width};
            lhsp->dtypep(type.dtp);
        }
        add(new AstAssign{flp, lhsp, makeDefaultValue(flp, type)});
        return;
    }
    if (type.kind == VType::RECORD) {
        for (const VField& field : type.fields.data()) {
            addDefaults(modp, varp, *field.type, basep, offset + field.offset, driversp, stmtsp);
        }
        return;
    }
    if (driven || noLoop) {
        for (int element = 0; element < type.width;) {
            VType part = *type.elemp;
            const int start = element;
            element += type.elemWidth;
            if (!noLoop && !isDriven(offset + start, type.elemWidth)) {
                // A run of undriven elements is an array of its own
                while (element < type.width && !isDriven(offset + element, type.elemWidth)) {
                    element += type.elemWidth;
                }
                part = type;
                part.width = element - start;
                part.dtp = findVectorWidth(flp, type.kwd, VSigning::NOSIGN, part.width);
            }
            addDefaults(modp, varp, part, nullptr, offset + start, driversp, stmtsp);
        }
        return;
    }
    // Step a variable over the bit offsets of the elements
    AstVar* const lsbVarp
        = newInternalVar(flp, "__Vdefault_" + std::to_string(++m_loopSeq), intT.dtp);
    modp->addStmtsp(lsbVarp);
    AstNodeStmt* bodysp = nullptr;
    addDefaults(modp, varp, *type.elemp, lsbVarp, 0, nullptr, bodysp);
    AstLoop* const loopp = new AstLoop{flp};
    AstNodeExpr* const testp
        = new AstLt{flp, new AstVarRef{flp, lsbVarp, VAccess::READ}, lsbAt(offset + type.width)};
    testp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    loopp->addStmtsp(new AstLoopTest{flp, loopp, testp});
    loopp->addStmtsp(bodysp);
    AstNodeExpr* const nextp = new AstAdd{flp, new AstVarRef{flp, lsbVarp, VAccess::READ},
                                          makeIntConst(flp, type.elemWidth)};
    nextp->dtypep(intT.dtp);
    loopp->addStmtsp(new AstAssign{flp, new AstVarRef{flp, lsbVarp, VAccess::WRITE}, nextp});
    add(new AstAssign{flp, new AstVarRef{flp, lsbVarp, VAccess::WRITE}, lsbAt(offset)});
    add(loopp);
}

AstVar* Lowering::newInternalVar(FileLine* flp, const std::string& name, AstNodeDType* dtp) {
    FileLine* const quietFlp = new FileLine{flp};
    quietFlp->modifyWarnOff(V3ErrorCode::UNDRIVEN, true);
    quietFlp->modifyWarnOff(V3ErrorCode::UNUSEDSIGNAL, true);
    return new AstVar{quietFlp, VVarType::VAR, name, dtp};
}

AstNodeStmt* Lowering::makeInitialAssign(AstVar* varp, const VType& type, const Expr& init) {
    FileLine* const flp = varp->fileline();
    AstNodeExpr* const rhsp = lowerExpr(init, &type);
    if (!rhsp) return nullptr;
    if (!valueConforms(type, init, "initial value")) {
        rhsp->deleteTree();
        return nullptr;
    }
    AstNodeExpr* const lhsp = new AstVarRef{flp, varp, VAccess::WRITE};
    AstNodeExpr* const valuep = resizeExpr(rhsp, type, flp);
    if (m_variables.count(varp)) return newVariableAssign(flp, lhsp, valuep);
    return new AstAssign{flp, lhsp, valuep};
}

void Lowering::emitInitialValue(AstNodeModule* modp, AstVar* varp, const VType& type,
                                const Expr* initp) {
    if (!initp) {
        m_defaultObjects.push_back({varp, type, nullptr});
    } else if (AstNodeStmt* const assignp = makeInitialAssign(varp, type, *initp)) {
        modp->addStmtsp(new AstInitialStatic{varp->fileline(), assignp});
    }
}

void Lowering::emitDefaultValues(AstNodeModule* modp) {
    // What a continuous assignment or an instance drives has its value once the model settles.
    // A default there would only be a second write, which keeps V3Dfg from splitting the
    // variable and so can bring up UNOPTFLAT. So does an initial value for the rest of the
    // variable, which is assigned continuously too unless something else writes the variable.
    std::unordered_map<const AstVar*, Drivers> drivers;
    for (const DefaultObject& object : m_defaultObjects) {
        if (object.initp || nonzeroDefaults(object.type) != NonzeroDefaults::NONE) {
            drivers[object.varp];
        }
    }
    const auto addContinuous = [&](AstNode* stmtp, AstVarRef* writep) {
        const auto it = drivers.find(writep->varp());
        if (it == drivers.end()) return;
        std::vector<bool>& bits = it->second.continuous;
        bits.resize(writep->varp()->width());
        int lsb = 0;
        int width = 0;
        // An index outside the bounds, which a later pass reports, names no bits
        if (!selectedBits(writep, lsb, width) || lsb < 0
            || lsb > static_cast<int>(bits.size()) - width) {
            it->second.other = true;
            return;
        }
        const auto beginIt = bits.begin() + lsb;
        // Every choice of a selected assignment writes the same bits
        if (std::find(beginIt, beginIt + width, false) == beginIt + width) return;
        // One that reads what it drives, as `x <= d when en else x`, holds the default
        const bool holds = stmtp->exists([&](AstVarRef* refp) {
            int readLsb = 0;
            int readWidth = 0;
            if (refp->varp() != writep->varp() || refp->access() != VAccess::READ) return false;
            selectedBits(refp, readLsb, readWidth);
            return readLsb < lsb + width && lsb < readLsb + readWidth;
        });
        if (holds) {
            it->second.other = true;
        } else {
            std::fill_n(beginIt, width, true);
        }
    };
    const auto addWrites = [&](AstNode* stmtp) {
        if (const AstCell* const cellp = VN_CAST(stmtp, Cell)) {
            for (AstPin* pinp = cellp->pinsp(); pinp; pinp = VN_AS(pinp->nextp(), Pin)) {
                if (!pinp->exprp()) continue;
                pinp->exprp()->foreach([&](AstVarRef* refp) {
                    if (refp->access() == VAccess::WRITE) addContinuous(pinp, refp);
                });
            }
            return;
        }
        const AstAlways* const alwaysp = VN_CAST(stmtp, Always);
        // An assignment under a condition, or one with a delay, leaves the default visible.
        // Only the case of a selected assignment is known to write in every choice.
        const bool called = m_concurrentCalls.count(stmtp);
        const bool continuous = alwaysp && alwaysp->keyword() == VAlwaysKwd::CONT_ASSIGN
                                && !stmtp->exists([called](const AstNode* nodep) {
                                       const AstNodeAssign* const assignp
                                           = VN_CAST(nodep, NodeAssign);
                                       return VN_IS(nodep, If) || (called && VN_IS(nodep, Case))
                                              || (assignp && assignp->timingControlp());
                                   });
        stmtp->foreach([&](AstVarRef* refp) {
            if (refp->access() != VAccess::WRITE) return;
            if (continuous) {
                addContinuous(stmtp, refp);
            } else {
                const auto it = drivers.find(refp->varp());
                if (it != drivers.end()) it->second.other = true;
            }
        });
    };
    for (AstNode* stmtp = modp->stmtsp(); stmtp; stmtp = stmtp->nextp()) addWrites(stmtp);
    for (AstNode* const runp : m_firstRuns) addWrites(runp);
    for (const DefaultObject& object : m_defaultObjects) {
        AstVar* const varp = object.varp;
        const auto it = drivers.find(varp);
        if (it == drivers.end()) continue;
        Drivers& driver = it->second;
        if (object.initp && driver.continuousOnly()) {
            object.initp->deleteTree();
            continue;
        }
        // V3Dfg takes the square of this in memory for the elements of a continuous assignment
        static constexpr int MAX_CONTINUOUS_WIDTH = 1 << 14;
        if (varp->width() > MAX_CONTINUOUS_WIDTH) driver.other = true;
        AstNodeStmt* stmtsp = object.initp;
        if (!stmtsp) addDefaults(modp, varp, object.type, nullptr, 0, &driver, stmtsp);
        if (!stmtsp) continue;
        if (driver.continuousOnly()) {
            modp->addStmtsp(
                new AstAlways{varp->fileline(), VAlwaysKwd::CONT_ASSIGN, nullptr, stmtsp});
        } else {
            // Ahead of the time-zero run of the processes, which may read it
            varp->addNextHere(new AstInitialStatic{varp->fileline(), stmtsp});
        }
    }
    m_defaultObjects.clear();
    m_concurrentCalls.clear();
}

AstNodeDType* Lowering::enumDType(FileLine* flp, const TypeDecl& decl, int width) {
    AstBasicDType* const basep = m_rootp->typeTablep()->findLogicBitDType(
        flp, VBasicDTypeKwd::LOGIC, width, width, VSigning::UNSIGNED);
    AstEnumItem* itemsp = nullptr;
    for (size_t i = 0; i < decl.literals.size(); ++i) {
        AstEnumItem* const itemp
            = new AstEnumItem{flp, decl.literals[i].second, nullptr,
                              new AstConst{flp, V3Number{flp, width, static_cast<uint32_t>(i)}}};
        itemsp = itemsp ? AstNode::addNext<AstEnumItem, AstEnumItem>(itemsp, itemp) : itemp;
    }
    // The constructor takes the basis type as a child (op1), which is only legal for
    // parser dtypes not yet in the type table. Give it a throw-away basis, then
    // reference the shared basic dtype and drop the child to reach the post-width shape.
    AstBasicDType* const basisp
        = new AstBasicDType{flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED, width, width};
    AstEnumDType* const enump = new AstEnumDType{flp, VFlagChildDType{}, basisp, itemsp};
    enump->refDTypep(basep);
    basisp->unlinkFrBack();
    VL_DO_DANGLING(basisp->deleteTree(), basisp);
    enump->dtypep(enump);
    for (AstEnumItem* const itemp : enump->itemspList()) itemp->dtypep(enump);
    m_rootp->typeTablep()->addTypesp(enump);
    return enump;
}

void Lowering::registerType(const TypeDecl& decl) {
    m_actualTypes.clear();
    FileLine* const flp = decl.flp;
    VType type;
    switch (decl.kind) {
    case TypeDecl::SUBTYPE:
        if (!resolveType(decl.base, type)) return;
        break;
    case TypeDecl::PHYSICAL:
        // Like the predefined `time', a physical value is a count of the step unit, so the
        // type is a plain 64-bit integer and only the literals carry the units
        type = timeType(flp);
        addPhysicalUnits(decl, *m_designp);
        break;
    case TypeDecl::ENUM: registerEnumType(flp, decl, type); break;
    case TypeDecl::ARRAY:
        if (!registerArrayType(decl, type)) return;
        break;
    case TypeDecl::RECORD:
        if (!registerRecordType(decl, type)) return;
        break;
    case TypeDecl::VIEW:
        if (!registerViewType(decl, type)) return;
        break;
    }
    if (decl.kind == TypeDecl::PHYSICAL) {
        type.typeName = m_unitName.empty() ? decl.name : m_unitName + "." + decl.name;
    } else if (decl.kind != TypeDecl::SUBTYPE && type.typeName.empty()) {
        type.typeName = m_unitName.empty() ? decl.name : m_unitName + "." + decl.name;
    }
    declareName(decl.name);  // The declaration hides a use-visible homograph
    m_types[decl.name] = type;
    m_ambiguousTypes.erase(decl.name);
}

//! A mode view takes its record's type; its leaves are the elements it lists, with those of
//! a nested view or array of views spliced in, so a view is flattened once where it is declared
bool Lowering::registerViewType(const TypeDecl& decl, VType& type) {
    FileLine* const flp = decl.flp;
    if (!resolveType(decl.base, type)) return false;
    if (type.kind != VType::RECORD || type.viewp) {
        flp->v3error("VHDL: view '" + decl.spelling + "' is not of a record type.");
        return false;
    }
    auto info = std::make_shared<ViewInfo>();
    std::set<std::string> listed;
    bool failed = false;
    for (const TypeDecl::Member& member : decl.members) {
        for (const auto& name : member.names) {
            const VField* const fieldp = findRecordField(type, name.first);
            if (!fieldp) {
                flp->v3error("VHDL: view '" + decl.spelling + "' names no element '" + name.second
                             + "' of its record.");
                failed = true;
                continue;
            }
            if (!listed.insert(name.first).second) {
                flp->v3error("VHDL: view '" + decl.spelling + "' lists element '" + name.second
                             + "' more than once.");
                failed = true;
                continue;
            }
            ViewInfo::Step step;
            step.name = name.first;
            if (!member.isView) {
                const VDirection dir = member.mode == PortMode::IN    ? VDirection::INPUT
                                       : member.mode == PortMode::OUT ? VDirection::OUTPUT
                                                                      : VDirection::INOUT;
                info->leaves.push_back(
                    ViewInfo::Leaf{{step}, dir, fieldp->offset, fieldp->width, fieldp->type->dtp});
                continue;
            }
            VType inner;
            if (!findViewByName(nullptr, member.type.mark, member.type.pkg, member.converse,
                                inner)) {
                flp->v3error("VHDL: '" + member.type.mark + "' is not an interface view.");
                failed = true;
                continue;
            }
            const VType& fieldType = *fieldp->type;
            const bool shaped = member.isArray ? fieldType.kind == VType::ARRAY && fieldType.elemp
                                                     && fieldType.elemp->typeName == inner.typeName
                                               : fieldType.typeName == inner.typeName;
            if (!shaped) {
                flp->v3error("VHDL: view '" + member.type.mark + "' does not fit element '"
                             + name.second + "' of view '" + decl.spelling + "'.");
                failed = true;
                continue;
            }
            // Each copy of the nested view sits at its own offset inside the element
            const int count = member.isArray ? fieldType.length() : 1;
            for (int pos = 0; pos < count; ++pos) {
                ViewInfo::Step indexStep;
                int base = fieldp->offset;
                if (member.isArray) {
                    const int index
                        = fieldType.ascending ? fieldType.left + pos : fieldType.left - pos;
                    indexStep.isIndex = true;
                    indexStep.index = index;
                    base += fieldType.indexOffset(index) * fieldType.elemWidth;
                }
                for (const ViewInfo::Leaf& leaf : inner.viewp->leaves) {
                    ViewInfo::Leaf copy = leaf;
                    copy.path.insert(copy.path.begin(), step);
                    if (member.isArray) copy.path.insert(copy.path.begin() + 1, indexStep);
                    copy.offset += base;
                    info->leaves.push_back(std::move(copy));
                }
            }
        }
    }
    if (failed) return false;
    for (const VField& field : type.fields.data()) {
        if (listed.count(field.name)) continue;
        flp->v3error("VHDL: view '" + decl.spelling + "' does not list element '" + field.name
                     + "'.");
        return false;
    }
    type.viewp = std::move(info);
    return true;
}

//! Register an enumeration's dtype and its literal positions
void Lowering::registerEnumType(FileLine* flp, const TypeDecl& decl, VType& type) {
    int width = 1;
    while ((1 << width) < static_cast<int>(decl.literals.size())) ++width;
    type.kind = VType::ENUM;
    type.width = width;
    type.left = 0;
    type.right = static_cast<int>(decl.literals.size()) - 1;
    type.ascending = true;
    type.dtp = enumDType(flp, decl, width);
    std::vector<std::string> literals;
    for (const auto& literal : decl.literals) literals.push_back(literal.first);
    type.literals.assign(std::move(literals));
    for (size_t i = 0; i < decl.literals.size(); ++i) {
        AstConst* const constp = new AstConst{flp, V3Number{flp, width, static_cast<uint32_t>(i)}};
        constp->dtypep(type.dtp);
        // The literal is this unit's own, so it publishes and hides a use-visible homograph
        declareName(decl.literals[i].first, true);
        const auto existing = m_enumConsts.find(decl.literals[i].first);
        if (existing != m_enumConsts.end() && existing->second->dtypep() != type.dtp) {
            m_ambiguousLiterals.insert(decl.literals[i].first);
        }
        m_enumConsts[decl.literals[i].first] = constp;
    }
}

//! Element type of an array declaration, including a vector or integer_vector base
bool Lowering::resolveArrayElement(const TypeDecl& decl, VType& elem) {
    FileLine* const flp = decl.flp;
    const std::string& baseMark = decl.base.mark;
    const bool unconstrainedVectorBase
        = (baseMark == "std_logic_vector" || baseMark == "std_ulogic_vector"
           || baseMark == "bit_vector" || baseMark == "unsigned" || baseMark == "signed"
           || baseMark == "u_unsigned" || baseMark == "u_signed")
          && !decl.base.hasRange && decl.base.constraintMark.empty();
    if (unconstrainedVectorBase) {
        // An array of an unconstrained vector; a use supplies the element's range
        elem.kind = VType::VECTOR;
        elem.kwd = baseMark == "bit_vector" ? VBasicDTypeKwd::BIT : VBasicDTypeKwd::LOGIC;
        elem.signing = vectorSigning(baseMark);
        elem.width = 0;
        elem.elemWidth = 1;
    } else if (baseMark == "integer_vector") {
        // An IEEE unconstrained array of integer: the constraint gives the element's bounds
        int64_t left = 0;
        int64_t right = 0;
        bool ascending = false;
        if (!decl.base.hasRange || !constraintBounds(decl.base, left, right, ascending)) {
            unsupportedError(flp, "non-static array range");
            return false;
        }
        VType intElem;
        predefinedIntegerType(flp, "integer", intElem);
        elem.kind = VType::ARRAY;
        elem.kwd = VBasicDTypeKwd::LOGIC;
        elem.signing = VSigning::UNSIGNED;
        elem.elemp = std::make_shared<VType>(intElem);
        elem.elemWidth = intElem.width;
        elem.left = static_cast<int>(left);
        elem.right = static_cast<int>(right);
        elem.ascending = ascending;
        elem.width
            = intElem.width * (std::abs(static_cast<int>(left) - static_cast<int>(right)) + 1);
        elem.dtp = findVectorWidth(flp, elem.kwd, elem.signing, elem.width);
    } else if (!resolveType(decl.base, elem)) {
        return false;
    }
    return true;
}

//! Register an array as a nested array of arrays, one level per index constraint
bool Lowering::registerArrayType(const TypeDecl& decl, VType& type) {
    FileLine* const flp = decl.flp;
    VType elem;
    if (!resolveArrayElement(decl, elem)) return false;
    if (!decl.index.hasRange) {
        // An index that is a type mark takes the mark's range: an enumeration's
        // positions (IEEE 1076-2008 5.2.2.1), or a discrete subtype's own bounds
        const auto indexIt = m_types.find(decl.index.mark);
        const bool enumIndex = indexIt != m_types.end() && indexIt->second.kind == VType::ENUM
                               && !indexIt->second.literals.empty();
        const bool intIndex = indexIt != m_types.end() && indexIt->second.kind == VType::INT;
        if (!enumIndex && !intIndex) {
            unsupportedError(flp, "array type without an index constraint");
            return false;
        }
    }
    type.kind = VType::ARRAY;
    type.signing = VSigning::NOSIGN;
    // Fold the index constraints (outermost first) into a nested array of arrays, so a
    // multi-dimensional array is a packed vector whose element is itself the inner array
    std::vector<const TypeSpec*> specs;
    specs.push_back(&decl.index);
    for (const TypeSpec& extra : decl.indexes) specs.push_back(&extra);
    std::vector<int64_t> lefts(specs.size());
    std::vector<int64_t> rights(specs.size());
    std::vector<char> ascends(specs.size());
    // The bounds of the index subtype itself, per level: an unconstrained array's
    // constant takes one element per aggregate element from the subtype's low bound
    std::vector<int64_t> indexLows(specs.size(), 0);
    for (size_t k = 0; k < specs.size(); ++k) {
        VType indexType;
        const auto markIt = m_types.find(specs[k]->mark);
        if (markIt != m_types.end() && markIt->second.kind == VType::INT) {
            indexLows[k] = markIt->second.intLow;
        } else if (markIt != m_types.end() && markIt->second.kind == VType::ENUM
                   && !markIt->second.literals.empty()) {
            indexLows[k] = 0;
        } else if (predefinedIntegerType(flp, specs[k]->mark, indexType)) {
            indexLows[k] = indexType.left;
        }
    }
    bool constrained = true;
    for (size_t k = 0; k < specs.size(); ++k) {
        if (!specs[k]->hasRange) {
            const auto markIt = m_types.find(specs[k]->mark);
            if (markIt != m_types.end() && markIt->second.kind == VType::INT) {
                // A discrete subtype as the index constraint: its own bounds
                lefts[k] = markIt->second.intLow;
                rights[k] = markIt->second.intHigh;
                ascends[k] = lefts[k] <= rights[k];
                continue;
            }
            // An enumeration index runs over the positions of its literals
            lefts[k] = 0;
            rights[k]
                = static_cast<int64_t>(m_types.find(specs[k]->mark)->second.literals.size()) - 1;
            ascends[k] = true;
            continue;
        }
        bool asc = false;
        if (!constraintBounds(*specs[k], lefts[k], rights[k], asc)) {
            constrained = false;  // Unconstrained: every use supplies the index constraint
            break;
        }
        ascends[k] = asc;
    }
    if (!constrained) {
        // Every level survives, so a use supplies one index constraint per level.
        // The index subtype's low bound is kept: an array constant that states no
        // constraint takes one element per aggregate element from it
        VType inner = elem;
        for (size_t k = specs.size(); k-- > 0;) {
            VType arr;
            arr.kind = VType::ARRAY;
            arr.elemp = std::make_shared<VType>(inner);
            arr.elemWidth = inner.width;
            arr.kwd = inner.kwd;
            arr.signing = VSigning::NOSIGN;
            arr.width = 0;
            arr.intLow = static_cast<int>(indexLows[k]);
            inner = arr;
        }
        inner.unconstrainedBase = true;
        type = inner;
        return true;
    }
    VType cur = elem;
    for (size_t k = specs.size(); k-- > 0;) {
        VType arr;
        arr.kind = VType::ARRAY;
        arr.elemp = std::make_shared<VType>(cur);
        arr.elemWidth = cur.width;
        arr.kwd = cur.kwd;
        arr.signing = VSigning::NOSIGN;
        arr.left = static_cast<int>(lefts[k]);
        arr.right = static_cast<int>(rights[k]);
        arr.ascending = ascends[k];
        arr.width = cur.width * arr.length();
        arr.dtp = findVectorWidth(flp, arr.kwd, VSigning::NOSIGN, arr.width);
        cur = arr;
    }
    type = cur;  // The outermost array type
    return true;
}

//! Register a record as MSB-first fields in a packed vector
bool Lowering::registerRecordType(const TypeDecl& decl, VType& type) {
    FileLine* const flp = decl.flp;
    int total = 0;
    VBasicDTypeKwd kwd = VBasicDTypeKwd::BIT;
    std::vector<VField> fields;
    for (const TypeDecl::Member& member : decl.members) {
        VType memberType;
        const std::string& mark = member.type.mark;
        const bool unconstrainedMember
            = (mark == "std_logic_vector" || mark == "std_ulogic_vector" || mark == "bit_vector"
               || mark == "unsigned" || mark == "signed" || mark == "u_unsigned"
               || mark == "u_signed")
              && !member.type.hasRange && member.type.constraintMark.empty();
        if (unconstrainedMember) {
            // An unconstrained element: its width comes from a subtype or port binding
            memberType.kind = VType::VECTOR;
            memberType.kwd = mark == "bit_vector" ? VBasicDTypeKwd::BIT : VBasicDTypeKwd::LOGIC;
            memberType.signing = vectorSigning(mark);
            memberType.width = 0;
        } else if (!resolveType(member.type, memberType)) {
            return false;
        }
        if (memberType.kwd == VBasicDTypeKwd::LOGIC) kwd = VBasicDTypeKwd::LOGIC;
        // `a, b : t` declares one record element per name, in order
        for (const auto& name : member.names) {
            VField field;
            field.name = name.first;
            field.width = memberType.width;
            field.type = std::make_shared<VType>(memberType);
            fields.push_back(std::move(field));
            total += memberType.width;
        }
    }
    // Declaration order is most significant first
    int offset = total;
    for (VField& field : fields) {
        offset -= field.width;
        field.offset = offset;
    }
    type.kind = VType::RECORD;
    type.width = total;
    type.kwd = kwd;
    type.signing = VSigning::NOSIGN;
    type.fields.assign(std::move(fields));
    // An unconstrained record (no fixed width) has no packed dtype until constrained
    type.dtp = total > 0 ? findVectorWidth(flp, kwd, VSigning::NOSIGN, total)
                         : findBasic(flp, kwd == VBasicDTypeKwd::BIT ? VBasicDTypeKwd::BIT
                                                                     : VBasicDTypeKwd::LOGIC);
    return true;
}

//! Whether an aggregate fills the rest of its elements with an `others` association
bool aggregateHasOthers(const Expr& expr) {
    for (const std::vector<ExprP>& choices : expr.choices) {
        for (const ExprP& choicep : choices) {
            if (choicep && choicep->kind == Expr::NAME && choicep->text == "others") return true;
        }
    }
    return false;
}

//! Whether `expr` names any of `names` anywhere in it
bool Lowering::exprNamesAny(const Expr& expr, const std::set<std::string>& names) {
    if (expr.kind == Expr::NAME && names.count(expr.text)) return true;
    if (expr.a && exprNamesAny(*expr.a, names)) return true;
    if (expr.b && exprNamesAny(*expr.b, names)) return true;
    for (const ExprP& argp : expr.args) {
        if (argp && exprNamesAny(*argp, names)) return true;
    }
    return false;
}

//! Whether one of the type's own or members' constraints names any of `names`
bool Lowering::typeDeclNamesAny(const TypeDecl& decl, const std::set<std::string>& names) {
    const auto specNames = [&names](const TypeSpec& spec) {
        if (spec.left && exprNamesAny(*spec.left, names)) return true;
        if (spec.right && exprNamesAny(*spec.right, names)) return true;
        for (const TypeSpec::MemberConstraint& member : spec.memberConstraints) {
            if (member.lo && exprNamesAny(*member.lo, names)) return true;
            if (member.hi && exprNamesAny(*member.hi, names)) return true;
        }
        return false;
    };
    std::vector<const TypeSpec*> specs;
    specs.push_back(&decl.base);
    specs.push_back(&decl.index);
    for (const TypeSpec& extra : decl.indexes) specs.push_back(&extra);
    for (const TypeDecl::Member& member : decl.members) specs.push_back(&member.type);
    for (const TypeSpec* const specp : specs) {
        if (specNames(*specp)) return true;
        for (const TypeSpec& nested : specp->indexConstraints) {
            if (specNames(nested)) return true;
        }
    }
    return false;
}

//! Whether one of the type's own or members' marks names any of `names`
bool Lowering::typeDeclMarksAny(const TypeDecl& decl, const std::set<std::string>& names) {
    const auto specMarks = [&names](const TypeSpec& spec) {
        if (names.count(spec.mark) || names.count(spec.constraintMark)) return true;
        for (const TypeSpec& nested : spec.indexConstraints) {
            if (names.count(nested.mark) || names.count(nested.constraintMark)) return true;
        }
        return false;
    };
    std::vector<const TypeSpec*> specs;
    specs.push_back(&decl.base);
    specs.push_back(&decl.index);
    for (const TypeSpec& extra : decl.indexes) specs.push_back(&extra);
    for (const TypeDecl::Member& member : decl.members) specs.push_back(&member.type);
    for (const TypeSpec* const specp : specs) {
        if (specMarks(*specp)) return true;
    }
    return false;
}

//! Whether an expression reads the range of a name that is not in scope yet. A type in a
//! declarative part is registered before that part's objects exist, so
//! `array (...) of std_logic_vector(sig'range)` has to wait for `sig`
bool Lowering::exprNeedsLaterObject(const Expr& expr) const {
    if (expr.kind == Expr::ATTR && expr.a && expr.a->kind == Expr::NAME
        && (expr.text == "range" || expr.text == "reverse_range" || expr.text == "low"
            || expr.text == "high" || expr.text == "left" || expr.text == "right"
            || expr.text == "length" || expr.text == "ascending")) {
        const std::string& name = expr.a->text;
        const bool known = activeEnv().count(name) || m_scope.count(name) || m_consts.count(name)
                           || m_preConsts.count(name) || m_constValues.count(name)
                           || m_constTypes.count(name) || m_enumConsts.count(name)
                           || m_types.count(name) || isPredefinedIntegerMark(name)
                           || name == "boolean" || name == "bit" || name == "character"
                           || name == "std_logic" || name == "std_ulogic";
        if (!known) return true;
    }
    if (expr.a && exprNeedsLaterObject(*expr.a)) return true;
    if (expr.b && exprNeedsLaterObject(*expr.b)) return true;
    if (expr.c && exprNeedsLaterObject(*expr.c)) return true;
    for (const ExprP& argp : expr.args) {
        if (argp && exprNeedsLaterObject(*argp)) return true;
    }
    return false;
}

bool Lowering::typeDeclNeedsLaterObject(const TypeDecl& decl) const {
    const auto specNeeds = [this](const TypeSpec& spec) {
        // `object'subtype` and `object'element` read an object declared after the types
        if (!spec.objectName.empty() && !m_scope.count(spec.objectName)
            && !m_types.count(spec.objectName)) {
            return true;
        }
        if (spec.left && exprNeedsLaterObject(*spec.left)) return true;
        if (spec.right && exprNeedsLaterObject(*spec.right)) return true;
        for (const TypeSpec::MemberConstraint& member : spec.memberConstraints) {
            if (member.lo && exprNeedsLaterObject(*member.lo)) return true;
            if (member.hi && exprNeedsLaterObject(*member.hi)) return true;
        }
        return false;
    };
    std::vector<const TypeSpec*> specs;
    specs.push_back(&decl.base);
    specs.push_back(&decl.index);
    for (const TypeSpec& extra : decl.indexes) specs.push_back(&extra);
    for (const TypeDecl::Member& member : decl.members) specs.push_back(&member.type);
    for (const TypeSpec* const specp : specs) {
        if (specNeeds(*specp)) return true;
        for (const TypeSpec& nested : specp->indexConstraints) {
            if (specNeeds(nested)) return true;
        }
    }
    return false;
}

void Lowering::registerTypes(const std::vector<TypeDecl>& types, const std::vector<Decl>& decls) {
    ++m_deferSeq;  // A part inlined while this one is emitted defers types of its own
    std::set<std::string> deferredNames;
    for (const TypeDecl& typeDecl : types) {
        // The pre-scan published the constants of the part it could fold; a constraint
        // naming one of the rest has to wait for the value the emitter computes for it
        std::set<std::string> unpublished;
        for (const Decl& decl : decls) {
            if (decl.kind != Decl::CONSTANT || decl.flp->lineno() > typeDecl.flp->lineno())
                continue;
            for (const auto& name : decl.names) {
                if (m_consts.count(name.first) || m_preConsts.count(name.first)
                    || m_constValues.count(name.first))
                    continue;
                unpublished.insert(name.first);
            }
        }
        // A type naming a type this part already deferred cannot be resolved either: the
        // deferred one is registered only once the part's constants have values
        if ((!unpublished.empty() && typeDeclNamesAny(typeDecl, unpublished))
            || (!deferredNames.empty() && typeDeclMarksAny(typeDecl, deferredNames))
            || typeDeclNeedsLaterObject(typeDecl)) {
            m_deferredTypes[typeDecl.name] = DeferredType{&typeDecl, m_deferSeq};
            deferredNames.insert(typeDecl.name);
            continue;
        }
        registerType(typeDecl);
    }
}

void Lowering::registerReadyDeferredTypes(const std::vector<Decl>& decls) {
    bool progress = true;
    while (progress) {
        progress = false;
        for (auto it = m_deferredTypes.begin(); it != m_deferredTypes.end(); ++it) {
            if (it->second.seq != m_deferSeq) continue;
            const TypeDecl& typeDecl = *it->second.declp;
            std::set<std::string> unpublished;
            for (const Decl& decl : decls) {
                if (decl.kind != Decl::CONSTANT || decl.flp->lineno() > typeDecl.flp->lineno())
                    continue;
                for (const auto& name : decl.names) {
                    if (m_consts.count(name.first) || m_preConsts.count(name.first)
                        || m_constValues.count(name.first))
                        continue;
                    unpublished.insert(name.first);
                }
            }
            std::set<std::string> otherDeferred;
            for (const auto& other : m_deferredTypes) {
                if (other.first != typeDecl.name) otherDeferred.insert(other.first);
            }
            if ((!unpublished.empty() && typeDeclNamesAny(typeDecl, unpublished))
                || typeDeclMarksAny(typeDecl, otherDeferred)
                || typeDeclNeedsLaterObject(typeDecl)) {
                continue;
            }
            const TypeDecl* const declp = it->second.declp;
            m_deferredTypes.erase(it);
            registerType(*declp);
            progress = true;
            break;
        }
    }
}

void Lowering::finishDeferredTypes() {
    for (auto it = m_deferredTypes.begin(); it != m_deferredTypes.end();) {
        if (it->second.seq != m_deferSeq) {
            ++it;
            continue;
        }
        const TypeDecl* const declp = it->second.declp;
        it = m_deferredTypes.erase(it);
        registerType(*declp);
    }
    --m_deferSeq;
}

//! Bounds of an index constraint; a discrete range attribute such as `sig'range`
//! contributes the bounds and direction of its prefix
//! Bounds of a loop range written as an integer or enumeration type mark, `mid` or
//! `mid'range`; an enumeration is counted by literal position. False for anything else.
bool Lowering::discreteTypeRange(const Expr& range, int64_t& left, int64_t& right, bool& up) {
    const bool attr
        = range.kind == Expr::ATTR && (range.text == "range" || range.text == "reverse_range");
    const Expr* const namep = attr ? range.a.get() : &range;
    if (!namep || namep->kind != Expr::NAME) return false;
    // A declared object of that name hides the type mark
    if (activeEnv().count(namep->text) || m_scope.count(namep->text)
        || m_constTypes.count(namep->text)) {
        return false;
    }
    const auto typeIt = m_types.find(namep->text);
    if (typeIt == m_types.end()) return false;
    const VType& type = typeIt->second;
    if (type.kind == VType::INT) {
        left = type.intLow;
        right = type.intHigh;
        up = left <= right;
    } else if (type.kind == VType::ENUM) {
        left = type.left;
        right = type.right;
        up = true;
    } else {
        return false;
    }
    if (attr && range.text == "reverse_range") {
        std::swap(left, right);
        up = !up;
    }
    return true;
}

//! Fill `out` with the enumeration type a for loop's parameter takes, false for an integer
//! parameter. The range is a type mark or its 'range, or its first bound is a literal.
bool Lowering::loopEnumType(const Stmt& loop, VType& out) const {
    const Expr* const bound = loop.b.get();
    if (!bound) return false;
    const Expr* const namep = !loop.c && bound->kind == Expr::ATTR ? bound->a.get() : bound;
    if (!namep || namep->kind != Expr::NAME) return false;
    if (!loop.c) {
        const auto typep = m_types.find(namep->text);
        if (!typep || typep->second.kind != VType::ENUM) return false;
        out = typep->second;
        return true;
    }
    if (m_ambiguousLiterals.count(namep->text)) return false;
    VType enumType;
    bool found = false;
    m_types.forEach([&](const auto& entry) {
        if (found || entry.second.kind != VType::ENUM) return;
        if (!entry.second.declares(namep->text)) return;
        enumType = entry.second;
        found = true;
    });
    if (found) out = enumType;
    return found;
}

bool Lowering::constraintBounds(const TypeSpec& spec, int64_t& left, int64_t& right,
                                bool& ascending) {
    if (spec.right) {
        if (!staticIndexesFold(spec.left, spec.right, left, right)) return false;
        ascending = spec.ascending;
        return true;
    }
    if (!spec.left || spec.left->kind != Expr::ATTR
        || (spec.left->text != "range" && spec.left->text != "reverse_range") || !spec.left->a) {
        return false;
    }
    VType prefix;
    if (!typeOfDesignator(*spec.left->a, prefix) && !typeOfCall(*spec.left->a, prefix)) {
        // A range attribute's prefix may be a type mark rather than an object, which only a
        // plain name can name
        const auto typeIt
            = spec.left->a->kind == Expr::NAME ? m_types.find(spec.left->a->text) : m_types.end();
        if (typeIt == m_types.end()) return false;
        prefix = typeIt->second;
    }
    const VType* const levelp = indexRangeLevel(*spec.left, prefix);
    if (!levelp) return false;
    left = levelp->left;
    right = levelp->right;
    ascending = levelp->ascending;
    if (spec.left->text == "reverse_range") {
        // The same bounds in the opposite direction
        left = levelp->right;
        right = levelp->left;
        ascending = !levelp->ascending;
    }
    return true;
}

//! Deep-copy the array element chain so a use-site constraint does not mutate the shared type
VType cloneArrayChain(const VType& type) {
    VType copy = type;
    if (type.kind == VType::ARRAY && type.elemp) {
        copy.elemp = std::make_shared<VType>(cloneArrayChain(*type.elemp));
    }
    return copy;
}

bool Lowering::applyIndexConstraints(const TypeSpec& spec, VType& out) {
    FileLine* const flp = spec.flp;
    out = cloneArrayChain(out);  // The instance owns its levels
    // Descend one array level per index constraint; the innermost element may be a vector
    std::vector<const TypeSpec*> constraints;
    std::vector<VType*> levels;
    VType* levelp = &out;
    constraints.push_back(&spec);
    levels.push_back(levelp);
    for (const TypeSpec& extra : spec.indexConstraints) {
        // A record constraint applies to the element this level holds, like a range does
        if (levelp->kind != VType::ARRAY || !levelp->elemp) {
            unsupportedError(flp, "too many index constraints for the array type");
            return false;
        }
        levelp = levelp->elemp.get();
        constraints.push_back(&extra);
        levels.push_back(levelp);
    }
    // Apply the innermost constraint first, so each outer level sees its element's width
    for (size_t k = constraints.size(); k-- > 0;) {
        VType& level = *levels[k];
        if (!constraints[k]->memberConstraints.empty()) {
            // A record constraint on this level: `t(open)(f(r), g(r))`
            if (!applyMemberConstraints(*constraints[k], level)) return false;
            continue;
        }
        if (level.kind == VType::ARRAY && level.elemp) level.elemWidth = level.elemp->width;
        if (!level.isVector()) {
            unsupportedError(flp, "index constraint on a non-array subtype element");
            return false;
        }
        if (!applyRange(*constraints[k], level)) return false;
    }
    return true;
}

bool Lowering::arrayWidthFits(FileLine* flp, const VType& type) {
    if (static_cast<int64_t>(type.elemWidth) * type.length() <= MAX_TYPE_WIDTH) return true;
    unsupportedError(flp, "array of more than " + std::to_string(MAX_TYPE_WIDTH) + " bits");
    return false;
}

bool Lowering::applyRange(const TypeSpec& spec, VType& type) {
    FileLine* const flp = spec.flp;
    if (spec.hasRange) {
        int64_t left = 0;
        int64_t right = 0;
        bool ascending = false;
        if (!constraintBounds(spec, left, right, ascending)) {
            unsupportedError(flp, "non-static range constraint");
            return false;
        }
        type.left = static_cast<int>(left);
        type.right = static_cast<int>(right);
        type.ascending = ascending;
        if (type.kind == VType::INT || type.kind == VType::ENUM) {
            type.leftValue = static_cast<double>(left);
        }
        if (type.kind == VType::INT) {
            type.intLow = static_cast<int>(std::min(left, right));
            type.intHigh = static_cast<int>(std::max(left, right));
            return true;
        }
        if (type.kind == VType::ENUM) return true;  // The bounds are literal positions
        if (type.isVector()) {
            if (!arrayWidthFits(flp, type)) return false;
            type.width = type.elemWidth * type.length();
            type.dtp = type.kind == VType::ARRAY || originOf(left) >= 0
                           ? findVectorWidth(flp, type.kwd, type.signing, type.width)
                           : findVector(flp, type.kwd, type.signing, type.left, type.right,
                                        type.ascending);
        } else {
            unsupportedError(flp, "range constraint on a type that is not an array");
            return false;
        }
        return true;
    }
    if (!spec.constraintMark.empty()) {
        const auto it = m_types.find(spec.constraintMark);
        if (it == m_types.end()) {
            flp->v3error("VHDL: unknown subtype '" + spec.constraintMark + "'.");
            return false;
        }
        // The subtype's range constrains this type whatever the subtype itself is: an
        // integer subtype gives an array's index range, as `unsigned(Addr_c)` uses it
        type.left = it->second.left;
        type.right = it->second.right;
        type.ascending = it->second.ascending;
        if (type.kind == VType::INT) {
            type.intLow = it->second.intLow;
            type.intHigh = it->second.intHigh;
            type.leftValue = it->second.leftValue;
        } else if (type.isVector()) {
            if (!arrayWidthFits(flp, type)) return false;
            type.width = type.elemWidth * type.length();
            type.dtp = type.kind == VType::ARRAY
                           ? findVectorWidth(flp, type.kwd, type.signing, type.width)
                           : findVector(flp, type.kwd, type.signing, type.left, type.right,
                                        type.ascending);
        }
        return true;
    }
    return true;
}

//! Constrain one record element to a fixed vector range, keeping its element keyword/signing
void Lowering::setRecordField(FileLine* flp, VField& field, int left, int right, bool ascending) {
    // A member whose element is wider than one bit (a string) keeps that width, so the
    // member's packed size is its element count times the element width
    const int elemWidth = field.type && field.type->elemWidth > 0 ? field.type->elemWidth : 1;
    const int elements = std::abs(left - right) + 1;
    VType constrained;
    constrained.kind = elemWidth > 1 ? VType::ARRAY : VType::VECTOR;
    constrained.kwd = VBasicDTypeKwd::LOGIC;
    constrained.signing = VSigning::UNSIGNED;
    if (field.type) {
        constrained.kwd = field.type->kwd;
        constrained.signing = field.type->signing;
        if (elemWidth > 1) constrained.elemp = field.type->elemp;
        constrained.typeName = field.type->typeName;
    }
    constrained.elemWidth = elemWidth;
    constrained.left = left;
    constrained.right = right;
    constrained.ascending = ascending;
    constrained.width = elements * elemWidth;
    constrained.dtp
        = findVectorWidth(flp, constrained.kwd, constrained.signing, constrained.width);
    field.type = std::make_shared<VType>(constrained);
    field.width = constrained.width;
}

//! Recompute a record's total width, MSB-first element offsets and packed dtype
void Lowering::finalizeRecordFields(FileLine* flp, VType& rec) {
    std::vector<VField>& fields = rec.fields.mutate();
    int total = 0;
    for (const VField& f : fields) total += f.width;
    int offset = total;
    for (VField& f : fields) {
        offset -= f.width;
        f.offset = offset;
    }
    rec.width = total;
    if (total > 0) rec.dtp = findVectorWidth(flp, rec.kwd, VSigning::UNSIGNED, total);
}

std::vector<TypeSpec::MemberConstraint>
Lowering::copyMemberConstraints(const std::vector<TypeSpec::MemberConstraint>& members) {
    std::vector<TypeSpec::MemberConstraint> out;
    for (const TypeSpec::MemberConstraint& member : members) {
        TypeSpec::MemberConstraint copy;
        copy.name = member.name;
        copy.ascending = member.ascending;
        copy.open = member.open;
        if (member.lo) copy.lo = cloneExpr(*member.lo);
        if (member.hi) copy.hi = cloneExpr(*member.hi);
        if (member.range) copy.range = cloneExpr(*member.range);
        for (const TypeSpec& element : member.elementConstraints) {
            copy.elementConstraints.push_back(copySpec(element));
        }
        copy.nested = copyMemberConstraints(member.nested);
        out.push_back(std::move(copy));
    }
    return out;
}

//! A copy of a subtype indication: its bound expressions are owned, so they are cloned
TypeSpec Lowering::copySpec(const TypeSpec& spec) {
    TypeSpec out;
    out.mark = spec.mark;
    out.pkg = spec.pkg;
    out.resolution = spec.resolution;
    out.objectName = spec.objectName;
    out.elementMark = spec.elementMark;
    out.flp = spec.flp;
    out.hasRange = spec.hasRange;
    out.ascending = spec.ascending;
    out.constraintMark = spec.constraintMark;
    if (spec.left) out.left = cloneExpr(*spec.left);
    if (spec.right) out.right = cloneExpr(*spec.right);
    out.memberConstraints = copyMemberConstraints(spec.memberConstraints);
    for (const TypeSpec& nested : spec.indexConstraints) {
        out.indexConstraints.push_back(copySpec(nested));
    }
    return out;
}

//! Text of a packed string constant: one 8-bit character per element, first character
//! in the most significant bits, as `makeStringConst` packs them
std::string stringTextOfConst(AstConst* constp) {
    const int width = constp->width();
    if (width <= 0 || width % 8 != 0) return std::string{};
    const int length = width / 8;
    std::string text;
    for (int i = 0; i < length; ++i) {
        unsigned code = 0;
        const int base = (length - 1 - i) * 8;
        for (int bit = 0; bit < 8; ++bit) {
            if (constp->num().bitIs1(base + bit)) code |= 1u << bit;
        }
        text.push_back(static_cast<char>(code));
    }
    return text;
}

//! A record type whose members are unconstrained takes their bounds from the constant's
//! aggregate, as an array takes its bounds from its initial value (IEEE 1076-2008 6.4.2.1)
void Lowering::completeRecordType(TypeSpec& spec, const Expr& init) {
    VType rec;
    if (init.kind != Expr::AGG_NAMED || !resolveType(spec, rec) || rec.kind != VType::RECORD) {
        return;
    }
    for (std::size_t i = 0; i < init.args.size() && i < init.choices.size(); ++i) {
        const std::vector<ExprP>& choices = init.choices[i];
        if (choices.size() != 1 || !choices[0] || choices[0]->kind != Expr::NAME) continue;
        const std::string& fieldName = choices[0]->text;
        const VField* fieldp = nullptr;
        for (const VField& candidate : rec.fields.data()) {
            if (candidate.name == fieldName) fieldp = &candidate;
        }
        if (!fieldp || !fieldp->type || fieldp->type->width != 0) continue;
        const Expr& value = *init.args[i];
        int elements = 0;
        int left = 0;
        int right = 0;
        bool ascending = false;
        if (value.kind == Expr::BITS_LIT) {
            // A bit-string literal spells one character per element, whether the member's
            // elements are bits or characters
            elements = static_cast<int>(value.bits.size());
            left = elements - 1;
            right = 0;
        } else if (value.kind == Expr::STRING_LIT) {
            elements = static_cast<int>(value.spelling.size());
            left = elements - 1;
            right = 0;
        } else {
            // An expression of the member's type gives its own bounds
            VType valueType;
            if (!actualType(value, valueType) || !valueType.isVector()) continue;
            elements = valueType.length();
            left = valueType.left;
            right = valueType.right;
            ascending = valueType.ascending;
        }
        if (elements <= 0) continue;
        TypeSpec::MemberConstraint member;
        member.name = fieldName;
        member.ascending = ascending;
        member.lo = std::make_unique<Expr>(Expr::INT_LIT);
        member.lo->flp = init.flp;
        member.lo->intValue = left;
        member.hi = std::make_unique<Expr>(Expr::INT_LIT);
        member.hi->flp = init.flp;
        member.hi->intValue = right;
        spec.memberConstraints.push_back(std::move(member));
    }
}

bool Lowering::applyMemberConstraints(const TypeSpec& spec, VType& out) {
    FileLine* const flp = spec.flp;
    if (out.kind != VType::RECORD) {
        unsupportedError(flp, "constraint on a type that is not a record");
        return false;
    }
    std::vector<VField>& outFields = out.fields.mutate();
    for (const TypeSpec::MemberConstraint& member : spec.memberConstraints) {
        VField* fieldp = nullptr;
        for (VField& f : outFields) {
            if (f.name == member.name) fieldp = &f;
        }
        if (!fieldp) {
            flp->v3error("VHDL: record '" + spec.mark + "' has no element '" + member.name + "'.");
            return false;
        }
        if (fieldp->type && fieldp->type->kind == VType::RECORD) {
            if (member.nested.empty()) {
                unsupportedError(flp, "range constraint on a record element");
                return false;
            }
            TypeSpec inner;
            inner.flp = flp;
            inner.mark = member.name;
            inner.memberConstraints = copyMemberConstraints(member.nested);
            VType innerType = *fieldp->type;
            if (!applyMemberConstraints(inner, innerType)) return false;
            fieldp->width = innerType.width;
            fieldp->type = std::make_shared<VType>(innerType);
            continue;
        }
        if (!member.nested.empty()) {
            unsupportedError(flp, "record constraint on an element that is not a record");
            return false;
        }
        int64_t lo = 0;
        int64_t hi = 0;
        bool ascending = member.ascending;
        if (member.open) {
            // Only the elements are constrained; the member's own range comes from its use
            if (!member.elementConstraints.empty()) {
                TypeSpec chain;
                chain.flp = flp;
                for (const TypeSpec& element : member.elementConstraints) {
                    chain.indexConstraints.push_back(copySpec(element));
                }
                VType memberType = *fieldp->type;
                if (!applyIndexConstraints(chain, memberType)) return false;
                fieldp->type = std::make_shared<VType>(memberType);
                fieldp->width = memberType.width;
            }
            continue;
        }
        if (member.range) {
            // The member takes its range from another object: `rec_t(f(sig'range))`
            TypeSpec range;
            range.flp = member.range->flp;
            range.left = cloneExpr(*member.range);
            range.hasRange = true;
            if (!constraintBounds(range, lo, hi, ascending)) {
                unsupportedError(flp, "non-static record element constraint");
                return false;
            }
        } else if (!staticIntFold(member.lo, lo) || !staticIntFold(member.hi, hi)) {
            unsupportedError(flp, "non-static record element constraint");
            return false;
        }
        if (!member.elementConstraints.empty()) {
            // The elements are constrained first, so the member's width counts them
            TypeSpec chain;
            chain.flp = flp;
            for (const TypeSpec& element : member.elementConstraints) {
                chain.indexConstraints.push_back(copySpec(element));
            }
            VType memberType = *fieldp->type;
            if (!applyIndexConstraints(chain, memberType)) return false;
            fieldp->type = std::make_shared<VType>(memberType);
        }
        setRecordField(flp, *fieldp, static_cast<int>(lo), static_cast<int>(hi), ascending);
    }
    finalizeRecordFields(flp, out);
    return true;
}

//! A mode view names no subtype, so it cannot declare an object
bool Lowering::notATypeView(FileLine* flp, const std::string& mark) {
    flp->v3error("VHDL: view '" + mark + "' is not a type.");
    return false;
}

bool Lowering::resolveType(const TypeSpec& spec, VType& out) {
    FileLine* const flp = spec.flp;
    if (!flp) return false;
    // std_logic is the one resolved subtype the model knows: `resolved std_ulogic`
    if (!spec.resolution.empty()
        && !(spec.resolution == "resolved" && spec.mark.compare(0, 9, "std_ulogi") == 0)) {
        unsupportedError(flp, "resolution function '" + spec.resolution + "'");
        return false;
    }
    if (!spec.objectName.empty()) {  // `name'subtype` or `name'element`
        // `name'element` names the element of an array, which the name may denote either
        // as a type or as an object
        if (spec.elementMark) {
            VType base;
            const auto typeIt = m_types.find(spec.objectName);
            if (typeIt != m_types.end()) {
                base = typeIt->second;
            } else {
                Expr prefix{Expr::NAME};
                prefix.flp = flp;
                prefix.text = spec.objectName;
                prefix.spelling = spec.objectName;
                if (!typeOfDesignator(prefix, base)) return false;
            }
            if (!base.isVector() || !base.elemp) {
                unsupportedError(flp, "'element of a type that is not an array");
                return false;
            }
            out = *base.elemp;
            return true;
        }
        Expr prefix{Expr::NAME};
        prefix.flp = flp;
        prefix.text = spec.objectName;
        prefix.spelling = spec.objectName;
        return typeOfDesignator(prefix, out);
    }
    const std::string& mark = spec.mark;
    if (!spec.pkg.empty() && m_packagesp) {
        // A qualified mark names one package's type even when another imported package
        // declares the same name
        const auto pkgIt = m_packagesp->packages.find(spec.pkg);
        if (pkgIt != m_packagesp->packages.end()) {
            const auto typeIt = pkgIt->second.types.find(mark);
            if (typeIt != pkgIt->second.types.end()) {
                if (typeIt->second.viewp) return notATypeView(flp, mark);
                out = typeIt->second;
                if (out.typeName.empty()) out.typeName = spec.pkg + "." + mark;
                if (!spec.memberConstraints.empty() && !applyMemberConstraints(spec, out)) {
                    return false;
                }
                if (!spec.indexConstraints.empty()) return applyIndexConstraints(spec, out);
                return applyRange(spec, out);
            }
        }
    }
    if (m_ambiguousTypes.count(mark)) {
        flp->v3error("VHDL: type name '" + mark + "' is ambiguous between imported packages.");
        return false;
    }
    auto declared = m_types.find(mark);
    if (declared == m_types.end() && m_inlineFrames.empty()) {
        // The part deferred this type because its constraint named a constant with no value
        // yet; at a use outside an inlining the part's items are all visible
        const auto deferred = m_deferredTypes.find(mark);
        if (deferred != m_deferredTypes.end() && deferred->second.seq == m_deferSeq) {
            const TypeDecl* const declp = deferred->second.declp;
            m_deferredTypes.erase(deferred);
            registerType(*declp);
            declared = m_types.find(mark);
        }
    }
    if (declared == m_types.end() && !spec.pkg.empty()) {
        // A qualified reference such as `work.defs.rec` may name a package the unit
        // never imported with a `use` clause; import it so the mark resolves
        importPackage(spec.pkg);
        declared = m_types.find(mark);
    }
    if (declared != m_types.end()) {
        if (declared->second.viewp) return notATypeView(flp, mark);
        out = declared->second;
        if (out.typeName.empty()) out.typeName = mark;
        if (!spec.memberConstraints.empty() && !applyMemberConstraints(spec, out)) return false;
        if (!spec.indexConstraints.empty()) return applyIndexConstraints(spec, out);
        return applyRange(spec, out);
    }
    return resolveTypePredefined(spec, mark, out);
}

bool Lowering::checkStdTypeVisible(const TypeSpec& spec) {
    // A mark the name of an object supersedes resolves through that object, so only a
    // written type mark is checked here
    if (spec.mark.empty()) return true;
    return checkStdTypeVisible(spec, spec.mark);
}

bool Lowering::checkStdTypeVisible(const TypeSpec& spec, const std::string& mark) {
    // The packages that declare each type of the IEEE libraries; the types of package
    // STANDARD are always visible
    static const std::map<std::string, std::vector<std::string>> declaredBy
        = {{"std_logic", {"std_logic_1164"}},
           {"std_ulogic", {"std_logic_1164"}},
           {"std_logic_vector", {"std_logic_1164"}},
           {"std_ulogic_vector", {"std_logic_1164"}},
           {"unsigned", {"numeric_std", "numeric_bit", "std_logic_arith"}},
           {"signed", {"numeric_std", "numeric_bit", "std_logic_arith"}},
           {"u_unsigned", {"numeric_std", "numeric_bit", "std_logic_arith"}},
           {"u_signed", {"numeric_std", "numeric_bit", "std_logic_arith"}},
           {"sfixed", {"fixed_pkg", "fixed_generic_pkg"}},
           {"ufixed", {"fixed_pkg", "fixed_generic_pkg"}},
           {"u_sfixed", {"fixed_pkg", "fixed_generic_pkg"}},
           {"u_ufixed", {"fixed_pkg", "fixed_generic_pkg"}}};
    const auto declared = declaredBy.find(mark);
    if (declared == declaredBy.end()) return true;
    for (const std::string& pkg : declared->second) {
        if (spec.pkg == pkg || m_stdUses.count(pkg) || m_stdUses.count(pkg + "." + mark)) {
            return true;
        }
    }
    spec.flp->v3error("VHDL: type '" + mark + "' is not visible; a use clause for package '"
                      + declared->second.front() + "' is required in this design unit"
                      + " (IEEE 1076-2008 12.4).");
    return false;
}

bool Lowering::resolveTypePredefined(const TypeSpec& spec, const std::string& mark, VType& out) {
    FileLine* const flp = spec.flp;
    if (!checkStdTypeVisible(spec, mark)) return false;
    if (mark == "u_unsigned" || mark == "u_signed") {
        // An unconstrained numeric_std vector type; the use site supplies the index range
        if (!spec.hasRange && spec.constraintMark.empty()) {
            unsupportedError(flp, "unconstrained array type mark without an index constraint");
            return false;
        }
        out = vectorType(flp, VBasicDTypeKwd::LOGIC,
                         mark == "u_signed" ? VSigning::SIGNED : VSigning::UNSIGNED, 1);
        out.typeName = mark == "u_signed" ? "signed" : "unsigned";
        return applyRange(spec, out);
    }
    if (mark == "character") {
        out = vectorType(flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED, 8);
        out.typeName = "character";
        if (spec.left && spec.left->kind == Expr::CHAR_LIT) {
            out.leftValue = static_cast<unsigned char>(spec.left->charValue);
        }
        return true;
    }
    if (mark == "string") {
        // A string is an array of 8-bit character; a use supplies the index range,
        // which `applyRange` turns into an 8-bit-per-element packed vector
        out.kind = VType::ARRAY;
        out.elemp = std::make_shared<VType>(
            vectorType(flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED, 8));
        out.elemp->typeName = "character";
        out.elemWidth = 8;
        out.kwd = VBasicDTypeKwd::LOGIC;
        out.signing = VSigning::UNSIGNED;
        out.width = 0;
        out.left = 0;
        out.right = 0;
        out.typeName = "string";
        if (spec.hasRange || !spec.constraintMark.empty()) return applyRange(spec, out);
        return true;
    }
    if (mark == "std_logic" || mark == "std_ulogic" || mark == "bit" || mark == "boolean") {
        if (spec.hasRange) {
            flp->v3error("VHDL: range constraint on scalar type '" + mark + "'.");
            return false;
        }
        out.kind = mark == "bit" ? VType::BIT : VType::LOGIC;
        out.dtp = findBasic(flp, mark == "bit" ? VBasicDTypeKwd::BIT : VBasicDTypeKwd::LOGIC);
        out.typeName = mark == "bit" ? "bit" : (mark == "boolean" ? "boolean" : mark);
        return true;
    }
    if (mark == "integer" || mark == "natural" || mark == "positive") {
        VType bounds;
        predefinedIntegerType(flp, mark, bounds);
        out = intType(flp);
        out.leftValue = bounds.leftValue;
        out.intLow = mark == "positive" ? 1 : 0;
        out.intHigh = mark == "integer" ? 0x7fffffff : 0x7fffffff;
        return applyRange(spec, out);
    }
    if (mark == "time") {
        out = timeType(flp);
        return true;
    }
    if (mark == "real") {
        // A double: a real constant folds at elaboration, and a real variable or signal is
        // a double in the model. Its width is that of the double, so a resize is a no-op.
        out = VType{};
        out.kind = VType::REAL;
        out.dtp = findBasic(flp, VBasicDTypeKwd::DOUBLE);
        out.width = 64;
        out.kwd = VBasicDTypeKwd::DOUBLE;
        out.typeName = "real";
        out.leftValue = std::numeric_limits<double>::lowest();
        // Only the left bound is kept; the range is not checked
        if (spec.left && !evalReal(*spec.left, out.leftValue)) out.leftValue = 0;
        return true;
    }
    if (mark == "text" || mark == "line") {
        // A textio type has no width. A line is a run-time string and a file the integer
        // descriptor of an open file
        out = VType{};
        out.kind = mark == "line" ? VType::LINE : VType::FILE;
        out.dtp = findBasic(flp, mark == "line" ? VBasicDTypeKwd::STRING : VBasicDTypeKwd::INT);
        out.typeName = mark;
        return true;
    }
    // The predefined arrays of a scalar element (IEEE 1076-2008 5.3.2.3): a use supplies
    // the index range, as `integer_vector(0 to 1)` does in poc's memory package. The
    // element is the scalar, so indexing yields an integer rather than a packed slice
    if (mark == "integer_vector" || mark == "natural_vector" || mark == "positive_vector"
        || mark == "boolean_vector" || mark == "time_vector") {
        VType elem;
        if (mark == "boolean_vector") {
            elem.kind = VType::BOOLEAN;
            elem.dtp = findBasic(flp, VBasicDTypeKwd::BIT);
            elem.typeName = "boolean";
        } else if (mark == "time_vector") {
            elem = timeType(flp);
        } else {
            // The mark is the element's with a "_vector" suffix
            predefinedIntegerType(flp, mark.substr(0, mark.rfind('_')), elem);
        }
        out = VType{};
        out.kind = VType::ARRAY;
        out.signing = VSigning::NOSIGN;
        out.elemp = std::make_shared<VType>(elem);
        out.elemWidth = elem.width;
        out.typeName = mark;
        return applyRange(spec, out);
    }
    if (isFixedName(mark)) {
        // sfixed and ufixed are vectors whose index range places the binary point; the
        // range must descend (IEEE 1076-2008 fixed_pkg)
        if (!spec.hasRange) {
            unsupportedError(flp, "unconstrained type '" + mark + "'");
            return false;
        }
        out = VType{};
        out.kind = VType::VECTOR;
        out.kwd = VBasicDTypeKwd::LOGIC;
        out.signing
            = mark == "sfixed" || mark == "u_sfixed" ? VSigning::SIGNED : VSigning::UNSIGNED;
        out.elemWidth = 1;
        out.typeName = out.isSigned() ? "sfixed" : "ufixed";
        if (!applyRange(spec, out)) return false;
        if (out.ascending) {
            flp->v3error("VHDL: a fixed-point type needs a descending range.");
            return false;
        }
        return true;
    }
    const bool vectorMark = mark == "std_logic_vector" || mark == "std_ulogic_vector"
                            || mark == "bit_vector" || mark == "unsigned" || mark == "signed";
    if (!vectorMark) {
        unsupportedError(flp, "type '" + mark + "'");
        return false;
    }
    if (!spec.hasRange && spec.constraintMark.empty()) {
        unsupportedError(flp, "unconstrained type '" + mark + "'");
        return false;
    }
    // The constraint is either a written range or a discrete subtype mark, as in
    // `unsigned(Addr_c)`; `applyRange` resolves both
    out = VType{};
    out.kind = VType::VECTOR;
    out.kwd = mark == "bit_vector" ? VBasicDTypeKwd::BIT : VBasicDTypeKwd::LOGIC;
    out.signing = vectorSigning(mark);
    out.elemWidth = 1;
    out.typeName = mark;
    if (!applyRange(spec, out)) return false;
    return true;
}

}  // namespace vhdlnative
