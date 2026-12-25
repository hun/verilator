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
// Elaborates VHDL subprogram bodies and inlines their calls
//
//*************************************************************************

#include "V3PchAstNoMT.h"  // VL_MT_DISABLED_CODE_UNIT

#include "V3Error.h"
#include "V3FileLine.h"
#include "V3VhdlNativeLower.h"
#include "V3VhdlNativeLowerImpl.h"

#include <algorithm>
#include <cctype>
#include <climits>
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

//! Whether two declarations are one profile: a declaration of the same name and formal
//! types is a homograph of the other, whatever the names of its formals are
//! (IEEE 1076-2008 4.5.1, 12.3)
bool homograph(const SubprogramDecl& lhs, const SubprogramDecl& rhs) {
    if (lhs.kind != rhs.kind || lhs.returnType.mark != rhs.returnType.mark
        || lhs.returnType.objectName != rhs.returnType.objectName) {
        return false;
    }
    const auto formalTypes = [](const SubprogramDecl& sub) {
        std::vector<const TypeSpec*> types;
        for (const FormalDecl& formal : sub.formals) {
            types.insert(types.end(), formal.names.size(), &formal.type);
        }
        return types;
    };
    const std::vector<const TypeSpec*> lhsTypes = formalTypes(lhs);
    const std::vector<const TypeSpec*> rhsTypes = formalTypes(rhs);
    // The type mark decides, not the constraint written after it
    return lhsTypes.size() == rhsTypes.size()
           && std::equal(lhsTypes.begin(), lhsTypes.end(), rhsTypes.begin(),
                         [](const TypeSpec* const lp, const TypeSpec* const rp) {
                             return lp->mark == rp->mark && lp->objectName == rp->objectName
                                    && lp->elementMark == rp->elementMark
                                    && lp->constraintMark == rp->constraintMark;
                         });
}

void Lowering::registerComponents(const std::vector<ComponentDecl>& components) {
    for (const ComponentDecl& component : components) {
        declareName(component.name);
        m_components[component.name] = &component;
    }
}

void Lowering::registerSubprograms(const std::vector<SubprogramDecl>& decls, int frame, int part) {
    for (const SubprogramDecl& decl : decls) {
        // The signature's type marks are declared in the same declarative region, so a
        // standard package's type there needs this unit's use clause (IEEE 1076-2008 12.4)
        for (const FormalDecl& formal : decl.formals) checkStdTypeVisible(formal.type);
        if (decl.kind == SubprogramDecl::FUNCTION) checkStdTypeVisible(decl.returnType);
        declareName(decl.name, true);
        if (part >= 0 || frame >= 0) eraseObject(decl.name);
        std::vector<SubprogramRef>& refs = m_subprograms[decl.name];
        // A specification and its completing body are one subprogram; two of either in one
        // declarative region are not, while an inner region hides the outer one
        if (std::any_of(refs.begin(), refs.end(), [&](const SubprogramRef& ref) {
                return !ref.imported && ref.declp->hasBody == decl.hasBody && ref.part == part
                       && ref.frame == frame && homograph(*ref.declp, decl);
            })) {
            decl.flp->v3error(std::string{"VHDL: duplicate subprogram "}
                              + (decl.hasBody ? "body" : "declaration") + " for '" + decl.spelling
                              + "' (IEEE 1076-2008 12.3).");
            continue;
        }
        // A declaration of this unit hides an imported one of the same profile; the
        // declaration a package body completes is its own, not one it hides
        // (IEEE 1076-2008 12.4)
        refs.erase(std::remove_if(refs.begin(), refs.end(),
                                  [&](const SubprogramRef& ref) {
                                      return ref.imported && !ref.ownSpec
                                             && homograph(*ref.declp, decl);
                                  }),
                   refs.end());
        const ScopeSave* const scopep = frame >= 0  ? nullptr
                                        : part >= 0 ? &m_localParts[part]
                                                    : &m_moduleScope;
        refs.push_back(SubprogramRef{&decl, part, frame, false, false, "", scopep});
    }
}

std::vector<const Lowering::SubprogramRef*>
Lowering::visibleSubprograms(const std::string& name) const {
    std::vector<const SubprogramRef*> out;
    const auto it = m_subprograms.find(name);
    if (!it) return out;
    const std::vector<SubprogramRef>& refs = it->second;
    // A declaration of a nested inlining, or else of a nested part such as a process, hides
    // the homographs around it and overloads the rest (IEEE 1076-2008 12.3)
    const auto depth
        = [](const SubprogramRef& ref) { return std::make_pair(ref.frame, ref.part); };
    std::vector<const SubprogramRef*> nested;  // Only these can hide another declaration
    for (const SubprogramRef& ref : refs) {
        if (ref.frame >= 0 || ref.part >= 0) nested.push_back(&ref);
    }
    for (const SubprogramRef& ref : refs) {
        const bool hidden
            = std::any_of(nested.begin(), nested.end(), [&](const SubprogramRef* const otherp) {
                  return depth(*otherp) > depth(ref) && homograph(*otherp->declp, *ref.declp);
              });
        if (!hidden) out.push_back(&ref);
    }
    return out;
}

//! Whether a subprogram opens a file to build its result while the design is elaborated
bool readsFile(const SubprogramDecl& subp) {
    return std::any_of(subp.decls.begin(), subp.decls.end(),
                       [](const Decl& decl) { return decl.kind == Decl::FILE && decl.init; });
}

bool Lowering::subprogramMatches(const Expr& call, const SubprogramDecl& sub,
                                 std::string& why) const {
    // A formal declaration can declare several names; positional actuals fill them in order
    const std::vector<std::pair<const FormalDecl*, std::string>> slots = formalSlots(sub);
    std::vector<bool> given(slots.size(), false);
    std::size_t positional = 0;
    for (std::size_t i = 0; i < call.actualCount(); ++i) {
        if (i >= call.formalNames.size() || call.formalNames[i].empty()) {
            ++positional;
            continue;
        }
        bool found = false;
        for (std::size_t s = 0; s < slots.size(); ++s) {
            if (slots[s].second != call.formalNames[i]) continue;
            if (given[s]) {
                why = "formal '" + call.formalNames[i] + "' is given twice";
                return false;
            }
            given[s] = true;
            found = true;
            break;
        }
        if (!found) {
            why = "no formal named '" + call.formalNames[i] + "'";
            return false;
        }
    }
    if (positional > slots.size()) {
        why = "more actuals than formals";
        return false;
    }
    for (std::size_t s = 0; s < slots.size(); ++s) {
        if (s < positional) {
            if (given[s]) {
                why = "formal '" + slots[s].second + "' is given twice";
                return false;
            }
            continue;
        }
        if (given[s]) continue;
        if (!slots[s].first->init) {
            why = "no actual for formal '" + slots[s].second + "'";
            return false;
        }
    }
    return true;
}

const SubprogramDecl* Lowering::resolveCall(const Expr& call, bool function,
                                            const SubprogramRef** foundpp, const VType* contextp) {
    std::string name;
    std::vector<const SubprogramRef*> refs;
    std::string packageName;
    if (call.a && call.a->kind == Expr::SELECTED && call.a->a
        && packageNameOf(*call.a->a, packageName)) {
        // A qualified call `package.name(...)`, or `work.package.name(...)`: consult
        // that package
        name = call.a->text;
        const PackageInfo& info = m_packagesp->packages.at(packageName);
        const auto it = packageScope(packageName).subprograms.find(name);
        if (it && info.declared.count(name)) {
            for (const SubprogramRef& ref : it->second) refs.push_back(&ref);
        }
    } else {
        name = call.kind == Expr::INDEX && call.a ? call.a->text : call.text;
        const auto it = m_subprograms.find(name);
        if (it) {
            // Keep every ref the visible declarations name, in table order
            std::set<const SubprogramDecl*> visible;
            for (const SubprogramRef* const refp : visibleSubprograms(name)) {
                visible.insert(refp->declp);
            }
            for (const SubprogramRef& ref : it->second) {
                if (visible.count(ref.declp)) refs.push_back(&ref);
            }
        }
    }
    std::string firstWhy;
    bool withoutBody = false;
    bool sawOtherClass = false;
    std::vector<const SubprogramRef*> matching;
    for (const SubprogramRef* const refp : refs) {
        const SubprogramDecl& sub = *refp->declp;
        if ((sub.kind == SubprogramDecl::FUNCTION) != function) {
            sawOtherClass = true;
            continue;
        }
        if (!sub.hasBody) {
            withoutBody = true;
            continue;
        }
        std::string why;
        if (!subprogramMatches(call, sub, why)) {
            if (firstWhy.empty()) firstWhy = why;
            continue;
        }
        matching.push_back(refp);
    }
    if (matching.size() > 1) {
        // Several declarations take this many actuals, so the actuals' categories decide
        // which one is called (IEEE 1076-2008 12.5). A single declaration is not a
        // choice and keeps the acceptance `subprogramMatches` gave it.
        std::vector<const SubprogramRef*> fitting;
        for (const SubprogramRef* const refp : matching) {
            if (formalsAccept(call, *refp)) fitting.push_back(refp);
        }
        if (fitting.empty()) {
            unsupportedError(call.flp, "no declaration of '" + name + "' accepts the actuals");
            return nullptr;
        }
        if (fitting.size() > 1) {
            std::vector<const SubprogramRef*> exact;
            for (const SubprogramRef* const refp : fitting) {
                if (formalsExact(call, *refp)) exact.push_back(refp);
            }
            const bool ambiguous = exact.size() > 1;
            if (!exact.empty()) fitting = std::move(exact);
            if (fitting.size() > 1 && contextp) {
                // The result's context picks the declaration whose base type the enclosing
                // expression needs: an operand of a typed operator takes that one type
                // (IEEE 1076-2008 9.1), as does the actual of a typed formal
                std::vector<const SubprogramRef*> contextual;
                for (const SubprogramRef* const refp : fitting) {
                    VType retType;
                    if (!formalType(refp->declp->returnType, retType, &declaredScope(*refp))) {
                        continue;
                    }
                    if (sameBaseType(retType, *contextp)) contextual.push_back(refp);
                }
                if (!contextual.empty()) fitting = std::move(contextual);
            }
            if (ambiguous && fitting.size() > 1) {
                call.flp->v3error("VHDL: ambiguous call to '" + name + "'.");
                return nullptr;
            }
        }
        matching = std::move(fitting);
    } else if (matching.size() == 1 && !formalsAccept(call, *matching[0])) {
        // A single declaration is not a choice, but it still has to accept the actuals:
        // an actual of the wrong base type is a user error, not an overload ambiguity
        call.flp->v3error("VHDL: arguments to '" + name
                          + "' do not conform to its formal parameters.");
        return nullptr;
    }
    if (!matching.empty()) {
        if (foundpp) *foundpp = matching[0];
        return matching[0]->declp;
    }
    if (withoutBody) {
        unsupportedError(call.flp, "call to subprogram '" + name + "' whose body was not read");
    } else if (!refs.empty() && !firstWhy.empty()) {
        unsupportedError(call.flp,
                         "arguments to '" + name + "' match no declaration: " + firstWhy);
    } else if (!refs.empty() && sawOtherClass) {
        call.flp->v3error(
            "VHDL: '" + name + "' designates a "
            + (function ? "procedure, not a function." : "function, not a procedure."));
    }
    return nullptr;
}

//! A type mark that has no width until a constraint or context gives it one
bool isUnconstrainedMark(const std::string& mark) {
    return mark == "std_logic_vector" || mark == "std_ulogic_vector" || mark == "bit_vector"
           || mark == "unsigned" || mark == "signed" || mark == "string";
}

//! A vector or an array: one category for overload matching, as only the element type
//! separates them and that is not compared here
bool isVectorKind(const VType::Kind kind) { return kind == VType::VECTOR || kind == VType::ARRAY; }

//! The formal slots of a declaration, one per formal name, in the order positional actuals
//! fill them
std::vector<std::pair<const FormalDecl*, std::string>>
Lowering::formalSlots(const SubprogramDecl& sub) {
    std::vector<std::pair<const FormalDecl*, std::string>> slots;
    for (const FormalDecl& formal : sub.formals)
        for (const auto& name : formal.names) slots.emplace_back(&formal, name.first);
    return slots;
}

//! The category a type mark names, without resolving a constraint: an unconstrained formal
//! array has none to resolve to. False for a mark the frontend gives no category.
bool Lowering::markKind(const std::string& mark, VType::Kind& out) const {
    const auto declared = m_types.find(mark);
    if (declared != m_types.end()) {
        out = declared->second.kind;
        return true;
    }
    if (mark == "integer" || mark == "natural" || mark == "positive") {
        out = VType::INT;
        return true;
    }
    if (mark == "real") {
        out = VType::REAL;
        return true;
    }
    if (mark == "text" || mark == "line") {
        out = mark == "line" ? VType::LINE : VType::FILE;
        return true;
    }
    if (mark == "boolean" || mark == "std_logic" || mark == "std_ulogic") {
        out = VType::LOGIC;
        return true;
    }
    if (mark == "bit") {
        out = VType::BIT;
        return true;
    }
    if (isUnconstrainedMark(mark) || mark == "u_unsigned" || mark == "u_signed") {
        out = VType::VECTOR;
        return true;
    }
    return false;
}

//! The category an actual presents to a formal: what its literal, or what the static tables
//! know of the name. False when nothing is known, and an actual of unknown category fits any
//! declaration, as the choice only excludes what it can tell apart.
bool Lowering::actualKind(const Expr& expr, VType::Kind& out) const {
    switch (expr.kind) {
    case Expr::INT_LIT:
    case Expr::PHYS_LIT: out = VType::INT; return true;
    case Expr::REAL_LIT: out = VType::REAL; return true;
    case Expr::TRUE_LIT:
    case Expr::FALSE_LIT: out = VType::LOGIC; return true;
    case Expr::BITS_LIT: out = VType::VECTOR; return true;
    case Expr::STRING_LIT: out = VType::ARRAY; return true;
    case Expr::QUAL: return markKind(expr.text, out);
    case Expr::PAREN: return expr.a && actualKind(*expr.a, out);
    case Expr::UNARY: {
        if (!visibleSubprograms(expr.text).empty()) return false;
        if (expr.text == "??") {
            out = VType::LOGIC;
            return true;
        }
        if (expr.text == "and" || expr.text == "or" || expr.text == "xor" || expr.text == "nand"
            || expr.text == "nor" || expr.text == "xnor") {
            VType operand;
            if (!actualType(*expr.a, operand)) return false;
            out = operand.isVector()
                      ? (operand.kwd == VBasicDTypeKwd::BIT ? VType::BIT : VType::LOGIC)
                      : operand.kind;
            return true;
        }
        return expr.a && actualKind(*expr.a, out);
    }
    case Expr::NAME:
    case Expr::SELECTED:
    case Expr::INDEX:
    case Expr::SLICE: {
        if (expr.kind == Expr::INDEX && expr.a && expr.a->kind == Expr::NAME
            && (expr.a->text == "rising_edge" || expr.a->text == "falling_edge")) {
            out = VType::LOGIC;
            return true;
        }
        VType type;
        if (typeOfDesignator(expr, type)) {
            out = type.kind;
            return true;
        }
        if (expr.kind != Expr::NAME) return false;
        // A constant the pre-scan folded has a value but no type entry of its own
        if (m_consts.count(expr.text) || m_preConsts.count(expr.text)) {
            out = VType::INT;
            return true;
        }
        if (isRealConst(expr.text)) {
            out = VType::REAL;
            return true;
        }
        if (m_enumConsts.count(expr.text)) {
            out = VType::ENUM;
            return true;
        }
        return false;
    }
    case Expr::ATTR: {
        if (expr.text == "length" || expr.text == "pos" || expr.text == "to_integer") {
            out = VType::INT;
            return true;
        }
        // Signal attributes that yield a boolean
        if (expr.text == "event" || expr.text == "active" || expr.text == "quiet"
            || expr.text == "stable" || expr.text == "rising_edge"
            || expr.text == "falling_edge") {
            out = VType::LOGIC;
            return true;
        }
        if (expr.text == "high" || expr.text == "low" || expr.text == "left"
            || expr.text == "right") {
            VType prefix;
            bool known = false;
            if (expr.a && expr.a->kind == Expr::NAME) {
                TypeSpec spec;
                spec.flp = expr.flp;
                spec.mark = expr.a->text;
                known = formalType(spec, prefix);
            }
            if (!known && expr.a) known = typeOfDesignator(*expr.a, prefix);
            if (!known) return false;
            // An array attribute names the index type, which is a discrete scalar here
            out = prefix.isVector() ? VType::INT : prefix.kind;
            return true;
        }
        return false;
    }
    case Expr::BINARY:
        if (!userOperators(expr, nullptr).empty()) return false;
        if (expr.text == "=" || expr.text == "/=" || expr.text == "<" || expr.text == ">"
            || expr.text == "<=" || expr.text == ">=" || expr.text == "?=" || expr.text == "?/="
            || expr.text == "?<" || expr.text == "?>" || expr.text == "?<="
            || expr.text == "?>=") {
            out = VType::LOGIC;  // The frontend models BOOLEAN as one logic bit
            return true;
        }
        if (!expr.a || !expr.b) return false;
        VType::Kind aKind;
        VType::Kind bKind;
        if (!actualKind(*expr.a, aKind) || !actualKind(*expr.b, bKind)) return false;
        if (aKind == bKind) {
            out = aKind;
            return true;
        }
        if (isVectorKind(aKind) && bKind == VType::INT) {
            out = aKind;  // A shift keeps its vector
            return true;
        }
        if (aKind == VType::INT && isVectorKind(bKind)) {
            out = bKind;
            return true;
        }
        if ((aKind == VType::INT || aKind == VType::REAL)
            && (bKind == VType::INT || bKind == VType::REAL)) {
            out = VType::REAL;  // Mixed-mode numeric arithmetic yields REAL
            return true;
        }
        return false;
    default: return false;
    }
}

//! Whether an actual of `actual` category may be associated with a formal of `formal`
//! category (IEEE 1076-2008 12.5). The frontend models no conversion except the numeric
//! literals' universal type, so the categories have to agree.
bool Lowering::kindAccepts(VType::Kind formal, VType::Kind actual) {
    if (formal == actual) return true;
    if (isVectorKind(formal) && isVectorKind(actual)) return true;
    if ((formal == VType::INT || formal == VType::REAL)
        && (actual == VType::INT || actual == VType::REAL)) {
        return true;
    }
    return false;
}

//! Record every node of an expression, so inference results survive by address. A
//! synthesized expression is not in this set: its storage is a stack frame or a copy.
void Lowering::collectExprNodes(const Expr& expr, std::set<const Expr*>& nodes) {
    nodes.insert(&expr);
    if (expr.a) collectExprNodes(*expr.a, nodes);
    if (expr.b) collectExprNodes(*expr.b, nodes);
    if (expr.c) collectExprNodes(*expr.c, nodes);
    for (const ExprP& argp : expr.args) {
        if (argp) collectExprNodes(*argp, nodes);
    }
    for (const std::vector<ExprP>& choices : expr.choices) {
        for (const ExprP& choicep : choices) {
            if (choicep) collectExprNodes(*choicep, nodes);
        }
    }
}

//! Types a declaration and a value present to overload resolution
bool Lowering::actualType(const Expr& expr, VType& out) const {
    // The outermost inference owns the results for its whole expression, so a chain or a
    // nest of calls types each node once rather than once per node above it
    const TypeMemo memo{*this, expr};
    if (m_loweredNodes.count(&expr)) {
        const auto cached = m_actualTypes.find(&expr);
        if (cached != m_actualTypes.end()) {
            if (!cached->second.known) return false;
            out = cached->second.type;
            return true;
        }
        ActualType entry;
        entry.known = actualTypeUncached(expr, entry.type);
        m_actualTypes.emplace(&expr, entry);
        if (!entry.known) return false;
        out = entry.type;
        return true;
    }
    return actualTypeUncached(expr, out);
}

bool Lowering::actualTypeUncached(const Expr& expr, VType& out) const {
    switch (expr.kind) {
    case Expr::INT_LIT:
        out = VType{};
        out.kind = VType::INT;
        out.typeName = "integer";
        return true;
    case Expr::REAL_LIT:
        out = VType{};
        out.kind = VType::REAL;
        out.typeName = "real";
        return true;
    case Expr::TRUE_LIT:
    case Expr::FALSE_LIT:
        out = VType{};
        out.kind = VType::LOGIC;
        out.typeName = "boolean";
        return true;
    case Expr::PAREN: return expr.a && actualType(*expr.a, out);
    case Expr::UNARY: return actualTypeUnary(expr, out);
    case Expr::BINARY: return actualTypeBinary(expr, out);
    case Expr::QUAL: {
        TypeSpec spec;
        spec.flp = expr.flp;
        spec.mark = expr.text;
        return formalType(spec, out);
    }
    case Expr::NAME:
    case Expr::SELECTED:
    case Expr::SLICE: return actualTypeName(expr, out);
    case Expr::INDEX: return actualTypeIndex(expr, out);
    case Expr::ATTR: return actualTypeAttr(expr, out);
    case Expr::CALL: return actualTypeCall(expr, out);
    default: return false;
    }
}

//! Type a unary expression, or the element type a logical reduction yields
bool Lowering::actualTypeUnary(const Expr& expr, VType& out) const {
    bool decided = false;
    if (userOperatorType(expr, out, decided)) return true;
    if (decided) return false;
    // The explicit condition operator yields boolean (IEEE 1076-2008 9.2.9)
    if (expr.text == "??") {
        out = VType{};
        out.kind = VType::LOGIC;
        out.typeName = "boolean";
        return true;
    }
    if (expr.text == "and" || expr.text == "or" || expr.text == "xor" || expr.text == "nand"
        || expr.text == "nor" || expr.text == "xnor") {
        VType operand;
        if (!expr.a || !actualType(*expr.a, operand)) return false;
        if (operand.isVector()) {
            out = elementType(operand, expr.flp);
            out.typeName = operand.kwd == VBasicDTypeKwd::BIT ? "bit" : "std_ulogic";
        } else {
            out = operand;
        }
        return true;
    }
    return expr.a && actualType(*expr.a, out);
}

//! Result type of a binary operator over its operands' types
bool Lowering::actualTypeBinary(const Expr& expr, VType& out) const {
    const std::string& op = expr.text;
    if (op == "?=" || op == "?/=" || op == "?<" || op == "?<=" || op == "?>" || op == "?>=") {
        // A matching operator returns the operand's element type, bit or std_ulogic, not
        // boolean (IEEE 1076-2008 9.2.3)
        VType operand;
        const bool bits = (actualType(*expr.a, operand) || actualType(*expr.b, operand))
                          && (operand.kind == VType::BIT || operand.kwd == VBasicDTypeKwd::BIT);
        out = VType{};
        out.kind = bits ? VType::BIT : VType::LOGIC;
        out.typeName = bits ? "bit" : "std_ulogic";
        return true;
    }
    bool decided = false;
    if (userOperatorType(expr, out, decided)) return true;
    if (decided) return false;
    if (op == "=" || op == "/=" || op == "<" || op == "<=" || op == ">" || op == ">=") {
        out = VType{};
        out.kind = VType::LOGIC;
        out.typeName = "boolean";
        return true;
    }
    VType aType;
    VType bType;
    const bool knownA = actualType(*expr.a, aType);
    const bool knownB = actualType(*expr.b, bType);
    // Two characters join to a string, not to a wider character
    const auto isCharacter = [](const Expr& operand, bool known, const VType& type) {
        return known ? type.typeName == "character" : operand.kind == Expr::CHAR_LIT;
    };
    if (op == "&" && (knownA || knownB) && isCharacter(*expr.a, knownA, aType)
        && isCharacter(*expr.b, knownB, bType)) {
        out = stringType(expr.flp, 2);
        return true;
    }
    if (op == "&" && knownA != knownB) {
        // A literal beside an array is of that array's type
        const Expr& other = knownA ? *expr.b : *expr.a;
        const VType& array = knownA ? aType : bType;
        if (array.kind != VType::ARRAY
            || (other.kind != Expr::STRING_LIT && other.kind != Expr::BITS_LIT
                && other.kind != Expr::CHAR_LIT)) {
            return false;
        }
        out = array;
        return true;
    }
    return knownA && knownB && binaryResultType(expr.flp, op, aType, bType, out);
}

//! Result type of a predefined or package operator that is neither relational nor matching
bool Lowering::binaryResultType(FileLine* flp, const std::string& op, const VType& aType,
                                const VType& bType, VType& out) const {
    if (op == "and" || op == "or" || op == "xor" || op == "nand" || op == "nor" || op == "xnor") {
        if (aType.isVector() || bType.isVector()) {
            out = aType.isVector() ? aType : bType;
            out.width = std::max(aType.width, bType.width);
            if (aType.typeName != bType.typeName) out.typeName.clear();
        } else {
            out = aType;
            if (aType.typeName != bType.typeName) out.typeName.clear();
        }
        return true;
    }
    if (op == "&") {
        if (!aType.isVector() && !bType.isVector()) return false;
        // A character is a vector of bits here, but an element of the string beside it
        const bool rightArray
            = !aType.isVector() || (aType.kind != VType::ARRAY && bType.kind == VType::ARRAY);
        out = rightArray ? bType : aType;
        out.width = aType.width + bType.width;
        out.dtp = nullptr;
        if (aType.typeName != bType.typeName) out.typeName.clear();
        return true;
    }
    if (op == "sll" || op == "srl" || op == "sla" || op == "sra" || op == "rol" || op == "ror") {
        if (!aType.isVector() && !bType.isVector()) return false;
        out = aType.isVector() ? aType : bType;
        return true;
    }
    const auto physical = [](const VType& type) {
        return type.kind == VType::INT && !type.typeName.empty() && type.typeName != "integer";
    };
    // A fixed-point value with an integer or a real is a fixed-point value
    // (ieee.fixed_pkg); the bounds follow the operator and are fixed at lowering
    if (isFixedType(aType) && (bType.kind == VType::REAL || bType.isInt())) {
        out = aType;
        return true;
    }
    if (isFixedType(bType) && (aType.kind == VType::REAL || aType.isInt())) {
        out = bType;
        return true;
    }
    if (aType.kind == VType::INT && bType.kind == VType::INT) {
        // Addition and subtraction keep a physical type; a physical divided or
        // multiplied by an integer keeps it too, while physical/physical is an
        // integer (IEEE 1076-2008 9.2.7)
        const bool aPhysical = physical(aType);
        const bool bPhysical = physical(bType);
        if ((op == "+" || op == "-") && aType.typeName == bType.typeName) {
            out = aType;
        } else if ((op == "*" || op == "/") && aPhysical && bType.typeName == "integer") {
            out = aType;
        } else if ((op == "*" || op == "/") && bPhysical && aType.typeName == "integer") {
            out = bType;
        } else {
            out = intType(flp);
        }
        return true;
    }
    if (aType.kind == VType::REAL || bType.kind == VType::REAL) {
        // A physical value multiplied or divided by a real keeps its type
        if ((op == "*" || op == "/") && physical(aType) && bType.kind == VType::REAL) {
            out = aType;
            return true;
        }
        if ((op == "*" || op == "/") && physical(bType) && aType.kind == VType::REAL) {
            out = bType;
            return true;
        }
        out = VType{};
        out.kind = VType::REAL;
        out.typeName = "real";
        return true;
    }
    if (aType.isVector() && bType.isVector()) {
        out = aType;
        if (op == "*") {
            out.width = aType.width + bType.width;
        } else if (op == "mod" || op == "rem") {
            out.width = bType.width;
        } else if (op != "/") {
            out.width = std::max(aType.width, bType.width);
        }
        out.dtp = nullptr;
        if (aType.typeName != bType.typeName) out.typeName.clear();
        return true;
    }
    if ((aType.isVector() && bType.isInt()) || (aType.isInt() && bType.isVector())) {
        // The numeric packages give a vector and an integer the vector's type
        out = aType.isVector() ? aType : bType;
        if (op == "*") out.width *= 2;
        out.dtp = nullptr;
        return true;
    }
    return false;
}

//! The result type of the user-defined operator an expression calls; false with `decided`
//! set when one may be called but the context has to say which
bool Lowering::userOperatorType(const Expr& expr, VType& out, bool& decided) const {
    decided = false;
    const std::vector<const SubprogramRef*> matches = userOperators(expr, nullptr);
    if (matches.empty()) return false;
    decided = true;
    if (matches.size() > 1
        || !formalType(matches[0]->declp->returnType, out, &declaredScope(*matches[0]))) {
        return false;
    }
    // A relational operator with another result does not hide the predefined one
    const std::string& op = expr.text;
    const bool relational
        = op == "=" || op == "/=" || op == "<" || op == "<=" || op == ">" || op == ">=";
    return !relational || out.typeName == "boolean";
}

//! Type a name designator, including a bare call or a previously lowered constant
bool Lowering::actualTypeName(const Expr& expr, VType& out) const {
    // A formal of a function being folded hides the caller's names
    if (expr.kind == Expr::NAME && !m_pureCalls.empty()) {
        for (const FormalDecl& formal : m_pureCalls.back().subp->formals) {
            for (const auto& name : formal.names) {
                if (name.first == expr.text) return formalType(formal.type, out);
            }
        }
    }
    if (typeOfDesignator(expr, out)) return true;
    if (expr.kind == Expr::SLICE) {
        VType base;
        if (!actualType(*expr.a, base)) return false;
        if (dynamicSliceType(expr, base, out)) return true;
        // A slice of a string is one whatever its length
        out = base;
        return isCharacterArray(out);
    }
    if (expr.kind == Expr::SELECTED) return packageCallType(expr, out);
    if (expr.kind != Expr::NAME) return false;
    if (m_subprograms.count(expr.text)) {
        Expr call{Expr::CALL};
        call.flp = expr.flp;
        call.text = expr.text;
        call.spelling = expr.spelling;
        return actualType(call, out);
    }
    if (m_consts.count(expr.text) || m_preConsts.count(expr.text)) {
        out = VType{};
        out.kind = VType::INT;
        out.typeName = "integer";
        return true;
    }
    // A constant whose value was lowered before its type folded keeps its VHDL type
    // here, which is what an operator overload sees when it reads an operand
    const auto constTypeIt = m_constTypes.find(expr.text);
    if (constTypeIt != m_constTypes.end()) {
        out = constTypeIt->second;
        return true;
    }
    if (isRealConst(expr.text)) {
        out = VType{};
        out.kind = VType::REAL;
        out.typeName = "real";
        return true;
    }
    return false;
}

//! Type an indexed expression, which may be an array index, a call or a conversion
bool Lowering::actualTypeIndex(const Expr& expr, VType& out) const {
    if (expr.a && expr.a->kind == Expr::NAME
        && (expr.a->text == "rising_edge" || expr.a->text == "falling_edge"
            || expr.a->text == "is_x" || expr.a->text == "is_x01" || expr.a->text == "is_x01z"
            || expr.a->text == "is_ux01")) {
        out = VType{};
        out.kind = VType::LOGIC;
        out.typeName = "boolean";
        return true;
    }
    // A prefix that names a type mark is a conversion, not an index of a type object
    const bool typeMark = expr.a && expr.a->kind == Expr::NAME && m_types.count(expr.a->text) != 0;
    if (!typeMark && typeOfDesignator(expr, out)) return true;
    // The parser writes an array index, a function call, and a type conversion all as
    // INDEX; the prefix says which.
    if (expr.a && expr.a->kind == Expr::SELECTED) return packageCallType(*expr.a, out);
    if (!expr.a || expr.a->kind != Expr::NAME) return false;
    if (isToStringFunction(expr.a->text) && !m_subprograms.count(expr.a->text)) {
        out = stringType(expr.flp, 1);  // Its length is the lowered value's
        return true;
    }
    if (m_subprograms.count(expr.a->text)) {
        // The call borrows these actuals, so their inferred types are the ones the INDEX
        // node's own resolution keeps
        Expr call{Expr::CALL};
        call.flp = expr.flp;
        call.text = expr.a->text;
        call.spelling = expr.a->spelling;
        call.formalNames = expr.formalNames;
        for (const ExprP& argp : expr.args) call.borrowedArgs.push_back(argp.get());
        return actualType(call, out);
    }
    // A type conversion carries its mark, and an unconstrained array mark takes the
    // operand's bounds (IEEE 1076-2008 9.3.6). Overload resolution needs this: without
    // it a user-defined operator over an unrelated type is selected for the built-in
    // operator, as poc's `"xor"(T_POLARITY, std_logic_vector)` was for
    // `std_logic_vector(z(...)) xor p`.
    if (expr.args.size() != 1 || !expr.args[0]) return false;
    VType operandType;
    if (!actualType(*expr.args[0], operandType)) return false;
    const auto declared = m_types.find(expr.a->text);
    if (declared != m_types.end()) {
        out = declared->second;
        if (!out.dtp) {
            out.width = operandType.width;
            out.left = operandType.left;
            out.right = operandType.right;
            out.ascending = operandType.ascending;
        }
        return true;
    }
    if (expr.a->text == "integer" || expr.a->text == "natural" || expr.a->text == "positive"
        || expr.a->text == "to_integer") {
        out = intType(expr.flp);
        return true;
    }
    // A conversion to a predefined scalar such as boolean has that type, not the operand's
    TypeSpec scalarMark;
    scalarMark.flp = expr.flp;
    scalarMark.mark = expr.a->text;
    if (formalType(scalarMark, out) && !out.isVector()) return true;
    if (!isConversion(expr.a->text) || !operandType.isVector()) return false;
    out = literalVectorType(expr.flp, expr.a->text, operandType.width);
    out.left = operandType.left;
    out.right = operandType.right;
    out.ascending = operandType.ascending;
    return true;
}

//! Type an attribute, from the attribute's own result or from its prefix type
bool Lowering::actualTypeAttr(const Expr& expr, VType& out) const {
    if (expr.text == "length" || expr.text == "pos" || expr.text == "to_integer") {
        out = intType(expr.flp);
        return true;
    }
    if (expr.text == "image") {
        out = stringType(expr.flp, 1);  // Its length is the lowered value's
        return true;
    }
    // Signal attributes that yield a boolean
    if (expr.text == "event" || expr.text == "active" || expr.text == "quiet"
        || expr.text == "stable" || expr.text == "rising_edge" || expr.text == "falling_edge") {
        out = VType{};
        out.kind = VType::LOGIC;
        out.typeName = "boolean";
        return true;
    }
    if (expr.text == "val" || expr.text == "value" || expr.text == "succ" || expr.text == "pred"
        || expr.text == "leftof" || expr.text == "rightof") {
        TypeSpec spec;
        spec.flp = expr.flp;
        if (!expr.a || expr.a->kind != Expr::NAME) return false;
        spec.mark = expr.a->text;
        return formalType(spec, out);
    }
    if (expr.text == "high" || expr.text == "low" || expr.text == "left" || expr.text == "right") {
        VType prefix;
        bool known = false;
        if (expr.a && expr.a->kind == Expr::NAME) {
            TypeSpec spec;
            spec.flp = expr.flp;
            spec.mark = expr.a->text;
            known = formalType(spec, prefix);
        }
        if (!known && expr.a) known = typeOfDesignator(*expr.a, prefix);
        if (!known) return false;
        out = prefix.isVector() ? intType(expr.flp) : prefix;
        return true;
    }
    return false;
}

//! Type a call of a package's function by its expanded name, when all of that name agree
bool Lowering::packageCallType(const Expr& name, VType& out) const {
    std::string pkgName;
    if (!name.a || !packageNameOf(*name.a, pkgName)) return false;
    const TypeSpec* returnp = nullptr;
    for (const SubprogramDecl* const subp : m_packagesp->packages.at(pkgName).subprograms) {
        if (subp->name != name.text || subp->kind != SubprogramDecl::FUNCTION) continue;
        if (returnp && returnp->mark != subp->returnType.mark) return false;
        returnp = &subp->returnType;
    }
    return returnp && formalType(*returnp, out, &packageScope(pkgName));
}

//! Type a call by its conversion mark or by its single matching subprogram
bool Lowering::actualTypeCall(const Expr& expr, VType& out) const {
    TypeSpec spec;
    spec.flp = expr.flp;
    spec.mark = expr.text;
    if (formalType(spec, out)) return true;  // A type conversion carries its mark
    // Each actual of this call is typed once for all its candidates; without the memo a
    // call at one level is inferred again for every candidate of every level above it
    const TypeMemo memo{*this, expr};
    std::vector<const SubprogramRef*> candidates;
    for (const SubprogramRef* const refp : visibleSubprograms(expr.text)) {
        const SubprogramDecl* const subp = refp->declp;
        if (subp->kind != SubprogramDecl::FUNCTION || !subp->hasBody) continue;
        std::string why;
        if (!subprogramMatches(expr, *subp, why)) continue;
        if (!formalsAccept(expr, *refp)) continue;
        candidates.push_back(refp);
    }
    if (candidates.size() != 1) return false;
    const SubprogramRef& ref = *candidates.front();
    return formalType(ref.declp->returnType, out, &declaredScope(ref));
}

//! The types a call or user-defined operator may have when its actuals fit several
//! declarations exactly, so that only the result type tells them apart; else empty
std::vector<VType> Lowering::overloadedTypes(const Expr& expr) const {
    const Expr* exprp = &expr;
    while (exprp->kind == Expr::PAREN && exprp->a) exprp = exprp->a.get();
    std::vector<const SubprogramRef*> candidates;
    if (exprp->kind == Expr::BINARY || exprp->kind == Expr::UNARY) {
        candidates = userOperators(*exprp, nullptr);
    } else {
        const Expr* const namep = exprp->kind == Expr::INDEX ? exprp->a.get() : exprp;
        if (!namep || (namep->kind != Expr::NAME && namep->kind != Expr::CALL)) return {};
        const std::vector<const SubprogramRef*> visible = visibleSubprograms(namep->text);
        if (visible.size() < 2) return {};
        for (const SubprogramRef* const refp : visible) {
            const SubprogramDecl& sub = *refp->declp;
            std::string why;
            if (sub.kind == SubprogramDecl::FUNCTION && sub.hasBody
                && subprogramMatches(*exprp, sub, why) && formalsExact(*exprp, *refp)) {
                candidates.push_back(refp);
            }
        }
    }
    std::vector<VType> types;
    if (candidates.size() < 2) return types;
    for (const SubprogramRef* const refp : candidates) {
        VType type;
        if (formalType(refp->declp->returnType, type, &declaredScope(*refp))) {
            types.push_back(type);
        }
    }
    return types;
}

//! Whether the predefined and package operators take operands of these types, with a result
//! the context takes
bool Lowering::operatorTakes(FileLine* flp, const std::string& op, const VType& lhs,
                             const VType& rhs, const VType* contextp) const {
    const auto numericVector = [this](const VType& type) {
        return type.typeName == "unsigned" || type.typeName == "signed"
               || (type.isPredefinedVector() && type.kwd == VBasicDTypeKwd::LOGIC
                   && (usesStd("std_logic_arith") || usesStd("std_logic_unsigned")
                       || usesStd("std_logic_signed") || usesStd("numeric_std_unsigned")
                       || usesStd("numeric_std_signed")));
    };
    const auto numeric = [&](const VType& type) {
        return type.kind == VType::INT || type.kind == VType::REAL || numericVector(type);
    };
    const bool same = sameBaseType(lhs, rhs);
    const bool mixed = (lhs.isInt() && numericVector(rhs)) || (rhs.isInt() && numericVector(lhs));
    VType result;
    if (op == "=" || op == "/=" || op == "<" || op == "<=" || op == ">" || op == ">=") {
        result.typeName = "boolean";
        if (!same && !mixed) return false;
    } else if (op == "+" || op == "-" || op == "*" || op == "/" || op == "mod" || op == "rem") {
        const bool scaled = (op == "*" || op == "/") && lhs.isInt() && rhs.isInt();
        if (!numeric(lhs) || !numeric(rhs) || !(same || mixed || scaled)) return false;
        if (!binaryResultType(flp, op, lhs, rhs, result)) return false;
    } else {
        const bool logical = lhs.kind == VType::LOGIC || lhs.kind == VType::BIT || lhs.isVector();
        if (!logical || !same) return false;
        result = lhs;
    }
    return !contextp || sameBaseType(result, *contextp);
}

//! Pick the types of overloaded operands that the operator, the other operand and the
//! context leave possible (IEEE 1076-2008 12.5). `overloaded` says which operands are; false
//! when their types stay ambiguous.
bool Lowering::pickOperandTypes(const Expr& expr, const VType* contextp,
                                std::array<VType, 2>& types,
                                std::array<bool, 2>& overloaded) const {
    const std::array<const Expr*, 2> operands{expr.a.get(), expr.b.get()};
    std::array<std::vector<VType>, 2> possible{overloadedTypes(*expr.a), overloadedTypes(*expr.b)};
    overloaded = {!possible[0].empty(), !possible[1].empty()};
    if (!overloaded[0] && !overloaded[1]) return true;
    std::array<bool, 2> open{};  // The operand takes its type from the other one
    for (std::size_t i = 0; i < 2; ++i) {
        if (overloaded[i]) continue;
        VType type;
        open[i] = !actualType(*operands[i], type);
        possible[i].push_back(type);
    }
    const auto literalFits = [](const Expr& literal, const VType& type) {
        if (literal.kind == Expr::CHAR_LIT) return charLiteralFits(type, literal.charValue);
        if (literal.kind == Expr::NAME) return type.declares(literal.text);
        return type.isVector() || type.kind == VType::RECORD;
    };
    int count = 0;
    for (const VType& lhs : possible[0]) {
        for (const VType& rhs : possible[1]) {
            if (open[0] && !literalFits(*operands[0], rhs)) continue;
            if (open[1] && !literalFits(*operands[1], lhs)) continue;
            const VType& lhsType = open[0] ? rhs : lhs;
            const VType& rhsType = open[1] ? lhs : rhs;
            if (!operatorTakes(expr.flp, expr.text, lhsType, rhsType, contextp)) continue;
            types = {lhsType, rhsType};
            ++count;
        }
    }
    return count == 1;
}

//! The base type of a formal, without needing a constraint. Constraints do not distinguish
//! overloads; the base element type and signing do.
//! `scopep` is the scope that declares the formal, where it is not the current one.
bool Lowering::formalType(const TypeSpec& spec, VType& out, const ScopeSave* scopep) const {
    const std::string& mark = spec.mark;
    if (!spec.pkg.empty() && m_packagesp) {
        const auto pkgIt = m_packagesp->packages.find(spec.pkg);
        if (pkgIt != m_packagesp->packages.end()) {
            const auto typeIt = pkgIt->second.types.find(mark);
            if (typeIt != pkgIt->second.types.end()) {
                out = typeIt->second;
                return true;
            }
        }
    }
    if ((scopep ? scopep->ambiguousTypes : m_ambiguousTypes).count(mark)) return false;
    const auto declared = (scopep ? scopep->types : m_types).find(mark);
    if (declared) {
        out = declared->second;
        return true;
    }
    if (!spec.flp) return false;
    if (mark == "integer" || mark == "natural" || mark == "positive") {
        out = intType(spec.flp);
        return true;
    }
    if (mark == "real") {
        out = VType{};
        out.kind = VType::REAL;
        out.typeName = "real";
        return true;
    }
    if (mark == "boolean" || mark == "std_logic" || mark == "std_ulogic" || mark == "bit") {
        out = VType{};
        out.kind = mark == "bit" ? VType::BIT : VType::LOGIC;
        out.dtp = findBasic(spec.flp, mark == "bit" ? VBasicDTypeKwd::BIT : VBasicDTypeKwd::LOGIC);
        out.typeName = mark == "bit" ? "bit" : (mark == "boolean" ? "boolean" : mark);
        return true;
    }
    // A character is a VHDL array element, not a numeric_std vector, so it signs like
    // `stringType` builds one; mismatched signing would make every string actual fail to
    // match a `string` formal
    if (mark == "character") {
        out = vectorType(spec.flp, VBasicDTypeKwd::LOGIC, VSigning::NOSIGN, 8);
        out.typeName = "character";
        return true;
    }
    if (mark == "string") {
        out.kind = VType::ARRAY;
        out.elemp = std::make_shared<VType>(
            vectorType(spec.flp, VBasicDTypeKwd::LOGIC, VSigning::NOSIGN, 8));
        out.elemp->typeName = "character";
        out.elemWidth = 8;
        out.kwd = VBasicDTypeKwd::LOGIC;
        out.signing = VSigning::NOSIGN;
        out.typeName = "string";
        return true;
    }
    if (mark == "time") {
        out = timeType(spec.flp);
        return true;
    }
    if (mark == "text" || mark == "line") {
        out = VType{};
        out.kind = mark == "line" ? VType::LINE : VType::FILE;
        out.typeName = mark;
        return true;
    }
    if (isUnconstrainedMark(mark) || mark == "u_unsigned" || mark == "u_signed") {
        out = VType{};
        out.kind = VType::VECTOR;
        out.kwd = mark == "bit_vector" ? VBasicDTypeKwd::BIT : VBasicDTypeKwd::LOGIC;
        out.signing = vectorSigning(mark);
        out.typeName = (mark == "u_signed" || mark == "signed")
                           ? "signed"
                           : ((mark == "u_unsigned" || mark == "unsigned") ? "unsigned" : mark);
        return true;
    }
    return false;
}

//! Whether an actual may be associated with a formal of the given base type
bool Lowering::typesMatch(const VType& formal, const VType& actual) {
    // Universal integer literals also fit a real formal
    if (formal.kind == VType::REAL && actual.kind == VType::INT) return true;
    if (!formal.typeName.empty() && !actual.typeName.empty()) {
        if (!baseTypesRelated(formal.typeName, actual.typeName)) return false;
        // The same base type under different constraints, which is what an unconstrained
        // formal and a constrained actual are (IEEE 1076-2008 12.5)
        return true;
    }
    if (formal.kind != actual.kind && !(formal.isVector() && actual.isVector())) return false;
    if (formal.kind == VType::INT || formal.kind == VType::REAL) return true;
    if (formal.isVector() && actual.isVector()) {
        if (formal.kwd != actual.kwd) return false;
        if (formal.signing != actual.signing) return false;
        if (formal.elemWidth != actual.elemWidth) return false;
        if (formal.elemp && actual.elemp) return typesMatch(*formal.elemp, *actual.elemp);
    }
    return true;
}

//! Whether two types have one base type, without the conversion an integer literal gets
bool Lowering::sameBaseType(const VType& lhs, const VType& rhs) {
    return typesMatch(lhs, rhs) && typesMatch(rhs, lhs);
}

//! Whether a numeric literal, possibly parenthesized or signed, is a universal value
bool Lowering::isNumericLiteral(const Expr& expr) {
    const Expr* ep = &expr;
    while (ep->kind == Expr::PAREN && ep->a) ep = ep->a.get();
    if (ep->kind == Expr::UNARY && ep->a && (ep->text == "-" || ep->text == "+")) {
        ep = ep->a.get();
        while (ep->kind == Expr::PAREN && ep->a) ep = ep->a.get();
    }
    return ep->kind == Expr::INT_LIT || ep->kind == Expr::REAL_LIT;
}

//! Whether two values of one base type have the same array or record shape. A null or
//! unconstrained width is left to the later lowering, which reports it if it matters.
bool Lowering::sameShape(const VType& target, const VType& value) {
    if (target.kind == VType::ARRAY && value.kind == VType::ARRAY) {
        if (target.width <= 0 || value.width <= 0) return true;
        if (target.length() != value.length()) return false;
        if (target.elemp && value.elemp) return sameShape(*target.elemp, *value.elemp);
        return true;
    }
    // A scalar's width is part of its type; the type mark already matched
    if (target.kind == VType::VECTOR && value.kind == VType::VECTOR) {
        if (target.width > 0 && value.width > 0) return target.width == value.width;
    } else if (target.kind == VType::RECORD && value.kind == VType::RECORD) {
        if (target.width > 0 && value.width > 0) return target.width == value.width;
    }
    return true;
}

//! A real literal with an integral value, possibly parenthesized or signed
bool integralRealLiteral(const Expr& expr, double& value) {
    const Expr* ep = &expr;
    while (ep->kind == Expr::PAREN && ep->a) ep = ep->a.get();
    if (ep->kind == Expr::UNARY && ep->a && (ep->text == "-" || ep->text == "+")) {
        ep = ep->a.get();
        while (ep->kind == Expr::PAREN && ep->a) ep = ep->a.get();
    }
    if (ep->kind != Expr::REAL_LIT) return false;
    value = ep->realValue;
    return std::floor(value) == value;
}

//! Whether a value may be assigned to a target of `target`'s base type. A value that has
//! no type of its own (an aggregate, a string literal) takes the target's type; a
//! character literal may only take a character-like one, and only a universal numeric
//! literal converts implicitly.
bool Lowering::valueConforms(const VType& target, const Expr& value, const char* what,
                             bool checkShape) const {
    if (value.kind == Expr::CHAR_LIT) {
        if (!charLiteralFits(target, value.charValue)) {
            value.flp->v3error(std::string{"VHDL: "} + what
                               + " character literal does not have the target's type.");
            return false;
        }
        return true;
    }
    if (target.typeName.empty()) return true;
    // A concatenation takes its result type from the target context, so only the
    // target category matters here (IEEE 1076-2008 9.2.5)
    if (value.kind == Expr::BINARY && value.text == "&") {
        if (!target.isVector()) {
            value.flp->v3error(std::string{"VHDL: "} + what + " does not have the target's type.");
            return false;
        }
        return true;
    }
    // A fixed-point result has the exact bounds its operator gave it (IEEE 1076-2008
    // fixed_pkg), unlike the width an operator result is otherwise guessed to have
    const Expr* resultp = &value;
    while (resultp->kind == Expr::PAREN && resultp->a) resultp = resultp->a.get();
    const auto lowered = m_exprTypes.find(resultp);
    if (checkShape && !m_unfoldedBranch && lowered != m_exprTypes.end()
        && isFixedType(lowered->second.type) && isFixedType(target)
        && lowered->second.type.width != target.width) {
        value.flp->v3error(std::string{"VHDL: "} + what + " of type '"
                           + lowered->second.type.typeName
                           + "' does not have the target's length.");
        return false;
    }
    VType source;
    if (actualType(value, source) && !source.typeName.empty()) {
        // A universal integer literal takes any integer type, but not a physical type
        // (IEEE 1076-2008 9.3.6)
        if (source.kind == VType::INT && target.kind == VType::INT && target.typeName == "integer"
            && isNumericLiteral(value)) {
            return true;
        }
        if (source.kind == VType::INT && target.kind == VType::REAL && isNumericLiteral(value)) {
            return true;
        }
        // A universal real literal with an integral value takes an integer type, but
        // not a physical type
        if (source.kind == VType::REAL && target.kind == VType::INT
            && target.typeName == "integer") {
            double integral = 0.0;
            if (integralRealLiteral(value, integral)) return true;
        }
        // std_logic_arith declares each arithmetic operator on unsigned and signed operands,
        // unary ones too, with a std_logic_vector result as well, which the target then selects
        const bool arithmetic
            = (resultp->kind == Expr::BINARY
               && (resultp->text == "+" || resultp->text == "-" || resultp->text == "*"))
              || (resultp->kind == Expr::UNARY
                  && (resultp->text == "+" || resultp->text == "-" || resultp->text == "abs"));
        if (usesStd("std_logic_arith") && arithmetic
            && (source.typeName == "unsigned" || source.typeName == "signed")
            && target.isPredefinedVector() && target.signing == VSigning::NOSIGN
            && target.kwd == VBasicDTypeKwd::LOGIC) {
            return true;
        }
        // std_logic is the resolved subtype of std_ulogic (IEEE 1164)
        if (!baseTypesRelated(source.typeName, target.typeName)) {
            value.flp->v3error(std::string{"VHDL: "} + what + " of type '" + source.typeName
                               + "' does not have the target's base type '" + target.typeName
                               + "'.");
            return false;
        }
        // Only a simple designator has a width this pass can trust: a call or a
        // conversion is constrained by its context, and an operator result carries no
        // declared bounds. A name that is a function called without parentheses is a call.
        const bool bareCall = value.kind == Expr::NAME && !m_scope.count(value.text)
                              && m_subprograms.count(value.text);
        const bool sized = checkShape && !m_unfoldedBranch && !bareCall
                           && (value.kind == Expr::NAME || value.kind == Expr::SELECTED
                               || value.kind == Expr::SLICE);
        if (sized && !sameShape(target, source)) {
            value.flp->v3error(std::string{"VHDL: "} + what + " of type '" + source.typeName
                               + "' does not have the target's length.");
            return false;
        }
        return true;
    }
    VType::Kind sourceKind;
    if (!actualKind(value, sourceKind)) return true;
    // A bare enumeration literal is typed by the target. Reject one that the target
    // type does not declare; a shared literal name stays a valid choice (IEEE 1076-2008
    // 12.5)
    if (target.kind == VType::ENUM && value.kind == Expr::NAME && !target.declares(value.text)) {
        value.flp->v3error(std::string{"VHDL: "} + what
                           + " uses an enumeration literal of another type.");
        return false;
    }
    if (!kindAccepts(target.kind, sourceKind)) {
        value.flp->v3error(std::string{"VHDL: "} + what + " does not have the target's type.");
        return false;
    }
    return true;
}

//! Whether a type conversion relates its target and operand. Arrays convert to arrays with
//! the same element type, numeric types to numeric types, and a subtype to its base; a
//! conversion between unrelated types is an error (IEEE 1076-2008 9.3.6).
bool Lowering::conversionRelated(const VType& target, const VType& source) {
    const bool targetNumeric = target.kind == VType::INT || target.kind == VType::REAL;
    const bool sourceNumeric = source.kind == VType::INT || source.kind == VType::REAL;
    if (targetNumeric && sourceNumeric) {
        // The predefined numeric types convert among themselves; a physical type only
        // converts to itself (IEEE 1076-2008 9.3.6)
        const auto builtinNumeric = [](const VType& type) {
            return type.typeName == "integer" || type.typeName == "real";
        };
        if (builtinNumeric(target) && builtinNumeric(source)) return true;
        return !target.typeName.empty() && target.typeName == source.typeName;
    }
    // An enumeration converts to and from its position number
    if ((target.kind == VType::ENUM && source.kind == VType::INT)
        || (target.kind == VType::INT && source.kind == VType::ENUM)) {
        return true;
    }
    if (target.typeName == "character" && source.kind == VType::INT) return true;
    if (target.isVector() && source.isVector()) return true;
    if (!target.typeName.empty() && !source.typeName.empty()) {
        if (baseTypesRelated(target.typeName, source.typeName)) return true;
    }
    // A literal or aggregate has no type of its own; the mark types it
    return source.typeName.empty();
}

//! Whether two operands of a logical operator have the same element type. VHDL allows
//! an array and a scalar of its element type, and a character literal is an element of
//! either a logic or a bit array (IEEE 1076-2008 9.2.2).
bool Lowering::logicalOperandsConform(const Expr& a, const Expr& b, const VType& aLowered,
                                      const VType& bLowered) const {
    // A comparison expression lowers to a logic bit but is a boolean; prefer the VHDL
    // type where the expression has one, and fall back to the lowered dtype otherwise
    VType aTyped;
    VType bTyped;
    const VType& aType = actualType(a, aTyped) ? aTyped : aLowered;
    const VType& bType = actualType(b, bTyped) ? bTyped : bLowered;
    const auto nonLogical = [](const VType& type) {
        return type.kind == VType::INT || type.kind == VType::REAL || type.kind == VType::ENUM
               || type.kind == VType::FILE || type.kind == VType::LINE;
    };
    if (nonLogical(aType) || nonLogical(bType)) {
        a.flp->v3error("VHDL: logical operator operand is not a logic or bit value.");
        return false;
    }
    // Two arrays must be of the same VHDL array type, not merely of the same element
    // kind: unsigned and std_logic_vector are unrelated (IEEE 1076-2008 9.2.2)
    if (aType.isVector() && bType.isVector() && !aType.typeName.empty() && !bType.typeName.empty()
        && !arrayBaseTypesRelated(aType.typeName, bType.typeName)) {
        a.flp->v3error("VHDL: logical operator operands do not have the same base type.");
        return false;
    }
    // boolean and std_logic are distinct enumeration types; a character literal is an
    // element of the logic or bit type beside it, never a boolean
    if ((a.kind == Expr::CHAR_LIT && bType.typeName == "boolean")
        || (b.kind == Expr::CHAR_LIT && aType.typeName == "boolean")) {
        a.flp->v3error("VHDL: logical operator operands do not have the same element type.");
        return false;
    }
    const auto elementName = [](const VType& type) -> std::string {
        if (type.kind == VType::ARRAY && type.elemp) return type.elemp->typeName;
        if (type.kind == VType::VECTOR) {
            return type.kwd == VBasicDTypeKwd::BIT ? "bit" : "std_ulogic";
        }
        return type.typeName;
    };
    // A character literal is a logic or bit element, whichever the other operand needs
    const std::string aName = a.kind == Expr::CHAR_LIT ? "" : elementName(aType);
    const std::string bName = b.kind == Expr::CHAR_LIT ? "" : elementName(bType);
    if (!aName.empty() && !bName.empty() && !baseTypesRelated(aName, bName)) {
        a.flp->v3error("VHDL: logical operator operands do not have the same element type.");
        return false;
    }
    return true;
}

//! Whether two operands of a relational operator have related base types. A numeric
//! vector compares with an integer only where a package defines that operator; a scalar
//! logic value and a number are unrelated (IEEE 1076-2008 9.2.3, 12.5).
bool Lowering::relationalOperandsConform(const Expr& a, const Expr& b) const {
    VType aType;
    VType bType;
    const bool aKnown = actualType(a, aType);
    const bool bKnown = actualType(b, bType);
    if (a.kind == Expr::CHAR_LIT || b.kind == Expr::CHAR_LIT) {
        // A character literal compares with a logic/bit scalar, a character, or an
        // enumeration type that declares it (IEEE 1076-2008 9.2.3, 12.5)
        if (a.kind == Expr::CHAR_LIT && b.kind == Expr::CHAR_LIT) return true;
        const Expr& literal = a.kind == Expr::CHAR_LIT ? a : b;
        const Expr& other = a.kind == Expr::CHAR_LIT ? b : a;
        const bool otherKnown = a.kind == Expr::CHAR_LIT ? bKnown : aKnown;
        const VType& otherType = a.kind == Expr::CHAR_LIT ? bType : aType;
        // An element of a string loses the character type name in the packed model; its
        // declared array still says every element is a character
        bool characterElement = false;
        if ((other.kind == Expr::INDEX || other.kind == Expr::SLICE) && other.a) {
            VType prefixType;
            if (typeOfDesignator(*other.a, prefixType)) {
                characterElement = prefixType.kind == VType::ARRAY && prefixType.elemWidth == 8
                                   && (!prefixType.elemp || prefixType.elemp->typeName.empty()
                                       || prefixType.elemp->typeName == "character");
            }
        }
        if (otherKnown && !characterElement && !charLiteralFits(otherType, literal.charValue)) {
            literal.flp->v3error("VHDL: relational operator compares a character with "
                                 "an unrelated type.");
            return false;
        }
        return true;
    }
    if (!aKnown || !bKnown) return true;
    const bool aNumeric = aType.kind == VType::INT || aType.kind == VType::REAL;
    const bool bNumeric = bType.kind == VType::INT || bType.kind == VType::REAL;
    if (aNumeric && bNumeric) {
        if (aType.kind != bType.kind) {
            a.flp->v3error("VHDL: relational operator compares a real with an integer.");
            return false;
        }
        if (aType.kind == VType::INT && !aType.typeName.empty() && !bType.typeName.empty()
            && aType.typeName != bType.typeName) {
            a.flp->v3error("VHDL: relational operator operands do not have the same base type.");
            return false;
        }
        return true;
    }
    if (aNumeric || bNumeric) {
        const VType& other = aNumeric ? bType : aType;
        if (other.isVector()) {
            const bool numericVector = other.typeName == "unsigned" || other.typeName == "signed"
                                       || other.typeName == "u_unsigned"
                                       || other.typeName == "u_signed";
            if (numericVector) return true;
            const bool logicVector
                = other.typeName == "std_logic_vector" || other.typeName == "std_ulogic_vector";
            if (logicVector
                && (usesStd("std_logic_arith") || usesStd("std_logic_unsigned")
                    || usesStd("std_logic_signed") || usesStd("numeric_std_unsigned")
                    || usesStd("numeric_std_signed"))) {
                return true;
            }
            if (other.typeName.empty()) return true;
        }
        a.flp->v3error("VHDL: relational operator operands do not have the same base type.");
        return false;
    }
    if (aType.isVector() && bType.isVector()) {
        // std_logic_arith declares comparisons between its signed and unsigned
        // vectors, and between either and an integer; numeric_std does not
        const auto numericVector = [](const std::string& name) {
            return name == "unsigned" || name == "signed" || name == "u_unsigned"
                   || name == "u_signed";
        };
        if (numericVector(aType.typeName) && numericVector(bType.typeName)
            && (usesStd("std_logic_arith") || usesStd("std_logic_unsigned")
                || usesStd("std_logic_signed"))) {
            return true;
        }
        // Otherwise both operands must be of one VHDL array type (or closely related
        // logic subtypes); std_logic_vector and unsigned are unrelated (IEEE 1076-2008
        // 9.2.3)
        if (!aType.typeName.empty() && !bType.typeName.empty()
            && !baseTypesRelated(aType.typeName, bType.typeName)) {
            a.flp->v3error("VHDL: relational operator operands do not have the same base type.");
            return false;
        }
        return true;
    }
    if (aType.isVector() || bType.isVector()) {
        a.flp->v3error("VHDL: relational operator compares an array with a scalar.");
        return false;
    }
    if (!aType.typeName.empty() && !bType.typeName.empty()
        && !baseTypesRelated(aType.typeName, bType.typeName)) {
        a.flp->v3error("VHDL: relational operator operands do not have the same base type.");
        return false;
    }
    return true;
}

//! Whether every actual of a call can be associated with the formal it fills. A caller asks
//! only to choose between declarations that already accept the actuals' count and names.
bool Lowering::formalsAccept(const Expr& call, const SubprogramRef& ref) const {
    const std::vector<std::pair<const FormalDecl*, std::string>> slots = formalSlots(*ref.declp);
    const ScopeSave& scope = declaredScope(ref);  // Where the marks of the formals are written
    std::size_t positional = 0;
    for (std::size_t i = 0; i < call.actualCount(); ++i) {
        const Expr* const actualp = call.actualp(i);
        if (!actualp) return true;
        const std::string formal = i < call.formalNames.size() ? call.formalNames[i] : "";
        const FormalDecl* formalp = nullptr;
        if (formal.empty()) {
            if (positional >= slots.size()) return true;
            formalp = slots[positional++].first;
        } else {
            for (const auto& slot : slots) {
                if (slot.second == formal) formalp = slot.first;
            }
            if (!formalp) return true;
        }
        VType aType;
        VType fType;
        const bool formalKnown = formalType(formalp->type, fType, &scope);
        // A character literal is an overloaded enumeration literal whose type comes from
        // its context (IEEE 1076-2008 9.3.2, 5.2.2.1), so only a formal that can take one
        // accepts this actual
        if (actualp->kind == Expr::CHAR_LIT) {
            if (!formalKnown || charLiteralFits(fType, actualp->charValue)) { continue; }
            return false;
        }
        if (formalKnown && actualType(*actualp, aType)) {
            if (!typesMatch(fType, aType)) {
                // A universal integer literal takes any integer subtype
                // (IEEE 1076-2008 9.3.6)
                if (fType.kind == VType::INT && fType.typeName == "integer"
                    && aType.kind == VType::INT && isNumericLiteral(*actualp)) {
                    continue;
                }
                return false;
            }
            continue;
        }
        VType::Kind aKind;
        if (!formalKnown || !actualKind(*actualp, aKind)) continue;
        if (!kindAccepts(fType.kind, aKind)) return false;
    }
    return true;
}

//! Whether every known actual has exactly the base type of its formal, which picks one
//! declaration when the category-level test left several.
bool Lowering::formalsExact(const Expr& call, const SubprogramRef& ref) const {
    const std::vector<std::pair<const FormalDecl*, std::string>> slots = formalSlots(*ref.declp);
    const ScopeSave& scope = declaredScope(ref);
    std::size_t positional = 0;
    for (std::size_t i = 0; i < call.actualCount(); ++i) {
        const Expr* const actualp = call.actualp(i);
        if (!actualp) return false;
        const std::string formal = i < call.formalNames.size() ? call.formalNames[i] : "";
        const FormalDecl* formalp = nullptr;
        if (formal.empty()) {
            if (positional >= slots.size()) return false;
            formalp = slots[positional++].first;
        } else {
            for (const auto& slot : slots) {
                if (slot.second == formal) formalp = slot.first;
            }
            if (!formalp) return false;
        }
        VType aType;
        VType fType;
        if (!actualType(*actualp, aType) || !formalType(formalp->type, fType, &scope))
            return false;
        // An integer actual does not match a real formal exactly (IEEE 1076-2008 6.5.7.1): a
        // universal integer literal or an integer object takes the integer overload when
        // both are visible (IEEE 1076-2008 12.5)
        if (fType.kind == VType::REAL && aType.kind == VType::INT) return false;
        if (!typesMatch(fType, aType)) return false;
    }
    return true;
}

//! Whether a user declaration of a call's name hides the standard function of that name.
//! It does when it takes the actuals; a name that no standard function has always does.
//! Otherwise the call is the standard function's (IEEE 1076-2008 12.5), as an overload
//! like numeric_std's to_unsigned or resize does not take a call meant for the standard one.
bool Lowering::userDeclarationShadows(const Expr& call) const {
    const std::string& name = call.a->text;
    if (!isIntrinsic(name) && !isConversion(name) && !isFixedFunction(name)
        && !isToStringFunction(name)) {
        return true;
    }
    for (const SubprogramRef* const refp : visibleSubprograms(name)) {
        std::string why;
        if (subprogramMatches(call, *refp->declp, why) && formalsAccept(call, *refp)) {
            return true;
        }
    }
    return false;
}

//! Whether an expression is a call or an operator, whose declaration its result type may pick
bool Lowering::choosesByResult(const Expr& expr) const {
    const Expr* exprp = &expr;
    while (exprp->kind == Expr::PAREN && exprp->a) exprp = exprp->a.get();
    if (exprp->kind == Expr::BINARY || exprp->kind == Expr::CALL) return true;
    if (exprp->kind == Expr::NAME) return !visibleSubprograms(exprp->text).empty();
    return exprp->kind == Expr::INDEX && exprp->a
           && (exprp->a->kind == Expr::SELECTED || !visibleSubprograms(exprp->a->text).empty());
}

//! The base type of a mark as the context of an expression that needs one to pick a
//! declaration, or to take a literal of logic characters as others; null for any other.
//! The type may leave the bounds open.
const VType* Lowering::baseContext(const Expr& expr, const TypeSpec& mark, VType& base,
                                   const ScopeSave* scopep) const {
    const Expr* exprp = &expr;
    while (exprp->kind == Expr::PAREN && exprp->a) exprp = exprp->a.get();
    // The null string has no characters to take
    const bool literal = (exprp->kind == Expr::BITS_LIT || exprp->kind == Expr::STRING_LIT)
                         && !exprp->spelling.empty();
    if (!(literal || choosesByResult(expr)) || !formalType(mark, base, scopep)) return nullptr;
    return !literal || isCharacterArray(base) || isEnumArray(&base) ? &base : nullptr;
}

//! The user-defined operators an infix or prefix expression may call: their formals take the
//! operands and the context takes their result. An operand without a type of its own, such as
//! an aggregate, leaves the choice to the other one.
std::vector<const Lowering::SubprogramRef*> Lowering::userOperators(const Expr& expr,
                                                                    const VType* contextp) const {
    std::vector<const SubprogramRef*> matches;
    const std::vector<const SubprogramRef*> visible = visibleSubprograms(expr.text);
    if (visible.empty() || !expr.a) return matches;
    const std::array<const Expr*, 2> operands{expr.a.get(), expr.b.get()};
    const std::size_t count = expr.b ? 2 : 1;
    std::array<VType, 2> actuals;
    std::array<bool, 2> known{};
    for (std::size_t i = 0; i < count; ++i) known[i] = actualType(*operands[i], actuals[i]);
    // Two untyped operands are resolvable only when both are sized literals; a
    // pair of conversions or calls keeps its built-in operator.
    const auto sized = [](const Expr* operandp) {
        return operandp && operandp->kind == Expr::BITS_LIT && !operandp->bits.empty();
    };
    if (!known[0] && !known[1] && !(sized(operands[0]) && sized(operands[1]))) return matches;
    for (const SubprogramRef* const refp : visible) {
        const SubprogramDecl* const subp = refp->declp;
        if (subp->kind != SubprogramDecl::FUNCTION || !subp->hasBody || subp->impure) continue;
        const std::vector<std::pair<const FormalDecl*, std::string>> slots = formalSlots(*subp);
        if (slots.size() != count) continue;
        const ScopeSave& scope = declaredScope(*refp);
        bool takes = true;
        for (std::size_t i = 0; takes && i < count; ++i) {
            VType formal;
            VType::Kind kind;
            takes = formalType(slots[i].first->type, formal, &scope)
                    && (known[i]
                            ? typesMatch(formal, actuals[i])
                            : !actualKind(*operands[i], kind) || kindAccepts(formal.kind, kind));
        }
        VType returnType;
        if (takes && contextp && formalType(subp->returnType, returnType, &scope)) {
            takes = sameBaseType(returnType, *contextp);
        }
        if (takes) matches.push_back(refp);
    }
    return matches;
}

//! A user-defined infix or prefix operator whose formals match the operands
AstNodeExpr* Lowering::lowerUserOperator(const Expr& expr, const VType* contextp, bool& found) {
    std::vector<const SubprogramRef*> matches = userOperators(expr, contextp);
    // A formal's base type has no constraint width, so compare a bit-string literal
    // against the width its full type spec gives.
    const auto otherWidth = [this](const Expr* operandp, const FormalDecl& formal) {
        VType exact;
        return operandp && operandp->kind == Expr::BITS_LIT && !operandp->bits.empty()
               && !isUnconstrainedVectorMark(formal.type) && resolveType(formal.type, exact)
               && exact.width > 0 && exact.width != static_cast<int>(operandp->bits.size());
    };
    matches.erase(std::remove_if(matches.begin(), matches.end(),
                                 [&](const SubprogramRef* const refp) {
                                     const auto slots = formalSlots(*refp->declp);
                                     return otherWidth(expr.a.get(), *slots.front().first)
                                            || otherWidth(expr.b.get(), *slots.back().first);
                                 }),
                  matches.end());
    found = !matches.empty();
    if (!found) return nullptr;
    if (matches.size() > 1) {
        expr.flp->v3error("VHDL: operator '" + expr.text + "' is ambiguous for "
                          + (expr.b ? "these operands." : "this operand."));
        return nullptr;
    }
    Expr call{Expr::CALL};
    call.flp = expr.flp;
    call.text = expr.text;
    call.spelling = expr.spelling;
    call.args.push_back(cloneExpr(*expr.a));
    if (expr.b) call.args.push_back(cloneExpr(*expr.b));
    return lowerFunctionCall(call, contextp, matches.front());
}

void Lowering::captureBaseFor(const SubprogramRef& ref, ScopeSave& base, InlineEnv& env) {
    // An active inlining also captures its bindings
    if (ref.frame >= 0 && m_inlineFrames[ref.frame].envp) {
        env = cloneInlineEnv(*m_inlineFrames[ref.frame].envp);
    }
    base = declaredScope(ref);
    // The signals of the parent are variables of another module
    const bool own = !ref.scopep || ref.scopep == &m_moduleScope
                     || std::any_of(m_localParts.begin(), m_localParts.end(),
                                    [&](const ScopeSave& part) { return &part == ref.scopep; });
    if (!own) {
        base.scope.clear();
        base.aliases.clear();
    }
}

void Lowering::hideFormals(const SubprogramDecl& subp) {
    for (const FormalDecl& formal : subp.formals) {
        for (const auto& name : formal.names) hideOuterName(name.first);
    }
}

const Lowering::ScopeSave& Lowering::declaredScope(const SubprogramRef& ref) const {
    if (ref.frame >= 0) return m_inlineFrames[ref.frame].liveScope;
    if (ref.unit.empty()) return *ref.scopep;
    return ref.unit == m_unitName ? m_moduleScope : packageScope(ref.unit);
}

Lowering::InlineEnv Lowering::cloneInlineEnv(const InlineEnv& env) {
    InlineEnv out;
    for (const auto& entry : env) {
        out[entry.first] = entry.second;
        out[entry.first].exprp = entry.second.exprp->cloneTree(false);
    }
    return out;
}

void Lowering::deleteInlineEnv(InlineEnv& env) {
    for (auto& entry : env) entry.second.exprp->deleteTree();
    env.clear();
}

AstNodeExpr* Lowering::inlineBinding(FileLine* flp, const std::string& name, bool write) const {
    const InlineEnv& bindings = activeEnv();
    const auto it = bindings.find(name);
    if (it == bindings.end()) return nullptr;
    const InlineBinding& binding = it->second;
    if (write && !binding.lvalue) {
        flp->v3error("VHDL: cannot assign to formal argument '" + name + "'.");
        return nullptr;
    }
    if (!write && !binding.readable) {
        flp->v3error("VHDL: out mode parameter '" + name
                     + "' may not be read before the procedure returns.");
        return nullptr;
    }
    AstNodeExpr* const clonep = binding.exprp->cloneTree(false);
    if (binding.lvalue) {
        // Only the designated object is read or written; an index or slice expression
        // inside the designator is read whichever way the designator goes
        if (AstVarRef* const refp = VN_CAST(clonep->baseFromp(true), VarRef)) {
            refp->access(write ? VAccess::WRITE : VAccess::READ);
        }
    }
    return clonep;
}

void Lowering::bindName(InlineEnv& env, const std::string& name, InlineBinding&& binding) {
    InlineBinding& slot = env[name];
    if (slot.exprp) slot.exprp->deleteTree();
    slot = std::move(binding);
}

//! Whether a mark is a predefined vector type written without bounds
static bool isPredefinedUnconstrained(const TypeSpec& spec) {
    const std::string& mark = spec.mark;
    return !spec.hasRange && spec.constraintMark.empty() && spec.indexConstraints.empty()
           && (mark == "std_logic_vector" || mark == "std_ulogic_vector" || mark == "bit_vector"
               || mark == "unsigned" || mark == "signed" || mark == "u_unsigned"
               || mark == "u_signed");
}

//! Resolve the types of the formals and lower the defaults of those without an actual, in
//! the scope the subprogram is declared in
bool Lowering::evalFormalDecls(const SubprogramDecl& sub, const std::set<std::string>& given,
                               const ScopeSave& base, InlineEnv& env,
                               std::map<const FormalDecl*, VType>& types, InlineEnv& defaults) {
    const ScopeGuard guard{*this};
    restoreScope(base);
    VL_RESTORER(m_inlinep);
    m_inlinep = &env;
    for (const FormalDecl& formal : sub.formals) {
        for (const auto& name : formal.names) {
            if (given.count(name.first)) {
                VType type;
                if (!types.count(&formal) && !isPredefinedUnconstrained(formal.type)
                    && resolveType(formal.type, type)) {
                    types[&formal] = type;
                }
                continue;
            }
            // resolveCall matched the call, so a formal without an actual has a default
            UASSERT_OBJ(formal.init, formal.flp, "Formal without an actual or a default");
            // An aggregate or a literal default takes its shape from the formal's own type
            VType formalType;
            const bool aggregateInit = formal.init->kind == Expr::AGG_POSITIONAL
                                       || formal.init->kind == Expr::AGG_NAMED
                                       || formal.init->kind == Expr::AGG_OTHERS;
            const bool literalInit
                = formal.init->kind == Expr::BITS_LIT && !isPredefinedUnconstrained(formal.type);
            const bool typed = (aggregateInit || literalInit)
                               && resolveType(formal.type, formalType) && formalType.width > 0;
            AstNodeExpr* const initp = lowerExpr(
                *formal.init,
                typed ? &formalType : baseContext(*formal.init, formal.type, formalType));
            if (!initp) return false;
            InlineBinding binding{initp, false, true, VType{}, nullptr};
            binding.type = typed ? formalType
                           : formal.type.mark == "string"
                               ? stringType(formal.flp, initp->width() / 8)
                               : typeOfLowered(*formal.init, initp);
            bindName(defaults, name.first, std::move(binding));
        }
    }
    return true;
}

//! Bind the actuals of a call, or the defaults of the formals without one, over the bindings
//! the callee captures; `base` is the scope its declaration is written in
bool Lowering::bindSubprogramFormals(const Expr& call, const SubprogramDecl& sub,
                                     const ScopeSave& base, InlineEnv& env, AstNodeStmt*& prologsp,
                                     AstNodeStmt*& epilogsp, bool lvalueFormals, bool concurrent) {
    std::vector<std::pair<const FormalDecl*, std::string>> slots;
    for (const FormalDecl& formal : sub.formals)
        for (const auto& name : formal.names) slots.emplace_back(&formal, name.first);
    std::size_t positional = 0;
    for (std::size_t i = 0; i < call.args.size(); ++i)
        if (i >= call.formalNames.size() || call.formalNames[i].empty()) ++positional;
    if (positional > slots.size()) {
        unsupportedError(call.flp, "more actuals than formals in call to '" + sub.name + "'");
        return false;
    }
    std::set<std::string> given;  // Formals with an actual
    for (std::size_t s = 0; s < positional; ++s) given.insert(slots[s].second);
    given.insert(call.formalNames.begin(), call.formalNames.end());
    // The marks and defaults of the formals are written in the declaration, so its scope
    // gives them their meaning; only the actuals belong to the caller
    std::map<const FormalDecl*, VType> formalTypes;
    InlineEnv defaults;
    if (!evalFormalDecls(sub, given, base, env, formalTypes, defaults)) {
        deleteInlineEnv(defaults);
        return false;
    }
    for (auto& entry : defaults) bindName(env, entry.first, std::move(entry.second));
    for (std::size_t i = 0; i < call.args.size(); ++i) {
        const bool named = i < call.formalNames.size() && !call.formalNames[i].empty();
        if (named && i < positional) {
            unsupportedError(call.flp, "positional actual after a named one");
            return false;
        }
        const std::string formalName = named ? call.formalNames[i] : slots[i].second;
        const FormalDecl* formalp = nullptr;
        for (const auto& slot : slots)
            if (slot.second == formalName) {
                formalp = slot.first;
                break;
            }
        if (!formalp) {
            unsupportedError(call.flp,
                             "no formal named '" + formalName + "' in '" + sub.name + "'");
            return false;
        }
        if (!lvalueFormals && formalp->mode != PortMode::IN) {
            unsupportedError(formalp->flp, "function formal not in mode in");
            return false;
        }
        // Out and inout parameters, and variables, bind the actual's location itself
        const bool asLvalue
            = lvalueFormals
              && (formalp->mode != PortMode::IN || formalp->cls == FormalDecl::VARIABLE);
        const Expr& actual = *call.args[i];
        if (formalp->cls == FormalDecl::SIGNAL
            && (actual.kind == Expr::BINARY || actual.kind == Expr::UNARY
                || actual.kind == Expr::CHAR_LIT || actual.kind == Expr::BITS_LIT)) {
            actual.flp->v3error("VHDL: actual of signal parameter '" + formalName
                                + "' is not the name of a signal (IEEE 1076-2008 4.2.2.1).");
            return false;
        }
        VType formalType;
        const std::string& formalMark = formalp->type.mark;
        const bool predefinedUnconstrained = isPredefinedUnconstrained(formalp->type);
        bool haveFormalType = false;
        const auto resolvedIt = formalTypes.find(formalp);
        if (resolvedIt != formalTypes.end()) {
            formalType = resolvedIt->second;
            if (formalType.isVector() && formalType.width <= 0) {
                // An unconstrained array formal takes its bounds from the actual: an
                // aggregate names its own range (IEEE 1076-2008 9.3.3.3), while a name
                // brings its own through typeOfDesignator below
                constrainAggregateType(actual, formalType);
                haveFormalType = formalType.width > 0;
            } else {
                haveFormalType = formalType.isVector() || formalType.dtp != nullptr;
            }
        }
        const VType* ctxp = haveFormalType ? &formalType : nullptr;
        // A literal's characters do not say what it is: the formal does
        if (predefinedUnconstrained && actual.kind == Expr::BITS_LIT && !actual.bits.empty()) {
            formalType
                = sizedLiteralType(actual.flp, formalMark, static_cast<int>(actual.bits.size()));
            ctxp = &formalType;
        } else if (formalMark == "string" && !haveFormalType) {
            formalType = stringType(actual.flp, 0);
            ctxp = &formalType;
        }
        VType pickBase;
        const VType* const pickp
            = ctxp ? ctxp : baseContext(actual, formalp->type, pickBase, &base);
        // An empty literal is the null string, with the value an empty string generic has
        const bool nullString = formalMark == "string" && !asLvalue
                                && actual.kind == Expr::STRING_LIT && actual.spelling.empty();
        AstNodeExpr* actualp = nullString ? makeStringConst(actual.flp, "")
                               : asLvalue ? lowerDesignator(actual, true)
                                          : lowerExpr(actual, pickp);
        if (!actualp) return false;
        InlineBinding binding{actualp, asLvalue, true, VType{}, nullptr};
        binding.constant = !asLvalue;
        // The actual's VHDL type first: an array's element width and index bounds are gone
        // from its data type, and a formal indexing the actual needs both
        const bool haveActualType = typeOfDesignator(actual, binding.type);
        // A string formal's element is a character whatever the actual is; a null actual
        // has no element to take that width from, and a packed fallback type would give
        // the formal one-bit elements
        if (formalMark == "string"
            && !(haveActualType && binding.type.kind == VType::ARRAY
                 && binding.type.elemWidth == 8)) {
            binding.type = stringType(formalp->flp, actualp->width() / 8);
            binding.type.runtimeBounds = typeOfLowered(actual, actualp).runtimeBounds;
        } else if (!haveActualType) {
            if (ctxp) {
                binding.type = *ctxp;
            } else {
                binding.type = typeOfLowered(actual, actualp);
                // The actual is an aggregate or another untyped value: its base type is
                // the formal's, and only its bounds come from the value
                VType formalBase;
                if (this->formalType(formalp->type, formalBase, &base)
                    && !formalBase.typeName.empty()) {
                    binding.type.typeName = formalBase.typeName;
                    binding.type.signing = formalBase.signing;
                    binding.type.kwd = formalBase.kwd;
                }
            }
        }
        // A scalar formal keeps its declared subtype: case coverage and attributes see
        // the formal's bounds, not the actual's narrower ones.
        if (haveFormalType && !formalType.isVector()) binding.type = formalType;
        // A constrained array formal indexes by its own bounds, whatever the actual's are
        // (IEEE 1076-2008 5.3.2.2); an unconstrained one takes the actual's
        if (haveFormalType && formalType.isVector() && binding.type.isVector()
            && formalType.width > 0 && formalType.length() == binding.type.length()) {
            binding.type.left = formalType.left;
            binding.type.right = formalType.right;
            binding.type.ascending = formalType.ascending;
            binding.type.runtimeBounds = false;
        } else if (!takeOrigin(actual, binding.type)) {
            binding.exprp->deleteTree();
            return false;
        }
        if (asLvalue && formalp->mode == PortMode::OUT && formalp->cls == FormalDecl::SIGNAL) {
            // Reading an out signal formal before return would see the actual's old value
            binding.readable = false;
        }
        // An out variable is a copy that starts at its default value (IEEE 1076-2008 4.2.2.2),
        // as the body may read the actual through another name. A signal formal is the actual
        // itself, so the elements the body leaves alone keep their values (4.2.2.3). A
        // concurrent call's body drives the actual with continuous assignments, so a prologue
        // would add a second driver.
        if (asLvalue && formalp->mode == PortMode::OUT && !concurrent
            && formalp->cls != FormalDecl::SIGNAL) {
            FileLine* const pflp = formalp->flp;
            AstVar* const copyp = newInternalVar(
                pflp, "__Vproc_" + std::to_string(++m_procVarSeq) + "__" + formalName,
                actualp->dtypep());
            m_modp->addStmtsp(copyp);
            // An array or record may be passed by reference instead, and both GHDL and NVC do:
            // the elements the body leaves alone keep the actual's values
            AstNodeExpr* defp = nullptr;
            if (binding.type.isVector() || binding.type.kind == VType::RECORD) {
                defp = actualp->cloneTree(false);
                defp->foreach([](AstVarRef* refp) { refp->access(VAccess::READ); });
            } else {
                defp = resizeExpr(makeDefaultValue(pflp, binding.type), binding.type, pflp);
            }
            prologsp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(
                prologsp,
                newVariableAssign(pflp, new AstVarRef{pflp, copyp, VAccess::WRITE}, defp));
            epilogsp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(
                epilogsp,
                newVariableAssign(pflp, actualp, new AstVarRef{pflp, copyp, VAccess::READ}));
            binding.exprp = new AstVarRef{pflp, copyp, VAccess::WRITE};
        }
        bindName(env, formalName, std::move(binding));
    }
    return true;
}

//! `read`/`hread` take one value of `width` bits from the front of a line and leave
//! the rest of it unread, which is what GHDL and nvc both do
bool fileReadValue(const std::string& line, size_t& pos, int width, bool hex, std::string& bits) {
    const size_t want = hex ? static_cast<size_t>((width + 3) / 4) : static_cast<size_t>(width);
    std::string found;
    size_t i = pos;
    while (found.size() < want && i < line.size()) {
        const char c = line[i];
        const bool ok = hex ? std::isxdigit(static_cast<unsigned char>(c)) != 0
                            : std::strchr("01xXzZwWlLhH-", c) != nullptr;
        if (!ok) break;
        found += c;
        ++i;
    }
    if (found.empty()) return false;
    pos = i;
    bits.clear();
    for (const char c : found) {
        if (!hex) {
            bits += (c == '1' || c == 'H' || c == 'h') ? '1' : '0';
            continue;
        }
        const int v = std::isdigit(static_cast<unsigned char>(c))
                          ? c - '0'
                          : std::tolower(static_cast<unsigned char>(c)) - 'a' + 10;
        for (int b = 3; b >= 0; --b) bits += char('0' + ((v >> b) & 1));
    }
    // The value is right-aligned in the target, so keep its low bits
    if (static_cast<int>(bits.size()) > width) {
        bits.erase(0, bits.size() - static_cast<size_t>(width));
    }
    while (static_cast<int>(bits.size()) < width) bits.insert(bits.begin(), '0');
    return true;
}

bool Lowering::evalFileExpr(const Expr& expr, FileVal& out, FileVals& vals, FileReaders& files) {
    out = FileVal{};
    switch (expr.kind) {
    case Expr::INT_LIT: out.i = expr.intValue; return true;
    case Expr::TRUE_LIT: out.i = 1; return true;
    case Expr::FALSE_LIT: out.i = 0; return true;
    case Expr::BITS_LIT:
        out.bits = expr.bits;
        out.width = static_cast<int>(expr.bits.size());
        return true;
    case Expr::STRING_LIT: out.text = expr.spelling; return true;
    case Expr::NAME: {
        const auto it = vals.find(expr.text);
        if (it != vals.end()) {
            out = it->second;
            return true;
        }
        if (stringConstText(expr.text, out.text)) return true;
        return evalInt(expr, out.i);
    }
    case Expr::PAREN: return evalFileExpr(*expr.a, out, vals, files);
    case Expr::UNARY: {
        FileVal operand;
        if (!evalFileExpr(*expr.a, operand, vals, files)) return false;
        out.i = expr.text == "-" ? -operand.i : operand.i;
        return true;
    }
    case Expr::BINARY: {
        FileVal lhs;
        FileVal rhs;
        if (!evalFileExpr(*expr.a, lhs, vals, files)) return false;
        if (!evalFileExpr(*expr.b, rhs, vals, files)) return false;
        const std::string& op = expr.text;
        if (op == "+") {
            out.i = lhs.i + rhs.i;
        } else if (op == "-") {
            out.i = lhs.i - rhs.i;
        } else if (op == "*") {
            out.i = lhs.i * rhs.i;
        } else if (op == "/" && rhs.i) {
            out.i = lhs.i / rhs.i;
        } else if (op == "mod" && rhs.i) {
            out.i = lhs.i % rhs.i;
        } else {
            return false;
        }
        return true;
    }
    case Expr::INDEX:
        // `endfile(f)`: whether the file has no line left to read
        if (expr.a && expr.a->kind == Expr::NAME && expr.a->text == "endfile"
            && expr.args.size() == 1 && expr.args[0]->kind == Expr::NAME) {
            const auto it = files.find(expr.args[0]->text);
            out.i = it == files.end() || it->second.eof ? 1 : 0;
            return true;
        }
        return false;
    default: return false;
    }
}

bool Lowering::fileAssign(const Stmt& stmt, FileVal& value, FileVals& vals, FileReaders& files) {
    const Expr& target = *stmt.target;
    if (target.kind == Expr::NAME) {
        FileVal& slot = vals[target.text];
        if (!value.bits.empty()) {
            if (!slot.width) slot.width = value.width;
            slot.bits = value.bits;
            return true;
        }
        slot = value;
        return true;
    }
    // An element of an image: it is kept by index, and placed in the packed value
    // once the bounds of the array it belongs to are known
    if (target.kind == Expr::INDEX && target.a && target.a->kind == Expr::NAME
        && target.args.size() == 1 && !value.bits.empty()) {
        FileVal index;
        if (!evalFileExpr(*target.args[0], index, vals, files)) return false;
        FileVal& slot = vals[target.a->text];
        slot.width = static_cast<int>(value.bits.size());
        slot.elems[static_cast<size_t>(index.i)] = value.bits;
        return true;
    }
    unsupportedError(stmt.flp, "assignment target in a subprogram that reads a file");
    return false;
}

bool Lowering::fileCall(const Stmt& stmt, FileVals& vals, FileReaders& files) {
    const Expr& call = *stmt.value;
    // A predefined file operation is written like a call, and parses like an index
    std::string name;
    if (call.kind == Expr::CALL) {
        name = call.text;
    } else if (call.kind == Expr::INDEX && call.a && call.a->kind == Expr::NAME) {
        name = call.a->text;
    }
    if (call.args.size() != 2 || call.args[0]->kind != Expr::NAME
        || call.args[1]->kind != Expr::NAME) {
        unsupportedError(stmt.flp, "file operation with unexpected arguments");
        return false;
    }
    const std::string& file = call.args[0]->text;
    const std::string& var = call.args[1]->text;
    if (name == "readline") {
        const auto it = files.find(file);
        if (it == files.end() || !it->second.in.is_open()) {
            unsupportedError(stmt.flp, "read of a file that is not open");
            return false;
        }
        std::string line;
        if (!std::getline(it->second.in, line)) {
            it->second.eof = true;
            return false;
        }
        it->second.eof = false;
        // A line variable holds the text, and its cursor in i
        FileVal& slot = vals[var];
        slot.text = line;
        slot.i = 0;
        slot.bits.clear();
        return true;
    }
    if (name != "read" && name != "hread") {
        unsupportedError(stmt.flp, "file operation '" + name + "'");
        return false;
    }
    const auto lineIt = vals.find(file);
    if (lineIt == vals.end()) {
        unsupportedError(stmt.flp, "read from a line that was never filled");
        return false;
    }
    // The width is the target's, not the line's: the line holds text only
    const int width = vals[call.args[1]->text].width;
    if (width <= 0) {
        unsupportedError(stmt.flp, "read into a value of unknown width");
        return false;
    }
    std::string bits;
    size_t pos = static_cast<size_t>(lineIt->second.i);
    if (!fileReadValue(lineIt->second.text, pos, width, name == "hread", bits)) {
        unsupportedError(stmt.flp, "read past the end of a line");
        return false;
    }
    lineIt->second.i = static_cast<int64_t>(pos);
    FileVal& slot = vals[call.args[1]->text];
    slot.bits = bits;
    slot.width = width;
    return true;
}

bool Lowering::evalFileStmts(const std::vector<StmtP>& stmts, FileVal& result, bool& returned,
                             bool& exited, FileVals& vals, FileReaders& files) {
    for (const StmtP& stmtp : stmts) {
        if (!stmtp) continue;
        const Stmt& stmt = *stmtp;
        if (stmt.kind == Stmt::RETURN) {
            if (!stmt.value || !evalFileExpr(*stmt.value, result, vals, files)) return false;
            returned = true;
            return true;
        }
        if (stmt.kind == Stmt::VAR_ASSIGN) {
            FileVal value;
            if (!stmt.value || !evalFileExpr(*stmt.value, value, vals, files)) return false;
            if (!fileAssign(stmt, value, vals, files)) return false;
            continue;
        }
        if (stmt.kind == Stmt::CALL) {
            if (!fileCall(stmt, vals, files)) return false;
            continue;
        }
        if (stmt.kind == Stmt::FOR) {
            FileVal lo;
            FileVal hi;
            if (!stmt.b || !stmt.c || !evalFileExpr(*stmt.b, lo, vals, files)
                || !evalFileExpr(*stmt.c, hi, vals, files)) {
                unsupportedError(stmt.flp, "loop in a subprogram that reads a file");
                return false;
            }
            for (int64_t k = lo.i; stmt.rangeAscending ? k <= hi.i : k >= hi.i;
                 stmt.rangeAscending ? ++k : --k) {
                FileVal& loopVar = vals[stmt.loopVar];
                loopVar = FileVal{};
                loopVar.i = k;
                bool bodyReturned = false;
                bool bodyExited = false;
                if (!evalFileStmts(stmt.body, result, bodyReturned, bodyExited, vals, files)) {
                    return false;
                }
                if (bodyReturned) {
                    returned = true;
                    return true;
                }
                if (bodyExited) break;
            }
            continue;
        }
        if (stmt.kind == Stmt::EXIT) {
            FileVal cond;
            cond.i = 1;
            if (stmt.value && !evalFileExpr(*stmt.value, cond, vals, files)) return false;
            if (cond.i) {
                exited = true;
                return true;
            }
            continue;
        }
        if (stmt.kind == Stmt::REPORT || stmt.kind == Stmt::ASSERT) continue;
        unsupportedError(stmt.flp, "statement in a subprogram that reads a file");
        return false;
    }
    return true;
}

AstNodeExpr* Lowering::evalFileInit(const SubprogramDecl& subp, const Expr& call,
                                    const ScopeSave& base) {
    FileVals vals;
    FileReaders files;
    // Bind the formals: a string one takes the actual's text, the rest its value
    for (size_t i = 0; i < subp.formals.size() && i < call.args.size(); ++i) {
        const FormalDecl& formal = subp.formals[i];
        FileVal value;
        bool known = true;
        if (formal.type.mark == "string") {
            if (call.args[i]->kind == Expr::STRING_LIT) {
                value.text = call.args[i]->spelling;
            } else if (call.args[i]->kind == Expr::NAME) {
                stringConstText(call.args[i]->text, value.text);
                known = !value.text.empty();
            } else {
                known = false;
            }
        } else {
            known = evalFileExpr(*call.args[i], value, vals, files);
        }
        if (!known) {
            unsupportedError(call.args[i]->flp, "argument of a subprogram that reads a file");
            return nullptr;
        }
        for (const auto& name : formal.names) vals[name.first] = value;
    }
    const ScopeGuard guard{*this};
    restoreScope(base);
    // The locals, so a read knows how wide the value it fills is
    for (const Decl& decl : subp.decls) {
        if (decl.kind == Decl::FILE) {
            std::string name;
            if (decl.init && decl.init->kind == Expr::STRING_LIT) {
                name = decl.init->spelling;
            } else if (decl.init && decl.init->kind == Expr::NAME) {
                const auto bound = vals.find(decl.init->text);
                if (bound != vals.end()) name = bound->second.text;
                if (name.empty()) stringConstText(decl.init->text, name);
            }
            if (name.empty()) {
                unsupportedError(decl.flp, "file name that is not a string constant");
                return nullptr;
            }
            if (!decl.fileMode.empty() && decl.fileMode != "read"
                && decl.fileMode != "read_mode") {
                unsupportedError(decl.flp, "file opened for writing");
                return nullptr;
            }
            for (const auto& one : decl.names) {
                FileReader reader;
                reader.in.open(name);
                if (!reader.in.is_open()) {
                    unsupportedError(decl.flp, "cannot open file '" + name + "'");
                    return nullptr;
                }
                files.emplace(one.first, std::move(reader));
            }
            continue;
        }
        VType declType;
        if (!resolveType(decl.type, declType)) return nullptr;
        for (const auto& one : decl.names) {
            FileVal& slot = vals[one.first];
            slot.width = declType.width;
            if (slot.bits.empty())
                slot.bits = std::string(static_cast<size_t>(declType.width), '0');
        }
    }
    VType retType;
    if (!resolveType(subp.returnType, retType)) return nullptr;
    FileVal result;
    bool returned = false;
    bool exited = false;
    if (!evalFileStmts(subp.body, result, returned, exited, vals, files)) return nullptr;
    if (!returned) {
        unsupportedError(call.flp, "subprogram that reads a file returns no image");
        return nullptr;
    }
    if (!result.elems.empty()) {
        // An array of elements: indexOffset says where each one sits, counted in
        // elements from the least significant
        if (!retType.isVector() || retType.elemWidth <= 0) {
            unsupportedError(call.flp, "image that is not an array of vectors");
            return nullptr;
        }
        std::string bits(static_cast<size_t>(retType.width), '0');
        for (const auto& elem : result.elems) {
            const int offset = retType.indexOffset(static_cast<int>(elem.first));
            if (offset < 0 || offset >= retType.length()) {
                unsupportedError(call.flp, "image element outside the array bounds");
                return nullptr;
            }
            const size_t begin = bits.size() - static_cast<size_t>(offset + 1) * retType.elemWidth;
            const size_t count
                = std::min(elem.second.size(), static_cast<size_t>(retType.elemWidth));
            std::copy(elem.second.end() - static_cast<std::ptrdiff_t>(count), elem.second.end(),
                      bits.begin()
                          + static_cast<std::ptrdiff_t>(begin + retType.elemWidth - count));
        }
        result.bits = std::move(bits);
    }
    if (static_cast<int>(result.bits.size()) < retType.width) {
        result.bits.insert(result.bits.begin(), retType.width - result.bits.size(), '0');
    }
    return makeBitsConst(call.flp, retType.dtp, result.bits);
}

//! Bind an inlined function's aliases, local types and local variables into its
//! environment; false if one of them could not be lowered
bool Lowering::bindFunctionLocals(const SubprogramDecl& subp, InlineEnv& env) {
    // A local type may name a constant of the same declarative part, so the types register
    // in source order here, once the constants before them are bound
    std::vector<const TypeDecl*> pendingTypes;
    for (const TypeDecl& typeDecl : subp.types) pendingTypes.push_back(&typeDecl);
    const auto registerTypesBefore = [&](int lineno) {
        for (auto it = pendingTypes.begin(); it != pendingTypes.end();) {
            if ((*it)->flp->lineno() > lineno) {
                ++it;
                continue;
            }
            registerType(**it);
            it = pendingTypes.erase(it);
        }
    };
    registerSubprograms(subp.subprograms, static_cast<int>(m_inlineFrames.size() - 1));
    // An alias denotes its designator; its subtype mark gives it bounds of its own. An
    // alias with a signature renames a subprogram, so it is registered as one instead of
    // being valued like an object alias would be. It binds where it is declared, after
    // the locals before it, which it may name.
    std::size_t nextAlias = 0;
    const auto bindAliasesBefore = [&](int lineno) {
        for (; nextAlias < subp.aliases.size() && subp.aliases[nextAlias].flp->lineno() < lineno;
             ++nextAlias) {
            const AliasDecl& alias = subp.aliases[nextAlias];
            if (!alias.designator) continue;
            if (alias.hasSignature) {
                registerSubprogramAlias(alias);
                continue;
            }
            AstNodeExpr* const valuep = lowerExpr(*alias.designator, nullptr);
            if (!valuep) return false;
            InlineBinding binding{valuep, false, true, VType{}, nullptr};
            VType aliasType;
            if (alias.mark.flp && resolveType(alias.mark, aliasType)
                && aliasType.width == valuep->width()) {
                valuep->dtypep(aliasType.dtp);
                binding.type = aliasType;
            } else {
                binding.type = typeOfValue(*alias.designator, valuep);
            }
            hideOuterName(alias.name);
            bindName(env, alias.name, std::move(binding));
        }
        return true;
    };
    // Locals are bound to values; assignments rebuild the whole bound expression
    for (const Decl& decl : subp.decls) {
        if (!bindAliasesBefore(decl.flp->lineno())) return false;
        registerTypesBefore(decl.flp->lineno());
        VType declType;
        const bool resolved = resolveType(decl.type, declType);
        AstNodeExpr* initp = nullptr;
        // A local whose range is null holds no elements, so its value needs no evaluating:
        // `lower : v(mid - 1 downto 0) := v(mid - 1 downto 0)` with `mid = 0`
        const bool nullRange
            = resolved && decl.type.hasRange && declType.isVector() && declType.length() == 0;
        if (decl.init && !nullRange) {
            initp = relativeIndex(*decl.init);
            if (!initp) initp = lowerExpr(*decl.init, resolved ? &declType : nullptr);
        } else if (resolved && declType.kind == VType::LINE) {
            // A fold prints nothing, so the text the body collects is not kept
            for (const auto& name : decl.names) m_foldedLines.insert(name.first);
            continue;
        } else if (resolved && (declType.kind == VType::FILE)) {
            // A function is inlined as an expression, which has no place for a textio object
            unsupportedError(
                decl.flp,
                "textio object in a subprogram whose file is not opened in its declaration");
            return false;
        } else if (resolved) {
            initp = makeDefaultValue(decl.flp, declType);
        }
        if (!initp) return false;
        // An unconstrained string constant takes its bounds from its value
        if (resolved && !nullRange && declType.width == 0 && isCharacterArray(declType)) {
            declType = stringType(decl.flp, initp->width() / 8);
        }
        VType localType = resolved ? declType : typeOfDType(initp->dtypep());
        if (decl.init && localType.isVector() && !decl.type.hasRange
            && decl.type.constraintMark.empty()
            && (isUnconstrainedMark(decl.type.mark) || localType.unconstrainedBase)) {
            const VType initType = typeOfValue(*decl.init, initp);
            if (originOf(initType.right) >= 0) {
                localType.left = initType.left;
                localType.right = initType.right;
                localType.ascending = initType.ascending;
            }
        }
        // An element write rebuilds an array local's whole value, and each read of the
        // local copies that value into the rebuild, so its expression can grow by a
        // factor per write (open-logic's ppcOr). Where the call has a statement sink the
        // local becomes a real variable and its writes are statements.
        const bool materialize = m_materializeLocals && decl.kind == Decl::VARIABLE && resolved
                                 && declType.kind == VType::ARRAY && declType.dtp;
        bool first = true;
        for (const auto& name : decl.names) {
            hideOuterName(name.first);
            if (materialize) {
                AstVar* const varp = new AstVar{
                    decl.flp, VVarType::VAR,
                    "__Vfn_" + std::to_string(++m_localVarSeq) + "__" + name.first, declType.dtp};
                m_modp->addStmtsp(varp);
                addPendingStmt(
                    newVariableAssign(decl.flp, new AstVarRef{decl.flp, varp, VAccess::WRITE},
                                      resizeExpr(initp->cloneTree(false), declType, decl.flp)));
                InlineBinding binding{new AstVarRef{decl.flp, varp, VAccess::READ}, true, true,
                                      VType{}, nullptr};
                binding.type = localType;
                binding.materializedp = varp;
                bindName(env, name.first, std::move(binding));
                continue;
            }
            InlineBinding binding{first ? initp : initp->cloneTree(false), false, true, VType{},
                                  nullptr};
            binding.type = localType;
            bindName(env, name.first, std::move(binding));
            first = false;
        }
        if (materialize) initp->deleteTree();
    }
    if (!bindAliasesBefore(INT_MAX)) return false;
    // A type no declaration follows still belongs to the part
    for (const TypeDecl* const typeDeclp : pendingTypes) registerType(*typeDeclp);
    return true;
}

//! Keep the array structure of a returned value, so an unconstrained return type can take
//! its bounds from the body: `return ret` of a constrained local
void Lowering::noteReturnedType(InlineFrame& frame, const Expr& value, AstNodeExpr* valuep) {
    if (frame.returnedTypeMixed) return;
    const VType type = typeOfValue(value, valuep);
    if (!type.isVector() || !type.dtp || type.width != valuep->width()) return;
    if (frame.hasReturnedType
        && (frame.returnedType.left != type.left || frame.returnedType.right != type.right
            || frame.returnedType.ascending != type.ascending)) {
        frame.returnedTypeMixed = true;
        return;
    }
    frame.returnedType = type;
    frame.hasReturnedType = true;
}

//! Keep the type of the value a call returned
void Lowering::noteCallType(const Expr& call, AstNodeExpr* resultp, VType type) {
    m_exprTypes[&call] = LoweredType{resultp, type};
    // The data type is shared by every value of this width, so only a type with element
    // structure to keep is worth recording against it, and without the origin of its bounds
    if (type.kind != VType::ARRAY) return;
    const int origin = originOf(type.right);
    if (origin >= 0) {
        type.left -= static_cast<int>(FIRST_ORIGIN + origin * ORIGIN_SPAN);
        type.right -= static_cast<int>(FIRST_ORIGIN + origin * ORIGIN_SPAN);
    }
    m_arrayDtypes[resultp->dtypep()] = type;
}

//! Give an inlined call's result the declared return type, or the caller's type when the
//! widths agree, and record the element structure of an array result
AstNodeExpr* Lowering::adoptCallResultType(AstNodeExpr* resultp, const Expr& call,
                                           const SubprogramDecl& subp, const VType& retType,
                                           const VType* contextp) {
    FileLine* const flp = call.flp;
    if (retType.dtp && retType.width > 0) {
        // The return expression was lowered without the return type; normalize it so an
        // enum-backed std_ulogic adopts the one-bit logic type and vice versa
        if (resultp->width() == retType.width) {
            resultp->dtypep(retType.dtp);
        } else {
            resultp = resizeExpr(resultp, retType, flp);
        }
    }
    if (contextp && contextp->dtp && resultp->width() == contextp->width) {
        resultp->dtypep(contextp->dtp);
    }
    // A constrained array return type keeps the element structure that the packed dtype
    // would otherwise lose; comparisons of a direct call need it. An unconstrained return
    // takes the element type from the declaration and the element count from the result.
    VType structType;
    bool haveStruct = retType.kind == VType::ARRAY && retType.elemWidth > 0;
    const InlineFrame& frame = m_inlineFrames.back();
    // A return type without bounds of its own takes the ones the body returned
    if ((!haveStruct || retType.width == 0) && frame.hasReturnedType && !frame.returnedTypeMixed
        && frame.returnedType.width == resultp->width()) {
        noteCallType(call, resultp, frame.returnedType);
        return resultp;
    }
    if (haveStruct) {
        structType = retType;
    } else {
        const auto typeIt = m_types.find(subp.returnType.mark);
        if (typeIt != m_types.end() && typeIt->second.kind == VType::ARRAY
            && typeIt->second.elemWidth > 0) {
            structType = typeIt->second;
            haveStruct = true;
        }
    }
    if (haveStruct && resultp->width() % structType.elemWidth == 0) {
        structType.width = resultp->width();
        const int elements = structType.width / structType.elemWidth;
        if (elements > 0 && structType.length() != elements) {
            // Packed order: the first element is the most significant one
            structType.left = elements - 1;
            structType.right = 0;
            structType.ascending = false;
        }
        m_arrayDtypes[resultp->dtypep()] = structType;
    }
    return resultp;
}

//! Whether a statement writes to a line or prints one
bool Lowering::isLineOutput(const Stmt& stmt) const {
    if (stmt.kind != Stmt::CALL) return false;
    const Expr& call = *stmt.value;
    const std::string& name = call.kind == Expr::INDEX && call.a ? call.a->text : call.text;
    return (name == "write" || name == "writeline") && !m_subprograms.count(name);
}

Lowering::StatementBody Lowering::statementBody(const SubprogramDecl& subp) const {
    StatementBody needs;
    const std::function<void(const std::vector<StmtP>&, bool)> scan =
        [&](const std::vector<StmtP>& stmts, bool conditional) {
            for (const StmtP& stmtp : stmts) {
                if (!stmtp) continue;
                const Stmt& stmt = *stmtp;
                if (stmt.kind == Stmt::REPORT || stmt.kind == Stmt::ASSERT || isLineOutput(stmt)) {
                    needs.reports = true;
                    continue;
                }
                if (stmt.kind == Stmt::FOR || stmt.kind == Stmt::WHILE
                    || stmt.kind == Stmt::LOOP) {
                    needs.bulky = true;
                } else if (conditional && stmt.kind == Stmt::VAR_ASSIGN && stmt.target
                           && stmt.target->kind != Expr::NAME) {
                    needs.bulky = true;
                }
                for (const auto& branch : stmt.branches) scan(branch.second, true);
                for (const auto& item : stmt.caseItems) scan(item.second, true);
            }
        };
    scan(subp.body, false);
    return needs;
}

bool Lowering::materializeActuals(const SubprogramDecl& subp, InlineEnv& env,
                                  AstNodeStmt*& prologsp) {
    bool allFold = true;
    for (const FormalDecl& formal : subp.formals) {
        for (const auto& name : formal.names) {
            const auto it = env.find(name.first);
            if (it == env.end()) continue;
            InlineBinding& binding = it->second;
            if (VN_IS(binding.exprp, Const)) continue;
            if (AstConst* const foldedp = foldStatic(binding.exprp)) {
                binding.exprp->deleteTree();
                binding.exprp = foldedp;
                continue;
            }
            allFold = false;
        }
    }
    if (allFold) return false;
    for (const FormalDecl& formal : subp.formals) {
        for (const auto& name : formal.names) {
            const auto it = env.find(name.first);
            if (it == env.end()) continue;
            InlineBinding& binding = it->second;
            if (VN_IS(binding.exprp, Const) || VN_IS(binding.exprp, VarRef)) continue;
            FileLine* const flp = formal.flp;
            AstVar* const varp
                = new AstVar{flp, VVarType::VAR,
                             "__Vproc_" + std::to_string(++m_procVarSeq) + "__" + name.first,
                             binding.exprp->dtypep()};
            m_modp->addStmtsp(varp);
            AstNodeStmt* const initp
                = newVariableAssign(flp, new AstVarRef{flp, varp, VAccess::WRITE}, binding.exprp);
            prologsp
                = prologsp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(prologsp, initp) : initp;
            binding.exprp = new AstVarRef{flp, varp, VAccess::READ};
        }
    }
    return true;
}

//! Assign valuep to a new variable ahead of the statement being lowered, and read that
//! variable instead: a value a function body reads more than once is not copied per read
AstNodeExpr* Lowering::holdInTemp(FileLine* flp, const std::string& name, AstNodeExpr* valuep) {
    AstVar* const varp
        = new AstVar{flp, VVarType::VAR, "__Vfn_" + std::to_string(++m_localVarSeq) + "__" + name,
                     valuep->dtypep()};
    m_modp->addStmtsp(varp);
    addPendingStmt(newVariableAssign(flp, new AstVarRef{flp, varp, VAccess::WRITE}, valuep));
    return new AstVarRef{flp, varp, VAccess::READ};
}

//! Hold each large actual of a function call in a temporary: the body may read the formal
//! more than once, and an actual that is itself such a call would be copied into every read
void Lowering::holdLargeActuals(const SubprogramDecl& subp, InlineEnv& env) {
    for (const FormalDecl& formal : subp.formals) {
        for (const auto& name : formal.names) {
            const auto it = env.find(name.first);
            if (it == env.end()) continue;
            InlineBinding& binding = it->second;
            if (binding.lvalue || binding.materializedp || VN_IS(binding.exprp, Const)
                || binding.exprp->nodeCount() <= MAX_LOCAL_VALUE_NODES) {
                continue;
            }
            if (AstConst* const foldedp = foldStatic(binding.exprp)) {
                binding.exprp->deleteTree();
                binding.exprp = foldedp;
                continue;
            }
            binding.exprp = holdInTemp(formal.flp, name.first, binding.exprp);
        }
    }
}

AstNodeExpr* Lowering::lowerFunctionCall(const Expr& call, const VType* contextp,
                                         const SubprogramRef* forcedp) {
    const SubprogramRef* refp = forcedp;
    if (!refp && !resolveCall(call, true, &refp, contextp)) return nullptr;  // Reported why
    const SubprogramDecl* const subp = refp->declp;
    // A context without bounds has picked the declaration and has no size to give the result
    if (contextp && !contextp->dtp) contextp = nullptr;
    m_funcWriteCost = 0;  // This call's own fold budget
    InlineEnv env;
    // A function has no out mode formal
    AstNodeStmt* unusedPrologsp = nullptr;
    AstNodeStmt* unusedEpilogsp = nullptr;
    // The captured environment supplies enclosing names; formals bind on top of them
    ScopeSave base;
    captureBaseFor(*refp, base, env);
    // A subprogram that reads a file builds its result at elaboration
    if (readsFile(*subp)) {
        deleteInlineEnv(env);
        return evalFileInit(*subp, call, base);
    }
    if (!bindSubprogramFormals(call, *subp, base, env, unusedPrologsp, unusedEpilogsp, false,
                               false)) {
        deleteInlineEnv(env);
        return nullptr;
    }
    if (m_materializeLocals) holdLargeActuals(*subp, env);
    // Where the call has a statement sink it runs its body as statements. A report or assert
    // runs once per call, which a folded expression has no place for, so such a body needs
    // that whatever its actuals are; a loop or conditional element write needs it only when
    // its run-time actuals would otherwise be copied into every read
    if (m_materializeLocals && !m_inlineBodies.count(subp) && m_functionDepth[subp] == 0) {
        const StatementBody needs = statementBody(*subp);
        AstNodeStmt* prologsp = nullptr;
        if (needs.reports || (needs.bulky && materializeActuals(*subp, env, prologsp))) {
            if (m_inlineFrames.empty()) m_execIterations = 0;
            FnExpansion fn;
            if (!expandSubprogram(call, *subp, env, base, prologsp, &fn)) return nullptr;
            return fn.valuep;
        }
        UASSERT(!prologsp, "Prologue of a call that folds");
    }
    // An actual may call this same subprogram again: nesting is not recursion, so the body
    // is marked only once its actuals are bound
    // A recursive call is inlined again, so the recursion has to end at elaboration: on a
    // condition that folds, such as a length. One that does not never reaches its end.
    if (m_inlineFrames.empty()) {
        m_recursiveCalls = 0;
        m_execIterations = 0;
    }
    int& depth = m_functionDepth[subp];
    if (depth >= MAX_RECURSION_DEPTH || (depth > 0 && ++m_recursiveCalls > MAX_FOLD_ITERATIONS)) {
        deleteInlineEnv(env);
        unsupportedError(call.flp, "recursive call of function '" + subp->spelling
                                       + "' that does not end on a static condition");
        return nullptr;
    }
    ++depth;
    const ScopeSave outer = saveScope();
    InlineEnv* const savedInlinep = m_inlinep;
    m_inlineFrames.push_back(InlineFrame{subp, ScopeSave{}, &env});
    restoreScope(base);
    hideFormals(*subp);
    m_inlinep = &env;
    const auto finish = [&](AstNodeExpr* nullp) -> AstNodeExpr* {
        deleteInlineEnv(env);
        m_inlineFrames.pop_back();
        m_inlinep = savedInlinep;
        restoreScope(outer);
        --m_functionDepth[subp];
        return nullp;
    };

    if (!bindFunctionLocals(*subp, env)) return finish(nullptr);
    // A function declared in this body sees the types and names of the body
    m_inlineFrames.back().liveScope = saveScope();
    VType retType;
    const VType* const outerRetp = m_funcRetp;
    // An unconstrained array return type takes its width from the body and the context
    const bool retSized = !isUnconstrainedMark(subp->returnType.mark) || subp->returnType.hasRange
                          || !subp->returnType.constraintMark.empty();
    // An unconstrained return type takes its width from the body, and a body that needs
    // one (a conversion whose width is a run-time value) takes the caller's type
    m_funcRetp = retSized && resolveType(subp->returnType, retType) ? &retType : contextp;
    const InlineCont noCont = [](InlineEnv&) -> AstNodeExpr* { return nullptr; };
    AstNodeExpr* resultp = evalFuncBlock(subp->body, 0, env, noCont, nullptr, 0);
    m_funcRetp = outerRetp;
    if (resultp) resultp = adoptCallResultType(resultp, call, *subp, retType, contextp);
    return finish(resultp);
}

AstNodeExpr* Lowering::evalFuncBlock(const std::vector<StmtP>& stmts, std::size_t index,
                                     InlineEnv& env, const InlineCont& cont,
                                     const InlineCont* exitContp, int depth) {
    InlineEnv* const savedInlinep = m_inlinep;
    m_inlinep = &env;
    if (depth > 64) {
        unsupportedError(m_inlineFrames.back().declp->flp,
                         "VHDL function statement nesting is too deep");
        m_inlinep = savedInlinep;
        return nullptr;
    }
    AstNodeExpr* const resultp = evalFuncBlockBody(stmts, index, cont, exitContp, depth);
    m_inlinep = savedInlinep;
    return resultp;
}

//! Assign a local of an inlined function body: a whole local takes the new value, an
//! element rebuilds the local's value around it; false if the assignment cannot fold
bool Lowering::evalFuncVarAssign(const Stmt& stmt) {
    FileLine* const flp = stmt.flp;
    const Expr& target = *stmt.target;
    if (target.kind != Expr::NAME) return evalFuncElementAssign(stmt);
    InlineEnv& bindings = activeEnv();
    const auto it = bindings.find(target.text);
    if (it == bindings.end()) {
        unsupportedError(flp, "assignment to a name that is not local to the inlined subprogram");
        return false;
    }
    if (it->second.constant) {
        flp->v3error("VHDL: cannot assign to '" + target.text
                     + "', an in parameter (IEEE 1076-2008 10.6.2.1).");
        return false;
    }
    // The target constrains the value, e.g. an aggregate's width
    AstNodeExpr* valuep = it->second.materializedp ? nullptr : relativeIndex(*stmt.value);
    if (!valuep) {
        valuep = lowerExpr(*stmt.value, it->second.type.dtp ? &it->second.type : nullptr);
    }
    if (!valuep) return false;
    if (it->second.materializedp) {
        // The evaluator lowers both sides of a run-time branch, so a
        // statement here would run on both paths
        if (m_runtimeBranchDepth > 0) {
            unsupportedError(flp, "array local assigned under a run-time condition");
            return false;
        }
        // A real variable takes the assignment as a statement
        addPendingStmt(
            newVariableAssign(flp, new AstVarRef{flp, it->second.materializedp, VAccess::WRITE},
                              resizeExpr(valuep, it->second.type, flp)));
        return true;
    }
    // A value that folds is bound as a constant, so a loop that updates a local from its
    // previous value does not nest one more tree around it per iteration
    AstNodeExpr* boundp = valuep;
    if (AstConst* const foldedp = foldStatic(valuep)) {
        valuep->deleteTree();
        boundp = foldedp;
    }
    // A tree this large that a later statement reads twice would be copied into each read,
    // doubling per statement. The temporary is assigned once, in the sink of the call.
    if (m_materializeLocals && !VN_IS(boundp, Const)
        && boundp->nodeCount() > MAX_LOCAL_VALUE_NODES) {
        boundp = holdInTemp(flp, target.text, boundp);
    }
    it->second.exprp->deleteTree();
    it->second.exprp = boundp;
    return true;
}

//! Assign one element of a local of an inlined function body
bool Lowering::evalFuncElementAssign(const Stmt& stmt) {
    FileLine* const flp = stmt.flp;
    const Expr& target = *stmt.target;
    // Locals are bound to values: rebuild the whole value around the element update
    const Expr* basep = nullptr;
    for (const Expr* prefixp = &target;;) {
        if (prefixp->kind == Expr::NAME) {
            basep = prefixp;
            break;
        }
        // A designator's own parts nest the same way the lowered selects do
        if ((prefixp->kind != Expr::INDEX && prefixp->kind != Expr::SLICE
             && prefixp->kind != Expr::SELECTED)
            || !prefixp->a) {
            break;
        }
        prefixp = prefixp->a.get();
    }
    if (!basep) {
        unsupportedError(flp, "assignment target form in an inlined function body");
        return false;
    }
    InlineEnv& bindings = activeEnv();
    const auto it = bindings.find(basep->text);
    if (it == bindings.end()) {
        unsupportedError(flp, "assignment to an element outside the inlined subprogram");
        return false;
    }
    if (it->second.constant) {
        flp->v3error("VHDL: cannot assign to an element of '" + basep->text
                     + "', an in parameter (IEEE 1076-2008 10.6.2.1).");
        return false;
    }
    if (it->second.materializedp) {
        // The evaluator lowers both sides of a run-time branch, so a statement
        // here would run on both paths
        if (m_runtimeBranchDepth > 0) {
            unsupportedError(flp, "array local assigned under a run-time condition");
            return false;
        }
        // A real variable takes one element assignment as one statement, with no
        // rebuild of the value around it
        AstNodeExpr* const lhsp = lowerDesignator(target, true);
        if (!lhsp) return false;
        // The declared type keeps a record element's fields; the lowered lvalue is
        // the packed vector, which would turn `r(i) := (a, b, c)` into an array
        // aggregate that covers no field
        const VType elemType = typeOfTarget(target, lhsp);
        AstNodeExpr* const valuep = lowerExpr(*stmt.value, &elemType);
        if (!valuep) {
            lhsp->deleteTree();
            return false;
        }
        addPendingStmt(newVariableAssign(flp, lhsp, resizeExpr(valuep, elemType, flp)));
        return true;
    }
    // Each element write rebuilds the local's whole value, and a body that reads
    // the local back grows the rebuilt tree by that read too. The budget follows
    // the value's size, which is what every write copies
    // A constant local is updated in place below when the write folds, which adds no nodes
    AstConst* const constLocalp = VN_CAST(it->second.exprp, Const);
    const auto chargeWrite = [&]() {
        m_funcWriteCost += 64 + it->second.exprp->width() / 64 + it->second.exprp->nodeCount();
        if (m_funcWriteCost <= MAX_FOLD_WRITE_COST) return true;
        unsupportedError(flp, "function body with too many element assignments");
        return false;
    };
    if (!constLocalp && !chargeWrite()) return false;
    AstNodeExpr* const readp = lowerDesignator(target, false);
    AstSel* const selp = VN_CAST(readp, Sel);
    if (!selp) {
        if (readp) readp->deleteTree();
        unsupportedError(flp, "assignment to an element of a non-vector value");
        return false;
    }
    // A nested target selects inside a select, so its offset in the local's value
    // is the sum of the levels: `v(i)(j)` lands inside `v`. The selects that came
    // from binding the local to its actual are not part of the target -- the
    // local's own value is what is rebuilt -- so summing stops at the level whose
    // width is the local's
    const int localWidth = it->second.exprp->width();
    AstNodeExpr* offsetp = selp->lsbp()->cloneTree(false);
    for (AstSel* subjectp = VN_CAST(selp->fromp(), Sel);
         subjectp && subjectp->width() != localWidth; subjectp = VN_CAST(subjectp->fromp(), Sel)) {
        AstNodeExpr* const summed = new AstAdd{flp, offsetp, subjectp->lsbp()->cloneTree(false)};
        summed->dtypep(findBasic(flp, VBasicDTypeKwd::INT));
        offsetp = summed;
    }
    // The declared element type keeps a record's fields; the lowered select is the
    // packed vector, which would turn `r(i) := (a, b, c)` into an array aggregate
    VType elemType;
    if (!typeOfDesignator(target, elemType)) elemType = typeOfDType(selp->dtypep());
    AstNodeExpr* valuep = lowerExpr(*stmt.value, &elemType);
    if (!valuep) {
        readp->deleteTree();
        offsetp->deleteTree();
        return false;
    }
    if (constLocalp) {
        // Both the position and the value are constants: overwrite the bits of the local
        AstNodeExpr* const sizedp = valuep->width() == selp->widthConst()
                                        ? valuep
                                        : resizeExpr(valuep, typeOfDType(selp->dtypep()), flp);
        AstConst* const posp = foldStatic(offsetp);
        AstConst* const bitsp = foldStatic(sizedp);
        if (posp && bitsp && posp->num().isFourState() == false && posp->toSInt() >= 0
            && posp->toSInt() + bitsp->width() <= constLocalp->width()) {
            const int lsb = posp->toSInt();
            for (int bit = 0; bit < bitsp->width(); ++bit) {
                const V3Number& value = bitsp->num();
                constLocalp->num().setBit(lsb + bit, value.bitIs1(bit)   ? '1'
                                                     : value.bitIsX(bit) ? 'x'
                                                     : value.bitIsZ(bit) ? 'z'
                                                                         : '0');
            }
            posp->deleteTree();
            bitsp->deleteTree();
            sizedp->deleteTree();
            offsetp->deleteTree();
            readp->deleteTree();
            return true;
        }
        if (posp) posp->deleteTree();
        if (bitsp) bitsp->deleteTree();
        valuep = sizedp;
        if (!chargeWrite()) {
            valuep->deleteTree();
            offsetp->deleteTree();
            readp->deleteTree();
            return false;
        }
    }
    AstNodeExpr* const updatedp
        = updateLocalElement(flp, it->second.exprp->cloneTree(false), valuep, selp->dtypep(),
                             offsetp, selp->widthConst());
    readp->deleteTree();
    it->second.exprp->deleteTree();
    it->second.exprp = updatedp;
    return true;
}

//! Select between the values two run-time paths of an inlined function body return; takes
//! ownership of all three trees, and is null when the paths cannot share one value
AstNodeExpr* Lowering::joinReturned(FileLine* flp, AstNodeExpr* condp, AstNodeExpr* thenp,
                                    AstNodeExpr* elsep) {
    if (thenp->width() != elsep->width()) {
        // Widening the null string would give it characters
        if (m_inlineFrames.back().declp->returnType.mark == "string"
            && std::min(thenp->width(), elsep->width()) < 8) {
            unsupportedError(flp, "function returns values of different lengths");
            condp->deleteTree();
            thenp->deleteTree();
            elsep->deleteTree();
            return nullptr;
        }
        if (thenp->width() > elsep->width()) {
            elsep = resizeExpr(elsep, typeOfDType(thenp->dtypep()), flp);
        } else {
            thenp = resizeExpr(thenp, typeOfDType(elsep->dtypep()), flp);
        }
    }
    AstCond* const resultp = new AstCond{flp, condp, thenp, elsep};
    resultp->dtypep(thenp->dtypep());
    return resultp;
}

//! An exit or next statement of an inlined function body; a conditional one selects
//! between its target and the rest of the body
AstNodeExpr* Lowering::evalFuncExitNext(const std::vector<StmtP>& stmts, std::size_t i,
                                        const InlineCont& cont, const InlineCont* exitContp,
                                        int depth) {
    const Stmt& stmt = *stmts[i];
    FileLine* const flp = stmt.flp;
    AstNodeExpr* const condExprp = stmt.value ? lowerCond(*stmt.value) : nullptr;
    if (stmt.value && !condExprp) return nullptr;
    AstNodeExpr* targetp = nullptr;
    // A conditional exit lowers the rest of the body as well, and only one of
    // the two paths runs
    const RuntimeBranchScope exitScope{stmt.value ? m_runtimeBranchDepth : m_unusedDepth};
    if (!stmt.loopLabel.empty()) {
        // A label selects that active loop; the innermost match wins
        const InlineCont* foundp = nullptr;
        for (std::size_t t = m_funcLoopTargets.size(); t-- > 0;) {
            if (m_funcLoopTargets[t].label != stmt.loopLabel) continue;
            foundp = stmt.kind == Stmt::EXIT ? m_funcLoopTargets[t].exitp
                                             : m_funcLoopTargets[t].nextp;
            break;
        }
        if (!foundp) {
            unsupportedError(flp, "exit/next to a loop that is not visible here");
            if (condExprp) condExprp->deleteTree();
            return nullptr;
        }
        targetp = (*foundp)(activeEnv());
    } else if (stmt.kind == Stmt::EXIT) {
        if (!exitContp) {
            unsupportedError(flp, "exit statement outside a static loop in a function");
            if (condExprp) condExprp->deleteTree();
            return nullptr;
        }
        targetp = (*exitContp)(activeEnv());
    } else {
        targetp = cont(activeEnv());
    }
    if (!condExprp) return targetp;
    // A condition that folds takes one path only, so a loop ending on a static exit
    // condition ends where it unrolls
    if (AstConst* const foldedp = foldStatic(condExprp)) {
        const bool taken = foldedp->num().isTrue();
        foldedp->deleteTree();
        condExprp->deleteTree();
        if (taken) return targetp;
        if (targetp) targetp->deleteTree();
        return evalFuncBlockBody(stmts, i + 1, cont, exitContp, depth);
    }
    // The statements after a conditional exit/next only run when it is not taken
    AstNodeExpr* restp = evalFuncBlockBody(stmts, i + 1, cont, exitContp, depth);
    if (!targetp || !restp) {
        if (targetp) targetp->deleteTree();
        if (restp) restp->deleteTree();
        return nullptr;
    }
    return joinReturned(flp, condExprp, targetp, restp);
}

//! The value a return statement of an inlined function body gives the call
AstNodeExpr* Lowering::evalFuncReturn(const Stmt& stmt) {
    if (!stmt.value) {
        unsupportedError(stmt.flp, "return without a value in a VHDL function body");
        return nullptr;
    }
    VType base;
    const VType* const contextp
        = m_funcRetp ? m_funcRetp
                     : baseContext(*stmt.value, m_inlineFrames.back().declp->returnType, base);
    AstNodeExpr* const valuep = lowerExpr(*stmt.value, contextp);
    if (!valuep) return nullptr;
    if (!m_inlineFrames.empty()) {
        noteReturnedType(m_inlineFrames.back(), *stmt.value, valuep);
        VType retType;
        if (formalType(m_inlineFrames.back().declp->returnType, retType)
            && !valueConforms(retType, *stmt.value, "return value", false)) {
            valuep->deleteTree();
            return nullptr;
        }
    }
    return valuep;
}

AstNodeExpr* Lowering::evalFuncBlockBody(const std::vector<StmtP>& stmts, std::size_t index,
                                         const InlineCont& cont, const InlineCont* exitContp,
                                         int depth) {
    for (std::size_t i = index; i < stmts.size(); ++i) {
        const Stmt& stmt = *stmts[i];
        FileLine* const flp = stmt.flp;
        // A conditional waveform cannot be folded to a single value here; lower it at run time
        if ((stmt.kind == Stmt::ASSIGN || stmt.kind == Stmt::VAR_ASSIGN)
            && !stmt.alternatives.empty()) {
            return nullptr;
        }
        if (stmt.kind == Stmt::VAR_ASSIGN) {
            if (!evalFuncVarAssign(stmt)) return nullptr;
            continue;
        }
        if (stmt.kind == Stmt::REPORT || stmt.kind == Stmt::ASSERT) continue;
        if (stmt.kind == Stmt::CALL) {
            if (!evalProcedureCall(stmt, depth + 1)) return nullptr;
            continue;
        }
        if (stmt.kind == Stmt::RETURN) return evalFuncReturn(stmt);
        if (stmt.kind == Stmt::IF || stmt.kind == Stmt::CASE || stmt.kind == Stmt::FOR
            || stmt.kind == Stmt::WHILE || stmt.kind == Stmt::LOOP) {
            // Control statements continue with the rest of this statement list
            const InlineCont restCont = [&](InlineEnv& restEnv) -> AstNodeExpr* {
                return evalFuncBlock(stmts, i + 1, restEnv, cont, exitContp, depth);
            };
            if (stmt.kind == Stmt::IF ? isStraightIf(stmt)
                                      : stmt.kind == Stmt::CASE && isStraightCase(stmt)) {
                // No arm leaves the function or loop, so the rest of the body is
                // lowered once, after the arms merge, rather than once per arm
                InlineEnv mergedEnv = cloneInlineEnv(activeEnv());
                AstNodeExpr* resultp = nullptr;
                if (stmt.kind == Stmt::IF ? evalMergedBranches(stmt, 0, mergedEnv, depth + 1)
                                          : evalMergedCase(stmt, mergedEnv, depth + 1)) {
                    resultp = restCont(mergedEnv);
                }
                deleteInlineEnv(mergedEnv);
                return resultp;
            }
            if (stmt.kind == Stmt::IF) {
                return evalFuncBranches(stmt, 0, restCont, exitContp, depth + 1);
            }
            if (stmt.kind == Stmt::CASE) return evalFuncCase(stmt, restCont, exitContp, depth + 1);
            if (stmt.kind == Stmt::WHILE || stmt.kind == Stmt::LOOP) {
                return evalFuncWhile(stmt, restCont, depth + 1);
            }
            return evalFuncFor(stmt, restCont, depth + 1);
        }
        if (stmt.kind == Stmt::EXIT || stmt.kind == Stmt::NEXT) {
            return evalFuncExitNext(stmts, i, cont, exitContp, depth);
        }
        unsupportedError(flp, "this statement form in an inlined VHDL function body");
        return nullptr;
    }
    AstNodeExpr* const resultp = cont(activeEnv());
    // Only a body that really has no value on some path is a missing return; a null from a
    // nested fold already has its own diagnostic
    if (!resultp && !V3Error::errorCount()) {
        unsupportedError(m_inlineFrames.back().declp->flp,
                         "function does not return a value on all paths");
    }
    return resultp;
}

//! True when every arm only assigns variables, so the arms' effects can be merged
bool Lowering::isStraightLine(const std::vector<StmtP>& stmts) {
    for (const StmtP& stmtp : stmts) {
        switch (stmtp->kind) {
        case Stmt::CALL:
        case Stmt::VAR_ASSIGN:
        case Stmt::REPORT:
        case Stmt::ASSERT: break;
        case Stmt::IF:
            if (!isStraightIf(*stmtp)) return false;
            break;
        case Stmt::CASE:
            if (!isStraightCase(*stmtp)) return false;
            break;
        case Stmt::FOR:
            if (!isStraightLine(stmtp->body)) return false;
            break;
        default: return false;
        }
    }
    return true;
}

bool Lowering::isStraightCase(const Stmt& stmt) {
    for (const auto& item : stmt.caseItems) {
        if (!isStraightLine(item.second)) return false;
    }
    return true;
}

bool Lowering::isStraightIf(const Stmt& stmt) {
    for (const auto& branch : stmt.branches) {
        if (!isStraightLine(branch.second)) return false;
    }
    return true;
}

bool Lowering::evalStraightLine(const std::vector<StmtP>& stmts, InlineEnv& env, int depth) {
    if (depth > 64) {
        unsupportedError(m_inlineFrames.back().declp->flp,
                         "VHDL function statement nesting is too deep");
        return false;
    }
    InlineEnv* const savedInlinep = m_inlinep;
    m_inlinep = &env;
    bool ok = true;
    for (const StmtP& stmtp : stmts) {
        if (stmtp->kind == Stmt::VAR_ASSIGN) {
            if (!stmtp->alternatives.empty() || !evalFuncVarAssign(*stmtp)) ok = false;
        } else if (stmtp->kind == Stmt::IF) {
            ok = evalMergedBranches(*stmtp, 0, env, depth + 1);
        } else if (stmtp->kind == Stmt::CASE) {
            ok = evalMergedCase(*stmtp, env, depth + 1);
        } else if (stmtp->kind == Stmt::CALL) {
            ok = evalProcedureCall(*stmtp, depth + 1);
        } else if (stmtp->kind == Stmt::FOR) {
            // The body is straight-line, so the loop ends in one continuation: it carries
            // the bindings of the last iteration back into env
            const InlineCont endCont = [&](InlineEnv& endEnv) -> AstNodeExpr* {
                InlineEnv copy = cloneInlineEnv(endEnv);
                deleteInlineEnv(env);
                env = std::move(copy);
                return makeIntConst(stmtp->flp, 0);
            };
            AstNodeExpr* const donep = evalFuncFor(*stmtp, endCont, depth + 1);
            ok = donep != nullptr;
            if (donep) donep->deleteTree();
        }
        if (!ok) break;
    }
    m_inlinep = savedInlinep;
    return ok;
}

//! A call of a procedure the function declares: its body runs on a copy of the function's
//! bindings, and what it leaves in the names it does not declare itself goes back
bool Lowering::evalProcedureCall(const Stmt& stmt, int depth) {
    if (isLineOutput(stmt)) return true;  // A fold prints nothing, as for a report
    const SubprogramRef* refp = nullptr;
    const SubprogramDecl* const subp = resolveCall(*stmt.value, false, &refp);
    if (!subp) return false;
    if (!refp || refp->frame != static_cast<int>(m_inlineFrames.size()) - 1
        || !isStraightLine(subp->body) || !m_inlineBodies.insert(subp).second) {
        unsupportedError(stmt.flp, "this statement form in an inlined VHDL function body");
        return false;
    }
    InlineEnv& callerEnv = activeEnv();
    InlineEnv env = cloneInlineEnv(callerEnv);
    // Only in mode formals bind here
    AstNodeStmt* unusedPrologsp = nullptr;
    AstNodeStmt* unusedEpilogsp = nullptr;
    bool ok = bindSubprogramFormals(*stmt.value, *subp, declaredScope(*refp), env, unusedPrologsp,
                                    unusedEpilogsp, false, false);
    const ScopeSave outer = saveScope();
    InlineEnv* const savedInlinep = m_inlinep;
    hideFormals(*subp);
    m_inlineFrames.push_back(InlineFrame{subp, ScopeSave{}, &env});
    m_inlinep = &env;
    ok = ok && bindFunctionLocals(*subp, env);
    m_inlineFrames.back().liveScope = saveScope();
    ok = ok && evalStraightLine(subp->body, env, depth);
    m_inlineFrames.pop_back();
    m_inlinep = savedInlinep;
    restoreScope(outer);
    m_inlineBodies.erase(subp);
    if (ok) {
        std::set<std::string> own;
        for (const FormalDecl& formal : subp->formals) {
            for (const auto& name : formal.names) own.insert(name.first);
        }
        for (const Decl& decl : subp->decls) {
            for (const auto& name : decl.names) own.insert(name.first);
        }
        for (auto& entry : callerEnv) {
            const auto it = env.find(entry.first);
            if (own.count(entry.first) || it == env.end()) continue;
            entry.second.exprp->deleteTree();
            entry.second.exprp = it->second.exprp->cloneTree(false);
        }
    }
    deleteInlineEnv(env);
    return ok;
}

//! Evaluate the if arms from branchIndex on into env: each variable an arm changes
//! becomes a conditional between the arms' values
bool Lowering::evalMergedBranches(const Stmt& stmt, std::size_t branchIndex, InlineEnv& env,
                                  int depth) {
    const auto& branch = stmt.branches[branchIndex];
    if (!branch.first) return evalStraightLine(branch.second, env, depth);
    InlineEnv* const savedInlinep = m_inlinep;
    m_inlinep = &env;
    AstNodeExpr* const condp = lowerCond(*branch.first);
    m_inlinep = savedInlinep;
    if (!condp) return false;
    const bool hasNext = branchIndex + 1 < stmt.branches.size();
    // A condition that folds takes one arm only
    if (AstConst* const foldedp = foldStatic(condp)) {
        const bool taken = foldedp->num().isTrue();
        foldedp->deleteTree();
        condp->deleteTree();
        if (taken) return evalStraightLine(branch.second, env, depth);
        return hasNext ? evalMergedBranches(stmt, branchIndex + 1, env, depth) : true;
    }
    InlineEnv thenEnv = cloneInlineEnv(env);
    InlineEnv elseEnv = cloneInlineEnv(env);
    bool ok = false;
    {
        // Both arms are lowered here, so a statement one of them emits would run on both
        const RuntimeBranchScope scope{m_runtimeBranchDepth};
        ok = evalStraightLine(branch.second, thenEnv, depth)
             && (!hasNext || evalMergedBranches(stmt, branchIndex + 1, elseEnv, depth));
    }
    if (ok) {
        std::set<std::string> merged;
        mergeBranchEnvs(stmt.flp, condp, thenEnv, elseEnv, env, merged);
        if (m_materializeLocals) materializeEntries(stmt.flp, env, merged);
    }
    deleteInlineEnv(thenEnv);
    deleteInlineEnv(elseEnv);
    condp->deleteTree();
    return ok;
}

//! Evaluate the arms of a case into env as evalMergedBranches does for an if
bool Lowering::evalMergedCase(const Stmt& stmt, InlineEnv& env, int depth) {
    InlineEnv* const savedInlinep = m_inlinep;
    m_inlinep = &env;
    AstNodeExpr* const selectorp = lowerExpr(*stmt.selector, nullptr);
    VType selType;
    if (selectorp) selType = selectorType(*stmt.selector, selectorp->dtypep());
    m_inlinep = savedInlinep;
    if (!selectorp) return false;
    AstConst* const selConstp = foldStatic(selectorp);
    const bool known = selConstp && !selConstp->num().isFourState();
    struct Arm final {
        AstNodeExpr* condp;  // Null for the "others" alternative
        const std::vector<StmtP>* bodyp;
        InlineEnv env;  // Bindings after the arm
    };
    std::vector<Arm> arms;
    const std::vector<StmtP>* othersp = nullptr;
    ChoiceCover covered;
    bool ok = true;
    for (const auto& item : stmt.caseItems) {
        std::vector<AstConst*> cops;
        WideRanges wide;
        const bool lowered = lowerChoiceConsts(item.first, selectorp, selType, cops, &wide);
        const bool othersArm = cops.empty() && wide.empty();
        if (!lowered) {
            ok = false;
        } else if (known) {
            // The first matching choice is the only arm that runs
            bool matches = othersArm || wideContains(wide, selConstp);
            for (AstConst* const cop : cops) {
                if (cop->num().isCaseEq(selConstp->num())) matches = true;
            }
            if (matches && arms.empty() && !othersp) {
                if (othersArm) {
                    othersp = &item.second;
                } else {
                    arms.push_back(Arm{nullptr, &item.second, InlineEnv{}});
                }
            }
        } else if (othersArm) {
            othersp = &item.second;
        } else if (!addChoiceValues(cops, covered, "case statement")
                   || !addWideChoices(stmt.flp, wide, covered, "case statement")) {
            ok = false;
        } else {
            arms.push_back(
                Arm{choiceCond(stmt.flp, selectorp, cops, wide), &item.second, InlineEnv{}});
        }
        for (AstConst* const cop : cops) cop->deleteTree();
        if (!ok) break;
    }
    if (known) {
        // Evaluate the one arm that runs in place
        const std::vector<StmtP>* const bodyp = !arms.empty() ? arms[0].bodyp : othersp;
        if (ok && bodyp) ok = evalStraightLine(*bodyp, env, depth);
        selConstp->deleteTree();
        selectorp->deleteTree();
        return ok;
    }
    if (selConstp) selConstp->deleteTree();
    InlineEnv defaultEnv;
    if (ok) {
        // Both a missing others and every other arm are lowered, so a statement one of them
        // emits would run on both
        const RuntimeBranchScope scope{m_runtimeBranchDepth};
        for (Arm& arm : arms) {
            arm.env = cloneInlineEnv(env);
            if (ok) ok = evalStraightLine(*arm.bodyp, arm.env, depth);
        }
        if (othersp) {
            defaultEnv = cloneInlineEnv(env);
            if (ok) ok = evalStraightLine(*othersp, defaultEnv, depth);
        } else if (!arms.empty() && choicesComplete(selectorp->dtypep(), selType, covered)) {
            // Every value of the selector is covered: the last arm serves as the default
            defaultEnv = std::move(arms.back().env);
            arms.back().condp->deleteTree();
            arms.pop_back();
        } else if (hasMetavalues(selType)) {
            errorCaseCoverage(stmt.flp);
            ok = false;
        } else {
            defaultEnv = cloneInlineEnv(env);
        }
    }
    if (ok) {
        std::set<std::string> merged;
        for (std::size_t i = arms.size(); i-- > 0;) {
            InlineEnv outEnv = cloneInlineEnv(defaultEnv);
            mergeBranchEnvs(stmt.flp, arms[i].condp, arms[i].env, defaultEnv, outEnv, merged);
            deleteInlineEnv(defaultEnv);
            defaultEnv = std::move(outEnv);
        }
        deleteInlineEnv(env);
        env = std::move(defaultEnv);
        if (m_materializeLocals) materializeEntries(stmt.flp, env, merged);
    } else {
        deleteInlineEnv(defaultEnv);
    }
    for (Arm& arm : arms) {
        if (arm.condp) arm.condp->deleteTree();
        deleteInlineEnv(arm.env);
    }
    selectorp->deleteTree();
    return ok;
}

//! Set each binding of outEnv to the value thenEnv has where condp holds and elseEnv has
//! elsewhere
void Lowering::mergeBranchEnvs(FileLine* flp, AstNodeExpr* condp, InlineEnv& thenEnv,
                               InlineEnv& elseEnv, InlineEnv& outEnv,
                               std::set<std::string>& merged) {
    for (auto& entry : outEnv) {
        AstNodeExpr* thenp = thenEnv[entry.first].exprp;
        AstNodeExpr* elsep = elseEnv[entry.first].exprp;
        if (thenp->sameTree(elsep)) {
            if (!thenp->sameTree(entry.second.exprp)) {
                entry.second.exprp->deleteTree();
                entry.second.exprp = thenp->cloneTree(false);
                merged.insert(entry.first);
            }
            continue;
        }
        if (thenp->width() != elsep->width()) {
            if (thenp->width() > elsep->width()) {
                elsep = resizeExpr(elsep, typeOfDType(thenp->dtypep()), flp);
            } else {
                thenp = resizeExpr(thenp, typeOfDType(elsep->dtypep()), flp);
            }
            elseEnv[entry.first].exprp = elsep;
            thenEnv[entry.first].exprp = thenp;
        }
        AstCond* const mergedp = new AstCond{flp, condp->cloneTree(false), thenp->cloneTree(false),
                                             elsep->cloneTree(false)};
        mergedp->dtypep(thenp->dtypep());
        entry.second.exprp->deleteTree();
        entry.second.exprp = mergedp;
        merged.insert(entry.first);
    }
}

//! Hold the named bindings of env in temporaries: a later merge reads a value twice, so
//! held as an expression it doubles per merge. A temporary is assigned once, so computing
//! it ahead of the enclosing arm is harmless.
void Lowering::materializeEntries(FileLine* flp, InlineEnv& env,
                                  const std::set<std::string>& names) {
    for (auto& entry : env) {
        if (!names.count(entry.first)) continue;
        AstNodeExpr* const valuep = entry.second.exprp;
        if (VN_IS(valuep, Const) || VN_IS(valuep, VarRef)) continue;
        entry.second.exprp = holdInTemp(flp, entry.first, valuep);
    }
}

AstNodeExpr* Lowering::evalFuncBranches(const Stmt& stmt, std::size_t branchIndex,
                                        const InlineCont& cont, const InlineCont* exitContp,
                                        int depth) {
    const auto& branch = stmt.branches[branchIndex];
    if (!branch.first) {
        // The final else continues through the rest of the enclosing block
        return evalFuncBlock(branch.second, 0, activeEnv(), cont, exitContp, depth);
    }
    AstNodeExpr* const condp = lowerCond(*branch.first);
    if (!condp) return nullptr;
    // A condition that folds to a constant selects the path taken, so the one not taken
    // needs no value -- which is what lets a body return from inside a static loop
    if (AstConst* const foldedp = foldStatic(condp)) {
        const bool taken = foldedp->num().isTrue();
        foldedp->deleteTree();
        condp->deleteTree();
        if (taken) {
            InlineEnv thenEnv = cloneInlineEnv(activeEnv());
            AstNodeExpr* const takenp
                = evalFuncBlock(branch.second, 0, thenEnv, cont, exitContp, depth);
            deleteInlineEnv(thenEnv);
            return takenp;
        }
        return branchIndex + 1 < stmt.branches.size()
                   ? evalFuncBranches(stmt, branchIndex + 1, cont, exitContp, depth)
                   : evalFuncBlock({}, 0, activeEnv(), cont, exitContp, depth);
    }
    InlineEnv thenEnv = cloneInlineEnv(activeEnv());
    AstNodeExpr* thenp = nullptr;
    AstNodeExpr* elsep = nullptr;
    {
        // Both paths are lowered here, so a statement one of them emits would run on
        // both
        const RuntimeBranchScope scope{m_runtimeBranchDepth};
        thenp = evalFuncBlock(branch.second, 0, thenEnv, cont, exitContp, depth);
        elsep = branchIndex + 1 < stmt.branches.size()
                    ? evalFuncBranches(stmt, branchIndex + 1, cont, exitContp, depth)
                    : evalFuncBlock({}, 0, activeEnv(), cont, exitContp, depth);
    }
    deleteInlineEnv(thenEnv);
    if (!thenp || !elsep) {
        if (!V3Error::errorCount()) {
            unsupportedError(stmt.flp, "function does not return a value on all paths");
        }
        if (thenp) thenp->deleteTree();
        if (elsep) elsep->deleteTree();
        return nullptr;
    }
    return joinReturned(stmt.flp, condp, thenp, elsep);
}

AstNodeExpr* Lowering::evalFuncCase(const Stmt& stmt, const InlineCont& cont,
                                    const InlineCont* exitContp, int depth) {
    AstNodeExpr* const selectorp = lowerExpr(*stmt.selector, nullptr);
    if (!selectorp) return nullptr;
    const VType selType = selectorType(*stmt.selector, selectorp->dtypep());
    // A selector that folds to a constant picks which arm runs, so the others need no value
    AstConst* const selConstp = foldStatic(selectorp);
    const bool known = selConstp && !selConstp->num().isFourState();
    bool kept = false;
    struct Branch final {
        AstNodeExpr* condp = nullptr;  // null for the "others" alternative
        AstNodeExpr* resultp = nullptr;  // Lowered value of the alternative
        InlineEnv env;  // Bindings in effect while lowering the value
    };
    std::vector<Branch> branches;
    const auto cleanup = [&]() {
        for (Branch& branch : branches) {
            if (branch.condp) branch.condp->deleteTree();
            if (branch.resultp) branch.resultp->deleteTree();
            deleteInlineEnv(branch.env);
        }
    };
    ChoiceCover covered;
    bool bad = false;
    for (const auto& item : stmt.caseItems) {
        std::vector<AstConst*> cops;
        WideRanges wide;
        if (!lowerChoiceConsts(item.first, selectorp, selType, cops, &wide)) {
            for (AstConst* const cop : cops) cop->deleteTree();
            if (selConstp) selConstp->deleteTree();
            cleanup();
            selectorp->deleteTree();
            return nullptr;
        }
        const bool othersArm = cops.empty() && wide.empty();
        // An exhaustive case needs no fallthrough value, as in a lowered case statement
        if (!known && !othersArm) {
            if (!addChoiceValues(cops, covered, "case statement")) bad = true;
            if (!addWideChoices(stmt.flp, wide, covered, "case statement")) bad = true;
        }
        if (known && kept) {
            for (AstConst* const cop : cops) cop->deleteTree();
            continue;  // The first matching choice wins
        }
        bool matches = !known || othersArm;
        for (AstConst* const cop : cops) {
            if (known && cop->num().isCaseEq(selConstp->num())) matches = true;
        }
        if (known && wideContains(wide, selConstp)) matches = true;
        if (!matches) {
            for (AstConst* const cop : cops) cop->deleteTree();
            continue;
        }
        kept = true;
        Branch branch;
        branch.env = cloneInlineEnv(activeEnv());
        {
            // Every matching arm is lowered, so an arm's statements would all run
            const RuntimeBranchScope scope{m_runtimeBranchDepth};
            branch.resultp = evalFuncBlock(item.second, 0, branch.env, cont, exitContp, depth);
        }
        if (known) {
            for (AstConst* const cop : cops) cop->deleteTree();
        } else if (!othersArm) {
            branch.condp = choiceCond(stmt.flp, selectorp, cops, wide);
        }
        branches.push_back(std::move(branch));
    }
    if (selConstp) selConstp->deleteTree();
    if (known && branches.empty()) return cont(activeEnv());  // No choice matched, no 'others'
    AstNodeExpr* resultp = nullptr;
    for (Branch& branch : branches) {
        if (branch.condp) continue;
        resultp = branch.resultp;
        branch.resultp = nullptr;
        break;
    }
    if (!resultp && !known && !bad && choicesComplete(selectorp->dtypep(), selType, covered)) {
        // Every value of the selector is covered, so no fallthrough value is ever used;
        // any arm's value serves as the chain's default
        for (Branch& branch : branches) {
            if (!branch.resultp) continue;
            resultp = branch.resultp->cloneTree(false);
            break;
        }
    }
    if (!resultp && !known && hasMetavalues(selType)
        && std::all_of(branches.begin(), branches.end(),
                       [](const Branch& branch) { return branch.condp; })) {
        errorCaseCoverage(stmt.flp);
        bad = true;
    }
    if (!resultp) {
        if (known || bad) {
            cleanup();
            selectorp->deleteTree();
            return nullptr;  // The arm that runs has no value on its path
        }
        // No `others` arm: the choices must cover every value (IEEE 1076-2008 10.9), so this
        // arises only where the coverage is not visible here; the rest of the body then runs
        // with the values it had before the case
        InlineEnv preEnv = cloneInlineEnv(activeEnv());
        resultp = cont(preEnv);
        deleteInlineEnv(preEnv);
        if (!resultp) {
            cleanup();
            selectorp->deleteTree();
            return nullptr;
        }
    }
    for (std::size_t i = branches.size(); i-- > 0;) {
        Branch& branch = branches[i];
        if (!branch.condp) continue;
        if (!branch.resultp) {
            resultp->deleteTree();
            cleanup();
            selectorp->deleteTree();
            return nullptr;  // evalFuncBlock reported the missing path
        }
        resultp = joinReturned(stmt.flp, branch.condp, branch.resultp, resultp);
        branch.condp = nullptr;
        branch.resultp = nullptr;
        if (!resultp) break;
    }
    cleanup();
    selectorp->deleteTree();
    return resultp;
}

//! The bounds and direction of a for loop of an inlined function body
bool Lowering::funcForBounds(const Stmt& stmt, int64_t& left, int64_t& right, bool& up) {
    FileLine* const flp = stmt.flp;
    up = stmt.rangeAscending;
    if (!stmt.c) {
        // `for i in name'range` / `name'reverse_range`: the bounds come from the prefix type
        const Expr* const rangep = stmt.b.get();
        if (rangep && discreteTypeRange(*rangep, left, right, up)) return true;
        if (!rangep || rangep->kind != Expr::ATTR || !rangep->a
            || (rangep->text != "range" && rangep->text != "reverse_range")) {
            unsupportedError(flp, "function loop range without static bounds");
            return false;
        }
        VType bounds;
        if (!typeOfDesignator(*rangep->a, bounds)) {
            unsupportedError(flp, "function loop range of an unresolved name");
            return false;
        }
        const VType* const levelp = indexRangeLevel(*rangep, bounds);
        if (!levelp) {
            unsupportedError(flp, "function loop range of an unknown index");
            return false;
        }
        left = levelp->left;
        right = levelp->right;
        up = levelp->ascending;
        if (rangep->text == "reverse_range") {
            std::swap(left, right);
            up = !up;
        }
    } else if (!staticIndexesFold(stmt.b, stmt.c, left, right)) {
        // A bound may be a local constant whose initializer folds only through a call
        unsupportedError(flp, "function loop range that is not static");
        return false;
    }
    return true;
}

//! Whether a condition of an inlined function body folds; taken is its value
bool Lowering::foldFuncCond(const Expr& cond, bool& taken) {
    AstNodeExpr* const condp = lowerCond(cond);
    AstConst* const foldedp = foldStatic(condp);
    if (condp) condp->deleteTree();
    if (!foldedp) return false;
    taken = foldedp->num().isTrue();
    foldedp->deleteTree();
    return true;
}

//! Run a loop of an inlined function body in place, on one copy of the bindings, when
//! every condition in it folds. The continuation-passing evaluation keeps a copy of the
//! bindings and a C++ frame alive per iteration, which a table of 64k entries cannot
//! afford. False, with no effect left behind, where that evaluation has to take over: a
//! condition that does not fold, a statement form not run here, a local held by a
//! variable. resultp is the loop's value otherwise, null after an error.
bool Lowering::execFuncStatic(const Stmt& loop, const InlineCont& postCont, int depth,
                              AstNodeExpr*& resultp) {
    for (const auto& entry : activeEnv()) {
        // Its writes are statements, which an attempt given up would leave behind
        if (entry.second.materializedp) return false;
    }
    const int64_t savedWriteCost = m_funcWriteCost;
    const int64_t savedIterations = m_execIterations;
    const int savedRecursiveCalls = m_recursiveCalls;
    const bool savedMaterialize = m_materializeLocals;
    AstNodeStmt* const savedPendingp = takePendingStmts();
    const int savedErrors = V3Error::errorCount();
    InlineEnv env = cloneInlineEnv(activeEnv());
    InlineEnv* const savedInlinep = m_inlinep;
    m_inlinep = &env;
    // A call in the loop must not turn its locals into variables, for the same reason
    m_materializeLocals = false;
    FuncExec status = execFuncLoop(loop, depth);
    m_materializeLocals = savedMaterialize;
    m_inlinep = savedInlinep;
    // An exit or next not taken by a loop here belongs to an enclosing loop
    if (status == FuncExec::EXIT || status == FuncExec::NEXT || m_pendingStmtp) {
        status = FuncExec::ABORT;
    }
    discardPendingStmts();
    m_pendingStmtp = savedPendingp;
    if (status == FuncExec::ABORT && V3Error::errorCount() == savedErrors) {
        if (m_execResultp) m_execResultp->deleteTree();
        m_execResultp = nullptr;
        deleteInlineEnv(env);
        m_funcWriteCost = savedWriteCost;
        m_execIterations = savedIterations;
        m_recursiveCalls = savedRecursiveCalls;
        return false;
    }
    // An error found here is the one the other evaluation would report on the same path
    resultp = nullptr;
    if (status == FuncExec::RETURN) {
        resultp = m_execResultp;
        m_execResultp = nullptr;
    } else if (status == FuncExec::NORMAL) {
        resultp = postCont(env);
    }
    deleteInlineEnv(env);
    return true;
}

//! One loop statement run in place; the loop parameter is bound like the unrolled form does
Lowering::FuncExec Lowering::execFuncLoop(const Stmt& stmt, int depth) {
    if (stmt.kind != Stmt::FOR) return execFuncIterations(stmt, 0, 0, true, depth);
    int64_t value = 0;
    int64_t right = 0;
    bool up = true;
    if (!funcForBounds(stmt, value, right, up)) return FuncExec::ABORT;
    // The parameter hides a name of the same spelling only inside the loop (IEEE 1076-2008
    // 10.10)
    InlineEnv& env = activeEnv();
    const auto hiddenIt = env.find(stmt.loopVar);
    const bool hides = hiddenIt != env.end();
    const InlineBinding hidden = hides ? hiddenIt->second : InlineBinding{};
    if (hides) env.erase(hiddenIt);
    const FuncExec status = execFuncIterations(stmt, value, right, up, depth);
    const auto loopIt = env.find(stmt.loopVar);
    if (loopIt != env.end()) {
        loopIt->second.exprp->deleteTree();
        env.erase(loopIt);
    }
    if (hides) env[stmt.loopVar] = hidden;
    return status;
}

//! The iterations of a loop run in place; value and right are a for loop's bounds
Lowering::FuncExec Lowering::execFuncIterations(const Stmt& stmt, int64_t value, int64_t right,
                                                bool up, int depth) {
    FileLine* const flp = stmt.flp;
    const bool isFor = stmt.kind == Stmt::FOR;
    VType enumType;
    const VType* const enump = isFor && loopEnumType(stmt, enumType) ? &enumType : nullptr;
    while (true) {
        if (isFor) {
            if (up ? value > right : value < right) return FuncExec::NORMAL;
            InlineBinding& loopBinding = activeEnv()[stmt.loopVar];
            if (loopBinding.exprp) loopBinding.exprp->deleteTree();
            loopBinding = InlineBinding{loopConst(flp, value, enump), false, true,
                                        enump ? *enump : intType(flp), nullptr};
            value += up ? 1 : -1;
        } else if (stmt.value) {
            // As evalFuncWhile: a false conjunct ends the loop before the rest is lowered
            if (conjunctFolds(*stmt.value, false)) return FuncExec::NORMAL;
            bool taken = false;
            if (!foldFuncCond(*stmt.value, taken)) return FuncExec::ABORT;
            if (!taken) return FuncExec::NORMAL;
        }
        // The cap is on all iterations under one call, so nested loops stay bounded too
        if (++m_execIterations > MAX_EXEC_ITERATIONS) {
            unsupportedError(flp, std::string{"function "}
                                      + (!isFor && stmt.value ? "while loop" : "loop")
                                      + " with more than " + std::to_string(MAX_EXEC_ITERATIONS)
                                      + " iterations");
            return FuncExec::ABORT;
        }
        const FuncExec status = execFuncStmts(stmt.body, depth);
        if (status == FuncExec::EXIT || status == FuncExec::NEXT) {
            if (!m_execLabel.empty() && m_execLabel != stmt.loopLabel) return status;
            if (status == FuncExec::EXIT) return FuncExec::NORMAL;
        } else if (status != FuncExec::NORMAL) {
            return status;
        }
    }
}

//! The arm a case statement takes, null when no choice matches; false if the selector or a
//! choice does not fold
bool Lowering::execFuncCaseArm(const Stmt& stmt, const std::vector<StmtP>*& armp) {
    AstNodeExpr* const selectorp = lowerExpr(*stmt.selector, nullptr);
    AstConst* const selConstp = foldStatic(selectorp);
    bool ok = selConstp && !selConstp->num().isFourState();
    const VType selType = selectorp ? selectorType(*stmt.selector, selectorp->dtypep()) : VType{};
    // Every choice is lowered, as evalFuncCase does, so a bad one is reported either way
    for (const auto& item : stmt.caseItems) {
        if (!ok) break;
        std::vector<AstConst*> cops;
        WideRanges wide;
        ok = lowerChoiceConsts(item.first, selectorp, selType, cops, &wide);
        bool matches = (cops.empty() && wide.empty()) || (ok && wideContains(wide, selConstp));
        for (AstConst* const cop : cops) {
            if (cop->num().isCaseEq(selConstp->num())) matches = true;
            cop->deleteTree();
        }
        if (ok && matches && !armp) armp = &item.second;
    }
    if (selConstp) selConstp->deleteTree();
    if (selectorp) selectorp->deleteTree();
    return ok;
}

//! Statements of a loop body run in place on the active bindings
Lowering::FuncExec Lowering::execFuncStmts(const std::vector<StmtP>& stmts, int depth) {
    if (depth > 64) return FuncExec::ABORT;  // evalFuncBlock reports it
    for (const StmtP& stmtp : stmts) {
        const Stmt& stmt = *stmtp;
        FuncExec status = FuncExec::NORMAL;
        switch (stmt.kind) {
        case Stmt::VAR_ASSIGN:
            if (!stmt.alternatives.empty() || !evalFuncVarAssign(stmt)) return FuncExec::ABORT;
            break;
        case Stmt::REPORT:
        case Stmt::ASSERT: break;
        case Stmt::CALL:
            if (!evalProcedureCall(stmt, depth + 1)) return FuncExec::ABORT;
            break;
        case Stmt::RETURN:
            m_execResultp = evalFuncReturn(stmt);
            return m_execResultp ? FuncExec::RETURN : FuncExec::ABORT;
        case Stmt::IF:
            for (const auto& branch : stmt.branches) {
                bool taken = true;
                if (branch.first && !foldFuncCond(*branch.first, taken)) return FuncExec::ABORT;
                if (!taken) continue;
                status = execFuncStmts(branch.second, depth + 1);
                break;
            }
            break;
        case Stmt::CASE: {
            const std::vector<StmtP>* armp = nullptr;
            if (!execFuncCaseArm(stmt, armp)) return FuncExec::ABORT;
            // No choice matched and no others: coverage is not visible here (IEEE 1076-2008 10.9),
            // so the rest of the body runs
            if (armp) status = execFuncStmts(*armp, depth + 1);
            break;
        }
        case Stmt::FOR:
        case Stmt::WHILE:
        case Stmt::LOOP: status = execFuncLoop(stmt, depth + 1); break;
        case Stmt::EXIT:
        case Stmt::NEXT: {
            bool taken = true;
            if (stmt.value && !foldFuncCond(*stmt.value, taken)) return FuncExec::ABORT;
            if (!taken) break;
            m_execLabel = stmt.loopLabel;
            return stmt.kind == Stmt::EXIT ? FuncExec::EXIT : FuncExec::NEXT;
        }
        default: return FuncExec::ABORT;
        }
        if (status != FuncExec::NORMAL) return status;
    }
    return FuncExec::NORMAL;
}

AstNodeExpr* Lowering::evalFuncFor(const Stmt& stmt, const InlineCont& postCont, int depth) {
    AstNodeExpr* staticp = nullptr;
    if (execFuncStatic(stmt, postCont, depth, staticp)) return staticp;
    FileLine* const flp = stmt.flp;
    int64_t left = 0;
    int64_t right = 0;
    bool up = true;
    if (!funcForBounds(stmt, left, right, up)) return nullptr;
    VType enumType;
    const VType* const enump = loopEnumType(stmt, enumType) ? &enumType : nullptr;
    if (up ? right < left : right > left) return postCont(activeEnv());  // Empty range
    const int64_t step = up ? 1 : -1;
    // Each iteration becomes a continuation frame; the body's continuation is the next
    std::function<AstNodeExpr*(int64_t, InlineEnv&)> evalIteration;
    evalIteration = [&](int64_t value, InlineEnv& inEnv) -> AstNodeExpr* {
        // The cap is on the iterations actually folded: a body that returns leaves the rest
        // of the range unevaluated, so a wide range can still be a short loop
        if (std::llabs(value - left) >= MAX_FOLD_ITERATIONS) {
            unsupportedError(flp, "function loop with more than "
                                      + std::to_string(MAX_FOLD_ITERATIONS) + " iterations");
            return nullptr;
        }
        InlineEnv iterEnv = cloneInlineEnv(inEnv);
        InlineBinding loopBinding{loopConst(flp, value, enump), false, true, VType{}, nullptr};
        loopBinding.type = enump ? *enump : intType(flp);
        iterEnv[stmt.loopVar] = std::move(loopBinding);
        const int64_t nextValue = value + step;
        const bool more = up ? nextValue <= right : nextValue >= right;
        const InlineCont bodyCont = [&](InlineEnv& bodyEnv) -> AstNodeExpr* {
            return more ? evalIteration(nextValue, bodyEnv) : postCont(bodyEnv);
        };
        const InlineCont exitCont
            = [&](InlineEnv& exitEnv) -> AstNodeExpr* { return postCont(exitEnv); };
        // The continuations live in this iteration's frame. Only a labeled exit or next
        // in the body can use one, and the body returns before the frame is popped.
        m_funcLoopTargets.push_back(FuncLoopTarget{stmt.loopLabel, &bodyCont, &exitCont});
        AstNodeExpr* const resultp
            = evalFuncBlock(stmt.body, 0, iterEnv, bodyCont, &exitCont, depth);
        m_funcLoopTargets.pop_back();
        deleteInlineEnv(iterEnv);
        return resultp;
    };
    return evalIteration(left, activeEnv());
}

//! Whether a conjunct of a condition folds to `value`. `and` on Booleans evaluates its left
//! operand first and the right one only when that is true (IEEE 1076-2008 9.2.2), so
//! `idx < 4 and x(idx) = '0'` is false at idx = 4 without reading x(4).
bool Lowering::conjunctFolds(const Expr& cond, bool value) {
    if (cond.kind == Expr::PAREN && cond.a) return conjunctFolds(*cond.a, value);
    if (cond.kind == Expr::BINARY && cond.text == "and" && cond.a && cond.b) {
        return conjunctFolds(*cond.a, value) || conjunctFolds(*cond.b, value);
    }
    AstNodeExpr* const condp = lowerCond(cond);
    if (!condp) return false;
    AstConst* const foldedp = foldStatic(condp);
    const bool matches = foldedp && foldedp->num().isTrue() == value;
    if (foldedp) foldedp->deleteTree();
    condp->deleteTree();
    return matches;
}

AstNodeExpr* Lowering::evalFuncWhile(const Stmt& stmt, const InlineCont& postCont, int depth) {
    AstNodeExpr* staticp = nullptr;
    if (execFuncStatic(stmt, postCont, depth, staticp)) return staticp;
    FileLine* const flp = stmt.flp;
    // One frame per iteration, like a for loop; the difference is that the trip count comes
    // from repeatedly evaluating the condition. A bare `loop` has none: only an exit ends it.
    std::function<AstNodeExpr*(int, InlineEnv&)> evalIteration;
    evalIteration = [&](int iteration, InlineEnv& inEnv) -> AstNodeExpr* {
        AstNodeExpr* condp = nullptr;
        bool taken = true;
        if (stmt.value && conjunctFolds(*stmt.value, false)) {
            taken = false;
        } else if (stmt.value) {
            condp = lowerCond(*stmt.value);
            if (!condp) return nullptr;
            // A condition that folds says whether the loop runs; one that does not splits
            // the paths, and a later iteration has to fold for the unrolling to end
            if (AstConst* const foldedp = foldStatic(condp)) {
                taken = foldedp->num().isTrue();
                foldedp->deleteTree();
                condp->deleteTree();
                condp = nullptr;
            } else if (!conjunctFolds(*stmt.value, true)) {
                // Nothing in it folds, so nothing bounds the unrolling
                condp->deleteTree();
                unsupportedError(flp, "function while loop whose condition is not static");
                return nullptr;
            }
        }
        if (!taken) return postCont(inEnv);
        const bool dynamic = condp != nullptr;
        const int64_t limit
            = dynamic || !stmt.value ? MAX_FOLD_ITERATIONS / 4 : MAX_FOLD_ITERATIONS;
        if (iteration >= limit) {
            if (condp) condp->deleteTree();
            unsupportedError(flp, std::string{"function "} + (stmt.value ? "while loop" : "loop")
                                      + " with more than " + std::to_string(limit)
                                      + (dynamic || !stmt.value ? " iterations before a static end"
                                                                : " iterations"));
            return nullptr;
        }
        InlineEnv bodyEnv = cloneInlineEnv(inEnv);
        // Running to the end of the body re-tests the condition; `exit` leaves the loop
        const InlineCont bodyCont = [&](InlineEnv& nextEnv) -> AstNodeExpr* {
            return evalIteration(iteration + 1, nextEnv);
        };
        const InlineCont exitCont
            = [&](InlineEnv& exitEnv) -> AstNodeExpr* { return postCont(exitEnv); };
        // The continuations live in this iteration's frame, as for a for loop
        m_funcLoopTargets.push_back(FuncLoopTarget{stmt.loopLabel, &bodyCont, &exitCont});
        AstNodeExpr* bodyp = nullptr;
        AstNodeExpr* afterp = nullptr;
        {
            // With a condition that does not fold, both paths are lowered
            const RuntimeBranchScope scope{dynamic ? m_runtimeBranchDepth : m_unusedDepth};
            bodyp = evalFuncBlock(stmt.body, 0, bodyEnv, bodyCont, &exitCont, depth);
            if (dynamic && bodyp) afterp = postCont(inEnv);
        }
        m_funcLoopTargets.pop_back();
        deleteInlineEnv(bodyEnv);
        if (!dynamic) return bodyp;
        if (!bodyp || !afterp) {
            condp->deleteTree();
            if (bodyp) bodyp->deleteTree();
            if (afterp) afterp->deleteTree();
            return nullptr;
        }
        return joinReturned(flp, condp, bodyp, afterp);
    };
    return evalIteration(0, activeEnv());
}

//! Value of a vector-bound local after replacing one element or slice
AstNodeExpr* Lowering::updateLocalElement(FileLine* flp, AstNodeExpr* oldp, AstNodeExpr* valuep,
                                          AstNodeDType* elemDtp, AstNodeExpr* lsbp, int width) {
    const int total = oldp->dtypep()->width();
    AstNodeExpr* valp = valuep;
    if (valp->width() != width) valp = resizeExpr(valp, typeOfDType(elemDtp), flp);
    AstNodeExpr* const extendedp
        = valp->width() == total ? valp
                                 : static_cast<AstNodeExpr*>(new AstExtend{flp, valp, total});
    extendedp->dtypep(oldp->dtypep());
    AstNodeExpr* const shiftedp = new AstShiftL{flp, extendedp, lsbp->cloneTree(false), total};
    shiftedp->dtypep(oldp->dtypep());
    V3Number maskNum{flp, total, 0u};
    for (int bit = 0; bit < width && bit < total; ++bit) maskNum.setBit(bit, '1');
    AstConst* const onesp = new AstConst{flp, maskNum};
    onesp->dtypep(oldp->dtypep());
    AstNodeExpr* const maskp = new AstShiftL{flp, onesp, lsbp, total};
    maskp->dtypep(oldp->dtypep());
    AstNodeExpr* const notmaskp = new AstNot{flp, maskp->cloneTree(false)};
    notmaskp->dtypep(oldp->dtypep());
    AstNodeExpr* const clearedp = new AstAnd{flp, oldp, notmaskp};
    clearedp->dtypep(oldp->dtypep());
    AstNodeExpr* const setp = new AstAnd{flp, shiftedp, maskp};
    setp->dtypep(oldp->dtypep());
    AstNodeExpr* const resultp = new AstOr{flp, clearedp, setp};
    resultp->dtypep(oldp->dtypep());
    return resultp;
}

AstNodeStmt* Lowering::lowerUniform(const Expr& callExpr) {
    FileLine* const flp = callExpr.flp;
    if (callExpr.args.size() != 3) {
        unsupportedError(flp, "'uniform' without three arguments");
        return nullptr;
    }
    AstNodeDType* const intDtp = intType(flp).dtp;
    AstNodeDType* const bitDtp = findBasic(flp, VBasicDTypeKwd::LOGIC);
    AstNodeDType* const realDtp = findBasic(flp, VBasicDTypeKwd::DOUBLE);
    const auto typed = [&](AstNodeExpr* nodep, AstNodeDType* dtp) {
        nodep->dtypep(dtp);
        return nodep;
    };
    const auto intConst = [&](int64_t value) { return makeIntConst(flp, value); };
    // The seed after its step, s' = a*(s rem m) - (s/m)*b, plus c when that is negative. The
    // seed is lowered once and copied per use, so each use is the same value.
    const auto seedStep
        = [&](const Expr& seedExpr, int64_t m, int64_t a, int64_t b, int64_t c) -> AstNodeExpr* {
        AstNodeExpr* const seedp = lowerExpr(seedExpr, nullptr);
        if (!seedp) return nullptr;
        const auto stepValue = [&]() -> AstNodeExpr* {
            AstNodeExpr* const remp
                = typed(new AstModDivS{flp, seedp->cloneTree(false), intConst(m)}, intDtp);
            AstNodeExpr* const quotp
                = typed(new AstDivS{flp, seedp->cloneTree(false), intConst(m)}, intDtp);
            AstNodeExpr* const scaledp = typed(new AstMul{flp, intConst(a), remp}, intDtp);
            AstNodeExpr* const offsetp = typed(new AstMul{flp, quotp, intConst(b)}, intDtp);
            return typed(new AstSub{flp, scaledp, offsetp}, intDtp);
        };
        AstNodeExpr* const resultp = typed(
            new AstCond{flp, typed(new AstLtS{flp, stepValue(), intConst(0)}, bitDtp),
                        typed(new AstAdd{flp, stepValue(), intConst(c)}, intDtp), stepValue()},
            intDtp);
        seedp->deleteTree();
        return resultp;
    };
    // Both seeds step before the result, which reads the new seeds, as the reference body does
    AstNodeExpr* const seed1p = seedStep(*callExpr.args[0], 53668, 40014, 12211, 2147483563);
    AstNodeExpr* const seed2p = seedStep(*callExpr.args[1], 52774, 40692, 3791, 2147483399);
    AstNodeExpr* const write1p = seed1p ? lowerDesignator(*callExpr.args[0], true) : nullptr;
    AstNodeExpr* const write2p = seed2p ? lowerDesignator(*callExpr.args[1], true) : nullptr;
    AstNodeExpr* const z1p = lowerExpr(*callExpr.args[0], nullptr);
    AstNodeExpr* const z2p = lowerExpr(*callExpr.args[1], nullptr);
    AstNodeExpr* const writeXp = lowerDesignator(*callExpr.args[2], true);
    if (!seed1p || !seed2p || !write1p || !write2p || !z1p || !z2p || !writeXp) {
        for (AstNodeExpr* const nodep : {seed1p, seed2p, write1p, write2p, z1p, z2p, writeXp}) {
            if (nodep) nodep->deleteTree();
        }
        return nullptr;
    }
    // The difference of the seeds, plus 2147483562 when it is below 1; scaled to [0, 1)
    const auto diffValue = [&]() {
        return typed(new AstSub{flp, z1p->cloneTree(false), z2p->cloneTree(false)}, intDtp);
    };
    AstNodeExpr* const zp
        = typed(new AstCond{flp, typed(new AstLtS{flp, diffValue(), intConst(1)}, bitDtp),
                            typed(new AstAdd{flp, diffValue(), intConst(2147483562)}, intDtp),
                            diffValue()},
                intDtp);
    AstNodeExpr* const realZp = typed(new AstIToRD{flp, zp}, realDtp);
    AstNodeExpr* const scaleConstp
        = typed(new AstConst{flp, AstConst::RealDouble{}, 4.656613e-10}, realDtp);
    AstNodeExpr* const scaledp = typed(new AstMulD{flp, realZp, scaleConstp}, realDtp);
    z1p->deleteTree();
    z2p->deleteTree();
    AstNodeStmt* const seed1Stmtp = new AstAssign{flp, write1p, seed1p};
    AstNodeStmt* const seed2Stmtp = new AstAssign{flp, write2p, seed2p};
    AstNodeStmt* const resultStmtp = new AstAssign{flp, writeXp, scaledp};
    return AstNode::addNext<AstNodeStmt, AstNodeStmt>(
        AstNode::addNext<AstNodeStmt, AstNodeStmt>(seed1Stmtp, seed2Stmtp), resultStmtp);
}

AstNodeStmt* Lowering::lowerProcedureCall(const Expr& callExpr, bool concurrent) {
    // ieee.math_real is not parsed, so its uniform is lowered here
    if (callExpr.kind == Expr::INDEX && callExpr.a && callExpr.a->text == "uniform"
        && !m_subprograms.count("uniform")) {
        return lowerUniform(callExpr);
    }
    const SubprogramRef* refp = nullptr;
    const SubprogramDecl* const subp = resolveCall(callExpr, false, &refp);
    if (!subp) {
        const std::string name
            = callExpr.kind == Expr::INDEX && callExpr.a ? callExpr.a->text : callExpr.text;
        if (!m_subprograms.count(name)) {
            callExpr.flp->v3error("VHDL: unknown subprogram '" + name + "'.");
        }
        return nullptr;  // resolveCall reported the reason for a known subprogram
    }
    m_funcWriteCost = 0;  // This call's own fold budget
    if (m_inlineFrames.empty()) m_execIterations = 0;
    InlineEnv env;
    AstNodeStmt* prologsp = nullptr;  // Out-parameter initializations
    AstNodeStmt* epilogsp = nullptr;  // Copies of the out parameters to their actuals
    // The captured environment supplies enclosing names; formals bind on top of them
    ScopeSave base;
    captureBaseFor(*refp, base, env);
    if (!bindSubprogramFormals(callExpr, *subp, base, env, prologsp, epilogsp, true, concurrent)) {
        deleteInlineEnv(env);
        if (prologsp) prologsp->deleteTree();
        if (epilogsp) epilogsp->deleteTree();
        return nullptr;
    }
    AstNodeStmt* const bodysp = expandSubprogram(callExpr, *subp, env, base, prologsp, nullptr);
    if (!epilogsp) return bodysp;
    if (!bodysp) {
        epilogsp->deleteTree();
        return nullptr;
    }
    return AstNode::addNext<AstNodeStmt, AstNodeStmt>(bodysp, epilogsp);
}

//! Expand a subprogram body as statements, once its formals are bound in `env`, which is
//! deleted here. A function (`fnp` set) leaves its statements pending and its result in
//! `fnp->valuep`.
AstNodeStmt* Lowering::expandSubprogram(const Expr& callExpr, const SubprogramDecl& subpRef,
                                        InlineEnv& env, ScopeSave& base, AstNodeStmt* prologsp,
                                        FnExpansion* fnp) {
    const SubprogramDecl* const subp = &subpRef;
    // An actual may call this same subprogram again: nesting is not recursion
    if (!m_inlineBodies.insert(subp).second) {
        deleteInlineEnv(env);
        if (prologsp) prologsp->deleteTree();
        unsupportedError(callExpr.flp, "recursive call of procedure '" + subp->spelling + "'");
        return nullptr;
    }
    // The statements of the enclosing expression's earlier calls stay out of this body
    AstNodeStmt* const outerPendingp = takePendingStmts();
    const ScopeSave outer = saveScope();
    InlineEnv* const savedInlinep = m_inlinep;
    m_inlineFrames.push_back(InlineFrame{subp, ScopeSave{}, &env});
    InlineFrame& frameRef = m_inlineFrames.back();
    restoreScope(base);
    hideFormals(*subp);
    frameRef.liveScope = saveScope();
    m_inlinep = &env;
    const auto fail = [&](AstNodeStmt* nullp) -> AstNodeStmt* {
        deleteInlineEnv(env);
        m_inlineFrames.pop_back();
        m_inlinep = savedInlinep;
        restoreScope(outer);
        m_inlineBodies.erase(subp);
        if (prologsp) prologsp->deleteTree();
        return nullp;
    };
    AstVar* retVarp = nullptr;
    VType retType;
    // An unconstrained return type takes its length from the first return lowered
    bool retSized = fnp
                    && (!isUnconstrainedMark(subp->returnType.mark) || subp->returnType.hasRange
                        || !subp->returnType.constraintMark.empty());
    if (retSized) {
        if (!resolveType(subp->returnType, retType)) return fail(nullptr);
        // A declared array type without bounds has no data type to hold the result yet
        retSized = retType.dtp != nullptr;
        if (retSized)
            retVarp = newResultVar(subp->flp, subp->name, retType);
        else
            retType = VType{};
    }

    // A declaration of the body hides an outer one of its name, or one the body captures
    std::set<std::string> declared;
    for (const FormalDecl& formal : subp->formals) {
        for (const auto& name : formal.names) declared.insert(name.first);
    }
    const auto hideOuter = [&](const std::string& folded) {
        if (!declared.insert(folded).second) return;
        hideOuterName(folded);
        const auto captured = env.find(folded);
        if (captured == env.end()) return;
        captured->second.exprp->deleteTree();
        env.erase(captured);
    };
    // A local type may name a constant of the same declarative part, so the types register
    // in source order here, once the constants before them are emitted
    std::vector<const TypeDecl*> pendingTypes;
    for (const TypeDecl& typeDecl : subp->types) pendingTypes.push_back(&typeDecl);
    const auto registerTypesBefore = [&](int lineno) {
        for (auto it = pendingTypes.begin(); it != pendingTypes.end();) {
            if ((*it)->flp->lineno() > lineno) {
                ++it;
                continue;
            }
            hideOuter((*it)->name);
            for (const auto& literal : (*it)->literals) eraseObject(literal.first);
            registerType(**it);
            it = pendingTypes.erase(it);
        }
    };
    registerSubprograms(subp->subprograms, static_cast<int>(m_inlineFrames.size() - 1));
    // An alias may name a constant declared before it, so aliases register in source order
    // with the declarations, like the types above
    std::vector<const AliasDecl*> pendingAliases;
    for (const AliasDecl& alias : subp->aliases) pendingAliases.push_back(&alias);
    const auto registerAliasesBefore = [&](int lineno) {
        for (auto it = pendingAliases.begin(); it != pendingAliases.end();) {
            if ((*it)->flp->lineno() > lineno) {
                ++it;
                continue;
            }
            if (!(*it)->hasSignature) hideOuter((*it)->name);
            registerAlias(**it);
            it = pendingAliases.erase(it);
        }
    };
    // An initial value below may call a nested subprogram, which sees its siblings
    frameRef.liveScope = saveScope();

    // Locals are real module variables reinitialized on every call, like automatics
    AstNodeStmt* initsp = nullptr;
    for (const Decl& decl : subp->decls) {
        registerTypesBefore(decl.flp->lineno());
        registerAliasesBefore(decl.flp->lineno());
        for (const auto& name : decl.names) hideOuter(name.first);
        if (decl.kind == Decl::CONSTANT) {
            std::vector<RuntimeConst> runtimeConsts;
            emitConstant(decl.names, decl.type, decl.init.get(), decl.flp, false, &runtimeConsts);
            for (const RuntimeConst& rc : runtimeConsts) {
                for (size_t i = 0; i < rc.names.size(); ++i) {
                    const std::string mangled
                        = "__Vproc_" + std::to_string(++m_procVarSeq) + "__" + rc.names[i].first;
                    AstVar* const varp = new AstVar{rc.flp, VVarType::VAR, mangled, rc.type.dtp};
                    traceDeclared(varp);
                    m_modp->addStmtsp(varp);
                    m_scope[rc.names[i].first] = VarInfo{varp, rc.type};
                    frameRef.liveScope = saveScope();
                    AstNodeExpr* const valuep
                        = i + 1 == rc.names.size() ? rc.valuep : rc.valuep->cloneTree(false);
                    AstNodeStmt* const initp = newVariableAssign(
                        rc.flp, new AstVarRef{rc.flp, varp, VAccess::WRITE}, valuep);
                    initsp = initsp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(initsp, initp)
                                    : initp;
                }
            }
            continue;
        }
        VType ltype;
        if (!resolveType(decl.type, ltype)) return fail(nullptr);
        if (rejectUnmodelledObject(ltype, decl.flp)) return fail(nullptr);
        for (const auto& name : decl.names) {
            const std::string mangled
                = "__Vproc_" + std::to_string(++m_procVarSeq) + "__" + name.first;
            AstVar* const varp = new AstVar{decl.flp, VVarType::VAR, mangled, ltype.dtp};
            traceDeclared(varp);
            m_modp->addStmtsp(varp);
            m_scope[name.first] = VarInfo{varp, ltype};
            m_variables.insert(varp);
            frameRef.liveScope = saveScope();
            AstNodeExpr* rhsp = nullptr;
            if (decl.init) rhsp = lowerExpr(*decl.init, &ltype);
            if (!rhsp) rhsp = makeDefaultValue(decl.flp, ltype);
            AstNodeExpr* const lhsp = new AstVarRef{decl.flp, varp, VAccess::WRITE};
            AstNodeStmt* const initp = newVariableAssign(decl.flp, lhsp, rhsp);
            initsp = initsp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(initsp, initp) : initp;
        }
    }
    // A type or alias no declaration follows still belongs to the part
    registerTypesBefore(INT_MAX);
    registerAliasesBefore(INT_MAX);
    frameRef.liveScope = saveScope();  // A nested subprogram sees all of this part

    bool fallsThrough = true;
    m_retFrames.push_back(
        ReturnFrame{retVarp, retType, nullptr, m_loops.size(), fnp != nullptr, retSized});
    AstNodeStmt* bodysp = lowerProcChain(rawPtrs(subp->body), 0, fallsThrough);
    if (fnp) {
        retVarp = m_retFrames.back().resultp;
        retType = m_retFrames.back().type;
    }
    // A return from inside a loop latches a flag the statements after the loop test
    if (AstVar* const flagp = m_retFrames.back().flagp) {
        bodysp
            = AstNode::addNext<AstNodeStmt, AstNodeStmt>(clearLoopFlag(subp->flp, flagp), bodysp);
        // The flag guards the writes of the result, which liveness analysis cannot follow, so
        // it would count the result as read before it is written
        if (fnp && retVarp) {
            bodysp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(
                new AstAssign{subp->flp, new AstVarRef{subp->flp, retVarp, VAccess::WRITE},
                              makeVectorConst(subp->flp, retType, 0)},
                bodysp);
        }
    }
    m_retFrames.pop_back();
    AstNodeStmt* resultp = prologsp;
    prologsp = nullptr;
    if (initsp)
        resultp = resultp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(resultp, initsp) : initsp;
    if (bodysp)
        resultp = resultp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(resultp, bodysp) : bodysp;
    resultp = fail(resultp);
    UASSERT_OBJ(!m_pendingStmtp, subp->flp, "Pending statements left behind by a subprogram body");
    m_pendingStmtp = outerPendingp;
    if (!fnp) return resultp;
    if (!resultp) return nullptr;
    if (!retVarp) {
        unsupportedError(subp->flp, "function '" + subp->spelling + "' without a return value");
        resultp->deleteTree();
        return nullptr;
    }
    addPendingStmt(resultp);
    fnp->valuep = new AstVarRef{subp->flp, retVarp, VAccess::READ};
    if (retType.isVector() && retType.elemWidth > 0) noteCallType(callExpr, fnp->valuep, retType);
    return resultp;
}

std::vector<const Stmt*> Lowering::rawPtrs(const std::vector<StmtP>& stmts) {
    std::vector<const Stmt*> out;
    out.reserve(stmts.size());
    for (const StmtP& stmtp : stmts) out.push_back(stmtp.get());
    return out;
}

//! Lower a procedure statement chain. `fallsThroughp` is false when every path returns
AstNodeStmt* Lowering::lowerProcChain(const std::vector<const Stmt*>& stmts, std::size_t index,
                                      bool& fallsThroughp) {
    m_varVals.clear();
    AstNodeStmt* headp = nullptr;
    const auto add = [&headp](AstNodeStmt* nodep) {
        if (nodep)
            headp = headp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(headp, nodep) : nodep;
    };
    for (std::size_t i = index; i < stmts.size(); ++i) {
        const Stmt& stmt = *stmts[i];
        if (stmt.kind == Stmt::RETURN) {
            add(lowerReturn(stmt));
            fallsThroughp = false;
            return headp;
        }
        if (stmt.kind == Stmt::IF) {
            AstNodeStmt* const ifp
                = lowerProcIf(stmt, 0, {stmts.begin() + i + 1, stmts.end()}, fallsThroughp);
            add(ifp);
            return headp;
        }
        if (stmt.kind == Stmt::CASE) {
            AstNodeStmt* const casep
                = lowerProcCase(stmt, {stmts.begin() + i + 1, stmts.end()}, fallsThroughp);
            add(casep);
            return headp;
        }
        const bool savedMaterialize = m_materializeLocals;
        m_materializeLocals = true;
        AstNodeStmt* const stmtNodep = lowerStmt(stmt);
        AstNodeStmt* const pendingp = takePendingStmts();
        m_materializeLocals = savedMaterialize;
        if (pendingp) {
            add(stmtNodep ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(pendingp, stmtNodep)
                          : pendingp);
        } else {
            add(stmtNodep);
        }
        // A return inside the loop latched its flag: the rest of the body runs without it
        if (containsReturn(stmt) && m_retFrames.back().flagp) {
            bool restFalls = true;
            AstNodeStmt* const restp = lowerProcChain(stmts, i + 1, restFalls);
            if (restp) {
                AstNodeExpr* const notp = new AstNot{
                    stmt.flp, new AstVarRef{stmt.flp, m_retFrames.back().flagp, VAccess::READ}};
                notp->dtypep(findBasic(stmt.flp, VBasicDTypeKwd::LOGIC));
                add(new AstIf{stmt.flp, notp, restp, nullptr});
            }
            fallsThroughp = true;
            return headp;
        }
    }
    fallsThroughp = true;
    return headp;
}

//! Lower the statements and then `tail`, so a return truncates the tail in that path only
AstNodeStmt* Lowering::lowerProcChainWithTail(const std::vector<StmtP>& stmts,
                                              const std::vector<const Stmt*>& tail,
                                              bool& fallsThroughp) {
    std::vector<const Stmt*> combined = rawPtrs(stmts);
    combined.insert(combined.end(), tail.begin(), tail.end());
    return lowerProcChain(combined, 0, fallsThroughp);
}

//! Lower an if/elsif/else statement, appending the following statements to each branch
AstNodeStmt* Lowering::lowerProcIf(const Stmt& stmt, std::size_t branchIndex,
                                   const std::vector<const Stmt*>& tail, bool& fallsThroughp) {
    m_varVals.clear();
    FileLine* const flp = stmt.flp;
    const auto& branch = stmt.branches[branchIndex];
    AstNodeExpr* const condp = branch.first ? lowerCond(*branch.first) : nullptr;
    if (branch.first && !condp) {
        fallsThroughp = false;
        return nullptr;
    }
    if (!condp) {
        // The final else has no condition, so its statements are appended as they are
        return lowerProcChainWithTail(branch.second, tail, fallsThroughp);
    }
    // A static condition picks its branch before it is lowered: a branch that cannot run
    // may hold an out-of-range slice, a run-time check (IEEE 1076-2008 8.5)
    if (AstConst* const foldedp = foldStatic(condp)) {
        const bool decided = foldedp->num().width() == 1 && !foldedp->num().isFourState();
        const bool taken = decided && foldedp->num().toUInt() != 0;
        foldedp->deleteTree();
        if (decided) {
            condp->deleteTree();
            if (taken) return lowerProcChainWithTail(branch.second, tail, fallsThroughp);
            return branchIndex + 1 < stmt.branches.size()
                       ? lowerProcIf(stmt, branchIndex + 1, tail, fallsThroughp)
                       : lowerProcChain(tail, 0, fallsThroughp);
        }
    }
    bool thenFalls = true;
    AstNodeStmt* const thensp = lowerProcChainWithTail(branch.second, tail, thenFalls);
    bool elseFalls = true;
    AstNodeStmt* elsesp = nullptr;
    if (branchIndex + 1 < stmt.branches.size()) {
        elsesp = lowerProcIf(stmt, branchIndex + 1, tail, elseFalls);
    } else {
        // A missing else falls through to the following statements
        elsesp = lowerProcChain(tail, 0, elseFalls);
    }
    fallsThroughp = thenFalls || elseFalls;
    return new AstIf{flp, condp, thensp, elsesp};
}

//! Lower a case statement, appending the following statements to each alternative
AstNodeStmt* Lowering::lowerProcCase(const Stmt& stmt, const std::vector<const Stmt*>& tail,
                                     bool& fallsThroughp) {
    m_varVals.clear();
    FileLine* const flp = stmt.flp;
    AstNodeExpr* const selectorp = lowerExpr(*stmt.selector, nullptr);
    if (!selectorp) {
        fallsThroughp = false;
        return nullptr;
    }
    const VType selType = selectorType(*stmt.selector, selectorp->dtypep());
    // The alternatives, as case items, or as a chain of conditions when a choice range is
    // too wide to expand
    struct Alternative final {
        std::vector<AstConst*> cops;
        WideRanges wide;
        AstNodeStmt* bodyp = nullptr;
    };
    std::vector<Alternative> alternatives;
    bool anyWide = false;
    fallsThroughp = false;
    bool failed = false;
    for (const auto& item : stmt.caseItems) {
        Alternative alt;
        if (!lowerChoiceConsts(item.first, selectorp, selType, alt.cops, &alt.wide)) {
            for (AstConst* const cop : alt.cops) cop->deleteTree();
            failed = true;
            break;
        }
        anyWide = anyWide || !alt.wide.empty();
        bool altFalls = true;
        alt.bodyp = lowerProcChainWithTail(item.second, tail, altFalls);
        fallsThroughp = fallsThroughp || altFalls;
        alternatives.push_back(std::move(alt));
    }
    if (!failed && hasMetavalues(selType)
        && std::none_of(alternatives.begin(), alternatives.end(),
                        [](const Alternative& alt) { return alt.cops.empty(); })) {
        errorCaseCoverage(flp);
        failed = true;
    }
    if (failed) {
        for (Alternative& alt : alternatives) {
            for (AstConst* const cop : alt.cops) cop->deleteTree();
            if (alt.bodyp) alt.bodyp->deleteTree();
        }
        selectorp->deleteTree();
        return nullptr;
    }
    if (anyWide) {
        AstNodeStmt* chainp = nullptr;
        for (std::size_t i = alternatives.size(); i-- > 0;) {
            Alternative& alt = alternatives[i];
            if (alt.cops.empty() && alt.wide.empty()) {  // The others alternative ends the chain
                if (chainp) chainp->deleteTree();
                chainp = alt.bodyp;
                continue;
            }
            AstNodeExpr* const condp = choiceCond(flp, selectorp, alt.cops, alt.wide);
            chainp = new AstIf{flp, condp, alt.bodyp, chainp};
        }
        selectorp->deleteTree();
        return chainp;
    }
    AstCaseItem* itemsp = nullptr;
    for (Alternative& alt : alternatives) {
        AstCaseItem* const itemp = alt.cops.empty()
                                       ? new AstCaseItem{flp, nullptr, alt.bodyp}
                                       : new AstCaseItem{flp, alt.cops.front(), alt.bodyp};
        for (std::size_t i = 1; i < alt.cops.size(); ++i) itemp->addCondsp(alt.cops[i]);
        itemsp = itemsp ? AstNode::addNext<AstCaseItem, AstCaseItem>(itemsp, itemp) : itemp;
    }
    return makeCase(flp, selectorp, itemsp);
}

//! Whether a statement list (recursively) contains a return
bool Lowering::containsReturn(const Stmt& stmt) {
    if (stmt.kind == Stmt::RETURN) return true;
    const auto inList = [](const std::vector<StmtP>& list) {
        return std::any_of(list.begin(), list.end(),
                           [](const StmtP& stmtp) { return stmtp && containsReturn(*stmtp); });
    };
    if (inList(stmt.body)) return true;
    for (const auto& branch : stmt.branches) {
        if (inList(branch.second)) return true;
    }
    for (const auto& item : stmt.caseItems) {
        if (inList(item.second)) return true;
    }
    return false;
}

AstVar* Lowering::newResultVar(FileLine* flp, const std::string& name, const VType& type) {
    AstVar* const varp = new AstVar{
        flp, VVarType::VAR, "__Vret_" + std::to_string(++m_procVarSeq) + "__" + name, type.dtp};
    m_modp->addStmtsp(varp);
    return varp;
}

//! A return: the value goes to the result variable, and a return inside loops of this
//! body also latches the flag and ends each of those loops
AstNodeStmt* Lowering::lowerReturn(const Stmt& stmt) {
    FileLine* const flp = stmt.flp;
    if (m_retFrames.empty()) {
        unsupportedError(flp, "return outside a subprogram body");
        return nullptr;
    }
    const std::size_t frameIndex = m_retFrames.size() - 1;
    AstNodeStmt* headp = nullptr;
    if (m_retFrames[frameIndex].function) {
        if (!stmt.value) {
            unsupportedError(flp, "return without a value in a function");
            return nullptr;
        }
        const VType declared = m_retFrames[frameIndex].type;
        VType base;
        const VType* const contextp
            = m_retFrames[frameIndex].sized
                  ? &declared
                  : baseContext(*stmt.value, m_inlineFrames.back().declp->returnType, base);
        AstNodeExpr* const valuep = lowerExpr(*stmt.value, contextp);
        if (!valuep) return nullptr;
        if (!m_retFrames[frameIndex].resultp) {
            VType type = typeOfValue(*stmt.value, valuep);
            if (!type.dtp) type = typeOfDType(valuep->dtypep());
            m_retFrames[frameIndex].type = type;
            m_retFrames[frameIndex].resultp = newResultVar(flp, "result", type);
        }
        const VType type = m_retFrames[frameIndex].type;
        if (!m_retFrames[frameIndex].sized && valuep->width() != type.width) {
            unsupportedError(flp, "function returns values of different lengths");
            valuep->deleteTree();
            return nullptr;
        }
        headp = newVariableAssign(
            flp, new AstVarRef{flp, m_retFrames[frameIndex].resultp, VAccess::WRITE},
            resizeExpr(valuep, type, flp));
        headp = takePendingFor(headp);
    } else if (stmt.value) {
        unsupportedError(flp, "return value in a procedure body");
        return nullptr;
    }
    const std::size_t loopBase = m_retFrames[frameIndex].loopBase;
    if (m_loops.size() <= loopBase) return headp;
    if (!m_retFrames[frameIndex].flagp) m_retFrames[frameIndex].flagp = newLoopFlag(flp, "return");
    const auto add = [&headp](AstNodeStmt* nodep) {
        headp = headp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(headp, nodep) : nodep;
    };
    add(setLoopFlag(flp, m_retFrames[frameIndex].flagp, nullptr));
    for (std::size_t i = loopBase; i < m_loops.size(); ++i) {
        add(setLoopFlag(flp, m_loops[i].exitp, nullptr));
    }
    return headp;
}

}  // namespace vhdlnative
