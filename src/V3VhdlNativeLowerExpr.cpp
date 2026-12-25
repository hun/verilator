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
// Lowers VHDL expressions into the V3 AST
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

bool Lowering::containsEdgeCall(const Expr& expr, bool orEvent) const {
    if (expr.kind == Expr::INDEX && expr.a && expr.a->kind == Expr::NAME
        && (expr.a->text == "rising_edge" || expr.a->text == "falling_edge")) {
        return true;
    }
    if (orEvent && expr.kind == Expr::ATTR && expr.text == "event") return true;
    if (expr.a && containsEdgeCall(*expr.a, orEvent)) return true;
    if (expr.b && containsEdgeCall(*expr.b, orEvent)) return true;
    if (expr.c && containsEdgeCall(*expr.c, orEvent)) return true;
    for (const ExprP& argp : expr.args) {
        if (argp && containsEdgeCall(*argp, orEvent)) return true;
    }
    return false;
}

AstNodeExpr* Lowering::lowerCharLiteral(FileLine* flp, const Expr& expr, const VType* contextp) {
    // A character can itself be an enumeration literal ('z'); resolve it to the
    // enum value before treating it as a logic value or 8-bit character code.
    if (contextp && contextp->kind == VType::ENUM) {
        const std::string key = std::string{"'"} + expr.charValue + "'";
        for (size_t i = 0; i < contextp->literals.size(); ++i) {
            if (contextp->literals[i] != key) continue;
            AstConst* const constp
                = new AstConst{flp, V3Number{flp, contextp->width, static_cast<uint32_t>(i)}};
            constp->dtypep(contextp->dtp);
            return constp;
        }
    }
    // A character in an 8-bit character context is its code; otherwise a logic value
    if (contextp && contextp->isVector() && contextp->width == 8) {
        return makeVectorConst(flp, *contextp, static_cast<unsigned char>(expr.charValue));
    }
    const char bit = vhdlLogicBit(expr.charValue);
    if (bit == 0) {
        unsupportedError(flp, std::string{"character literal '"} + expr.charValue
                                  + "' outside a logic context");
        return nullptr;
    }
    return bitConst(flp, bit);
}

//! A literal giving a vector of std_ulogic or bit its value holds only that type's
//! characters; strings and arrays of user enumerations take others
bool Lowering::checkLiteralElements(FileLine* flp, const Expr& expr, const VType* contextp) {
    if (!contextp || !contextp->isVector() || contextp->elemWidth != 1) return true;
    // A string's packed type, eight bits a character, can carry a vector's name; a vector of
    // that width would not take the literal's length anyway
    if (contextp->width == 8 * static_cast<int>(expr.spelling.size())) return true;
    // A packed type without a name or element does not say what it holds
    const VType* const elemp = contextp->elemp.get();
    const std::string& name = contextp->typeName;
    const bool logicVector = name == "std_logic_vector" || name == "std_ulogic_vector"
                             || name == "bit_vector" || name == "unsigned" || name == "signed";
    if (elemp ? (elemp->kind != VType::LOGIC && elemp->kind != VType::BIT)
                    || elemp->typeName == "boolean"
              : !logicVector) {
        return true;
    }
    const bool bit = contextp->kwd == VBasicDTypeKwd::BIT || (elemp && elemp->kind == VType::BIT);
    const size_t bad = expr.spelling.find_first_not_of(bit ? "01" : "UX01ZWLH-");
    if (bad == std::string::npos) return true;
    flp->v3error(std::string{"VHDL: character '"} + expr.spelling[bad]
                 + "' is not a value of type " + (bit ? "bit" : "std_ulogic")
                 + " (IEEE 1076-2008 9.3.2).");
    return false;
}

//! A string literal of an array type whose element is an enumeration type with character
//! literals: the position of each
AstNodeExpr* Lowering::lowerEnumArrayLiteral(FileLine* flp, const Expr& expr, VType type) {
    const int length = static_cast<int>(expr.spelling.size());
    V3Number num{flp, length * type.elemWidth, 0u};
    for (int i = 0; i < length; ++i) {
        const char ch = expr.spelling[i];
        const int position = type.elemp->indexOf(std::string{"'"} + ch + "'");
        if (position < 0) {
            flp->v3error(std::string{"VHDL: character '"} + ch + "' is not a value of type "
                         + type.elemp->typeName + " (IEEE 1076-2008 9.3.2).");
            return nullptr;
        }
        for (int bit = 0; bit < type.elemWidth; ++bit) {
            if ((position >> bit) & 1) num.setBit((length - 1 - i) * type.elemWidth + bit, '1');
        }
    }
    if (type.width != num.width()) {
        type.width = num.width();
        type.left = 0;
        type.right = length - 1;
        type.ascending = true;
        type.dtp = findVectorWidth(flp, VBasicDTypeKwd::LOGIC, VSigning::NOSIGN, type.width);
    }
    AstConst* const constp = new AstConst{flp, num};
    constp->dtypep(type.dtp);
    m_exprTypes[&expr] = LoweredType{constp, type};
    return constp;
}

AstNodeExpr* Lowering::lowerBitStringLiteral(FileLine* flp, const Expr& expr,
                                             const VType* contextp) {
    // A string literal whose characters are all logic characters is a bit vector in a
    // logic context, but a string in a character-array context: `"ZU"` is a legal
    // std_logic_vector and a legal `string` (IEEE 1076-2008 9.3.2, 15.7)
    if (contextp && !expr.spelling.empty() && isCharacterArray(*contextp)) {
        return makeStringConst(flp, expr.spelling);
    }
    if (!checkLiteralElements(flp, expr, contextp)) return nullptr;
    const int width = static_cast<int>(expr.bits.size());
    AstNodeDType* dtp = nullptr;
    if (contextp && contextp->isVector() && contextp->width == width) {
        dtp = contextp->dtp;
    } else {
        // The literal runs from the left bound of its array type's index subtype, which is
        // natural for these marks (IEEE 1076-2008 9.3.2)
        dtp = findVector(flp, VBasicDTypeKwd::LOGIC, VSigning::NOSIGN, 0, width - 1, true);
    }
    return makeBitsConst(flp, dtp, expr.bits);
}

AstNodeExpr* Lowering::unknownName(const Expr& expr) const {
    if (m_foldedLines.count(expr.text)) {
        unsupportedError(expr.flp, "value of a line in a function that is folded");
    } else {
        expr.flp->v3error("VHDL: unknown identifier '" + expr.spelling + "'.");
    }
    return nullptr;
}

AstNodeExpr* Lowering::lowerName(FileLine* flp, const Expr& expr, const VType* contextp) {
    if (activeEnv().count(expr.text)) return inlineBinding(flp, expr.text, false);
    // An expected enumeration type picks its own literal, even when another visible
    // enumeration declares the same name (IEEE 1076-2008 12.5)
    if (contextp && contextp->kind == VType::ENUM) {
        const int position = contextp->indexOf(expr.text);
        if (position >= 0) {
            AstConst* const constp = new AstConst{
                flp, V3Number{flp, contextp->width, static_cast<uint32_t>(position)}};
            constp->dtypep(contextp->dtp);
            return constp;
        }
    }
    if (m_ambiguousLiterals.count(expr.text)) {
        flp->v3error("VHDL: enumeration literal '" + expr.spelling + "' is ambiguous.");
        return nullptr;
    }
    if (rejectAmbiguous(flp, expr.text, expr.spelling)) return nullptr;
    const auto constIt = m_consts.find(expr.text);
    if (constIt != m_consts.end()) return makeNamedConst(flp, expr.text, constIt->second);
    const auto preIt = m_preConsts.find(expr.text);
    if (preIt != m_preConsts.end()) return makeIntConst(flp, preIt->second);
    const auto valueIt = m_constValues.find(expr.text);
    if (valueIt != m_constValues.end()) return valueIt->second->cloneTree(false);
    const auto enumIt = m_enumConsts.find(expr.text);
    if (enumIt != m_enumConsts.end()) return enumIt->second->cloneTree(false);
    const auto it = m_scope.find(expr.text);
    if (it == m_scope.end()) {
        if (AstNodeExpr* const aliasp = lowerAlias(expr, false)) return aliasp;
        double realValue = 0.0;
        if (isRealConst(expr.text, &realValue)) {
            AstConst* const constp = new AstConst{flp, AstConst::RealDouble{}, realValue};
            constp->dtypep(findBasic(flp, VBasicDTypeKwd::DOUBLE));
            return constp;
        }
        if (expr.text == "now" && !m_subprograms.count(expr.text)) return makeNow(flp);
        if (m_subprograms.count(expr.text)) {
            // A function whose formals all have defaults may be called without
            // parentheses; a procedure name alone is not a value
            const std::vector<const SubprogramRef*> visible = visibleSubprograms(expr.text);
            const bool anyFunction
                = std::any_of(visible.begin(), visible.end(), [](const SubprogramRef* const refp) {
                      return refp->declp->kind == SubprogramDecl::FUNCTION;
                  });
            if (!anyFunction) {
                flp->v3error("VHDL: procedure '" + expr.spelling + "' used in an expression.");
                return nullptr;
            }
            Expr call{Expr::CALL};
            call.flp = flp;
            call.text = expr.text;
            call.spelling = expr.spelling;
            return lowerFunctionCall(call, contextp);
        }
        // A control character such as NUL is a literal of the character type, which a
        // context of eight bits stands for
        const int code = controlCharacterCode(expr.text);
        if (code >= 0 && contextp && contextp->isVector() && contextp->width == 8) {
            return makeVectorConst(flp, *contextp, static_cast<unsigned char>(code));
        }
        if (code >= 0) {
            // With no eight-bit context it is still a character: an operand of `&` or a
            // string element
            VType charType;
            charType.kind = VType::VECTOR;
            charType.kwd = VBasicDTypeKwd::LOGIC;  // As a string's elements
            charType.signing = VSigning::UNSIGNED;
            charType.width = 8;
            charType.typeName = "character";
            charType.dtp = findVectorWidth(flp, charType.kwd, charType.signing, 8);
            return makeVectorConst(flp, charType, static_cast<unsigned char>(code));
        }
        return unknownName(expr);
    }
    return new AstVarRef{flp, it->second.varp, VAccess::READ};
}

//! `std.standard.now`, the current time as a count of femtoseconds
AstNodeExpr* Lowering::makeNow(FileLine* flp) {
    // The time is only known in the module's timeunit, and one second imported into that unit
    // says how long it is, both filled in after this frontend
    AstTimeImport* const secondp
        = new AstTimeImport{flp, new AstConst{flp, AstConst::RealDouble{}, 1.0}};
    secondp->dtypeSetDouble();
    AstNodeExpr* const secondsp = new AstDivD{flp, new AstTimeD{flp, VTimescale{}}, secondp};
    AstNodeExpr* const fsp
        = new AstMulD{flp, secondsp, new AstConst{flp, AstConst::RealDouble{}, 1e15}};
    AstNodeExpr* const countp = new AstRToIRoundS{flp, fsp};
    countp->dtypep(timeType(flp).dtp);
    return countp;
}

AstNodeExpr* Lowering::lowerQualification(FileLine* flp, const Expr& expr, const VType* contextp) {
    // A type qualification fixes the operand's type and keeps its width. A
    // vector mark without a constraint takes an aggregate operand's bounds
    // from the choices it covers.
    const auto declared = m_types.find(expr.text);
    const bool builtinVector = expr.text == "std_logic_vector" || expr.text == "std_ulogic_vector"
                               || expr.text == "bit_vector" || expr.text == "unsigned"
                               || expr.text == "signed";
    // A null string literal has no elements, so its bounds are the index subtype's left
    // and the value before it (IEEE 1076-2008 9.3.2, 5.2.1). A packed value cannot be zero
    // bits wide, so the empty value is one bit and the bounds live in the recorded VHDL type
    const Expr* nullOperandp = expr.a.get();
    while (nullOperandp->kind == Expr::PAREN && nullOperandp->a) {
        nullOperandp = nullOperandp->a.get();
    }
    if (nullOperandp->kind == Expr::BITS_LIT && nullOperandp->bits.empty()
        && (builtinVector || expr.text == "string")) {
        const bool stringMark = expr.text == "string";
        VType nullType = stringMark ? stringType(flp, 0)
                                    : vectorType(flp,
                                                 expr.text == "bit_vector" ? VBasicDTypeKwd::BIT
                                                                           : VBasicDTypeKwd::LOGIC,
                                                 vectorSigning(expr.text), 0);
        if (!stringMark) {
            nullType.left = 0;
            nullType.right = -1;
            nullType.ascending = true;
        }
        VType placeholder = nullType;
        placeholder.width = 1;
        placeholder.left = 0;
        placeholder.right = 0;
        placeholder.ascending = false;
        placeholder.dtp = findVectorWidth(flp, placeholder.kwd, placeholder.signing, 1);
        AstConst* const valuep = makeBitsConst(flp, placeholder.dtp, std::string{"0"});
        m_exprTypes[&expr] = LoweredType{valuep, nullType};
        return valuep;
    }
    if (nullOperandp->kind == Expr::BITS_LIT && builtinVector) {
        const VType type
            = sizedLiteralType(flp, expr.text, static_cast<int>(nullOperandp->bits.size()));
        return lowerExpr(*nullOperandp, &type);
    }
    const bool aggregateOperand
        = expr.a->kind == Expr::AGG_POSITIONAL || expr.a->kind == Expr::AGG_NAMED;
    const auto unconstrainedRecord = [](const VType& type) {
        const std::vector<VField>& fields = type.fields.data();
        return type.kind == VType::RECORD
               && std::any_of(fields.begin(), fields.end(),
                              [](const VField& field) { return field.width == 0; });
    };
    AstNodeExpr* valuep = nullptr;
    if (aggregateOperand && declared != m_types.end()) {
        if (unconstrainedRecord(declared->second)) {
            // An unconstrained record mark takes each element's bounds from the value its
            // association gives (IEEE 1076-2008 9.3.6, 9.3.3)
            TypeSpec spec;
            spec.flp = flp;
            spec.mark = expr.text;
            completeRecordType(spec, *expr.a);
            if (!spec.memberConstraints.empty()) {
                VType marked;
                if (!resolveType(spec, marked)) return nullptr;
                AstNodeExpr* const valuep = lowerExpr(*expr.a, &marked);
                // typeOfLowered sees only the packed dtype, so keep the record type
                if (valuep) m_exprTypes[&expr] = LoweredType{valuep, marked};
                return valuep;
            }
        }
        valuep = lowerExpr(*expr.a, &declared->second);
    } else if (aggregateOperand && builtinVector) {
        VType aggregateType;
        aggregateType.kind = VType::VECTOR;
        aggregateType.kwd
            = expr.text == "bit_vector" ? VBasicDTypeKwd::BIT : VBasicDTypeKwd::LOGIC;
        aggregateType.signing = vectorSigning(expr.text);
        int64_t low = 0;
        int64_t high = 0;
        if (!aggregateBounds(*expr.a, low, high)) {
            unsupportedError(flp, "qualified aggregate with a non-static choice");
            return nullptr;
        }
        aggregateType.left = static_cast<int>(low);
        aggregateType.right = static_cast<int>(high);
        aggregateType.ascending = true;
        aggregateType.width = static_cast<int>(high - low + 1);
        aggregateType.dtp
            = findVector(flp, aggregateType.kwd, aggregateType.signing, aggregateType.left,
                         aggregateType.right, aggregateType.ascending);
        valuep = lowerExpr(*expr.a, &aggregateType);
    } else {
        TypeSpec mark;
        mark.flp = flp;
        mark.mark = expr.text;
        VType base;
        const VType* markp = baseContext(*expr.a, mark, base);
        // The literal 'Z' is a character or a logic value, as the mark says
        if (!markp && expr.text == "character" && formalType(mark, base)) markp = &base;
        valuep = lowerExpr(*expr.a, markp ? markp : contextp);
    }
    if (!valuep) return nullptr;
    const VType valueType = typeOfDType(valuep->dtypep());
    // An unconstrained mark leaves the operand's own bounds (IEEE 1076-2008 9.3.6)
    if (declared != m_types.end()
        && (declared->second.unconstrainedBase || !declared->second.dtp)) {
        return valuep;
    }
    if (declared != m_types.end()) return resizeExpr(valuep, declared->second, flp);
    // A predefined scalar mark keeps its scalar type (IEEE 1076-2008 9.3.6),
    // so `integer'(x)` stays an integer instead of becoming a vector
    TypeSpec markSpec;
    markSpec.flp = flp;
    markSpec.mark = expr.text;
    VType scalar;
    if (formalType(markSpec, scalar) && !scalar.isVector()) {
        return resizeExpr(valuep, scalar, flp);
    }
    VBasicDTypeKwd kwd = VBasicDTypeKwd::LOGIC;
    VSigning signing = VSigning::NOSIGN;
    if (expr.text == "bit_vector" || expr.text == "bit") kwd = VBasicDTypeKwd::BIT;
    if (expr.text == "signed" || expr.text == "unsigned") signing = vectorSigning(expr.text);
    const VType target = vectorType(flp, kwd, signing, valueType.width);
    return resizeExpr(valuep, target, flp);
}

AstNodeExpr* Lowering::lowerUnary(FileLine* flp, const Expr& expr, const VType* contextp) {
    bool userFound = false;
    if (AstNodeExpr* const userp = lowerUserOperator(expr, contextp, userFound)) return userp;
    if (userFound) return nullptr;
    // `not` yields its operand's type, so an aggregate operand takes the context's type
    // (IEEE 1076-2008 9.2.2, 9.3.3.1)
    const Expr* operandExprp = expr.a.get();
    while (operandExprp->kind == Expr::PAREN && operandExprp->a) {
        operandExprp = operandExprp->a.get();
    }
    const bool aggregateOperand
        = expr.text == "not"
          && (operandExprp->kind == Expr::AGG_POSITIONAL || operandExprp->kind == Expr::AGG_NAMED);
    // So does a call that only its result type tells apart from another
    const bool sameType
        = expr.text == "not" || expr.text == "-" || expr.text == "+" || expr.text == "abs";
    const bool typedOperand
        = aggregateOperand || (sameType && contextp && choosesByResult(*operandExprp));
    AstNodeExpr* operandp = lowerExpr(*expr.a, typedOperand ? contextp : nullptr);
    if (!operandp) return nullptr;
    const VType loweredType = typeOfLowered(*expr.a, operandp);
    if (isFixedType(loweredType)) return lowerFixedUnary(flp, expr, operandp, loweredType);
    const VType type = typeOfDType(operandp->dtypep());
    const bool reduction = expr.text == "and" || expr.text == "or" || expr.text == "xor"
                           || expr.text == "nand" || expr.text == "nor" || expr.text == "xnor";
    if (reduction) return makeReduction(flp, operandp, expr.text);
    if (expr.text == "abs") {
        // numeric_std defines "abs" for a signed operand (IEEE 1076-2008
        // 16.8.5), which compares and negates in place
        const bool signedLogic = isSignedLogicVector(type);
        const bool signedVec = type.isVector() && type.isSigned();
        const bool realOperand = type.kind == VType::REAL;
        if (!type.isInt() && !signedVec && !signedLogic && !realOperand) {
            unsupportedError(flp, "abs of a non-integer value");
            operandp->deleteTree();
            return nullptr;
        }
        // |x| is x when x is not negative, and -x otherwise
        AstNodeExpr* ltZerop = nullptr;
        AstNodeExpr* negp = nullptr;
        if (realOperand) {
            AstConst* const zerop = new AstConst{flp, AstConst::RealDouble{}, 0.0};
            zerop->dtypep(operandp->dtypep());
            ltZerop = new AstLtD{flp, operandp->cloneTree(false), zerop};
            negp = new AstNegateD{flp, operandp->cloneTree(false)};
        } else {
            AstNodeExpr* zerop = type.isInt() ? static_cast<AstNodeExpr*>(makeIntConst(flp, 0))
                                              : makeVectorConst(flp, type, 0);
            AstNodeExpr* valuep = operandp->cloneTree(false);
            if (signedLogic) {
                // The width pass only keeps a signed comparison when its operands are signed
                valuep = new AstSigned{flp, valuep};
                valuep->dtypep(operandp->dtypep());
                zerop = new AstSigned{flp, zerop};
                zerop->dtypep(operandp->dtypep());
            }
            ltZerop = new AstLtS{flp, valuep, zerop};
            negp = new AstNegate{flp, operandp->cloneTree(false)};
        }
        ltZerop->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        negp->dtypep(operandp->dtypep());
        AstCond* const resultp = new AstCond{flp, ltZerop, negp, operandp};
        resultp->dtypep(operandp->dtypep());
        return resultp;
    }
    if (expr.text == "??") {
        // Implicit condition: false for metavalues, which the 2-state model has none of
        AstNodeExpr* const oneConstp = operandp->dtypep()->width() == 1
                                           ? bitConst(flp, '1')
                                           : resizeExpr(bitConst(flp, '1'), type, flp);
        AstEqCase* const eqp = new AstEqCase{flp, operandp, oneConstp};
        eqp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        return eqp;
    }
    if (expr.text == "not") {
        VType operandType;
        if (!actualType(*expr.a, operandType)) operandType = type;
        // `not` is predefined for bit, boolean and arrays of them; an integer,
        // enumeration or character array has no such operator (IEEE 1076-2008 9.2.2)
        const bool logicArray = operandType.kind != VType::ARRAY || !operandType.elemp
                                || (operandType.elemWidth == 1
                                    && (operandType.elemp->typeName.empty()
                                        || operandType.elemp->typeName == "std_ulogic"
                                        || operandType.elemp->typeName == "bit"
                                        || operandType.elemp->typeName == "boolean"));
        if (operandType.kind == VType::INT || operandType.kind == VType::REAL
            || operandType.kind == VType::ENUM || operandType.kind == VType::FILE
            || operandType.kind == VType::LINE || !logicArray) {
            flp->v3error("VHDL: 'not' operand is not a logic or bit value.");
            operandp->deleteTree();
            return nullptr;
        }
        AstNot* const notp = new AstNot{flp, operandp};
        notp->dtypep(type.dtp);
        return notp;
    }
    if (expr.text == "+") return operandp;
    if (expr.text == "-") {
        if (type.kind == VType::REAL) {
            AstNegateD* const negp = new AstNegateD{flp, operandp};
            negp->dtypep(type.dtp);
            return negp;
        }
        // numeric_std defines unary minus for signed vectors and integers
        if (!type.isInt() && !(type.isVector() && type.isSigned()) && !isSignedLogicVector(type)) {
            unsupportedError(flp, "unary '-' on a non-signed value");
            operandp->deleteTree();
            return nullptr;
        }
        AstNegate* const negp = new AstNegate{flp, operandp};
        negp->dtypep(type.dtp);
        return negp;
    }
    unsupportedError(flp, "unary operator '" + expr.text + "'");
    operandp->deleteTree();
    return nullptr;
}

//! Arguments to a function that has no formals index its result: `fun(0, 0)` is `fun`'s
//! value indexed (IEEE 1076-2008 8.4). Null when the call is something else.
ExprP Lowering::indexOfNoFormalCall(const Expr& expr) const {
    if (expr.kind != Expr::INDEX || !expr.a || expr.a->kind != Expr::NAME || expr.args.empty()) {
        return nullptr;
    }
    const auto candidates = visibleSubprograms(expr.a->text);
    const bool noFormals = !candidates.empty()
                           && std::all_of(candidates.begin(), candidates.end(),
                                          [this](const SubprogramRef* const refp) {
                                              const SubprogramDecl& subp = *refp->declp;
                                              return subp.kind == SubprogramDecl::FUNCTION
                                                     && formalSlots(subp).empty();
                                          });
    if (!noFormals) return nullptr;
    ExprP indexed = std::make_unique<Expr>(Expr::INDEX);
    indexed->flp = expr.flp;
    indexed->a = std::make_unique<Expr>(Expr::CALL);
    indexed->a->flp = expr.a->flp;
    indexed->a->text = expr.a->text;
    indexed->a->spelling = expr.a->spelling;
    for (const ExprP& argp : expr.args) indexed->args.push_back(argp ? cloneExpr(*argp) : ExprP{});
    return indexed;
}

//! The logic values of a constant as characters, the leftmost first. The model has one
//! unknown value, so 'U', 'W' and '-' print as 'X'.
std::string logicTextOfConst(const AstConst* constp) {
    const V3Number& num = constp->num();
    std::string text;
    for (int bit = constp->width() - 1; bit >= 0; --bit) {
        text += num.bitIsZ(bit) ? 'Z' : num.bitIsX(bit) ? 'X' : num.bitIs1(bit) ? '1' : '0';
    }
    return text;
}

//! to_string, to_bstring, to_ostring and to_hstring (IEEE 1076-2008 5.3.2.4, 16.4). A vector
//! of known width gives a string of known length, one character per bit or per group of
//! bits. An integer, Boolean or enumeration value has a text whose length depends on the
//! value, so only a static one is supported.
AstNodeExpr* Lowering::lowerToString(FileLine* flp, const Expr& expr, const std::string& name) {
    if (expr.args.size() != 1 || !expr.args[0]) {
        unsupportedError(flp,
                         "'" + name + "' with " + std::to_string(expr.args.size()) + " arguments");
        return nullptr;
    }
    AstNodeExpr* argp = lowerExpr(*expr.args[0], nullptr);
    if (!argp) return nullptr;
    // The text of a character is the character itself
    VType actual;
    if (name == "to_string" && actualType(*expr.args[0], actual)
        && actual.typeName == "character") {
        return resizeExpr(argp, stringType(flp, 1), flp);
    }
    const VType type = typeOfLowered(*expr.args[0], argp);
    const bool bitwise = type.kind == VType::LOGIC || type.kind == VType::BIT
                         || (type.isVector() && type.elemWidth == 1);
    const bool boolean = bitwise && isBooleanValue(*expr.args[0]);
    if (!bitwise || boolean) {
        // The text of a scalar value is its literal or its decimal digits
        AstConst* constp = name == "to_string" ? foldStatic(argp) : nullptr;
        if (!constp || !(type.isInt() || type.kind == VType::ENUM || boolean)) {
            argp->deleteTree();
            unsupportedError(flp, "'" + name + "' of a value whose text length is not static");
            return nullptr;
        }
        std::string text;
        if (type.isInt()) {
            // A narrow unsigned value has no sign bit; every other integer is signed
            const bool sign = constp->width() >= 32 || type.intLow < 0;
            text = std::to_string(sign ? static_cast<int64_t>(constp->num().toSQuad())
                                       : static_cast<int64_t>(constp->num().toUQuad()));
        } else if (boolean) {
            text = constp->num().isNeqZero() ? "true" : "false";
        } else {
            const uint32_t pos = constp->num().toUInt();
            text = pos < type.literals.size() ? type.literals[pos] : std::string{};
            // A character literal's text is the character
            if (text.size() == 3 && text.front() == '\'') text = text.substr(1, 1);
        }
        if (constp != argp) constp->deleteTree();
        argp->deleteTree();
        return makeStringConst(flp, text);
    }
    if (type.isVector() && type.length() <= 0) {
        argp->deleteTree();
        unsupportedError(flp, "'" + name + "' of a null array");  // Its text is the empty string
        return nullptr;
    }
    // Bits per character: a hex digit is four, an octal digit three, anything else one
    const int group = name == "to_hstring" ? 4 : name == "to_ostring" ? 3 : 1;
    const int width = argp->width();
    const int digits = (width + group - 1) / group;
    const int pad = digits * group - width;
    const char* const digitChars = "0123456789ABCDEF";
    if (AstConst* const constp = foldStatic(argp)) {
        std::string bits = logicTextOfConst(constp);
        constp->deleteTree();
        argp->deleteTree();
        const bool extend = type.signing == VSigning::SIGNED || bits.front() == 'Z';
        bits.insert(0, pad, extend ? bits.front() : '0');
        std::string text;
        for (size_t i = 0; i < bits.size(); i += group) {
            const std::string digit = bits.substr(i, group);
            if (digit == std::string(group, 'Z')) {
                text += 'Z';
            } else if (digit.find_first_of("XZ") != std::string::npos) {
                text += 'X';
            } else {
                text += digitChars[std::stoi(digit, nullptr, 2)];
            }
        }
        return makeStringConst(flp, text);
    }
    AstNodeExpr* valuep = argp;
    if (pad > 0) {
        // The value extends to whole digits by its sign for a signed vector, else by zeros
        AstNodeExpr* padp = nullptr;
        if (type.signing == VSigning::SIGNED) {
            padp = new AstReplicate{flp, new AstSel{flp, argp->cloneTree(false), width - 1, 1},
                                    static_cast<uint32_t>(pad)};
            padp->dtypep(findVectorWidth(flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED, pad));
        } else {
            padp = new AstConst{flp, V3Number{flp, pad, 0u}};
            padp->dtypep(findVectorWidth(flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED, pad));
        }
        valuep = new AstConcat{flp, padp, argp};
        valuep->dtypep(
            findVectorWidth(flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED, width + pad));
    }
    AstNodeDType* const groupDtp
        = findVectorWidth(flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED, group);
    AstNodeExpr* resultp = nullptr;
    for (int digit = digits - 1; digit >= 0; --digit) {
        AstNodeExpr* const bitsp = new AstSel{flp, valuep->cloneTree(false), digit * group, group};
        bitsp->dtypep(groupDtp);
        // The character of a digit: a chain of compares against each value, the last one
        // being the remaining value
        const int values = 1 << group;
        AstNodeExpr* charp = makeStringConst(flp, std::string(1, digitChars[values - 1]));
        for (int value = values - 2; value >= 0; --value) {
            V3Number num{flp, group, static_cast<uint32_t>(value)};
            AstConst* const valueConstp = new AstConst{flp, num};
            valueConstp->dtypep(groupDtp);
            AstNodeExpr* const eqp = new AstEq{flp, bitsp->cloneTree(false), valueConstp};
            eqp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
            AstNodeExpr* const condp = new AstCond{
                flp, eqp, makeStringConst(flp, std::string(1, digitChars[value])), charp};
            condp->dtypep(charp->dtypep());
            charp = condp;
        }
        bitsp->deleteTree();
        if (resultp) {
            AstNodeExpr* const joinedp = new AstConcat{flp, resultp, charp};
            joinedp->dtypep(findVectorWidth(flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED,
                                            resultp->width() + 8));
            resultp = joinedp;
        } else {
            resultp = charp;
        }
    }
    valuep->deleteTree();
    return resultp;
}

AstNodeExpr* Lowering::lowerIndexedCall(FileLine* flp, const Expr& expr, const VType* contextp) {
    // An expression that converts a real back to an integer folds whole at
    // elaboration time: the real itself has no form in the model, but the integer
    // result does. math_pkg's `floor_log2` is `natural(log2(real(value)))`
    if (expr.a && expr.a->kind == Expr::NAME
        && (expr.a->text == "natural" || expr.a->text == "positive" || expr.a->text == "integer")
        && mentionsRealValue(expr)) {
        int64_t foldedValue = 0;
        if (evalInt(expr, foldedValue)) return makeIntConst(flp, foldedValue);
    }
    if (expr.a && namesPackageFunction(*expr.a)) return lowerFunctionCall(expr, contextp);
    if (expr.a && expr.a->kind == Expr::NAME) {
        if (expr.a->text == "rising_edge" || expr.a->text == "falling_edge") {
            return lowerEdgeCall(expr);
        }
        if (expr.a->text == "endfile" && !m_subprograms.count("endfile")) {
            return lowerEndfile(expr);
        }
        // A user subprogram shadows a standard-package function of the same name
        if (m_subprograms.count(expr.a->text)) {
            const ExprP indexedp = indexOfNoFormalCall(expr);
            if (indexedp) return lowerIndexedCall(flp, *indexedp, contextp);
            if (userDeclarationShadows(expr)) return lowerFunctionCall(expr, contextp);
        } else if (isMathRealFunction(expr.a->text)) {
            return lowerMathCall(expr);
        }
        if (isFixedFunction(expr.a->text)) {
            bool handled = false;
            AstNodeExpr* const fixedp = lowerFixedCall(expr, handled);
            if (handled) return fixedp;
        }
        if (isIntrinsic(expr.a->text)) return lowerIntrinsic(expr);
        if (isToStringFunction(expr.a->text)) {
            AstNodeExpr* const stringp = lowerToString(flp, expr, expr.a->text);
            // A comparison with a string literal reads the literal as characters
            if (stringp)
                m_exprTypes[&expr] = LoweredType{stringp, stringType(flp, stringp->width() / 8)};
            return stringp;
        }
        if (isConversion(expr.a->text)) return lowerConversion(expr, contextp);
        if (expr.a->text == "real") return lowerRealConversion(expr);
        // A predefined scalar type mark applied to a value is the identity conversion
        if (expr.a->text == "boolean" || expr.a->text == "bit" || expr.a->text == "std_logic"
            || expr.a->text == "std_ulogic") {
            if (expr.args.size() != 1) {
                unsupportedError(flp, "type conversion with " + std::to_string(expr.args.size())
                                          + " arguments");
                return nullptr;
            }
            return lowerExpr(*expr.args[0], nullptr);
        }
        // A declared type mark applied to a value is a type conversion
        const auto typeIt = m_types.find(expr.a->text);
        if (typeIt != m_types.end()) {
            if (expr.args.size() != 1) {
                unsupportedError(flp, "type conversion with " + std::to_string(expr.args.size())
                                          + " arguments");
                return nullptr;
            }
            const VType& target = typeIt->second;
            AstNodeExpr* valuep = lowerExpr(*expr.args[0], target.dtp ? &target : nullptr);
            if (!valuep) return nullptr;
            if (!target.dtp) {
                // A conversion to an unconstrained array takes its bounds from the
                // operand. Closely related arrays have the same packed form, so the
                // operand is the result; anything else has no representable size.
                const VType valueType = typeOfDType(valuep->dtypep());
                const VType targetElem = elementType(target, flp);
                const VType valueElem = elementType(valueType, flp);
                const bool sameType
                    = !target.typeName.empty() && target.typeName == valueType.typeName;
                const bool sameElement = target.isVector() && valueType.isVector()
                                         && target.elemWidth == valueType.elemWidth
                                         && targetElem.kind == valueElem.kind;
                if (sameType || sameElement) return valuep;
                unsupportedError(flp, "conversion to unconstrained type '" + expr.a->text + "'");
                valuep->deleteTree();
                return nullptr;
            }
            return resizeExpr(valuep, target, flp);
        }
    }
    return lowerDesignator(expr, false);
}

AstNodeExpr* Lowering::lowerOthersAssociation(FileLine* flp, const Expr& expr,
                                              const VType* contextp) {
    if (!contextp) {
        unsupportedError(flp, "aggregate without a known target type");
        return nullptr;
    }
    char bit = 0;
    if (expr.a->kind == Expr::CHAR_LIT) {
        bit = vhdlLogicBit(expr.a->charValue);
    } else if (expr.a->kind == Expr::BITS_LIT && expr.a->bits.size() == 1) {
        bit = expr.a->bits[0];
    }
    // A character or enumeration element takes the literal's own value, not a logic bit
    const VType* const elemp = contextp->elemp.get();
    const bool ownValue = elemp && (elemp->typeName == "character" || elemp->kind == VType::ENUM);
    if (bit != 0 && contextp->kind != VType::RECORD && !ownValue) {
        return makeRepeatedConst(flp, *contextp, bit);
    }
    if (contextp->kind == VType::RECORD && !contextp->fields.empty()) {
        // Every element of the record takes the value: a named aggregate of all of them
        Expr named{Expr::AGG_NAMED};
        named.flp = flp;
        for (const VField& field : contextp->fields.data()) {
            auto choice = std::make_unique<Expr>(Expr::NAME);
            choice->flp = flp;
            choice->text = field.name;
            choice->spelling = field.name;
            named.choices.emplace_back();
            named.choices.back().push_back(std::move(choice));
            named.args.push_back(cloneExpr(*expr.a));
        }
        return lowerExpr(named, contextp);
    }
    // An arbitrary value is replicated across every element
    if (!contextp->isVector()) {
        unsupportedError(flp, "aggregate value for a non-array type");
        return nullptr;
    }
    VType elemType = elementType(*contextp, flp);
    AstNodeExpr* valuep = lowerExpr(*expr.a, &elemType);
    if (!valuep) return nullptr;
    valuep = resizeExpr(valuep, elemType, flp);
    return repeatValue(flp, valuep, contextp->length(), contextp->dtp);
}

//! An external name is a hierarchical reference down the instances of this unit, which
//! the link stage resolves
AstNodeExpr* Lowering::lowerExternalName(const Expr& expr) {
    FileLine* const flp = expr.flp;
    std::vector<const Expr*> steps;
    for (const Expr* stepp = expr.a.get(); stepp; stepp = stepp->a.get()) steps.push_back(stepp);
    std::reverse(steps.begin(), steps.end());
    // An absolute path starts at the root entity, which is this unit when it is the top
    if (expr.intValue < 0 && steps.size() > 1 && steps.front()->text == m_entityName) {
        steps.erase(steps.begin());
    } else if (expr.intValue < 0 || expr.intValue > m_blockDepth) {
        // Each `^` leaves a block, which is part of this module
        unsupportedError(flp, "external name that does not start in this unit");
        return nullptr;
    }
    VType type;
    if (!resolveType(*expr.typeSpec, type)) return nullptr;
    AstNodeExpr* refp = new AstParseRef{flp, steps.front()->text};
    for (std::size_t i = 1; i < steps.size(); ++i) {
        refp = new AstDot{flp, false, refp, new AstParseRef{flp, steps[i]->text}};
    }
    refp->dtypep(type.dtp);
    if (m_recordExternals) m_externalReads.push_back(refp->cloneTree(false));
    return refp;
}

AstNodeExpr* Lowering::lowerExpr(const Expr& expr, const VType* contextp) {
    AstNodeExpr* resultp = lowerExprKind(expr, contextp);
    // An index folded relative to an origin gets its value
    AstConst* const constp = VN_CAST(resultp, Const);
    if (constp && !m_origins.empty() && expr.kind != Expr::INT_LIT && constp->width() == 32
        && typeOfDType(constp->dtypep()).isInt() && originOf(constp->num().toSInt()) >= 0) {
        resultp = makeIndex(expr.flp, constp->num().toSInt());
        constp->deleteTree();
    }
    // Without a value the caller drops its statement, which must not go unnoticed
    if (!resultp && !V3Error::errorCount()) {
        unsupportedError(expr.flp, "expression that the frontend cannot lower");
    }
    return resultp;
}

AstNodeExpr* Lowering::lowerExprKind(const Expr& expr, const VType* contextp) {
    FileLine* const flp = expr.flp;
    // A lowering of its own expression keeps the inferred types of that expression's nodes
    const TypeMemo memo{*this, expr};
    switch (expr.kind) {
    case Expr::INT_LIT: return makeIntConst(flp, expr.intValue);
    case Expr::PHYS_LIT: {
        int64_t scaled = 0;
        if (!physicalValue(*m_designp, expr, scaled)) return nullptr;
        return makeTimeConst(flp, scaled);
    }
    case Expr::REAL_LIT: {
        AstConst* const constp = new AstConst{flp, AstConst::RealDouble{}, expr.realValue};
        constp->dtypep(findBasic(flp, VBasicDTypeKwd::DOUBLE));
        return constp;
    }
    case Expr::UNAFFECTED:
        unsupportedError(flp, "'unaffected' outside an assignment");
        return nullptr;
    case Expr::EXTERNAL: return lowerExternalName(expr);
    case Expr::TRUE_LIT: return bitConst(flp, '1');
    case Expr::FALSE_LIT: return bitConst(flp, '0');
    case Expr::CHAR_LIT: return lowerCharLiteral(flp, expr, contextp);
    case Expr::BITS_LIT:
        if (!expr.spelling.empty() && isEnumArray(contextp)) {
            return lowerEnumArrayLiteral(flp, expr, *contextp);
        }
        return lowerBitStringLiteral(flp, expr, contextp);
    case Expr::NAME: return lowerName(flp, expr, contextp);
    case Expr::AGG_POSITIONAL:
    case Expr::AGG_NAMED: {
        if (!contextp) {
            // The aggregate's own choices say how wide it is, which is all an operand of `&`
            // needs; only an `others` association leaves the length open
            VType derived;
            if (!deriveAggregateType(expr, derived)) return nullptr;
            return lowerAggregate(expr, derived);
        }
        VType aggType = *contextp;
        constrainAggregateType(expr, aggType);
        return lowerAggregate(expr, aggType);
    }
    case Expr::QUAL: return lowerQualification(flp, expr, contextp);
    case Expr::ATTR: return lowerAttr(expr);
    case Expr::SELECTED: return lowerSelectedExpr(expr);
    case Expr::PAREN: return lowerExpr(*expr.a, contextp);
    case Expr::UNARY: return lowerUnary(flp, expr, contextp);
    case Expr::STRING_LIT: {
        // A string literal is an array of character; pack it as an unsigned vector
        // of 8-bit codes, first character most significant, matching a string
        // generic so assignments and comparisons line up without a known target.
        if (expr.spelling.empty()) {
            unsupportedError(flp, "empty string literal");
            return nullptr;
        }
        if (isEnumArray(contextp)) return lowerEnumArrayLiteral(flp, expr, *contextp);
        if (!checkLiteralElements(flp, expr, contextp)) return nullptr;
        return makeStringConst(flp, expr.spelling);
    }
    case Expr::BINARY: return lowerBinary(expr, contextp);
    case Expr::INDEX: return lowerIndexedCall(flp, expr, contextp);
    case Expr::CALL: {
        // An operator-symbol call to a unary reduction, e.g. `"or"(a)`
        const std::string& name = expr.text;
        const bool reduction = name == "and" || name == "or" || name == "xor" || name == "nand"
                               || name == "nor" || name == "xnor";
        if (reduction && expr.args.size() == 1 && !m_subprograms.count(name)) {
            AstNodeExpr* const operandp = lowerExpr(*expr.args[0], nullptr);
            if (!operandp) return nullptr;
            return makeReduction(flp, operandp, name);
        }
        // A call with named actuals, e.g. `resize(x, 3, -2, overflow_style => fixed_wrap)`
        if (isFixedFunction(name) && !m_subprograms.count(name)) {
            bool handled = false;
            AstNodeExpr* const fixedp = lowerFixedCall(expr, handled);
            if (handled) return fixedp;
        }
        return lowerFunctionCall(expr, contextp);
    }
    case Expr::SLICE: return lowerDesignator(expr, false);
    case Expr::AGG_OTHERS: return lowerOthersAssociation(flp, expr, contextp);
    }
    return nullptr;
}

//! Lexicographic ordering of two VHDL arrays. Arrays of signed integers flip each
//! element's sign bit, which turns signed element order into unsigned packed order.
AstNodeExpr* Lowering::lowerArrayRelation(FileLine* flp, const std::string& cmpOp, const VType& lt,
                                          const VType& rt, AstNodeExpr*& lp, AstNodeExpr*& rp,
                                          AstNodeDType* bitDtp) {
    const VType* structp = nullptr;
    if (lt.kind == VType::ARRAY && lt.elemp)
        structp = &lt;
    else if (rt.kind == VType::ARRAY && rt.elemp)
        structp = &rt;
    int elemWidth = 1;
    bool elemSigned = false;
    VType elem;
    if (structp) {
        if (lt.kind != VType::ARRAY || rt.kind != VType::ARRAY || !lt.elemp || !rt.elemp) {
            flp->v3error("VHDL: comparison of unrelated array types.");
            lp->deleteTree();
            rp->deleteTree();
            return nullptr;
        }
        elemWidth = structp->elemWidth;
        elem = *structp->elemp;
        elemSigned = elem.kind == VType::INT;
        if (elem.kind != VType::INT && elem.kind != VType::ENUM && elem.kind != VType::BOOLEAN
            && elem.kind != VType::LOGIC && elem.kind != VType::BIT
            && elem.typeName != "character") {
            flp->v3error("VHDL: array ordering requires a discrete element type.");
            lp->deleteTree();
            rp->deleteTree();
            return nullptr;
        }
    } else {
        elem = elementType(lt, flp);
        if (elem.kind != VType::LOGIC && elem.kind != VType::BIT) {
            flp->v3error("VHDL: array ordering requires a discrete element type.");
            lp->deleteTree();
            rp->deleteTree();
            return nullptr;
        }
    }
    const int lLen = lt.kind == VType::ARRAY ? lt.length() : lt.width;
    const int rLen = rt.kind == VType::ARRAY ? rt.length() : rt.width;
    // A null array has no elements; only its length orders it
    if (lLen <= 0 || rLen <= 0) {
        lp->deleteTree();
        rp->deleteTree();
        bool result = false;
        if (cmpOp == "<" || cmpOp == "<=") {
            result = lLen < rLen || (cmpOp == "<=" && lLen == rLen);
        } else {
            result = lLen > rLen || (cmpOp == ">=" && lLen == rLen);
        }
        return bitConst(flp, result ? '1' : '0');
    }
    // Related array types share their element type, and an array's width is its elements'
    UASSERT_OBJ(lLen * elemWidth == lt.width && rLen * elemWidth == rt.width, lp,
                "Related array operands differ in element width");
    const auto flipSigns = [&](AstNodeExpr* nodep, int elements) -> AstNodeExpr* {
        V3Number maskNum{flp, nodep->width(), 0u};
        for (int i = 0; i < elements; ++i) { maskNum.setBit(i * elemWidth + elemWidth - 1, '1'); }
        AstConst* const maskp = new AstConst{flp, maskNum};
        maskp->dtypep(findVectorWidth(flp, lt.kwd, VSigning::NOSIGN, nodep->width()));
        AstXor* const xorp = new AstXor{flp, nodep, maskp};
        xorp->dtypep(findVectorWidth(flp, lt.kwd, VSigning::NOSIGN, nodep->width()));
        return xorp;
    };
    if (elemSigned) {
        lp = flipSigns(lp, lLen);
        rp = flipSigns(rp, rLen);
    }
    if (lLen == rLen) {
        AstNodeExpr* cmpp = nullptr;
        if (cmpOp == "<") {
            cmpp = new AstLt{flp, lp, rp};
        } else if (cmpOp == "<=") {
            cmpp = new AstLte{flp, lp, rp};
        } else if (cmpOp == ">") {
            cmpp = new AstGt{flp, lp, rp};
        } else {
            cmpp = new AstGte{flp, lp, rp};
        }
        cmpp->dtypep(bitDtp);
        return cmpp;
    }
    const int commonElems = std::min(lLen, rLen);
    const int commonBits = commonElems * elemWidth;
    const VType prefixType = vectorType(flp, lt.kwd, VSigning::NOSIGN, commonBits);
    AstSel* const lpfxp = new AstSel{flp, lp->cloneTree(false), lt.width - commonBits, commonBits};
    lpfxp->dtypep(prefixType.dtp);
    AstSel* const rpfxp = new AstSel{flp, rp->cloneTree(false), rt.width - commonBits, commonBits};
    rpfxp->dtypep(prefixType.dtp);
    lp->deleteTree();
    rp->deleteTree();
    lp = nullptr;
    rp = nullptr;
    AstNodeExpr* const eqp = new AstEqCase{flp, lpfxp->cloneTree(false), rpfxp->cloneTree(false)};
    eqp->dtypep(bitDtp);
    AstNodeExpr* prefixp = nullptr;
    if (cmpOp == "<" || cmpOp == "<=") {
        prefixp = new AstLt{flp, lpfxp, rpfxp};
    } else {
        prefixp = new AstGt{flp, lpfxp, rpfxp};
    }
    prefixp->dtypep(bitDtp);
    // The prefix is equal and the lengths differ; the shorter array is the smaller one
    const bool lengthWins = (cmpOp == "<" || cmpOp == "<=") ? lLen < rLen : lLen > rLen;
    AstNodeExpr* const lengthp = bitConst(flp, lengthWins ? '1' : '0');
    AstAnd* const andp = new AstAnd{flp, eqp, lengthp};
    andp->dtypep(bitDtp);
    AstOr* const resultp = new AstOr{flp, prefixp, andp};
    resultp->dtypep(bitDtp);
    return resultp;
}

//! Whether a static integer arithmetic result fits the 32-bit integer type
bool Lowering::binaryStaticFits(FileLine* flp, const Expr& expr) {
    const std::string& op = expr.text;
    // A static integer expression must fit the 32-bit integer type (INTEGER's range is
    // implementation-defined, IEEE 1076-2008 5.2.3.2); the unrolled multiply or the middle end
    // would otherwise wrap it silently
    if ((op == "+" || op == "-" || op == "*" || op == "/" || op == "mod" || op == "rem"
         || op == "**")
        && expr.a && expr.b && literalIntegerExpr(expr)) {
        VType aType;
        VType bType;
        if (actualType(*expr.a, aType) && actualType(*expr.b, bType) && aType.isInt()
            && bType.isInt() && aType.width <= 32 && bType.width <= 32) {
            int64_t value = 0;
            if (evalInt(expr, value) && (value < -0x80000000LL || value > 0x7fffffffLL)) {
                flp->v3error("VHDL: integer overflow in a static expression.");
                return false;
            }
        }
    }
    return true;
}

AstNodeExpr* Lowering::foldRealRelation(FileLine* flp, const Expr& expr, const std::string& op) {
    // A relational operator whose static operands are reals folds to a bit before
    // either operand is lowered, so a real generic/constant compared to a literal (as in
    // a `when` condition, a generate, or `integer(x) = 8`) becomes a constant. It fires
    // only when at least one operand transitively mentions a real, so ordinary integer
    // or signal comparisons keep their existing path.
    const std::string& rop = op[0] == '?' ? op.substr(1) : op;
    if ((rop == "=" || rop == "/=" || rop == "<" || rop == "<=" || rop == ">" || rop == ">=")
        && (mentionsReal(*expr.a) || mentionsReal(*expr.b))) {
        double lhs = 0.0;
        double rhs = 0.0;
        if (evalReal(*expr.a, lhs) && evalReal(*expr.b, rhs)) {
            bool result = false;
            if (rop == "=") {
                result = lhs == rhs;
            } else if (rop == "/=") {
                result = lhs != rhs;
            } else if (rop == "<") {
                result = lhs < rhs;
            } else if (rop == "<=") {
                result = lhs <= rhs;
            } else if (rop == ">") {
                result = lhs > rhs;
            } else {
                result = lhs >= rhs;
            }
            AstConst* const bitp
                = new AstConst{flp, V3Number{flp, 1, static_cast<uint32_t>(result)}};
            bitp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
            return bitp;
        }
    }
    return nullptr;
}

bool Lowering::isCharacterArrayOperand(const Expr& other) {
    // A character literal is one character of a concatenated character array, but one
    // logic element of a concatenated logic or bit vector, even an eight-bit one
    if (other.kind == Expr::STRING_LIT || other.kind == Expr::CHAR_LIT) return true;
    VType otherType;
    if (!actualType(other, otherType)) return false;
    // A character is an element of a character array, so concatenating one with a
    // character literal is a string rather than two logic elements
    return otherType.kind == VType::ARRAY || otherType.typeName == "character";
}

//! Lower an index, bound or count. An enumeration can be an index too, but then the integer
//! context fits no declaration and picks none.
AstNodeExpr* Lowering::lowerIntExpr(const Expr& expr) {
    const VType type = intType(expr.flp);
    return lowerExpr(expr, choosesByResult(expr) ? &type : nullptr);
}

//! Lower an operand in the context of its type. A scalar one keeps that type for the checks
//! of the operator, since its data type is the same bit for a boolean and a std_logic.
AstNodeExpr* Lowering::lowerTypedOperand(const Expr& expr, const VType* contextp) {
    AstNodeExpr* const valuep = lowerExpr(expr, contextp);
    if (valuep && contextp && !contextp->isVector() && choosesByResult(expr)) {
        const Expr* exprp = &expr;
        while (exprp->kind == Expr::PAREN && exprp->a) exprp = exprp->a.get();
        VType type = *contextp;
        type.dtp = valuep->dtypep();
        m_exprTypes[exprp] = LoweredType{valuep, type};
    }
    return valuep;
}

bool Lowering::lowerBinaryOperands(const Expr& expr, const std::string& op, bool logicalOp,
                                   const VType* contextp, BinaryOperands& ops) {
    // Lower the side that is not a bare character literal first; a bare character
    // literal in the other slot then adopts that operand's type, so `inp >= 'a'`
    // compares character codes instead of mistaking `'a'` for a logic value.
    AstNodeExpr*& lp = ops.lp;
    AstNodeExpr*& rp = ops.rp;
    std::array<VType, 2> types;
    std::array<bool, 2> overloaded{};
    const bool picked = pickOperandTypes(expr, contextp, types, overloaded);
    if (overloaded[0] || overloaded[1]) {
        // An operand without a context reports its ambiguity
        lp = lowerTypedOperand(*expr.a, picked ? &types[0] : nullptr);
        rp = lp ? lowerTypedOperand(*expr.b, picked ? &types[1] : nullptr) : nullptr;
        return lp;
    }
    // The operands of a scalar logical operator have its result's type, which an operand
    // that is an overloaded operator itself is chosen by. So do those of an integer sum.
    const auto scalarContext = [&](const Expr& operand, const Expr& other) -> const VType* {
        if (!choosesByResult(operand)) return nullptr;
        if (contextp && contextp->isInt() && contextp->typeName == "integer"
            && (op == "+" || op == "-" || op == "*")) {
            return contextp;
        }
        if (!logicalOp) return nullptr;
        const auto scalar = [](const VType& type) {
            return type.kind == VType::LOGIC || type.kind == VType::BIT;
        };
        VType& type = types[&operand == expr.a.get() ? 0 : 1];
        if (actualType(other, type)) return scalar(type) ? &type : nullptr;
        return contextp && scalar(*contextp) ? contextp : nullptr;
    };
    // A character literal joined to a string or an array of enumeration values is an element
    const auto characterContext = [&](const Expr& operand, AstNodeExpr* loweredp) {
        VType type;
        if (op == "&" && actualType(operand, type)) {
            if (isCharacterArray(type)) return stringType(expr.flp, 1);
            if (isEnumArray(&type)) return *type.elemp;
        }
        return typeOfLowered(operand, loweredp);
    };
    const bool aChar = expr.a && expr.a->kind == Expr::CHAR_LIT;
    const bool bChar = expr.b && expr.b->kind == Expr::CHAR_LIT;
    const bool aEnumLit = expr.a && expr.a->kind == Expr::NAME && m_enumConsts.count(expr.a->text);
    const bool bEnumLit = expr.b && expr.b->kind == Expr::NAME && m_enumConsts.count(expr.b->text);
    const bool enumConcat = op == "&" && isEnumArray(contextp);
    if (enumConcat || (op == "&" && contextp && contextp->typeName == "string")) {
        // Literals in a string concatenation are characters, whatever they spell
        const VType oneChar = enumConcat ? *contextp->elemp : stringType(expr.flp, 1);
        // An aggregate operand has its own bounds, not the whole result's
        VType anyLength = enumConcat ? *contextp : stringType(expr.flp, 0);
        anyLength.width = 0;
        const auto operandType = [&](const Expr& operand, bool isChar) {
            if (isChar) return &oneChar;
            const bool aggregate
                = operand.kind == Expr::AGG_POSITIONAL || operand.kind == Expr::AGG_NAMED;
            return aggregate ? &anyLength : contextp;
        };
        lp = lowerExpr(*expr.a, operandType(*expr.a, aChar));
        if (!lp) return false;
        rp = lowerExpr(*expr.b, operandType(*expr.b, bChar));
    } else if (bChar && !aChar) {
        lp = lowerTypedOperand(*expr.a, scalarContext(*expr.a, *expr.b));
        if (!lp) return false;
        const VType lctx = characterContext(*expr.a, lp);
        const bool charCode = op != "&" || isCharacterArrayOperand(*expr.a);
        rp = lowerExpr(*expr.b, logicalOp || !charCode ? nullptr : &lctx);
    } else if (aChar && !bChar) {
        rp = lowerTypedOperand(*expr.b, scalarContext(*expr.b, *expr.a));
        if (!rp) return false;
        const VType rctx = characterContext(*expr.b, rp);
        const bool charCode = op != "&" || isCharacterArrayOperand(*expr.b);
        lp = lowerExpr(*expr.a, logicalOp || !charCode ? nullptr : &rctx);
    } else if (aEnumLit != bEnumLit) {
        // Resolve a bare enumeration literal from the type of the other operand, which is
        // how two visible enumeration types can share a literal name
        const Expr& typed = aEnumLit ? *expr.b : *expr.a;
        AstNodeExpr* typedp = lowerExpr(typed, nullptr);
        if (!typedp) return false;
        VType enumType;
        bool haveEnum = typeOfDesignator(typed, enumType) && enumType.kind == VType::ENUM;
        if (!haveEnum) haveEnum = enumTypeOfDType(typedp->dtypep(), enumType);
        if (haveEnum) {
            AstNodeExpr* const litp = lowerExpr(aEnumLit ? *expr.a : *expr.b, &enumType);
            if (!litp) {
                typedp->deleteTree();
                return false;
            }
            if (aEnumLit) {
                lp = litp;
                rp = typedp;
            } else {
                lp = typedp;
                rp = litp;
            }
        } else {
            typedp->deleteTree();
            lp = lowerExpr(*expr.a, nullptr);
            if (!lp) return false;
            rp = lowerExpr(*expr.b, nullptr);
        }
    } else {
        // A typed operand fixes the type of a call or aggregate beside it, e.g.
        // `C <= C + ite(c, (C'range => '1'), x)` takes the unsigned ite (IEEE 1076-2008
        // 12.5). Concatenation and shifts combine operands of different types, so they
        // give no such context.
        const bool sameType = op == "+" || op == "-" || op == "*" || op == "/" || op == "="
                              || op == "/=" || op == "<" || op == "<=" || op == ">" || op == ">="
                              || logicalOp;
        VType aType;
        VType bType;
        // A concatenation takes no type from its operands, except that a string beside a
        // literal of logic characters makes that literal characters too
        const auto knownOperand = [&](const Expr& operand, VType& type) {
            if (op == "&") {
                return actualType(operand, type)
                       && (type.typeName == "string" || isEnumArray(&type));
            }
            return sameType && actualType(operand, type);
        };
        const bool aKnown = knownOperand(*expr.a, aType);
        const bool bKnown = knownOperand(*expr.b, bType);
        if (aKnown != bKnown) {
            const bool lowerLeftFirst = aKnown;
            AstNodeExpr* const knownp = lowerExpr(lowerLeftFirst ? *expr.a : *expr.b, nullptr);
            if (!knownp) return false;
            const VType known = typeOfLowered(lowerLeftFirst ? *expr.a : *expr.b, knownp);
            // numeric_std's arithmetic operators take unconstrained array formals, so an
            // aggregate operand keeps the bounds its own choices give it
            // (IEEE 1076-2008 9.3.3.3): `ac + bc + (0 to 0 => c)` adds a one-element vector
            const Expr& untyped = lowerLeftFirst ? *expr.b : *expr.a;
            const bool aggregateOperand = untyped.kind == Expr::AGG_POSITIONAL
                                          || untyped.kind == Expr::AGG_NAMED
                                          || untyped.kind == Expr::AGG_OTHERS;
            const bool arithmeticOp
                = op == "+" || op == "-" || op == "*" || op == "/" || op == "mod" || op == "rem";
            const bool selfTypedAggregate
                = arithmeticOp && aggregateOperand && !aggregateHasOthers(untyped);
            // An unconstrained base type gives an aggregate the index range of its own choices,
            // even when the known operand is a constrained subtype of it (IEEE 1076-2008 9.3.3.3)
            const VType& declared = lowerLeftFirst ? aType : bType;
            const bool stringOperand = isCharacterArray(declared);
            VType ctxType = op == "&" || isEnumArray(&declared) ? declared
                            : stringOperand ? stringType(expr.flp, known.width / 8)
                                            : known;
            if ((known.unconstrainedBase || stringOperand) && aggregateOperand
                && !aggregateHasOthers(untyped)) {
                ctxType.width = 0;
            }
            const VType* const ctxp
                = !selfTypedAggregate
                          && (known.isVector() || known.kind == VType::ARRAY
                              || (known.kind == VType::RECORD && aggregateOperand))
                      ? &ctxType
                      : scalarContext(untyped, lowerLeftFirst ? *expr.a : *expr.b);
            if (lowerLeftFirst) {
                lp = knownp;
                rp = lowerTypedOperand(*expr.b, ctxp);
            } else {
                rp = knownp;
                lp = lowerTypedOperand(*expr.a, ctxp);
            }
        } else {
            lp = lowerTypedOperand(*expr.a, scalarContext(*expr.a, *expr.b));
            if (!lp) return false;
            rp = lowerTypedOperand(*expr.b, scalarContext(*expr.b, *expr.a));
        }
    }
    return true;
}

//! Matching equality of two std_logic characters, as the bit it gives: '1', '0' or 'x'
//! (IEEE 1076-2008 9.2.3). The four-state model has one unknown, so 'U', 'X', 'W' and 'Z'
//! all give 'x', and only a literal pair can tell '-' apart from an unknown.
static char matchingEqualityBit(char lhs, char rhs) {
    if (lhs == '-' || rhs == '-') return '1';
    const auto knownBit = [](char value) -> int {
        if (value == '0' || value == 'L') return 0;
        if (value == '1' || value == 'H') return 1;
        return -1;
    };
    const int lhsBit = knownBit(lhs);
    const int rhsBit = knownBit(rhs);
    if (lhsBit < 0 || rhsBit < 0) return 'x';
    return lhsBit == rhsBit ? '1' : '0';
}

AstNodeExpr* Lowering::lowerMatchingRelation(FileLine* flp, const Expr& expr,
                                             const std::string& op, BinaryOperands& ops) {
    AstNodeExpr*& lp = ops.lp;
    AstNodeExpr*& rp = ops.rp;
    VType& lt = ops.lt;
    VType& rt = ops.rt;
    if (expr.a->kind == Expr::CHAR_LIT && expr.b->kind == Expr::CHAR_LIT) {
        // Two literal characters fold on their own text, since their model values have
        // lost the '-' that makes the match succeed
        char bit = matchingEqualityBit(expr.a->charValue, expr.b->charValue);
        if (op == "?/=" && bit != 'x') bit = bit == '1' ? '0' : '1';
        lp->deleteTree();
        rp->deleteTree();
        return bitConst(flp, bit);
    }
    if (lt.isInt() != rt.isInt()) {
        // As with the plain relational operator, an integer matches a vector of the
        // same value by taking on the vector's type.
        const bool lhsInt = lt.isInt();
        const VType& vectorT = lhsInt ? rt : lt;
        AstNodeExpr*& intOperand = lhsInt ? lp : rp;
        int64_t value = 0;
        if (evalInt(lhsInt ? *expr.a : *expr.b, value)) {
            intOperand->deleteTree();
            intOperand = makeVectorConst(flp, vectorT, value);
        } else {
            intOperand = resizeExpr(intOperand, vectorT, flp);
        }
        (lhsInt ? lt : rt) = vectorT;
    }
    if (lt.width != rt.width) rp = resizeExpr(rp, lt, flp);
    AstNodeExpr* matchp = lowerMatching(expr, lp, rp);
    if (!matchp) return nullptr;
    if (op == "?/=") {
        AstNot* const notp = new AstNot{flp, matchp};
        notp->dtypep(matchp->dtypep());
        return notp;
    }
    return matchp;
}

void Lowering::reconcileRelationOperands(FileLine* flp, const Expr& expr, BinaryOperands& ops) {
    AstNodeExpr*& lp = ops.lp;
    AstNodeExpr*& rp = ops.rp;
    VType& lt = ops.lt;
    VType& rt = ops.rt;
    if (lt.isInt() != rt.isInt()) {
        const bool lhsInt = lt.isInt();
        const VType& vectorT = lhsInt ? rt : lt;
        // std_logic_arith and std_logic_unsigned compare an unsigned operand with an
        // integer as signed values one bit wider, truncating the integer to that
        if ((usesStd("std_logic_arith") && vectorT.isVector()
             && vectorT.signing == VSigning::UNSIGNED)
            || (usesStd("std_logic_unsigned") && isUnsignedLogicVector(vectorT))) {
            const VType arithType
                = vectorType(flp, vectorT.kwd, VSigning::SIGNED, vectorT.width + 1);
            lp = resizeExpr(lp, arithType, flp);
            rp = resizeExpr(rp, arithType, flp);
            lt = arithType;
            rt = arithType;
        } else {
            AstNodeExpr*& intOperand = lhsInt ? lp : rp;
            AstNodeExpr*& vectorp = lhsInt ? rp : lp;
            int64_t value = 0;
            const bool isStatic = evalInt(lhsInt ? *expr.a : *expr.b, value);
            // std_logic_arith, std_logic_signed and the matching operators truncate the
            // integer to the vector
            const bool truncates
                = !vectorT.isVector() || expr.text[0] == '?' || isSignedLogicVector(vectorT)
                  || (usesStd("std_logic_arith") && vectorT.signing != VSigning::NOSIGN);
            if (!truncates && !(isStatic && fitsVector(value, vectorT))) {
                // numeric_std compares by value, so both sides must hold either operand
                const bool sign = vectorT.signing == VSigning::SIGNED;
                const VType wide
                    = vectorType(flp, vectorT.kwd, VSigning::SIGNED,
                                 std::max(vectorT.width + (sign ? 0 : 1), intOperand->width()));
                vectorp
                    = sign ? signExtendExpr(vectorp, wide, flp) : resizeExpr(vectorp, wide, flp);
                intOperand = signExtendExpr(intOperand, wide, flp);
                // The width pass only keeps a signed comparison when its operands are signed
                lp = new AstSigned{flp, lp};
                lp->dtypep(wide.dtp);
                rp = new AstSigned{flp, rp};
                rp->dtypep(wide.dtp);
                lt = wide;
                rt = wide;
            } else {
                if (isStatic) {
                    intOperand->deleteTree();
                    intOperand = makeVectorConst(flp, vectorT, value);
                } else {
                    intOperand = resizeExpr(intOperand, vectorT, flp);
                }
                (lhsInt ? lt : rt) = vectorT;
            }
        }
    } else if (usesStd("std_logic_arith") && lt.isVector() && rt.isVector()
               && lt.signing != VSigning::NOSIGN && rt.signing != VSigning::NOSIGN
               && lt.isSigned() != rt.isSigned()) {
        // std_logic_arith's mixed comparison widens the unsigned operand by one bit
        // before comparing as signed, so the unsigned value never aliases a negative
        // signed value
        const int unsignedWidth = lt.isSigned() ? rt.width : lt.width;
        const int signedWidth = lt.isSigned() ? lt.width : rt.width;
        const VType arithType
            = vectorType(flp, lt.kwd, VSigning::SIGNED, std::max(unsignedWidth + 1, signedWidth));
        lp = resizeExpr(lp, arithType, flp);
        rp = resizeExpr(rp, arithType, flp);
        lt = arithType;
        rt = arithType;
    }
}

void Lowering::reSignBitStringLiteral(FileLine* flp, const Expr& side, AstNodeExpr*& operandp,
                                      VType& opType, const VType& modelType) {
    // A bare bit-string literal is typeless: a comparison like `-vs >= "110"`
    // resolves it to the signedness of the real operand so a signed/unsigned
    // mismatch between the literal and that operand does not arise.
    if (side.kind != Expr::BITS_LIT || !opType.isVector() || !modelType.isVector()) return;
    if (opType.isSigned() == modelType.isSigned()) return;
    operandp->deleteTree();
    const VType fixedType = vectorType(flp, modelType.kwd, modelType.signing, opType.width);
    operandp = makeBitsConst(flp, fixedType.dtp, side.bits);
    opType = fixedType;
}

//! Bits of an expression made only of bit-string and character literals joined by `&`
static bool literalConcatBits(const Expr& expr, std::string& out) {
    switch (expr.kind) {
    case Expr::BITS_LIT: out = expr.bits; return true;
    case Expr::CHAR_LIT: out = std::string(1, expr.charValue); return true;
    case Expr::PAREN: return literalConcatBits(*expr.a, out);
    case Expr::BINARY: {
        std::string lhs;
        std::string rhs;
        if (expr.text != "&" || !literalConcatBits(*expr.a, lhs)
            || !literalConcatBits(*expr.b, rhs)) {
            return false;
        }
        out = lhs + rhs;
        return true;
    }
    default: return false;
    }
}

//! An arithmetic operand made only of literals, e.g. `'0' & "1111"`, takes its type from
//! the other operand or else the context (IEEE 1076-2008 9.3.2)
void Lowering::typeLiteralOperand(FileLine* flp, const Expr& side, AstNodeExpr*& operandp,
                                  VType& opType, const VType& otherType, const VType* contextp) {
    std::string bits;
    if (!opType.isVector() || !literalConcatBits(side, bits)) return;
    const auto numeric = [](const VType* typep) {
        return typep && typep->isVector() && typep->signing != VSigning::NOSIGN;
    };
    const VType* const modelp = numeric(&otherType) ? &otherType
                                : numeric(contextp) ? contextp
                                                    : nullptr;
    if (!modelp) return;
    operandp->deleteTree();
    opType = vectorType(flp, modelp->kwd, modelp->signing, opType.width);
    operandp = makeBitsConst(flp, opType.dtp, bits);
}

//! Whether two values of one record type have every array element at the same length, so
//! their packed forms have the same layout. Record equality is elementwise and arrays of
//! different lengths are unequal (IEEE 1076-2008 9.2.3), while a packed comparison of
//! different widths would zero-extend the shorter value and call them equal.
static bool recordLengthsMatch(const VType& lt, const VType& rt) {
    if (lt.kind == VType::RECORD || rt.kind == VType::RECORD) {
        if (lt.kind != rt.kind || lt.fields.size() != rt.fields.size()) return false;
        for (size_t i = 0; i < lt.fields.size(); ++i) {
            if (!lt.fields[i].type || !rt.fields[i].type) return false;
            if (!recordLengthsMatch(*lt.fields[i].type, *rt.fields[i].type)) return false;
        }
        return true;
    }
    if (lt.isVector() && rt.isVector()) {
        if (lt.length() != rt.length()) return false;
        // An array of arrays compares its elements, which may themselves be arrays
        if (lt.kind == VType::ARRAY && rt.kind == VType::ARRAY && lt.elemp && rt.elemp) {
            return recordLengthsMatch(*lt.elemp, *rt.elemp);
        }
    }
    return true;
}

AstNodeExpr* Lowering::lowerRelation(FileLine* flp, const Expr& expr, const std::string& cmpOp,
                                     BinaryOperands& ops, AstNodeDType* bitDtp) {
    AstNodeExpr*& lp = ops.lp;
    AstNodeExpr*& rp = ops.rp;
    VType& lt = ops.lt;
    VType& rt = ops.rt;
    if (lt.isInt() && rt.isInt()) {
        AstNodeExpr* ip = nullptr;
        if (cmpOp == "=") {
            ip = new AstEq{flp, lp, rp};
        } else if (cmpOp == "/=") {
            ip = new AstNeq{flp, lp, rp};
        } else if (cmpOp == "<") {
            ip = new AstLtS{flp, lp, rp};
        } else if (cmpOp == "<=") {
            ip = new AstLteS{flp, lp, rp};
        } else if (cmpOp == ">") {
            ip = new AstGtS{flp, lp, rp};
        } else {
            ip = new AstGteS{flp, lp, rp};
        }
        // Tag the result like every other comparison so an integer test mixed with a
        // vector test in a logical expression sees matching operand types
        ip->dtypep(bitDtp);
        return ip;
    }
    // numeric_std's relational operators return false for a null operand, and "/=" true,
    // as its body warns, rather than comparing bit patterns (IEEE 1076.3)
    const auto nullNumeric = [](const VType& t) {
        return t.isVector() && t.width == 0 && t.signing != VSigning::NOSIGN;
    };
    if (nullNumeric(lt) || nullNumeric(rt)) {
        lp->deleteTree();
        rp->deleteTree();
        AstConst* const resultp
            = new AstConst{flp, V3Number{flp, 1, static_cast<uint32_t>(cmpOp == "/=")}};
        resultp->dtypep(bitDtp);
        return resultp;
    }
    reconcileRelationOperands(flp, expr, ops);
    reSignBitStringLiteral(flp, *expr.a, lp, lt, rt);
    reSignBitStringLiteral(flp, *expr.b, rp, rt, lt);
    // std_logic_signed and std_logic_unsigned compare two std_logic_vectors as numbers, so
    // vectors of different lengths are compared by value, not element by element
    if (isSignedLogicVector(lt)
        || (isUnsignedLogicVector(lt) && rt.isPredefinedVector() && rt.kwd == VBasicDTypeKwd::LOGIC
            && lt.width != rt.width)) {
        const bool sign = isSignedLogicVector(lt);
        const VType widenType
            = vectorType(flp, lt.kwd, sign ? VSigning{VSigning::SIGNED} : lt.signing,
                         std::max(lt.width, rt.width));
        lp = sign ? signExtendExpr(lp, widenType, flp) : resizeExpr(lp, widenType, flp);
        rp = sign ? signExtendExpr(rp, widenType, flp) : resizeExpr(rp, widenType, flp);
        if (sign) {
            // The width pass only keeps a signed comparison when its operands are signed
            lp = new AstSigned{flp, lp};
            lp->dtypep(widenType.dtp);
            rp = new AstSigned{flp, rp};
            rp->dtypep(widenType.dtp);
        }
        AstNodeExpr* cmpp = nullptr;
        if (cmpOp == "=") {
            cmpp = new AstEq{flp, lp, rp};
        } else if (cmpOp == "/=") {
            cmpp = new AstNeq{flp, lp, rp};
        } else if (cmpOp == "<") {
            cmpp = sign ? static_cast<AstNodeExpr*>(new AstLtS{flp, lp, rp})
                        : static_cast<AstNodeExpr*>(new AstLt{flp, lp, rp});
        } else if (cmpOp == "<=") {
            cmpp = sign ? static_cast<AstNodeExpr*>(new AstLteS{flp, lp, rp})
                        : static_cast<AstNodeExpr*>(new AstLte{flp, lp, rp});
        } else if (cmpOp == ">") {
            cmpp = sign ? static_cast<AstNodeExpr*>(new AstGtS{flp, lp, rp})
                        : static_cast<AstNodeExpr*>(new AstGt{flp, lp, rp});
        } else {
            cmpp = sign ? static_cast<AstNodeExpr*>(new AstGteS{flp, lp, rp})
                        : static_cast<AstNodeExpr*>(new AstGte{flp, lp, rp});
        }
        cmpp->dtypep(bitDtp);
        return cmpp;
    }
    // VHDL record equality is elementwise, so two records whose unconstrained array
    // elements have different lengths are unequal whatever their packed values
    // (IEEE 1076-2008 9.2.3)
    if ((cmpOp == "=" || cmpOp == "/=") && lt.kind == VType::RECORD && rt.kind == VType::RECORD
        && !recordLengthsMatch(lt, rt)) {
        lp->deleteTree();
        rp->deleteTree();
        AstConst* const resultp
            = new AstConst{flp, V3Number{flp, 1, static_cast<uint32_t>(cmpOp == "/=")}};
        resultp->dtypep(bitDtp);
        return resultp;
    }
    // VHDL array equality: different lengths are unequal, equal lengths compare
    // element by element. A packed bitwise identity comparison is the same test.
    if ((cmpOp == "=" || cmpOp == "/=") && lt.isVhdlArray() && rt.isVhdlArray()) {
        if (lt.width == 0 && rt.width == 0) {
            // Two null arrays of the same type are equal (IEEE 1076-2008 9.2.3)
            lp->deleteTree();
            rp->deleteTree();
            AstConst* const resultp
                = new AstConst{flp, V3Number{flp, 1, static_cast<uint32_t>(cmpOp == "=")}};
            resultp->dtypep(bitDtp);
            return resultp;
        }
        if (lt.width != rt.width) {
            lp->deleteTree();
            rp->deleteTree();
            AstConst* const resultp
                = new AstConst{flp, V3Number{flp, 1, static_cast<uint32_t>(cmpOp == "/=")}};
            resultp->dtypep(bitDtp);
            return resultp;
        }
        AstNodeExpr* cmpp = cmpOp == "=" ? static_cast<AstNodeExpr*>(new AstEqCase{flp, lp, rp})
                                         : static_cast<AstNodeExpr*>(new AstNeqCase{flp, lp, rp});
        cmpp->dtypep(bitDtp);
        return cmpp;
    }
    // IEEE 1164 defines `=` on std_logic as identity, so 'X' = 'X' is true; a 4-state
    // equality would report false. The same applies element-wise to a logic vector and a
    // record.
    const bool logicCompare
        = (lt.kind == VType::LOGIC && rt.kind == VType::LOGIC) || lt.kind == VType::RECORD
          || rt.kind == VType::RECORD
          || (lt.kind == VType::VECTOR && rt.kind == VType::VECTOR
              && lt.kwd == VBasicDTypeKwd::LOGIC && rt.kwd == VBasicDTypeKwd::LOGIC);
    if ((cmpOp == "=" || cmpOp == "/=") && logicCompare && lt.width == rt.width) {
        AstNodeExpr* cmpp = nullptr;
        if (cmpOp == "=") {
            cmpp = new AstEqCase{flp, lp, rp};
        } else {
            cmpp = new AstNeqCase{flp, lp, rp};
        }
        cmpp->dtypep(bitDtp);
        return cmpp;
    }
    // VHDL array ordering is lexicographic over the elements; a shorter array is
    // smaller when the common prefix is equal (IEEE 1076-2008 9.2.3).
    if ((cmpOp == "<" || cmpOp == "<=" || cmpOp == ">" || cmpOp == ">=") && lt.isVhdlArray()
        && rt.isVhdlArray()) {
        return lowerArrayRelation(flp, cmpOp, lt, rt, lp, rp, bitDtp);
    }
    if (lt.isVector() && lt.isSigned() != rt.isSigned()) {
        unsupportedError(flp, "comparison between signed and unsigned operands");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    if (lt.isVector()) {
        const int width = std::max(lt.width, rt.width);
        const VType widenType = vectorType(flp, lt.kwd, lt.signing, width);
        lp = resizeExpr(lp, widenType, flp);
        rp = resizeExpr(rp, widenType, flp);
    }
    AstNodeExpr* cmpp = nullptr;
    const bool sign = lt.isSigned();
    if (cmpOp == "=") {
        cmpp = new AstEq{flp, lp, rp};
    } else if (cmpOp == "/=") {
        cmpp = new AstNeq{flp, lp, rp};
    } else if (cmpOp == "<") {
        cmpp = sign ? static_cast<AstNodeExpr*>(new AstLtS{flp, lp, rp})
                    : static_cast<AstNodeExpr*>(new AstLt{flp, lp, rp});
    } else if (cmpOp == "<=") {
        cmpp = sign ? static_cast<AstNodeExpr*>(new AstLteS{flp, lp, rp})
                    : static_cast<AstNodeExpr*>(new AstLte{flp, lp, rp});
    } else if (cmpOp == ">") {
        cmpp = sign ? static_cast<AstNodeExpr*>(new AstGtS{flp, lp, rp})
                    : static_cast<AstNodeExpr*>(new AstGt{flp, lp, rp});
    } else {
        cmpp = sign ? static_cast<AstNodeExpr*>(new AstGteS{flp, lp, rp})
                    : static_cast<AstNodeExpr*>(new AstGte{flp, lp, rp});
    }
    cmpp->dtypep(bitDtp);
    return cmpp;
}

//! Whether a name denotes an object that is an array without elements
bool Lowering::isNullObject(const Expr& expr) const {
    if (expr.kind != Expr::NAME) return false;
    const InlineEnv& env = activeEnv();
    const auto bindIt = env.find(expr.text);
    const VType* const typep = bindIt != env.end()        ? &bindIt->second.type
                               : m_scope.count(expr.text) ? typeOfName(expr)
                                                          : nullptr;
    return typep && typep->isVector() && typep->length() == 0;
}

AstNodeExpr* Lowering::lowerConcat(FileLine* flp, const Expr& expr, BinaryOperands& ops) {
    AstNodeExpr*& lp = ops.lp;
    AstNodeExpr*& rp = ops.rp;
    VType& lt = ops.lt;
    VType& rt = ops.rt;
    // A string literal beside a logic or bit object takes its element type
    for (const bool left : {true, false}) {
        const Expr& literal = left ? *expr.a : *expr.b;
        VType other;
        if (literal.kind != Expr::STRING_LIT
            || !typeOfDesignator(left ? *expr.b : *expr.a, other)) {
            continue;
        }
        if (other.kind == VType::BIT
            || (other.kind == VType::LOGIC && other.typeName != "boolean")) {
            const VBasicDTypeKwd kwd
                = other.kind == VType::BIT ? VBasicDTypeKwd::BIT : VBasicDTypeKwd::LOGIC;
            other = vectorType(flp, kwd, VSigning::NOSIGN, 1);
            other.typeName = kwd == VBasicDTypeKwd::BIT ? "bit_vector" : "std_ulogic_vector";
        }
        if (!checkLiteralElements(flp, literal, &other)) {
            lp->deleteTree();
            rp->deleteTree();
            return nullptr;
        }
    }
    // A null array has no elements, so the concatenation is the other operand (IEEE
    // 1076-2008 9.2.5). Only an object is known to be constrained: an array type with an
    // open range has no elements either.
    // Any other null string has a value narrower than one character.
    const auto isNull = [this](const Expr& operand, const AstNodeExpr* valuep) {
        if (isNullObject(operand)) return true;
        VType type;
        return valuep->width() < 8 && actualType(operand, type) && type.elemWidth == 8;
    };
    if (isNull(*expr.a, lp)) {
        lp->deleteTree();
        return rp;
    }
    if (isNull(*expr.b, rp)) {
        rp->deleteTree();
        return lp;
    }
    // A concatenation of bit-string and character literals takes the element type of the
    // other operand (IEEE 1076-2008 9.2.5), so `"000" & bit_vector_signal` is a bit_vector
    {
        const auto elementKwd = [](const VType& type, VBasicDTypeKwd& kwd) {
            if (type.isVector()) {
                kwd = type.kwd;
            } else if (type.kind == VType::BIT) {
                kwd = VBasicDTypeKwd::BIT;
            } else if (type.kind == VType::LOGIC) {
                kwd = VBasicDTypeKwd::LOGIC;
            } else {
                return false;
            }
            return true;
        };
        VBasicDTypeKwd lhsKwd = VBasicDTypeKwd::LOGIC;
        VBasicDTypeKwd rhsKwd = VBasicDTypeKwd::LOGIC;
        std::string literalBits;
        const bool lhsLiteral = lt.isVector() && literalConcatBits(*expr.a, literalBits);
        const bool rhsLiteral
            = !lhsLiteral && rt.isVector() && literalConcatBits(*expr.b, literalBits);
        if ((lhsLiteral || rhsLiteral) && elementKwd(lt, lhsKwd) && elementKwd(rt, rhsKwd)
            && lhsKwd != rhsKwd && literalBits.find_first_not_of("01") == std::string::npos) {
            const VType& modelType = lhsLiteral ? rt : lt;
            AstNodeExpr*& literalp = lhsLiteral ? lp : rp;
            VType& literalType = lhsLiteral ? lt : rt;
            const VType fixedType
                = vectorType(flp, lhsLiteral ? rhsKwd : lhsKwd,
                             modelType.isVector() ? modelType.signing : VSigning{VSigning::NOSIGN},
                             literalType.width);
            literalp->deleteTree();
            literalp = makeBitsConst(flp, fixedType.dtp, literalBits);
            literalType = fixedType;
        }
    }
    // An element that is itself an array, such as a byte, joins an array of that element
    const auto isElementOfArray = [this](const VType& elem, const VType& array) {
        return array.kind == VType::ARRAY && array.elemp && !array.elemp->typeName.empty()
               && arrayBaseTypesRelated(elem.typeName, array.elemp->typeName);
    };
    if (!lt.isVector() && !rt.isVector()) {
        if (lt.kind != rt.kind) {
            unsupportedError(flp, "concatenation of mismatched element types");
            lp->deleteTree();
            rp->deleteTree();
            return nullptr;
        }
    } else if (lt.isVector() && rt.isVector() && lt.kwd != rt.kwd) {
        unsupportedError(flp, "concatenation of mismatched element types");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    } else if (lt.isVector() && rt.isVector() && !lt.typeName.empty() && !rt.typeName.empty()
               && (expr.a->kind == Expr::NAME || expr.a->kind == Expr::SELECTED
                   || expr.a->kind == Expr::INDEX || expr.a->kind == Expr::SLICE)
               && (expr.b->kind == Expr::NAME || expr.b->kind == Expr::SELECTED
                   || expr.b->kind == Expr::INDEX || expr.b->kind == Expr::SLICE)
               && !arrayBaseTypesRelated(lt.typeName, rt.typeName) && !isElementOfArray(lt, rt)
               && !isElementOfArray(rt, lt)) {
        flp->v3error("VHDL: concatenation of operands of unrelated array types.");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    if (lt.isInt() || rt.isInt()) {
        unsupportedError(flp, "concatenation with an integer operand");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    // A bit-string literal beside a numeric_std vector takes that vector's type, so
    // `"0" & unsigned(x)` stays unsigned and can be added (IEEE 1076-2008 9.2.5)
    const VType& named = !lt.isVector()                   ? rt
                         : !rt.isVector()                 ? lt
                         : lt.signing == VSigning::NOSIGN ? rt
                                                          : lt;
    // A scalar element has no keyword of its own, so a bit takes its kind from the type
    const VBasicDTypeKwd resultKwd = !named.isVector() && named.kind == VType::BIT
                                         ? VBasicDTypeKwd{VBasicDTypeKwd::BIT}
                                         : named.kwd;
    const VType resultType = vectorType(flp, resultKwd, named.signing, lt.width + rt.width);
    AstConcat* const concatp = new AstConcat{flp, lp, rp};
    concatp->dtypep(resultType.dtp);
    // An array with an element, or with another array of its element type, is an array of
    // that element type (IEEE 1076-2008 9.2.5), which ordering needs to see
    const VType& arrayType = lt.kind == VType::ARRAY ? lt : rt;
    if (arrayType.kind == VType::ARRAY) {
        VType structType = resultType;
        structType.kind = VType::ARRAY;
        structType.elemp = arrayType.elemp;
        structType.elemWidth = arrayType.elemWidth;
        structType.ascending = arrayType.ascending;
        structType.left = arrayType.left;
        const int elements = structType.width / structType.elemWidth;
        structType.right = arrayType.ascending ? structType.left + elements - 1
                                               : structType.left - elements + 1;
        m_exprTypes[&expr] = LoweredType{concatp, structType};
    }
    return concatp;
}

AstNodeExpr* Lowering::lowerLogicalBinary(FileLine* flp, const std::string& op,
                                          BinaryOperands& ops) {
    AstNodeExpr*& lp = ops.lp;
    AstNodeExpr*& rp = ops.rp;
    VType& lt = ops.lt;
    VType& rt = ops.rt;
    // IEEE 1164 and the predefined operators define and/or/xor/... between a vector and
    // a single scalar bit, applying the scalar to every element: replicate it to width.
    if (lt.isVector() != rt.isVector()) {
        const bool lhsVector = lt.isVector();
        AstNodeExpr*& scalarp = lhsVector ? rp : lp;
        VType& scalarType = lhsVector ? rt : lt;
        const VType& vecT = lhsVector ? lt : rt;
        const bool scalarBit = scalarType.kind == VType::BIT;
        const bool vectorBit = vecT.kwd == VBasicDTypeKwd::BIT;
        if (scalarType.width == 1 && scalarBit == vectorBit) {
            AstNodeExpr* const replp
                = new AstReplicate{flp, scalarp, static_cast<uint32_t>(vecT.width)};
            replp->dtypep(vecT.dtp);
            scalarp = replp;
            scalarType = vecT;
        }
    }
    if (lt.width != rt.width || lt.kind != rt.kind) {
        unsupportedError(flp, "logical operation on operands of different types");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    AstNodeExpr* resultp = nullptr;
    if (op == "and" || op == "nand") {
        resultp = new AstAnd{flp, lp, rp};
    } else if (op == "or" || op == "nor") {
        resultp = new AstOr{flp, lp, rp};
    } else {
        resultp = new AstXor{flp, lp, rp};
    }
    resultp->dtypep(lt.dtp);
    if (op == "nand" || op == "nor" || op == "xnor") {
        AstNot* const notp = new AstNot{flp, resultp};
        notp->dtypep(lt.dtp);
        return notp;
    }
    return resultp;
}

AstNodeExpr* Lowering::lowerShiftBinary(FileLine* flp, const Expr& expr, const std::string& op,
                                        BinaryOperands& ops) {
    AstNodeExpr*& lp = ops.lp;
    AstNodeExpr*& rp = ops.rp;
    const VType& lt = ops.lt;
    if (!lt.isVector()) {
        unsupportedError(flp, "shift or rotate of a non-vector value");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    if (!ops.rt.isInt()) {
        flp->v3error("VHDL: shift count is not an integer.");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    if (op == "rol" || op == "ror") return makeRotate(flp, lp, rp, op == "rol");
    // IEEE 1076-2008 9.2.4 gives the predefined shift operators bit and boolean
    // elements; std_logic_1164 (2008) declares the std_logic_vector ones, so a
    // std_logic_vector shifts without a numeric package
    // A negative count is the opposite shift (IEEE 1076-2008 9.2.4)
    const std::string oppositeOp = op == "sll"   ? "srl"
                                   : op == "srl" ? "sll"
                                   : op == "sla" ? "sra"
                                                 : "sla";
    int64_t count = 0;
    if (staticIntFold(expr.b, count)) {
        if (count < 0) {
            rp->deleteTree();
            rp = makeIntConst(flp, -count);
            return makeShift(flp, lp, rp, oppositeOp, lt);
        }
        return makeShift(flp, lp, rp, op, lt);
    }
    // A dynamic count selects its direction: the count itself when it is
    // non-negative, and `0 - count`, which is non-negative, the other way
    AstNodeExpr* const testp = new AstGteS{flp, rp, makeIntConst(flp, 0)};
    testp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    AstNodeExpr* const negp = new AstSub{flp, makeIntConst(flp, 0), rp->cloneTree(false)};
    negp->dtypep(intType(flp).dtp);
    AstNodeExpr* const forwardp
        = makeShift(flp, lp->cloneTree(false), rp->cloneTree(false), op, lt);
    AstNodeExpr* const backwardp = makeShift(flp, lp, negp, oppositeOp, lt);
    AstCond* const resultp = new AstCond{flp, testp, forwardp, backwardp};
    resultp->dtypep(forwardp->dtypep());
    return resultp;
}

AstNodeExpr* Lowering::lowerPowerBinary(FileLine* flp, const Expr& expr, BinaryOperands& ops) {
    AstNodeExpr*& lp = ops.lp;
    AstNodeExpr*& rp = ops.rp;
    const VType& lt = ops.lt;
    // A static exponent unrolls into a chain of multiplications
    int64_t exponent = 0;
    if (!staticIntFold(expr.b, exponent)) {
        if (!lt.isInt() || !ops.rt.isInt()) {
            unsupportedError(flp, "non-static exponent of a non-integer value");
            lp->deleteTree();
            rp->deleteTree();
            return nullptr;
        }
        // An integer base takes no negative exponent (IEEE 1076-2008 9.2.8)
        AstNodeExpr* const testp = new AstLtS{flp, rp->cloneTree(false), makeIntConst(flp, 0)};
        testp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        AstNodeExpr* const powp = new AstPowSS{flp, lp, rp};
        powp->dtypep(lt.dtp);
        if (!m_modp) {
            testp->deleteTree();
            return powp;
        }
        return new AstExprStmt{
            flp, makeRuntimeErrorStmt(flp, testp, "VHDL: negative exponent of an integer"), powp};
    }
    if (exponent < 0 || exponent > 64) {
        unsupportedError(flp, "exponent out of range");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    rp->deleteTree();
    if (!lt.isInt()) {
        unsupportedError(flp, "exponentiation of a non-integer value");
        lp->deleteTree();
        return nullptr;
    }
    if (exponent == 0) {
        lp->deleteTree();
        return makeIntConst(flp, 1);
    }
    AstNodeExpr* resultp = lp->cloneTree(false);
    for (int64_t i = 1; i < exponent; ++i) {
        AstNodeExpr* const mulp = new AstMul{flp, resultp, lp->cloneTree(false)};
        mulp->dtypep(lt.dtp);
        resultp = mulp;
    }
    lp->deleteTree();
    return resultp;
}

AstNodeExpr* Lowering::lowerIntArithmetic(FileLine* flp, const Expr& expr, const std::string& op,
                                          BinaryOperands& ops) {
    AstNodeExpr*& lp = ops.lp;
    AstNodeExpr*& rp = ops.rp;
    VType& lt = ops.lt;
    const VType& rt = ops.rt;
    // IEEE 1076-2008 5.2.3.1: an operation that cannot deliver the correct result is an
    // error, and a zero divisor has no result
    AstNodeExpr* zeroTestp = nullptr;  // True when the divisor is zero
    if (op == "/" || op == "mod" || op == "rem") {
        int64_t divisor = 0;
        if (evalInt(*expr.b, divisor) && divisor == 0) {
            flp->v3error("VHDL: division by zero.");
            lp->deleteTree();
            rp->deleteTree();
            return nullptr;
        }
        // A divisor that folds to a nonzero value needs no check, and a check would keep
        // the division from folding
        bool knownNonzero = false;
        {
            AstNodeExpr* const probep = rp->cloneTree(false);
            AstConst* const foldedp = foldStatic(probep);
            if (foldedp) {
                knownNonzero = !foldedp->num().isEqZero();
                if (foldedp != probep) probep->deleteTree();
                foldedp->deleteTree();
            } else {
                probep->deleteTree();
            }
        }
        if (m_modp && !knownNonzero) {
            // A dynamic divisor can reach zero at run time, where the standard
            // requires an error rather than a silent zero. Test the whole value with a
            // reduction so the operand's width and signedness need no constant.
            AstRedOr* const anyBitp = new AstRedOr{flp, rp->cloneTree(false)};
            anyBitp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
            zeroTestp = new AstNot{flp, anyBitp};
            zeroTestp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        }
    }
    AstNodeExpr* resultp = nullptr;
    // The operands are both integers but need not have the same width (time is 64 bits,
    // integer 32), and the width pass requires equal widths, so extend the narrower one
    if (lt.width != rt.width) {
        const int wideWidth = std::max(lt.width, rt.width);
        if (lt.width < wideWidth) {
            AstNodeExpr* const extendedp
                = lt.dtp->isSigned() || rt.dtp->isSigned()
                      ? static_cast<AstNodeExpr*>(new AstExtendS{flp, lp, wideWidth})
                      : static_cast<AstNodeExpr*>(new AstExtend{flp, lp, wideWidth});
            extendedp->dtypep(rt.dtp);
            lp = extendedp;
        } else {
            AstNodeExpr* const extendedp
                = lt.dtp->isSigned() || rt.dtp->isSigned()
                      ? static_cast<AstNodeExpr*>(new AstExtendS{flp, rp, wideWidth})
                      : static_cast<AstNodeExpr*>(new AstExtend{flp, rp, wideWidth});
            extendedp->dtypep(lt.dtp);
            rp = extendedp;
        }
    }
    if (op == "+") {
        resultp = new AstAdd{flp, lp, rp};
    } else if (op == "-") {
        resultp = new AstSub{flp, lp, rp};
    } else if (op == "*") {
        resultp = new AstMul{flp, lp, rp};
    } else if (op == "rem") {
        // rem takes the dividend's sign, which is what the remainder gives
        resultp = makeRem(flp, lp, rp, lt.dtp, true);
    } else if (op == "mod") {
        resultp = makeMod(flp, lp, rp, lt.dtp, true);
    } else {
        resultp = new AstDivS{flp, lp, rp};
    }
    resultp->dtypep(lt.dtp);
    // A division's width follows its widest operand in the width pass, while VHDL's
    // result is the dividend's type, or integer for a time divided by a time, so narrow
    // to it explicitly
    const int operandWidth = std::max(lt.width, rt.width);
    if (op == "/" && lt.width == 64 && rt.width == 64) lt = intType(flp);  // Both physical
    if ((op == "/" || op == "mod" || op == "rem") && operandWidth > lt.width) {
        AstNodeExpr* const narrowp = new AstSel{flp, resultp, 0, lt.width};
        narrowp->dtypep(lt.dtp);
        resultp = narrowp;
    }
    if (!zeroTestp) return resultp;
    // The check is part of the value, so it only runs where the division does: not on the
    // branch of an `if b /= 0` that keeps it away from a zero divisor
    return new AstExprStmt{flp, makeRuntimeErrorStmt(flp, zeroTestp, "VHDL: division by zero"),
                           resultp};
}

//! numeric_std's signed "/" with an integer, divided on operands wider than the result
AstNodeExpr* Lowering::narrowSignedQuotient(FileLine* flp, AstDivS* quotp, bool intOnLeft,
                                            const VType& to) {
    AstNodeDType* const bitDtp = findBasic(flp, VBasicDTypeKwd::LOGIC);
    const int width = to.width;
    AstNodeExpr* const divisorp = quotp->rhsp();
    AstNodeExpr* condp = nullptr;
    AstNodeExpr* thenp = nullptr;
    AstNodeExpr* elsep = nullptr;
    if (intOnLeft) {
        // The most negative value divided by -1 wraps to the vector's most negative value
        AstNodeExpr* const signp
            = new AstSel{flp, quotp->lhsp()->cloneTree(false), quotp->width() - 1, 1};
        signp->dtypep(bitDtp);
        AstNodeExpr* const minusOnep = new AstRedAnd{flp, divisorp->cloneTree(false)};
        minusOnep->dtypep(bitDtp);
        condp = new AstAnd{flp, signp, minusOnep};
        condp->dtypep(bitDtp);
        AstNodeExpr* const powerp = new AstOneHot{flp, quotp->cloneTree(false)};
        powerp->dtypep(bitDtp);
        condp = new AstAnd{flp, condp, powerp};
        condp->dtypep(bitDtp);
        if (width > 1) {
            AstNodeExpr* const lowp = new AstSel{flp, quotp->cloneTree(false), 0, width - 1};
            AstNodeExpr* const anyp = new AstRedOr{flp, lowp};
            anyp->dtypep(bitDtp);
            AstNodeExpr* const nonep = new AstNot{flp, anyp};
            nonep->dtypep(bitDtp);
            condp = new AstAnd{flp, condp, nonep};
            condp->dtypep(bitDtp);
        }
        thenp = makeBitsConst(flp, to.dtp, '1' + std::string(width - 1, '0'));
        elsep = signedNarrow(flp, quotp, to);
    } else {
        // A divisor that needs more bits than the vector has gives zero
        AstNodeExpr* const lowp = new AstSel{flp, divisorp->cloneTree(false), 0, width};
        lowp->dtypep(to.dtp);
        AstNodeExpr* const extendedp = new AstExtendS{flp, lowp, divisorp->width()};
        extendedp->dtypep(divisorp->dtypep());
        condp = new AstEq{flp, divisorp->cloneTree(false), extendedp};
        condp->dtypep(bitDtp);
        thenp = new AstSel{flp, quotp, 0, width};
        thenp->dtypep(to.dtp);
        elsep = makeBitsConst(flp, to.dtp, std::string(width, '0'));
    }
    AstNodeExpr* resultp = new AstCond{flp, condp, thenp, elsep};
    resultp->dtypep(to.dtp);
    resultp = new AstSigned{flp, resultp};
    resultp->dtypep(to.dtp);
    return resultp;
}

AstNodeExpr* Lowering::lowerVectorArithmetic(FileLine* flp, const Expr& expr,
                                             const std::string& op, BinaryOperands& ops) {
    AstNodeExpr*& lp = ops.lp;
    AstNodeExpr*& rp = ops.rp;
    VType& lt = ops.lt;
    VType& rt = ops.rt;
    // A static integer operand acts as a natural/signed literal of the vector operand's
    // type; a dynamic one is converted to that type, as numeric_std does
    int intResultWidth = 0;  // Result width when the operands are wider than the result
    const bool intOnLeft = lt.isInt();
    if (lt.isInt() != rt.isInt()) {
        const bool lhsInt = lt.isInt();
        const Expr& intExpr = lhsInt ? *expr.a : *expr.b;
        const VType vectorT = lhsInt ? rt : lt;
        AstNodeExpr*& intOperand = lhsInt ? lp : rp;
        int64_t value = 0;
        const bool isStatic = evalInt(intExpr, value);
        // numeric_std divides by the integer's value, unlike + - * which truncate it
        if ((op == "/" || op == "mod" || op == "rem") && vectorT.isVector()
            && !(isStatic && fitsVector(value, vectorT))) {
            VType wide = vectorType(flp, vectorT.kwd, vectorT.signing,
                                    std::max(vectorT.width, intOperand->width()));
            wide.typeName = vectorT.typeName;
            intResultWidth = vectorT.width;
            intOperand = resizeExpr(intOperand, wide, flp);
            (lhsInt ? lt : rt) = wide;
        } else {
            if (isStatic) {
                intOperand = makeVectorConst(flp, vectorT, value);
            } else {
                intOperand = resizeExpr(intOperand, vectorT, flp);
            }
            (lhsInt ? lt : rt) = vectorT;
        }
    }
    // std_logic_unsigned declares "+" and "-" between a std_logic_vector and a std_logic,
    // which counts as the unsigned value 0 or 1
    if (usesStd("std_logic_unsigned") && (op == "+" || op == "-")
        && ((lt.kind == VType::LOGIC && rt.isPredefinedVector() && rt.kwd == lt.kwd)
            || (rt.kind == VType::LOGIC && lt.isPredefinedVector() && lt.kwd == rt.kwd))) {
        if (lt.kind == VType::LOGIC) {
            lp = resizeExpr(lp, rt, flp);
            lt = rt;
        } else {
            rp = resizeExpr(rp, lt, flp);
            rt = lt;
        }
    }
    // An unsigned or signed vector plus or minus a single std_logic: the bit is the number
    // 0 or 1, as wide as the vector, and the result keeps the vector's type
    if (op == "+" || op == "-") {
        const auto isBit = [](const VType& type) {
            return type.kind == VType::LOGIC && type.typeName != "boolean";
        };
        const auto isNumericVector = [](const VType& type) {
            return type.isVector() && type.kwd == VBasicDTypeKwd::LOGIC
                   && type.signing != VSigning::NOSIGN;
        };
        const bool leftBit = isBit(lt) && isNumericVector(rt);
        if (leftBit || (isBit(rt) && isNumericVector(lt))) {
            VType& bitType = leftBit ? lt : rt;
            AstNodeExpr*& bitp = leftBit ? lp : rp;
            const VType& vectorT = leftBit ? rt : lt;
            const VType wide = vectorType(flp, vectorT.kwd, VSigning::UNSIGNED, vectorT.width);
            bitp = resizeExpr(bitp, wide, flp);
            bitp->dtypep(vectorT.dtp);
            bitType = vectorT;
        }
    }
    if (!lt.isVector() || !rt.isVector() || lt.kwd != rt.kwd) {
        unsupportedError(flp, "arithmetic on non-numeric operands");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    // std_logic_arith adds, subtracts and multiplies an unsigned and a signed operand as
    // signed, the unsigned one widened by a zero bit so it keeps its value
    bool mixedMultiply = false;
    if (usesStd("std_logic_arith") && (op == "+" || op == "-" || op == "*")
        && lt.kwd == VBasicDTypeKwd::LOGIC
        && ((lt.signing == VSigning::UNSIGNED && rt.signing == VSigning::SIGNED)
            || (lt.signing == VSigning::SIGNED && rt.signing == VSigning::UNSIGNED))) {
        const bool leftUnsigned = lt.signing == VSigning::UNSIGNED;
        VType& unsignedType = leftUnsigned ? lt : rt;
        AstNodeExpr*& unsignedp = leftUnsigned ? lp : rp;
        const VType widened
            = vectorType(flp, unsignedType.kwd, VSigning::UNSIGNED, unsignedType.width + 1);
        unsignedp = resizeExpr(unsignedp, widened, flp);
        unsignedType = vectorType(flp, unsignedType.kwd, VSigning::SIGNED, widened.width);
        unsignedp->dtypep(unsignedType.dtp);
        unsignedType.typeName = "signed";
        mixedMultiply = op == "*";
    }
    // Two vector operands must have one base type; a numeric_std unsigned and a
    // std_logic_vector do not mix (IEEE 1076-2008 9.2.5)
    if (!lt.typeName.empty() && !rt.typeName.empty()
        && !arrayBaseTypesRelated(lt.typeName, rt.typeName)) {
        flp->v3error("VHDL: arithmetic operands do not have the same base type.");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    // IEEE 1076-2008 9.2.5: the predefined + and - are for numeric types only, so a
    // std_logic_vector needs one of the packages that declare them
    if (lt.kwd == VBasicDTypeKwd::LOGIC && lt.signing == VSigning::NOSIGN
        && !usesStd("std_logic_arith") && !usesStd("std_logic_signed")
        && !isUnsignedLogicVector(lt)) {
        flp->v3error("VHDL: arithmetic on std_logic_vector needs a package that defines it "
                     "(IEEE 1076-2008 9.2.5).");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    // std_logic_signed reads a std_logic_vector as two's complement, which only changes
    // how a narrower operand is extended
    const bool signedLogic = isSignedLogicVector(lt);
    if (signedLogic && (op == "/" || op == "mod" || op == "rem")) {
        flp->v3error("VHDL: std_logic_signed declares no '" + op + "' operator.");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    if (lt.isSigned() != rt.isSigned()) {
        unsupportedError(flp, "arithmetic between signed and unsigned operands");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    const VSigning signing = lt.signing;
    int resultWidth = 0;
    if (op == "*") {
        // The widened unsigned operand adds a bit the product does not have
        resultWidth = lt.width + rt.width - (mixedMultiply ? 1 : 0);
    } else if (op == "/") {
        resultWidth = lt.width;
    } else if (op == "mod" || op == "rem") {
        resultWidth = rt.width;
    } else {
        resultWidth = std::max(lt.width, rt.width);
    }
    const int opWidth = std::max(resultWidth, std::max(lt.width, rt.width));
    if (intResultWidth) resultWidth = intResultWidth;
    const VType opType = vectorType(flp, lt.kwd, signing, opWidth);
    lp = signedLogic ? signExtendExpr(lp, opType, flp) : resizeExpr(lp, opType, flp);
    rp = signedLogic ? signExtendExpr(rp, opType, flp) : resizeExpr(rp, opType, flp);
    AstNodeExpr* resultp = nullptr;
    if (op == "+") {
        resultp = new AstAdd{flp, lp, rp};
    } else if (op == "-") {
        resultp = new AstSub{flp, lp, rp};
    } else if (op == "*") {
        resultp = new AstMul{flp, lp, rp};
    } else if (op == "rem") {
        resultp = makeRem(flp, lp, rp, lp->dtypep(), signing == VSigning::SIGNED);
    } else if (op == "mod") {
        resultp = makeMod(flp, lp, rp, lp->dtypep(), signing == VSigning::SIGNED);
    } else {
        resultp = signing == VSigning::SIGNED ? static_cast<AstNodeExpr*>(new AstDivS{flp, lp, rp})
                                              : static_cast<AstNodeExpr*>(new AstDiv{flp, lp, rp});
    }
    const VType resultType = vectorType(flp, lt.kwd, signing, resultWidth);
    if (resultWidth != opWidth) {
        if (intResultWidth && signing == VSigning::SIGNED && op == "/") {
            return narrowSignedQuotient(flp, VN_AS(resultp, DivS), intOnLeft, resultType);
        }
        // A modulus by an integer can exceed the vector's range
        if (intResultWidth && signing == VSigning::SIGNED && op == "mod" && !intOnLeft) {
            return signedNarrow(flp, resultp, resultType);
        }
        AstSel* const selp = new AstSel{flp, resultp, 0, resultWidth};
        selp->dtypep(resultType.dtp);
        return selp;
    }
    resultp->dtypep(resultType.dtp);
    return resultp;
}

AstNodeExpr* Lowering::lowerRealBinary(FileLine* flp, const std::string& op, BinaryOperands& ops) {
    AstNodeExpr*& lp = ops.lp;
    AstNodeExpr*& rp = ops.rp;
    if (op == "**" && ops.lt.kind == VType::REAL && ops.rt.isInt()) {
        // IEEE 1076-2008 9.2.8: a real raised to an integer power
        AstNodeExpr* const exponentp = new AstIToRD{flp, rp};
        exponentp->dtypep(findBasic(flp, VBasicDTypeKwd::DOUBLE));
        AstPowD* const powp = new AstPowD{flp, lp, exponentp};
        powp->dtypep(findBasic(flp, VBasicDTypeKwd::DOUBLE));
        return powp;
    }
    if (ops.lt.kind != VType::REAL || ops.rt.kind != VType::REAL) {
        unsupportedError(flp, "operator '" + op + "' on a real and a non-real value");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    AstNodeDType* const realDtp = findBasic(flp, VBasicDTypeKwd::DOUBLE);
    AstNodeDType* const bitDtp = findBasic(flp, VBasicDTypeKwd::LOGIC);
    AstNodeExpr* resultp = nullptr;
    if (op == "+") {
        resultp = new AstAddD{flp, lp, rp};
    } else if (op == "-") {
        resultp = new AstSubD{flp, lp, rp};
    } else if (op == "*") {
        resultp = new AstMulD{flp, lp, rp};
    } else if (op == "/") {
        resultp = new AstDivD{flp, lp, rp};
    } else if (op == "mod") {
        // ieee.math_real: x - y * floor(x / y)
        AstNodeExpr* const quotp = new AstDivD{flp, lp->cloneTree(false), rp->cloneTree(false)};
        quotp->dtypep(realDtp);
        AstNodeExpr* const floorp = new AstFloorD{flp, quotp};
        floorp->dtypep(realDtp);
        AstNodeExpr* const mulp = new AstMulD{flp, rp, floorp};
        mulp->dtypep(realDtp);
        resultp = new AstSubD{flp, lp, mulp};
    } else if (op == "=") {
        resultp = new AstEqD{flp, lp, rp};
    } else if (op == "/=") {
        resultp = new AstNeqD{flp, lp, rp};
    } else if (op == "<") {
        resultp = new AstLtD{flp, lp, rp};
    } else if (op == "<=") {
        resultp = new AstLteD{flp, lp, rp};
    } else if (op == ">") {
        resultp = new AstGtD{flp, lp, rp};
    } else if (op == ">=") {
        resultp = new AstGteD{flp, lp, rp};
    } else {
        unsupportedError(flp, "operator '" + op + "' on a real value");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    const bool relational
        = op == "=" || op == "/=" || op == "<" || op == "<=" || op == ">" || op == ">=";
    resultp->dtypep(relational ? bitDtp : realDtp);
    return resultp;
}

AstNodeExpr* Lowering::lowerBinary(const Expr& expr, const VType* contextp) {
    FileLine* const flp = expr.flp;
    const std::string& op = expr.text;
    {
        bool handled = false;
        AstNodeExpr* const realp = lowerFixedRealBinary(flp, expr, handled);
        if (handled) return realp;
    }
    if (!binaryStaticFits(flp, expr)) return nullptr;
    const bool relationalOp = op == "=" || op == "/=" || op == "<" || op == "<=" || op == ">"
                              || op == ">=" || op == "?=" || op == "?/=" || op == "?<"
                              || op == "?<=" || op == "?>" || op == "?>=";
    // An explicitly declared operator with matching parameter types takes precedence over
    // the built-in operator of the same symbol
    if (expr.a && expr.b) {
        bool userFound = false;
        if (AstNodeExpr* const userp = lowerUserOperator(expr, contextp, userFound)) return userp;
        if (userFound) return nullptr;
        // Checked before the real fold, which would otherwise compare a real with an integer
        if (relationalOp && !relationalOperandsConform(*expr.a, *expr.b)) return nullptr;
        if (AstNodeExpr* const bitp = foldRealRelation(flp, expr, op)) return bitp;
    }
    // A logical operator combines a scalar character literal element-wise with the
    // other operand (IEEE 1076-2008 9.2.2), so the literal stays a logic value and
    // never takes the character-code path an 8-bit operand context would give it.
    const bool logicalOp
        = op == "and" || op == "or" || op == "xor" || op == "nand" || op == "nor" || op == "xnor";
    BinaryOperands ops;
    if (!lowerBinaryOperands(expr, op, logicalOp, contextp, ops)) return nullptr;
    AstNodeExpr*& lp = ops.lp;
    AstNodeExpr*& rp = ops.rp;
    VType& lt = ops.lt;
    VType& rt = ops.rt;
    if (!rp) {
        if (lp) lp->deleteTree();
        return nullptr;
    }
    if (!lp) return nullptr;
    lt = typeOfLowered(*expr.a, lp);
    rt = typeOfLowered(*expr.b, rp);
    if (lt.kind == VType::REAL || rt.kind == VType::REAL) return lowerRealBinary(flp, op, ops);
    if (isFixedType(lt) || isFixedType(rt)) return lowerFixedBinary(flp, expr, op, ops);
    if (logicalOp && !logicalOperandsConform(*expr.a, *expr.b, lt, rt)) {
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    AstNodeDType* const bitDtp = findBasic(flp, VBasicDTypeKwd::LOGIC);
    if (op == "?=" || op == "?/=") return lowerMatchingRelation(flp, expr, op, ops);
    // A matching relational operator compares like the plain operator, but a '-' in an
    // operand would need don't-care semantics that the 2-state model cannot express
    if (op == "?<" || op == "?<=" || op == "?>" || op == "?>=") {
        for (const Expr* const sidep : {expr.a.get(), expr.b.get()}) {
            if (!sidep || sidep->kind != Expr::BITS_LIT) continue;
            if (sidep->bits.find('-') != std::string::npos) {
                unsupportedError(flp, "matching relational operator with a don't-care operand");
                lp->deleteTree();
                rp->deleteTree();
                return nullptr;
            }
        }
    }
    const std::string cmpOp = op[0] == '?' ? op.substr(1) : op;
    const bool relational = cmpOp == "=" || cmpOp == "/=" || cmpOp == "<" || cmpOp == "<="
                            || cmpOp == ">" || cmpOp == ">=";
    if (relational) {
        // The packed value of a string is a plain vector, which compares as a number
        VType declared;
        if ((actualType(*expr.a, declared) && isCharacterArray(declared))
            || (actualType(*expr.b, declared) && isCharacterArray(declared))) {
            // A function that returns strings of different lengths pads the shorter ones on
            // the left, so its result has no length of its own
            const auto padded = [](AstNodeExpr* valuep) {
                return VN_IS(valuep, Cond)
                       && valuep->exists([](const AstExtend*) { return true; });
            };
            if (lt.width && rt.width && (padded(lp) || padded(rp))) {
                const VType common = stringType(flp, std::max(lt.width, rt.width) / 8);
                lp = resizeExpr(lp, common, flp);
                rp = resizeExpr(rp, common, flp);
                lt.width = rt.width = common.width;
            }
            lt = stringType(flp, lt.width / 8);
            rt = stringType(flp, rt.width / 8);
        }
        return lowerRelation(flp, expr, cmpOp, ops, bitDtp);
    }
    if (op == "&") return lowerConcat(flp, expr, ops);
    if (logicalOp) return lowerLogicalBinary(flp, op, ops);
    if (op == "sll" || op == "srl" || op == "sla" || op == "sra" || op == "rol" || op == "ror") {
        return lowerShiftBinary(flp, expr, op, ops);
    }
    if (op == "**") return lowerPowerBinary(flp, expr, ops);
    const bool arithmetic
        = op == "+" || op == "-" || op == "*" || op == "/" || op == "mod" || op == "rem";
    if (!arithmetic) {
        unsupportedError(flp, "operator '" + op + "'");
        lp->deleteTree();
        rp->deleteTree();
        return nullptr;
    }
    if (lt.isInt() && rt.isInt()) return lowerIntArithmetic(flp, expr, op, ops);
    typeLiteralOperand(flp, *expr.a, lp, lt, rt, contextp);
    typeLiteralOperand(flp, *expr.b, rp, rt, lt, contextp);
    return lowerVectorArithmetic(flp, expr, op, ops);
}

//! rising_edge/falling_edge register a clock edge and are true only when it fires
AstNodeExpr* Lowering::lowerEdgeCall(const Expr& expr) {
    FileLine* const flp = expr.flp;
    if (expr.args.size() != 1 || expr.args[0]->kind != Expr::NAME) {
        unsupportedError(flp, "edge function argument");
        return nullptr;
    }
    AstVar* const varp = lookupVar(*expr.args[0]);
    if (!varp) {
        flp->v3error("VHDL: unknown signal '" + expr.args[0]->spelling + "' in an edge function.");
        return nullptr;
    }
    // std_logic_1164 defines the edge functions for a scalar std_ulogic and STANDARD
    // for a bit or a boolean (IEEE 1076-2008 16.3); a vector or an integer has no overload
    VType argType;
    if (actualType(*expr.args[0], argType)
        && ((argType.kind != VType::LOGIC && argType.kind != VType::BIT
             && argType.typeName != "boolean")
            || argType.isVector())) {
        flp->v3error("VHDL: " + expr.a->text
                     + " operand is not a scalar std_ulogic, bit or boolean.");
        return nullptr;
    }
    const bool rising = expr.a->text == "rising_edge";
    Edge edge;
    edge.varp = varp;
    edge.type = rising ? VEdgeType::ET_POSEDGE : VEdgeType::ET_NEGEDGE;
    m_edges.push_back(edge);
    // At time zero no signal has had an event
    if (m_initial) return bitConst(flp, '0');
    // In the body of a wait process the call is an event and the level it leaves
    if (m_waitEvents && !m_inWaitCond) {
        AstNodeExpr* const andp
            = new AstAnd{flp, waitEvent(flp, varp), edgeLevel(flp, varp, rising)};
        andp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        return andp;
    }
    // With one sensitivity signal the always is change sensitive and runs on both
    // edges, so the edge call is the signal's level
    if (m_edgeAsLevel) return edgeLevel(flp, varp, rising);
    // With several sensitivity signals the always runs for any of them, so the edge
    // call must check that this signal itself changed since the previous run
    if (m_edgeAsPrev) return edgeFromChanged(flp, varp, rising);
    // Otherwise the sensitivity item supplies the edge
    return bitConst(flp, '1');
}

AstNodeExpr* Lowering::edgeLevel(FileLine* flp, AstVar* varp, bool rising) {
    AstNodeExpr* const refp = new AstVarRef{flp, varp, VAccess::READ};
    if (rising) return refp;
    AstNot* const notp = new AstNot{flp, refp};
    notp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    return notp;
}

//! The variable holding what a signal had when the process last ran
AstVar* Lowering::edgePrevVar(FileLine* flp, AstVar* varp) {
    AstVar*& prevp = m_edgePrevVars[varp];
    if (!prevp) {
        const std::string name = "__Vedge_" + std::to_string(++m_edgeSeq) + "__" + varp->name();
        prevp = new AstVar{flp, VVarType::VAR, name, varp->dtypep()};
        m_modp->addStmtsp(prevp);
    }
    return prevp;
}

AstNodeExpr* Lowering::edgeChanged(FileLine* flp, AstVar* varp) {
    AstVar* const prevp = edgePrevVar(flp, varp);
    AstNodeExpr* const changedp = new AstNeq{flp, new AstVarRef{flp, varp, VAccess::READ},
                                             new AstVarRef{flp, prevp, VAccess::READ}};
    changedp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    return changedp;
}

AstNodeExpr* Lowering::edgeFromChanged(FileLine* flp, AstVar* varp, bool rising) {
    AstNodeExpr* const andp
        = new AstAnd{flp, edgeChanged(flp, varp), edgeLevel(flp, varp, rising)};
    andp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    return andp;
}

//! The remainder operator, signed or unsigned
AstNodeExpr* Lowering::makeRem(FileLine* flp, AstNodeExpr* lp, AstNodeExpr* rp, AstNodeDType* dtp,
                               bool sign) {
    AstNodeExpr* const remp = sign ? static_cast<AstNodeExpr*>(new AstModDivS{flp, lp, rp})
                                   : static_cast<AstNodeExpr*>(new AstModDiv{flp, lp, rp});
    remp->dtypep(dtp);
    return remp;
}

//! VHDL mod takes the divisor's sign: the remainder, plus the divisor when that remainder is
//! not zero and its sign differs from the divisor's. The sum of two numbers of opposite signs
//! fits the operand width, which `((a % b) + b) % b` would overflow.
AstNodeExpr* Lowering::makeMod(FileLine* flp, AstNodeExpr* lp, AstNodeExpr* rp, AstNodeDType* dtp,
                               bool sign) {
    AstNodeExpr* const remp = makeRem(flp, lp, rp->cloneTree(false), dtp, sign);
    if (!sign) {
        rp->deleteTree();
        return remp;
    }
    AstNodeDType* const bitp = findBasic(flp, VBasicDTypeKwd::LOGIC);
    const int msb = dtp->width() - 1;
    AstNodeExpr* const zerop = new AstConst{flp, V3Number{flp, dtp->width(), 0u}};
    zerop->dtypep(dtp);
    AstNodeExpr* const nonzerop = new AstNeq{flp, remp->cloneTree(false), zerop};
    nonzerop->dtypep(bitp);
    AstNodeExpr* const remSignp = new AstSel{flp, remp->cloneTree(false), msb, 1};
    remSignp->dtypep(bitp);
    AstNodeExpr* const divSignp = new AstSel{flp, rp->cloneTree(false), msb, 1};
    divSignp->dtypep(bitp);
    AstNodeExpr* const differp = new AstXor{flp, remSignp, divSignp};
    differp->dtypep(bitp);
    AstNodeExpr* const adjustp = new AstAnd{flp, nonzerop, differp};
    adjustp->dtypep(bitp);
    AstNodeExpr* const plusp = new AstAdd{flp, remp->cloneTree(false), rp};
    plusp->dtypep(dtp);
    AstCond* const resultp = new AstCond{flp, adjustp, plusp, remp};
    resultp->dtypep(dtp);
    return resultp;
}

//! One rotation of a vector: the low `count mod width` bits move to the other end. A
//! negative count is the opposite rotation (IEEE 1076-2008 9.2.4), so the signed
//! remainder is made non-negative before its direction picks the two shifts.
AstNodeExpr* Lowering::makeRotate(FileLine* flp, AstNodeExpr* valuep, AstNodeExpr* amountp,
                                  bool left) {
    AstNodeDType* const dtp = valuep->dtypep();
    const int width = dtp->width();
    const VType intT = intType(flp);
    AstNodeExpr* const remp = new AstModDivS{flp, amountp, makeIntConst(flp, width)};
    remp->dtypep(intT.dtp);
    // A signed remainder takes the dividend's sign, so a negative one adds the width to
    // become the count of the same direction; -width is a zero rotation either way
    AstNodeExpr* const negativep = new AstLtS{flp, remp->cloneTree(false), makeIntConst(flp, 0)};
    negativep->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    AstNodeExpr* const wrappedp
        = new AstAdd{flp, remp->cloneTree(false), makeIntConst(flp, width)};
    wrappedp->dtypep(intT.dtp);
    AstNodeExpr* const nmodp = new AstCond{flp, negativep, wrappedp, remp};
    nmodp->dtypep(intT.dtp);
    AstNodeExpr* const restp = new AstSub{flp, makeIntConst(flp, width), nmodp->cloneTree(false)};
    restp->dtypep(intT.dtp);
    AstNodeExpr* const innerp
        = left ? static_cast<AstNodeExpr*>(
                     new AstShiftL{flp, valuep, nmodp->cloneTree(false), width})
               : static_cast<AstNodeExpr*>(
                     new AstShiftR{flp, valuep, nmodp->cloneTree(false), width});
    AstNodeExpr* const outerp
        = left ? static_cast<AstNodeExpr*>(
                     new AstShiftR{flp, valuep->cloneTree(false), restp, width})
               : static_cast<AstNodeExpr*>(
                     new AstShiftL{flp, valuep->cloneTree(false), restp, width});
    innerp->dtypep(dtp);
    outerp->dtypep(dtp);
    AstNodeExpr* const resultp = new AstOr{flp, innerp, outerp};
    resultp->dtypep(dtp);
    return resultp;
}

//! The shifted value for one direction, consuming its operands. A predefined
//! `bit_vector` or logic-vector shift fills the vacated positions with the
//! array's edge element: sra with the leftmost, sla with the rightmost (IEEE
//! 1076-2008 9.2.4). The numeric_std vector types keep their own shift semantics.
AstNodeExpr* Lowering::makeShift(FileLine* flp, AstNodeExpr* valuep, AstNodeExpr* amountp,
                                 const std::string& op, const VType& vt) {
    AstNodeDType* const dtp = valuep->dtypep();
    const int width = dtp->width();
    const bool edgeFill = vt.kwd == VBasicDTypeKwd::BIT || vt.isPredefinedVector();
    AstNodeExpr* resultp = nullptr;
    if (op == "sll") {
        resultp = new AstShiftL{flp, valuep, amountp, width};
    } else if (op == "sra") {
        if (edgeFill) {
            // VHDL's predefined sra fills with the leftmost element. Shift a signed view so
            // the committed width survives: V3Width turns an AstShiftRS on an unsigned
            // dtype into a logical shift.
            AstNodeDType* const signedDtp
                = findVector(flp, VBasicDTypeKwd::LOGIC, VSigning::SIGNED, width - 1, 0, false);
            AstNodeExpr* const shiftedp
                = new AstShiftRS{flp, new AstCast{flp, valuep, signedDtp}, amountp, width};
            shiftedp->dtypep(signedDtp);
            resultp = new AstCast{flp, shiftedp, dtp};
        } else {
            resultp = vt.isSigned()
                          ? static_cast<AstNodeExpr*>(new AstShiftRS{flp, valuep, amountp, width})
                          : static_cast<AstNodeExpr*>(new AstShiftR{flp, valuep, amountp, width});
        }
    } else if (op == "sla" && edgeFill) {
        // (value << n) | (rightmost_element & ((1 << n) - 1)). The mask subtraction
        // wraps for n >= width, which fills the whole result with the edge element.
        AstConst* const onep = new AstConst{flp, V3Number{flp, width, 1u}};
        onep->dtypep(dtp);
        AstSel* const lsbp = new AstSel{flp, valuep->cloneTree(false), 0, 1};
        lsbp->dtypep(findBasic(flp, VBasicDTypeKwd::BIT));
        AstReplicate* const fillValuep = new AstReplicate{flp, lsbp, static_cast<uint32_t>(width)};
        fillValuep->dtypep(dtp);
        AstNodeExpr* const maskShiftp
            = new AstShiftL{flp, onep->cloneTree(false), amountp->cloneTree(false), width};
        maskShiftp->dtypep(dtp);
        AstNodeExpr* const maskp = new AstSub{flp, maskShiftp, onep};
        maskp->dtypep(dtp);
        AstAnd* const fillp = new AstAnd{flp, fillValuep, maskp};
        fillp->dtypep(dtp);
        AstNodeExpr* const shiftedp = new AstShiftL{flp, valuep, amountp, width};
        shiftedp->dtypep(dtp);
        AstOr* const resultOrp = new AstOr{flp, shiftedp, fillp};
        resultOrp->dtypep(dtp);
        resultp = resultOrp;
    } else if (op == "sla") {
        resultp = new AstShiftL{flp, valuep, amountp, width};
    } else {
        resultp = new AstShiftR{flp, valuep, amountp, width};
    }
    resultp->dtypep(dtp);
    return resultp;
}

//! Standard-package functions that lower to an AST idiom, keyed by folded name
AstNodeExpr* Lowering::makeReduction(FileLine* flp, AstNodeExpr* operandp, const std::string& op) {
    const VType type = typeOfDType(operandp->dtypep());
    AstNodeExpr* resultp = nullptr;
    if (op == "and" || op == "nand") {
        resultp = new AstRedAnd{flp, operandp};
    } else if (op == "or" || op == "nor") {
        resultp = new AstRedOr{flp, operandp};
    } else {
        resultp = new AstRedXor{flp, operandp};
    }
    AstNodeDType* const bitDtp = findBasic(
        flp, type.kwd == VBasicDTypeKwd::BIT ? VBasicDTypeKwd::BIT : VBasicDTypeKwd::LOGIC);
    resultp->dtypep(bitDtp);
    if (op == "nand" || op == "nor" || op == "xnor") {
        AstNot* const notp = new AstNot{flp, resultp};
        notp->dtypep(bitDtp);
        return notp;
    }
    return resultp;
}

//! A value whose 'Z' a conversion replaces, by an operation that never gives one
static AstNodeExpr* withoutHighZ(AstNodeExpr* valuep) {
    if (VN_IS(valuep, Const) && !astHasZ(valuep)) return valuep;
    AstConst* const zerop = new AstConst{valuep->fileline(), V3Number{valuep, valuep->width(), 0}};
    zerop->dtypeFrom(valuep);
    AstNodeExpr* const orp = new AstOr{valuep->fileline(), valuep, zerop};
    orp->dtypeFrom(valuep);
    return orp;
}

AstNodeExpr* Lowering::lowerIntrinsic(const Expr& expr) {
    FileLine* const flp = expr.flp;
    const std::string& fn = expr.a->text;
    const std::vector<ExprP>& argsp = expr.args;
    // The model is 2-state, so no value can be a metavalue
    if (fn == "is_x" || fn == "is_x01" || fn == "is_x01z" || fn == "is_ux01") {
        return bitConst(flp, '0');
    }
    // The model is 2-state, so every value is already 0 or 1 and the X01 mapping
    // of the X/Z/don't-care values is the identity
    if (fn == "to_x01" || fn == "to_01" || fn == "to_x01z" || fn == "to_ux01") {
        if (argsp.size() != 1) {
            unsupportedError(flp, "function '" + fn + "' without one argument");
            return nullptr;
        }
        AstNodeExpr* const valuep = lowerExpr(*argsp[0], nullptr);
        return valuep && fn != "to_x01z" ? withoutHighZ(valuep) : valuep;
    }
    if (fn == "std_match") return lowerIntrinsicStdMatch(flp, argsp);
    if (argsp.empty()) {
        unsupportedError(flp, "function '" + fn + "' without an argument");
        return nullptr;
    }
    if (fn == "and_reduce" || fn == "or_reduce" || fn == "xor_reduce" || fn == "nand_reduce"
        || fn == "nor_reduce" || fn == "xnor_reduce") {
        if (argsp.size() != 1) {
            unsupportedError(flp, "function '" + fn + "' without one argument");
            return nullptr;
        }
        AstNodeExpr* const operandp = lowerExpr(*argsp[0], nullptr);
        if (!operandp) return nullptr;
        return makeReduction(flp, operandp, fn.substr(0, fn.find("_reduce")));
    }
    if ((fn == "resize" || fn == "conv_std_logic_vector" || fn == "conv_unsigned"
         || fn == "conv_signed" || fn == "ext" || fn == "sxt")
        && argsp.size() == 2) {
        return lowerIntrinsicResize(flp, fn, argsp);
    }
    if (fn == "shift_left" || fn == "shift_right" || fn == "shl" || fn == "shr") {
        if (argsp.size() != 2) {
            unsupportedError(flp, "function '" + fn + "' without two arguments");
            return nullptr;
        }
        AstNodeExpr* valuep = lowerExpr(*argsp[0], nullptr);
        AstNodeExpr* amountp = valuep ? lowerIntExpr(*argsp[1]) : nullptr;
        if (!valuep || !amountp) {
            if (valuep) valuep->deleteTree();
            if (amountp) amountp->deleteTree();
            return nullptr;
        }
        AstNodeDType* const dtp = valuep->dtypep();
        const VType valueType = typeOfLowered(*argsp[0], valuep);
        AstNodeExpr* resultp = nullptr;
        // shift_right sign-extends a signed operand; shift_left does not.
        // std_logic_arith's shl/shr are logical for both signednesses.
        if (fn == "shift_left" || fn == "shl") {
            resultp = new AstShiftL{flp, valuep, amountp, dtp->width()};
        } else if (fn == "shift_right" && dtp->isSigned()) {
            resultp = new AstShiftRS{flp, valuep, amountp, dtp->width()};
        } else {
            resultp = new AstShiftR{flp, valuep, amountp, dtp->width()};
        }
        resultp->dtypep(dtp);
        // A fixed-point value keeps its bounds
        if (isFixedType(valueType)) noteFixed(expr, resultp, valueType);
        return resultp;
    }
    if (fn == "rotate_left" || fn == "rotate_right") {
        if (argsp.size() != 2) {
            unsupportedError(flp, "function '" + fn + "' without two arguments");
            return nullptr;
        }
        AstNodeExpr* const valuep = lowerExpr(*argsp[0], nullptr);
        AstNodeExpr* const amountp = valuep ? lowerIntExpr(*argsp[1]) : nullptr;
        if (!valuep || !amountp) {
            if (valuep) valuep->deleteTree();
            if (amountp) amountp->deleteTree();
            return nullptr;
        }
        return makeRotate(flp, valuep, amountp, fn == "rotate_left");
    }
    if (fn == "minimum" || fn == "maximum") return lowerIntrinsicMinMax(flp, fn, argsp);
    if (fn == "find_leftmost" || fn == "find_rightmost") {
        return lowerIntrinsicFind(flp, fn, argsp);
    }
    if (fn == "conv_integer" || fn == "to_stdulogic" || fn == "to_bit") {
        AstNodeExpr* valuep = lowerExpr(*argsp[0], nullptr);
        if (!valuep) return nullptr;
        if (fn == "to_bit") valuep = withoutHighZ(valuep);
        if (fn == "conv_integer") return resizeExpr(valuep, intType(flp), flp);
        // A scalar cast keeps the value and only changes the element type
        const VType valueType = typeOfDType(valuep->dtypep());
        const VType target
            = vectorType(flp, fn == "to_bit" ? VBasicDTypeKwd::BIT : VBasicDTypeKwd::LOGIC,
                         VSigning::NOSIGN, valueType.width);
        return resizeExpr(valuep, target, flp);
    }
    // numeric_std_unsigned's To_SLV and To_SULV are aliases of To_StdLogicVector and
    // To_StdULogicVector (IEEE 1076.3)
    if (fn == "to_stdlogicvector" || fn == "to_stdulogicvector" || fn == "to_bitvector"
        || fn == "to_slv" || fn == "to_sulv") {
        const bool toLogic = fn != "to_bitvector";
        if (argsp.size() == 2) {
            // `to_stdlogicvector(arg, size)`: an integer to a vector of that length
            int64_t size = 0;
            if (!staticIntFold(argsp[1], size) || size <= 0 || size > MAX_TYPE_WIDTH) {
                unsupportedError(flp, "non-static or invalid width of '" + fn + "'");
                return nullptr;
            }
            AstNodeExpr* const valuep = lowerExpr(*argsp[0], nullptr);
            if (!valuep) return nullptr;
            const VType target
                = vectorType(flp, toLogic ? VBasicDTypeKwd::LOGIC : VBasicDTypeKwd::BIT,
                             VSigning::NOSIGN, static_cast<int>(size));
            return resizeExpr(valuep, target, flp);
        }
        AstNodeExpr* valuep = lowerExpr(*argsp[0], nullptr);
        if (!valuep) return nullptr;
        if (!toLogic) valuep = withoutHighZ(valuep);
        const VType valueType = typeOfDType(valuep->dtypep());
        const VType target = vectorType(flp, toLogic ? VBasicDTypeKwd::LOGIC : VBasicDTypeKwd::BIT,
                                        VSigning::NOSIGN, valueType.width);
        return resizeExpr(valuep, target, flp);
    }
    unsupportedError(flp, "function '" + fn + "'");
    return nullptr;
}

AstNodeExpr* Lowering::lowerIntrinsicStdMatch(FileLine* flp, const std::vector<ExprP>& argsp) {
    // `std_match(a, b)`: a '-' bit of either operand matches anything, so the operands
    // are compared under a mask of the bits that are not wildcards. The model is
    // 2-state, so a metavalue is a 0 on both sides and compares equal
    if (argsp.size() != 2) {
        unsupportedError(flp, "std_match without two arguments");
        return nullptr;
    }
    AstNodeExpr* lp = lowerExpr(*argsp[0], nullptr);
    if (!lp) return nullptr;
    AstNodeExpr* rp = lowerExpr(*argsp[1], nullptr);
    if (!rp) {
        lp->deleteTree();
        return nullptr;
    }
    const int width = std::max(lp->width(), rp->width());
    std::string mask(static_cast<size_t>(width), '1');
    for (const ExprP& argp : argsp) {
        if (!argp || argp->kind != Expr::BITS_LIT) continue;
        const size_t argWidth = argp->bits.size();
        for (size_t i = 0; i < argWidth && i < static_cast<size_t>(width); ++i) {
            if (argp->bits[i] == '-') mask[i + static_cast<size_t>(width) - argWidth] = '0';
        }
    }
    // A don't-care can also arrive through a constant: its '-' bits are x bits in
    // the lowered value, whatever name or expression carried them here
    for (AstNodeExpr* const sidep : {lp, rp}) {
        const AstConst* const constp = VN_CAST(sidep, Const);
        if (!constp) continue;
        for (int b = 0; b < constp->width() && b < width; ++b) {
            if (!constp->num().bitIsX(b)) continue;
            mask[static_cast<size_t>(width - 1 - b)] = '0';
        }
    }
    const VType vec = vectorType(flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED, width);
    AstNodeExpr* const maskp = makeBitsConst(flp, vec.dtp, mask);
    lp = resizeExpr(lp, vec, flp);
    rp = resizeExpr(rp, vec, flp);
    AstNodeExpr* const leftp = new AstAnd{flp, lp, maskp->cloneTree(false)};
    leftp->dtypep(vec.dtp);
    AstNodeExpr* const rightp = new AstAnd{flp, rp, maskp};
    rightp->dtypep(vec.dtp);
    AstNodeExpr* const eqp = new AstEq{flp, leftp, rightp};
    eqp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    return eqp;
}

AstNodeExpr* Lowering::lowerIntrinsicResize(FileLine* flp, const std::string& fn,
                                            const std::vector<ExprP>& argsp) {
    AstNodeExpr* valuep = lowerExpr(*argsp[0], nullptr);
    if (!valuep) return nullptr;
    int64_t width = 0;
    if (!staticIntFold(argsp[1], width)) {
        // numeric_std also declares resize with a second operand of the result's own
        // vector type, `resize(x, size_res)`, which takes that operand's length
        // (IEEE 1076-2008 16.8.5)
        VType sizeRes;
        if (fn != "resize" || !typeOfDesignator(*argsp[1], sizeRes) || !sizeRes.isVector()) {
            unsupportedError(flp, "non-static width in '" + fn + "'");
            valuep->deleteTree();
            return nullptr;
        }
        width = sizeRes.width;
    }
    // A static result width is static whatever its size; MAX_TYPE_WIDTH is the largest
    // vector the model holds
    if (width <= 0 || width > MAX_TYPE_WIDTH) {
        unsupportedError(flp, "non-static width in '" + fn + "'");
        valuep->deleteTree();
        return nullptr;
    }
    const VType valueType = typeOfDType(valuep->dtypep());
    VBasicDTypeKwd kwd = valueType.kwd;
    VSigning signing = valueType.signing;
    if (fn != "resize") {
        kwd = VBasicDTypeKwd::LOGIC;
        if (fn == "conv_std_logic_vector" || fn == "ext" || fn == "sxt") {
            signing = VSigning::NOSIGN;
        } else {
            signing = fn == "conv_signed" ? VSigning::SIGNED : VSigning::UNSIGNED;
        }
    }
    const VType target = vectorType(flp, kwd, signing, static_cast<int>(width));
    if (fn == "sxt" && width > valueType.width) {
        // std_logic_arith's sxt replicates the sign bit of a std_logic_vector, which has no
        // signedness of its own for resizeExpr to go by
        AstExtendS* const extendedp = new AstExtendS{flp, valuep, static_cast<int>(width)};
        extendedp->dtypep(target.dtp);
        return extendedp;
    }
    if (fn == "resize" && signing == VSigning::SIGNED && width < valueType.width) {
        return signedNarrow(flp, valuep, target);
    }
    return resizeExpr(valuep, target, flp);
}

AstNodeExpr* Lowering::lowerIntrinsicMinMax(FileLine* flp, const std::string& fn,
                                            const std::vector<ExprP>& argsp) {
    if (argsp.size() != 2) {
        unsupportedError(flp, "function '" + fn + "' without two arguments");
        return nullptr;
    }
    // With one vector and one integer, the integer takes the vector's type. Both
    // functions are symmetric, so the vector is lowered first
    VType type0;
    VType type1;
    const bool int0 = actualType(*argsp[0], type0) && type0.isInt();
    const bool int1 = actualType(*argsp[1], type1) && type1.isInt();
    const bool swap = int0 && !int1;
    AstNodeExpr* const lhsp = lowerExpr(*argsp[swap], nullptr);
    if (!lhsp) return nullptr;
    const VType lhsType = typeOfDType(lhsp->dtypep());
    AstNodeExpr* rhsp = lowerExpr(*argsp[!swap], &lhsType);
    if (!rhsp) {
        lhsp->deleteTree();
        return nullptr;
    }
    if (lhsType.isVector() && (int0 || int1)) rhsp = resizeExpr(rhsp, lhsType, flp);
    AstNodeDType* const dtp = lhsp->dtypep();
    const bool sign = dtp->isSigned();
    AstNodeExpr* cmpp = nullptr;
    if (fn == "minimum") {
        cmpp = sign ? static_cast<AstNodeExpr*>(new AstLtS{flp, lhsp, rhsp})
                    : static_cast<AstNodeExpr*>(new AstLt{flp, lhsp, rhsp});
    } else {
        cmpp = sign ? static_cast<AstNodeExpr*>(new AstGtS{flp, lhsp, rhsp})
                    : static_cast<AstNodeExpr*>(new AstGt{flp, lhsp, rhsp});
    }
    cmpp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    AstCond* const resultp
        = new AstCond{flp, cmpp, lhsp->cloneTree(false), rhsp->cloneTree(false)};
    resultp->dtypep(dtp);
    return resultp;
}

//! find_leftmost and find_rightmost (IEEE 1076-2008 numeric_std): the index of the first
//! element equal to the second argument, scanning from the named end, or -1 if none is
AstNodeExpr* Lowering::lowerIntrinsicFind(FileLine* flp, const std::string& fn,
                                          const std::vector<ExprP>& argsp) {
    if (argsp.size() != 2) {
        unsupportedError(flp, "function '" + fn + "' without two arguments");
        return nullptr;
    }
    AstNodeExpr* const valuep = lowerExpr(*argsp[0], nullptr);
    if (!valuep) return nullptr;
    const VType type = typeOfLowered(*argsp[0], valuep);
    AstNodeExpr* const matchp = lowerExpr(*argsp[1], nullptr);
    if (!matchp) {
        valuep->deleteTree();
        return nullptr;
    }
    if (!type.isVector() || type.elemWidth != 1) {
        unsupportedError(flp, "function '" + fn + "' of an operand that is not a bit vector");
        valuep->deleteTree();
        matchp->deleteTree();
        return nullptr;
    }
    // The element at bit offset k has index right + k, or right - k for an ascending range.
    // The chain is built from the lowest-priority element out.
    const bool leftmost = fn == "find_leftmost";
    AstNodeExpr* resultp = makeIntConst(flp, -1);
    for (int step = 0; step < type.width; ++step) {
        const int offset = leftmost ? step : type.width - 1 - step;
        AstSel* const selp = new AstSel{flp, valuep->cloneTree(false), offset, 1};
        selp->dtypep(findBasic(flp, type.kwd));
        AstEq* const eqp = new AstEq{flp, selp, matchp->cloneTree(false)};
        eqp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        const int index = type.ascending ? type.right - offset : type.right + offset;
        AstCond* const condp = new AstCond{flp, eqp, makeIntConst(flp, index), resultp};
        condp->dtypep(resultp->dtypep());
        resultp = condp;
    }
    valuep->deleteTree();
    matchp->deleteTree();
    return resultp;
}

AstNodeExpr* Lowering::lowerRealConversion(const Expr& expr) {
    FileLine* const flp = expr.flp;
    if (expr.args.size() != 1) {
        unsupportedError(flp, "conversion 'real' with " + std::to_string(expr.args.size())
                                  + " arguments");
        return nullptr;
    }
    AstNodeExpr* const valuep = lowerExpr(*expr.args[0], nullptr);
    if (!valuep) return nullptr;
    const VType valueType = typeOfDType(valuep->dtypep());
    if (valueType.kind == VType::REAL) return valuep;
    if (!valueType.isInt()) {
        unsupportedError(flp, "conversion 'real' of a non-integer value");
        valuep->deleteTree();
        return nullptr;
    }
    AstNodeExpr* const realp = new AstIToRD{flp, valuep};
    realp->dtypep(findBasic(flp, VBasicDTypeKwd::DOUBLE));
    return realp;
}

//! A call of an ieee.math_real function on doubles. Most map to one double operation. The
//! rest keep the reference body's comparisons, so its halfway cases and zero come out the same.
AstNodeExpr* Lowering::lowerMathCall(const Expr& expr) {
    FileLine* const flp = expr.flp;
    const std::string& fn = expr.a->text;
    std::vector<AstNodeExpr*> ops;
    const auto discardOperands = [&ops]() {
        for (AstNodeExpr* const opp : ops) opp->deleteTree();
        ops.clear();
    };
    for (const ExprP& argp : expr.args) {
        AstNodeExpr* const opp = lowerExpr(*argp, nullptr);
        if (!opp) {
            discardOperands();
            return nullptr;
        }
        ops.push_back(opp);
    }
    const bool binary
        = ops.size() == 2 && (fn == "arctan" || fn == "log" || fn == "realmax" || fn == "realmin");
    const bool unary = ops.size() == 1 && fn != "realmax" && fn != "realmin";
    if (!binary && !unary) {
        unsupportedError(flp, "math_real '" + fn + "' with " + std::to_string(ops.size())
                                  + " arguments");
        discardOperands();
        return nullptr;
    }
    for (AstNodeExpr* const opp : ops) {
        if (typeOfDType(opp->dtypep()).kind != VType::REAL) {
            unsupportedError(flp, "math_real '" + fn + "' of a non-real argument");
            discardOperands();
            return nullptr;
        }
    }
    AstNodeDType* const realDtp = findBasic(flp, VBasicDTypeKwd::DOUBLE);
    AstNodeDType* const bitDtp = findBasic(flp, VBasicDTypeKwd::LOGIC);
    const auto asReal = [realDtp](AstNodeExpr* const nodep) {
        nodep->dtypep(realDtp);
        return nodep;
    };
    const auto asBit = [bitDtp](AstNodeExpr* const nodep) {
        nodep->dtypep(bitDtp);
        return nodep;
    };
    const auto realConst = [flp, realDtp](double value) {
        AstConst* const constp = new AstConst{flp, AstConst::RealDouble{}, value};
        constp->dtypep(realDtp);
        return constp;
    };
    if (binary) {
        AstNodeExpr* const lhsp = ops[0];
        AstNodeExpr* const rhsp = ops[1];
        if (fn == "arctan") return new AstAtan2D{flp, lhsp, rhsp};
        if (fn == "log") {
            return asReal(new AstDivD{flp, new AstLogD{flp, lhsp}, new AstLogD{flp, rhsp}});
        }
        // The body returns the first operand when it wins the comparison, else the second
        AstNodeExpr* const cmpp
            = fn == "realmax"
                  ? asBit(new AstGteD{flp, lhsp->cloneTree(false), rhsp->cloneTree(false)})
                  : asBit(new AstLteD{flp, lhsp->cloneTree(false), rhsp->cloneTree(false)});
        return asReal(new AstCond{flp, cmpp, lhsp, rhsp});
    }
    AstNodeExpr* const xp = ops[0];
    if (fn == "sqrt") return new AstSqrtD{flp, xp};
    if (fn == "exp") return new AstExpD{flp, xp};
    if (fn == "log") return new AstLogD{flp, xp};
    if (fn == "log10") return new AstLog10D{flp, xp};
    if (fn == "log2") {
        // The body is MATH_LOG2_OF_E * LOG(X)
        return asReal(new AstMulD{flp, realConst(1.4426950408889634074), new AstLogD{flp, xp}});
    }
    if (fn == "sin") return new AstSinD{flp, xp};
    if (fn == "cos") return new AstCosD{flp, xp};
    if (fn == "tan") return new AstTanD{flp, xp};
    if (fn == "arcsin") return new AstAsinD{flp, xp};
    if (fn == "arccos") return new AstAcosD{flp, xp};
    if (fn == "arctan") return new AstAtanD{flp, xp};
    if (fn == "sinh") return new AstSinhD{flp, xp};
    if (fn == "cosh") return new AstCoshD{flp, xp};
    if (fn == "tanh") return new AstTanhD{flp, xp};
    if (fn == "arcsinh") return new AstAsinhD{flp, xp};
    if (fn == "arccosh") return new AstAcoshD{flp, xp};
    if (fn == "arctanh") return new AstAtanhD{flp, xp};
    if (fn == "ceil") return new AstCeilD{flp, xp};
    if (fn == "floor") return new AstFloorD{flp, xp};
    // The body's sign, trunc and round: each compares the operand with zero, the operand
    // being cloned for every use
    const auto isPositive
        = [&]() { return asBit(new AstGtD{flp, xp->cloneTree(false), realConst(0.0)}); };
    const auto isNegative
        = [&]() { return asBit(new AstLtD{flp, xp->cloneTree(false), realConst(0.0)}); };
    AstNodeExpr* resultp = nullptr;
    if (fn == "sign") {
        resultp = asReal(
            new AstCond{flp, isPositive(), realConst(1.0),
                        asReal(new AstCond{flp, isNegative(), realConst(-1.0), realConst(0.0)})});
    } else if (fn == "trunc") {
        resultp = asReal(new AstCond{
            flp, isPositive(), new AstFloorD{flp, xp->cloneTree(false)},
            asReal(new AstCond{flp, isNegative(), new AstCeilD{flp, xp->cloneTree(false)},
                               realConst(0.0)})});
    } else {
        // round: halfway cases away from zero, as floor(x + 0.5) above zero
        resultp = asReal(new AstCond{
            flp, isPositive(),
            new AstFloorD{flp, asReal(new AstAddD{flp, xp->cloneTree(false), realConst(0.5)})},
            asReal(new AstCond{
                flp, isNegative(),
                new AstCeilD{flp, asReal(new AstSubD{flp, xp->cloneTree(false), realConst(0.5)})},
                realConst(0.0)})});
    }
    xp->deleteTree();
    return resultp;
}

AstNodeExpr* Lowering::lowerConversion(const Expr& expr, const VType* contextp) {
    FileLine* const flp = expr.flp;
    const std::string& name = expr.a->text;
    if (expr.args.size() == 2) {
        if (name == "to_unsigned" || name == "to_signed") {
            int64_t width = 0;
            const bool staticWidth
                = staticIntFold(expr.args[1], width) && width > 0 && width <= MAX_TYPE_WIDTH;
            // A width only the consumer knows takes that width: to_unsigned pads with
            // zeros, and the elements beyond the run-time width are never selected
            if (!staticWidth && name == "to_unsigned" && contextp && contextp->isVector()
                && contextp->width > 0) {
                AstNodeExpr* const operandp = lowerIntExpr(*expr.args[0]);
                if (!operandp) return nullptr;
                if (!typeOfDType(operandp->dtypep()).isInt()) {
                    unsupportedError(flp, "to_unsigned of a non-integer value");
                    operandp->deleteTree();
                    return nullptr;
                }
                return resizeExpr(operandp, *contextp, flp);
            }
            AstNodeExpr* valuep = lowerIntExpr(*expr.args[0]);
            if (!valuep) return nullptr;
            const VType valueType = typeOfDType(valuep->dtypep());
            if (!staticWidth) {
                unsupportedError(flp, "non-static or invalid conversion width");
                valuep->deleteTree();
                return nullptr;
            }
            if (!valueType.isInt()) {
                unsupportedError(flp, name + " of a non-integer value");
                valuep->deleteTree();
                return nullptr;
            }
            const VType target
                = vectorType(flp, VBasicDTypeKwd::LOGIC,
                             name == "to_signed" ? VSigning::SIGNED : VSigning::UNSIGNED,
                             static_cast<int>(width));
            return resizeExpr(valuep, target, flp);
        }
        unsupportedError(flp, "conversion '" + name + "' with two arguments");
        return nullptr;
    }
    if (expr.args.size() != 1) {
        unsupportedError(flp, "conversion '" + name + "' with " + std::to_string(expr.args.size())
                                  + " arguments");
        return nullptr;
    }
    // numeric_std returns 0 for a null argument (IEEE 1076.3 TO_INTEGER), and the model has
    // no zero-width value to pass on, so a null slice converted to integer folds to 0 here
    if (name == "to_integer" && isNullSliceArg(*expr.args[0])) return makeIntConst(flp, 0);
    // A constant operand folds first: a real expression inside it never reaches the
    // model, which has no real type, and the conversion of a constant is a constant.
    // A vector-valued designator must not fold to an integer, or the conversion would
    // see a non-vector value.
    int64_t folded = 0;
    VType operandType;
    const bool vectorOperand
        = typeOfDesignator(*expr.args[0], operandType) && operandType.isVector();
    // A nested conversion takes this conversion's context for its run-time width. A
    // function call does not, even one whose return type is unconstrained: the type of a
    // conversion's operand is determined as a complete context, independent of the target
    // type, so the target may not choose which overload the call denotes (IEEE 1076-2008
    // 9.3.6, 12.5)
    const bool operandNeedsContext = expr.args[0]->kind == Expr::INDEX && expr.args[0]->a
                                     && isConversion(expr.args[0]->a->text);
    AstNodeExpr* valuep = (!vectorOperand && evalInt(*expr.args[0], folded))
                              ? makeIntConst(flp, folded)
                              : lowerExpr(*expr.args[0], operandNeedsContext ? contextp : nullptr);
    if (!valuep) return nullptr;
    UASSERT_OBJ(valuep->dtypep(), valuep, "VHDL conversion operand has no data type");
    const VType valueType = typeOfDType(valuep->dtypep());
    // A type conversion needs closely related types. A conversion mark is not a
    // subprogram, so `formalType` resolving it is what distinguishes the two.
    {
        TypeSpec targetSpec;
        targetSpec.flp = flp;
        targetSpec.mark = name;
        VType targetType;
        VType sourceType = valueType;
        VType actual;
        if (actualType(*expr.args[0], actual) && !actual.typeName.empty()) sourceType = actual;
        if (formalType(targetSpec, targetType) && !conversionRelated(targetType, sourceType)) {
            flp->v3error("VHDL: type conversion '" + name + "' from an unrelated type.");
            valuep->deleteTree();
            return nullptr;
        }
    }
    if (name == "to_integer") {
        // numeric_std declares to_integer only for unsigned and signed (IEEE 1076-2008
        // 16.8.5); numeric_std_unsigned also declares it for a std_logic_vector, which
        // it reads as an unsigned number (IEEE 1076.3)
        const bool unsignedLogic = isUnsignedLogicVector(valueType);
        if (!unsignedLogic
            && (!valueType.isVector()
                || (valueType.signing != VSigning::UNSIGNED
                    && valueType.signing != VSigning::SIGNED))) {
            flp->v3error("VHDL: to_integer operand is not unsigned or signed.");
            valuep->deleteTree();
            return nullptr;
        }
        return resizeExpr(valuep, intType(flp), flp);
    }
    if (name == "integer" || name == "natural" || name == "positive") {
        if (valueType.isInt()) return valuep;
        // A real rounds to the nearest integer (IEEE 1076-2008 9.3.6); a halfway case may go
        // either way there, and this rounds it away from zero
        if (valueType.kind == VType::REAL) {
            AstNodeExpr* const roundp = new AstRToIRoundS{flp, valuep};
            roundp->dtypep(intType(flp).dtp);
            return roundp;
        }
        if (!valueType.isVector() || valueType.width > 32) {
            unsupportedError(flp, name + " of this operand");
            valuep->deleteTree();
            return nullptr;
        }
        return resizeExpr(valuep, intType(flp), flp);
    }
    if (!valueType.isVector()) {
        // A conversion of a value whose width only the consumer knows, e.g. one that
        // holds a run-time-width to_unsigned: the packed form is the same
        if (contextp && contextp->isVector() && contextp->width > 0 && valueType.isInt()) {
            return resizeExpr(valuep, *contextp, flp);
        }
        unsupportedError(flp, "conversion of a non-vector value");
        valuep->deleteTree();
        return nullptr;
    }
    VBasicDTypeKwd kwd = valueType.kwd;
    VSigning signing = VSigning::NOSIGN;
    if (name == "signed" || name == "u_signed") {
        signing = VSigning::SIGNED;
    } else if (name == "unsigned" || name == "u_unsigned") {
        signing = VSigning::UNSIGNED;
    } else if (name == "bit_vector") {
        kwd = VBasicDTypeKwd::BIT;
    }
    const VType target = vectorType(flp, kwd, signing, valueType.width);
    // A change of signedness is marked, since a dtype alone is lost when the width pass
    // gives a variable reference back its own
    return resizeExpr(valuep, target, flp);
}

AstNodeExpr* Lowering::lowerDesignator(const Expr& expr, bool write) {
    FileLine* const flp = expr.flp;
    if (expr.kind == Expr::EXTERNAL) return lowerExternalName(expr);
    if (expr.kind == Expr::NAME) {
        if (activeEnv().count(expr.text)) return inlineBinding(flp, expr.text, write);
        const auto constIt = m_consts.find(expr.text);
        if (constIt != m_consts.end()) {
            if (write) {
                flp->v3error("VHDL: cannot assign to constant '" + expr.spelling + "'.");
                return nullptr;
            }
            return makeNamedConst(flp, expr.text, constIt->second);
        }
        const auto preIt = m_preConsts.find(expr.text);
        if (preIt != m_preConsts.end()) {
            if (write) {
                flp->v3error("VHDL: cannot assign to constant '" + expr.spelling + "'.");
                return nullptr;
            }
            return makeIntConst(flp, preIt->second);
        }
        if (m_ambiguousLiterals.count(expr.text)) {
            flp->v3error("VHDL: enumeration literal '" + expr.spelling + "' is ambiguous.");
            return nullptr;
        }
        if (rejectAmbiguous(flp, expr.text, expr.spelling)) return nullptr;
        const auto valueIt = m_constValues.find(expr.text);
        if (valueIt != m_constValues.end() || m_enumConsts.count(expr.text)) {
            if (write) {
                flp->v3error("VHDL: cannot assign to constant '" + expr.spelling + "'.");
                return nullptr;
            }
            AstConst* const constp = valueIt != m_constValues.end()
                                         ? valueIt->second
                                         : m_enumConsts.find(expr.text)->second;
            return constp->cloneTree(false);
        }
        const auto it = m_scope.find(expr.text);
        if (it == m_scope.end()) {
            if (AstNodeExpr* const aliasp = lowerAlias(expr, write)) return aliasp;
            return unknownName(expr);
        }
        AstVar* const varp = it->second.varp;
        if (write && it->second.constant) {
            flp->v3error("VHDL: cannot assign to constant '" + expr.spelling + "'.");
            return nullptr;
        }
        if (write && varp->isInput()) {
            flp->v3error("VHDL: cannot assign to input port '" + expr.spelling + "'.");
            return nullptr;
        }
        return new AstVarRef{flp, varp, write ? VAccess::WRITE : VAccess::READ};
    }
    if (expr.kind == Expr::INDEX || expr.kind == Expr::SLICE) {
        const Expr& prefix = indexedPrefix(expr);
        if (prefix.kind != Expr::NAME && prefix.kind != Expr::INDEX && prefix.kind != Expr::SLICE
            && prefix.kind != Expr::SELECTED && prefix.kind != Expr::CALL) {
            unsupportedError(flp, "selection of a non-name expression");
            return nullptr;
        }
        // A slice of a function result is an expression, not a variable designator
        const bool expressionPrefix
            = isCallPrefix(prefix)
              || (prefix.kind == Expr::INDEX && prefix.a && prefix.a->kind == Expr::NAME
                  && (m_subprograms.count(prefix.a->text) || isIntrinsic(prefix.a->text)
                      || isConversion(prefix.a->text) || m_types.count(prefix.a->text)));
        AstNodeExpr* const basep
            = expressionPrefix ? lowerExpr(prefix, nullptr) : lowerDesignator(prefix, write);
        if (!basep) return nullptr;
        // Prefer the declared type: it keeps the element width of an array type
        VType baseType;
        const ExprP noFormalsp = indexOfNoFormalCall(prefix);
        if (!typeOfDesignator(noFormalsp ? *noFormalsp : prefix, baseType)) {
            // An array a function returns is typed by its declared return type, which the
            // returned value's own data type does not carry: `f(x)(0)` selects an
            // element, not a bit. A call with arguments reaches here as an index whose
            // prefix is the name
            const bool callPrefix
                = prefix.kind == Expr::CALL
                  || (prefix.kind == Expr::INDEX && prefix.a && prefix.a->kind == Expr::NAME
                      && m_subprograms.count(prefix.a->text));
            const SubprogramDecl* const subp
                = callPrefix && !noFormalsp ? resolveCall(prefix, true, nullptr) : nullptr;
            const auto typeIt = subp ? m_types.find(subp->returnType.mark) : m_types.end();
            const auto exprIt = m_exprTypes.find(&prefix);
            const auto shapeIt = m_arrayDtypes.find(basep->dtypep());
            const VType* const callTypep
                = exprIt != m_exprTypes.end() && exprIt->second.nodep == basep
                      ? &exprIt->second.type
                      : nullptr;
            if (callTypep && callTypep->kind == VType::ARRAY) {
                baseType = *callTypep;
            } else if (shapeIt != m_arrayDtypes.end() && shapeIt->second.width == basep->width()
                       && shapeIt->second.isVector()) {
                baseType = shapeIt->second;  // The shape the body returned
            } else if (subp && typeIt != m_types.end() && typeIt->second.kind == VType::ARRAY
                       && !subp->returnType.hasRange && subp->returnType.constraintMark.empty()) {
                baseType = typeIt->second;  // The element width survives only in the type
            } else if (subp && subp->returnType.mark == "string") {
                baseType = stringType(flp, basep->width() / 8);
            } else {
                baseType = callTypep ? *callTypep : typeOfDType(basep->dtypep());
            }
        }
        return lowerSel(expr, basep, baseType);
    }
    if (expr.kind == Expr::SELECTED) {
        std::string pkgName;
        if (expr.a && packageNameOf(*expr.a, pkgName)) {
            const PackageInfo& info = m_packagesp->packages.at(pkgName);
            const auto sigIt = info.signals.find(expr.text);
            if (sigIt != info.signals.end()) {
                const VAccess access = write ? VAccess::WRITE : VAccess::READ;
                return new AstVarRef{flp, sigIt->second.varp, access};
            }
            if (!write) return lowerPackageMember(expr, pkgName);
        }
        VType prefixType;
        if (!expr.a || !typeOfPrefix(*expr.a, prefixType) || prefixType.kind != VType::RECORD) {
            unsupportedError(flp, "record element as an assignment target");
            return nullptr;
        }
        const int position = prefixType.indexOf(expr.text);
        if (position < 0) {
            flp->v3error("VHDL: record has no element '" + expr.spelling + "'.");
            return nullptr;
        }
        const VField& field = prefixType.fields[static_cast<std::size_t>(position)];
        AstNodeExpr* const basep = isCallPrefix(*expr.a) ? lowerExpr(*expr.a, nullptr)
                                                         : lowerDesignator(*expr.a, write);
        if (!basep) return nullptr;
        AstSel* const selp = new AstSel{flp, basep, field.offset, field.width};
        selp->dtypep(field.type->dtp);
        return selp;
    }
    unsupportedError(flp, "expression as an assignment target");
    return nullptr;
}
bool Lowering::sliceBound(const ExprP& exprp, const std::string& prefix, const VType& baseType,
                          int64_t& out) {
    // A variable that was assigned a static value earlier counts as one here, as does the
    // loop constant it was computed from
    const ExprP boundp = substVars(*exprp);
    // A bound can name a constant whose value only a folded call provides, e.g. a slice of
    // a fixed number of address bits next to a base address
    if (evalIndex(*boundp, out) || staticIntFold(boundp, out)) return true;
    if (boundp->kind == Expr::PAREN && boundp->a) {
        return sliceBound(boundp->a, prefix, baseType, out);
    }
    if (boundp->kind == Expr::ATTR && boundp->a && boundp->a->spelling == prefix) {
        if (boundp->text == "left") {
            out = baseType.left;
            return true;
        }
        if (boundp->text == "right") {
            out = baseType.right;
            return true;
        }
        if (boundp->text == "length") {
            out = std::abs(baseType.left - baseType.right) + 1;
            return true;
        }
        return false;
    }
    if (boundp->kind == Expr::BINARY && (boundp->text == "+" || boundp->text == "-") && boundp->a
        && boundp->b) {
        int64_t lhs = 0;
        int64_t rhs = 0;
        if (!sliceBound(boundp->a, prefix, baseType, lhs)) return false;
        if (!staticIntFold(boundp->b, rhs)) return false;
        out = boundp->text == "+" ? lhs + rhs : lhs - rhs;
        return true;
    }
    return false;
}

//! A slice by the bounds of `prefix'range`, whose prefix names the bounds' type
AstNodeExpr* Lowering::lowerRangeAttrSlice(FileLine* flp, const Expr& rangeExpr,
                                           AstNodeExpr* basep, const VType& baseType) {
    if (!rangeExpr.a || rangeExpr.a->kind != Expr::NAME) {
        unsupportedError(flp, "'range of a non-name prefix");
        basep->deleteTree();
        return nullptr;
    }
    // The bounds come from the prefix name's type, not from the sliced array
    const VType* const prefixTypep = typeOfName(*rangeExpr.a);
    if (!prefixTypep) {
        flp->v3error("VHDL: unknown name '" + rangeExpr.a->spelling + "' in 'range.");
        basep->deleteTree();
        return nullptr;
    }
    // The attribute's own index selects which of the prefix's ranges is meant
    const VType* const levelp = indexRangeLevel(rangeExpr, *prefixTypep);
    if (!levelp) {
        unsupportedError(flp, "index of attribute 'range'");
        basep->deleteTree();
        return nullptr;
    }
    int hi = levelp->ascending ? levelp->right : levelp->left;
    int lo = levelp->ascending ? levelp->left : levelp->right;
    if (hi < lo) std::swap(hi, lo);
    return sliceOf(flp, basep, baseType, baseType.elemWidth, hi, lo, levelp->ascending);
}

//! Index one array level per argument of `m(i, j)`; a nested `m(i)(j)` arrives here as
//! separate single-argument indexes
AstNodeExpr* Lowering::lowerIndexChain(const Expr& expr, AstNodeExpr* basep,
                                       const VType& baseType) {
    FileLine* const flp = expr.flp;
    // A multi-dimensional index `m(i, j)` descends one array level per argument; a
    // nested `m(i)(j)` yields one single-argument INDEX per level and shares this path
    AstNodeExpr* curp = basep;
    VType levelType = baseType;
    for (size_t ai = 0; ai < expr.args.size(); ++ai) {
        if (!levelType.isVector()) {
            unsupportedError(flp, "index into a non-array value");
            curp->deleteTree();
            return nullptr;
        }
        // A second comma index would descend into a flat vector element. An array of
        // vectors is one-dimensional, so `v(i, j)` has too many indices; the valid form
        // is the chained `v(i)(j)`, which reaches here as separate single-index steps
        if (ai > 0 && levelType.kind == VType::VECTOR) {
            flp->v3error("VHDL: too many indices for an array of vectors (IEEE 1076-2008 8.4).");
            curp->deleteTree();
            return nullptr;
        }
        VType levelElem;
        if (levelType.kind == VType::ARRAY && levelType.elemp) {
            levelElem = *levelType.elemp;
        } else {
            levelElem.kind = levelType.kwd == VBasicDTypeKwd::BIT ? VType::BIT : VType::LOGIC;
            levelElem.dtp = findBasic(flp, levelType.kwd);
        }
        const int levelWidth = levelType.elemWidth;
        int64_t relative = 0;
        if (originOf(levelType.right) >= 0 && evalIndex(*expr.args[ai], relative)
            && originOf(relative) == originOf(levelType.right)) {
            const int offset = levelType.indexOffset(static_cast<int>(relative));
            AstSel* const selp = new AstSel{flp, curp, offset * levelWidth, levelWidth};
            curp = packedElementValue(flp, selp, levelElem);
            levelType = levelElem;
            continue;
        }
        AstNodeExpr* indexp = lowerIntExpr(*expr.args[ai]);
        if (!indexp) {
            curp->deleteTree();
            return nullptr;
        }
        // An enumeration value as an index is its position (IEEE 1076-2008 8.4), which
        // is also its encoding
        VType indexEnum;
        if (!typeOfDType(indexp->dtypep()).isInt()) {
            if (enumTypeOfDType(indexp->dtypep(), indexEnum)) {
                indexp = new AstExtend{flp, indexp, 32};
                indexp->dtypep(findBasic(flp, VBasicDTypeKwd::INT));
            } else {
                // A formal an inlined body bound to an enumeration literal has no enum type
                int64_t position = 0;
                if (!evalInt(*expr.args[ai], position)) {
                    unsupportedError(flp, "non-integer index");
                    indexp->deleteTree();
                    curp->deleteTree();
                    return nullptr;
                }
                indexp->deleteTree();
                indexp = makeIntConst(flp, position);
            }
        }
        AstSel* const selp
            = new AstSel{flp, curp, elementOffset(flp, indexp, levelType), levelWidth};
        curp = packedElementValue(flp, selp, levelElem);
        levelType = levelElem;
    }
    return curp;
}

//! A slice with a run-time position and a static width, in the base's direction
AstNodeExpr* Lowering::lowerDynamicSlice(const Expr& expr, AstNodeExpr* basep,
                                         const VType& baseType) {
    FileLine* const flp = expr.flp;
    // A dynamic slice position keeps the width static and runs in the base's
    // direction, so the selected elements need no reordering
    const bool ascendingSlice = expr.text != "downto";
    if (ascendingSlice != baseType.ascending) {
        unsupportedError(flp, "slice against the array direction with non-static bounds");
        basep->deleteTree();
        return nullptr;
    }
    VType sliceType;
    if (!dynamicSliceType(expr, baseType, sliceType)) {
        unsupportedError(flp, "non-static slice width");
        basep->deleteTree();
        return nullptr;
    }
    AstNodeExpr* const rightp = lowerIntExpr(*expr.c);
    if (!rightp) {
        basep->deleteTree();
        return nullptr;
    }
    // The right operand is the selection's least significant element
    AstSel* const selp
        = new AstSel{flp, basep, elementOffset(flp, rightp, baseType), sliceType.width};
    selp->dtypep(sliceType.dtp);
    m_exprTypes[&expr] = LoweredType{selp, sliceType};
    return selp;
}

//! Bit offset of the element at a run-time index, from the least significant element
AstNodeExpr* Lowering::elementOffset(FileLine* flp, AstNodeExpr* indexp, const VType& arrayType) {
    AstNodeDType* const intDtp = findBasic(flp, VBasicDTypeKwd::INT);
    AstNodeExpr* offsetp = indexp;
    // The right bound is the least significant element in either direction
    if (arrayType.ascending) {
        offsetp = new AstSub{flp, makeIndex(flp, arrayType.right), indexp};
    } else if (arrayType.right != 0) {
        offsetp = new AstSub{flp, indexp, makeIndex(flp, arrayType.right)};
    }
    offsetp->dtypep(intDtp);
    if (arrayType.elemWidth != 1) {
        offsetp = new AstMul{flp, offsetp, makeIntConst(flp, arrayType.elemWidth)};
        offsetp->dtypep(intDtp);
    }
    return offsetp;
}

//! Type of a slice whose bounds are only known at run time. Its length is static, and its
//! bounds count from zero in the direction of the array.
bool Lowering::dynamicSliceType(const Expr& slice, const VType& baseType, VType& out) const {
    int64_t count = 0;
    if (!slice.b || !slice.c || !baseType.isVector()
        || !sliceWidth(*slice.b, *slice.c, slice.text != "downto", count)) {
        return false;
    }
    const int last = static_cast<int>(count) - 1;
    out = baseType;
    out.runtimeBounds = true;
    out.left = baseType.ascending ? 0 : last;
    out.right = baseType.ascending ? last : 0;
    out.width = out.elemWidth * static_cast<int>(count);
    out.dtp = findVectorWidth(slice.flp, out.kwd, out.signing, out.width);
    return true;
}

//! The prefix that an index or slice of `expr` selects from. The elements of a slice keep
//! their indices, so a slice whose bounds are only known at run time is looked through.
const Expr& Lowering::indexedPrefix(const Expr& expr) const {
    const Expr* prefixp = expr.a.get();
    int64_t bound = 0;
    int64_t bound2 = 0;
    while (prefixp->kind == Expr::SLICE && prefixp->c
           && !staticIndexes(prefixp->b, prefixp->c, bound, bound2)) {
        prefixp = prefixp->a.get();
    }
    return *prefixp;
}

//! Whether the declarations fix the direction of an object, rather than an actual or the
//! value of a constant. A slice for another direction may then be in a branch that does not
//! run, but is lowered.
bool Lowering::hasOwnDirection(const Expr& object) const {
    if (m_actualDirection || !m_inlineFrames.empty()) return false;
    const Expr* namep = &object;
    while (namep->kind == Expr::INDEX || namep->kind == Expr::SLICE
           || namep->kind == Expr::SELECTED) {
        namep = namep->a.get();
    }
    const auto it = m_scope.find(namep->text);
    return namep->kind == Expr::NAME && it != m_scope.end() && !it->second.constant;
}

AstNodeExpr* Lowering::lowerSel(const Expr& expr, AstNodeExpr* basep, const VType& baseType) {
    FileLine* const flp = expr.flp;
    if (!baseType.isVector()) {
        unsupportedError(flp, "index or slice of a non-array value");
        basep->deleteTree();
        return nullptr;
    }
    const int elemWidth = baseType.elemWidth;
    if (elemWidth <= 0) {
        // An array of unconstrained elements has no element width to select
        unsupportedError(flp, "index of an array with an unconstrained element");
        basep->deleteTree();
        return nullptr;
    }
    if (baseType.runtimeBounds) {
        // Longer than takeOrigin supports
        unsupportedError(flp, "element or slice of a value whose bounds are not static");
        basep->deleteTree();
        return nullptr;
    }
    // Only `prefix'range` is a slice by the prefix's own bounds. Any other attribute used
    // as an index (`v(x'high)`) or slice bound (`v(x'high downto 0)`) lowers as an expression
    const auto rangeAttr = [](const ExprP& e) -> const Expr* {
        return e && e->kind == Expr::ATTR && e->text == "range" ? e.get() : nullptr;
    };
    const Expr* rangep = expr.kind == Expr::INDEX && expr.args.size() == 1
                             ? rangeAttr(expr.args[0])
                             : rangeAttr(expr.b);
    if (rangep) return lowerRangeAttrSlice(flp, *rangep, basep, baseType);
    if (expr.kind == Expr::INDEX) {
        // A single name argument that denotes a declared subtype is a discrete range
        // rather than a value: `v(some_range_t)` selects the elements those bounds denote
        // (IEEE 1076-2008 8.5). An object name is not a discrete range, so `v(i)` still
        // indexes; the subtype's direction decides whether the selected elements come out
        // reversed, which `sliceOf` already handles.
        if (expr.args.size() == 1) {
            if (const VType* const markp = discreteRangeType(*expr.args[0])) {
                if (markp->ascending != baseType.ascending) {
                    flp->v3error("VHDL: slice direction does not match the array "
                                 "(IEEE 1076-2008 8.5).");
                    basep->deleteTree();
                    return nullptr;
                }
                const int hi = std::max(markp->left, markp->right);
                const int lo = std::min(markp->left, markp->right);
                return sliceOf(flp, basep, baseType, elemWidth, hi, lo, markp->ascending);
            }
        }
        return lowerIndexChain(expr, basep, baseType);
    }
    if (baseType.ascending == (expr.text == "downto") && hasOwnDirection(*expr.a)) {
        flp->v3error("VHDL: slice direction does not match the array (IEEE 1076-2008 8.5).");
        basep->deleteTree();
        return nullptr;
    }
    int64_t hi = 0;
    int64_t lo = 0;
    if (staticSliceRange(expr, baseType, hi, lo)) {
        if (hi < lo) {
            flp->v3error("VHDL: empty or reversed slice.");
            basep->deleteTree();
            return nullptr;
        }
        const bool ascending = expr.text != "downto";
        AstNodeExpr* const slicep = sliceOf(flp, basep, baseType, elemWidth, static_cast<int>(hi),
                                            static_cast<int>(lo), ascending);
        if (slicep) {
            // A bound may be static by the value a variable has here, which its name is not
            VType type = baseType;
            type.left = static_cast<int>(ascending ? lo : hi);
            type.right = static_cast<int>(ascending ? hi : lo);
            type.ascending = ascending;
            type.width = slicep->width();
            type.dtp = slicep->dtypep();
            m_exprTypes[&expr] = LoweredType{slicep, type};
        }
        return slicep;
    }
    return lowerDynamicSlice(expr, basep, baseType);
}

//! The element range of a slice with static bounds, as hi and lo in element order. False
//! when a bound is not static
bool Lowering::staticSliceRange(const Expr& expr, const VType& baseType, int64_t& hi,
                                int64_t& lo) {
    // A bound may be an attribute of the sliced prefix itself, e.g. `s(s'left-1 downto 1)`:
    // the prefix's own type fixes it, so it needs no scope lookup of a record element
    const std::string prefix = expr.a ? expr.a->spelling : std::string();
    int64_t leftValue = 0;
    int64_t rightValue = 0;
    if (!sliceBound(expr.b, prefix, baseType, leftValue)
        || !sliceBound(expr.c, prefix, baseType, rightValue)) {
        return false;
    }
    if (originOf(leftValue) != originOf(rightValue)) return false;
    const bool downto = expr.text == "downto";
    hi = downto ? leftValue : rightValue;
    lo = downto ? rightValue : leftValue;
    return true;
}

//! Whether an argument is a slice with a static null range, possibly under the unsigned or
//! signed conversion that numeric_std applies first
bool Lowering::isNullSliceArg(const Expr& arg) {
    const Expr* slicep = &arg;
    if (arg.kind == Expr::INDEX && arg.args.size() == 1 && arg.a && arg.a->kind == Expr::NAME
        && (arg.a->text == "unsigned" || arg.a->text == "signed")) {
        slicep = arg.args[0].get();
    }
    if (slicep->kind != Expr::SLICE || !slicep->a) return false;
    VType baseType;
    if (!typeOfDesignator(*slicep->a, baseType) || !baseType.isVector()) return false;
    int64_t hi = 0;
    int64_t lo = 0;
    return staticSliceRange(*slicep, baseType, hi, lo) && hi < lo;
}

//! Slice assignment with a run-time width: VHDL bounds the result by the source, so every
//! width the arrays allow gets one guarded write with a static width and a run-time offset
AstNodeStmt* Lowering::lowerDynamicSliceAssign(const Stmt& stmt, bool variable) {
    FileLine* const flp = stmt.flp;
    const Expr& slice = *stmt.target;
    const bool ascendingSlice = slice.text != "downto";
    AstNodeExpr* const basep = lowerDesignator(*slice.a, true);
    if (!basep) return nullptr;
    VType baseType;
    if (!typeOfDesignator(*slice.a, baseType)) baseType = typeOfDType(basep->dtypep());
    if (!baseType.isVector() || baseType.elemWidth <= 0) {
        unsupportedError(flp, "slice of a non-array value with a run-time width");
        basep->deleteTree();
        return nullptr;
    }
    if (ascendingSlice != baseType.ascending) {
        unsupportedError(flp, "slice against the array direction with non-static bounds");
        basep->deleteTree();
        return nullptr;
    }
    const int elemWidth = baseType.elemWidth;
    const int maxCount = baseType.length();
    if (maxCount <= 0) {
        basep->deleteTree();
        return nullptr;
    }
    AstNodeExpr* const rightp = lowerIntExpr(*slice.c);
    AstNodeExpr* const leftp = lowerIntExpr(*slice.b);
    if (!rightp || !leftp) {
        basep->deleteTree();
        if (rightp) rightp->deleteTree();
        if (leftp) leftp->deleteTree();
        return nullptr;
    }
    // The value is evaluated once and zero-extended, so every guarded write can take its
    // own part of it (VHDL requires it to be exactly as wide as the slice)
    VType wideType = vectorType(flp, baseType.kwd, baseType.signing, maxCount * elemWidth);
    AstNodeExpr* valuep = lowerExpr(*stmt.value, &baseType);
    if (!valuep) {
        basep->deleteTree();
        rightp->deleteTree();
        leftp->deleteTree();
        return nullptr;
    }
    valuep = resizeExpr(valuep, wideType, flp);
    // The element count, captured once so every guard sees the same value
    VType intT = intType(flp);
    AstNodeExpr* countDiffp
        = new AstSub{flp, ascendingSlice ? rightp->cloneTree(false) : leftp->cloneTree(false),
                     ascendingSlice ? leftp->cloneTree(false) : rightp->cloneTree(false)};
    countDiffp->dtypep(intT.dtp);
    AstNodeExpr* const countp = new AstAdd{flp, countDiffp, makeIntConst(flp, 1)};
    countp->dtypep(intT.dtp);
    AstVar* const countVarp
        = new AstVar{flp, VVarType::VAR, "__Vslice_" + std::to_string(++m_loopSeq), intT.dtp};
    m_modp->addStmtsp(countVarp);
    AstNodeStmt* headp = new AstAssign{flp, new AstVarRef{flp, countVarp, VAccess::WRITE}, countp};
    // The right operand is the selection's least significant element
    AstNodeExpr* const offsetp = elementOffset(flp, rightp, baseType);
    for (int i = 0; i < maxCount; ++i) {
        AstNodeExpr* const condp
            = new AstGt{flp, new AstVarRef{flp, countVarp, VAccess::READ}, makeIntConst(flp, i)};
        condp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        AstNodeExpr* const offsetAddp
            = new AstAdd{flp, offsetp->cloneTree(false), makeIntConst(flp, i * elemWidth)};
        offsetAddp->dtypep(intT.dtp);
        AstSel* const lhsp = new AstSel{flp, basep->cloneTree(false), offsetAddp, elemWidth};
        lhsp->dtypep(findVectorWidth(flp, baseType.kwd, baseType.signing, elemWidth));
        AstSel* const rhsp = new AstSel{flp, valuep->cloneTree(false),
                                        makeIntConst(flp, i * elemWidth), elemWidth};
        rhsp->dtypep(findVectorWidth(flp, baseType.kwd, baseType.signing, elemWidth));
        AstNodeStmt* const assignp
            = variable ? static_cast<AstNodeStmt*>(newVariableAssign(flp, lhsp, rhsp))
                       : static_cast<AstNodeStmt*>(new AstAssignDly{flp, lhsp, rhsp});
        headp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(
            headp, new AstIf{flp, condp, assignp, nullptr});
    }
    basep->deleteTree();
    offsetp->deleteTree();
    leftp->deleteTree();
    valuep->deleteTree();
    return headp;
}

AstNodeExpr* Lowering::lowerCond(const Expr& expr) {
    FileLine* const flp = expr.flp;
    // A condition that is static folds to a constant, so the body of a pure function
    // used as an elaboration-time check is never lowered
    bool condValue = false;
    if (evalCond(expr, condValue)) {
        return makeVectorConst(flp, logicType(flp), condValue ? 1 : 0);
    }
    VType boolT = logicType(flp);
    boolT.typeName = "boolean";
    // The classic `clk'event and clk = '1'` idiom is a clock edge. In the body of a wait
    // process it is no sensitivity, so both terms are tested there
    if (expr.kind == Expr::BINARY && expr.text == "and" && expr.a && expr.b
        && (!m_waitEvents || m_inWaitCond)) {
        for (int side = 0; side < 2; ++side) {
            const Expr& attrExpr = side == 0 ? *expr.a : *expr.b;
            const Expr& levelExpr = side == 0 ? *expr.b : *expr.a;
            if (attrExpr.kind != Expr::ATTR || attrExpr.text != "event" || !attrExpr.a
                || attrExpr.a->kind != Expr::NAME) {
                continue;
            }
            if (levelExpr.kind != Expr::BINARY || (levelExpr.text != "=" && levelExpr.text != "/=")
                || !levelExpr.a || !levelExpr.b || levelExpr.a->kind != Expr::NAME
                || levelExpr.a->text != attrExpr.a->text) {
                continue;
            }
            // The level operand must be statically '0' or '1'
            const VType bitT = logicType(flp);
            AstNodeExpr* const levelConstp = lowerExpr(*levelExpr.b, &bitT);
            if (!levelConstp) continue;
            const AstConst* const constp = VN_CAST(levelConstp, Const);
            char level = 0;
            if (constp && constp->num().width() == 1) {
                if (constp->num().bitIs1(0))
                    level = '1';
                else if (constp->num().bitIs0(0))
                    level = '0';
            }
            const char opChar = levelExpr.text == "=" ? '=' : '/';
            levelConstp->deleteTree();
            if (level == 0 || opChar == 0) continue;
            if (opChar == '/') level = level == '1' ? '0' : '1';  // x /= v with a static v
            AstVar* const varp = lookupVar(*attrExpr.a);
            if (!varp) {
                flp->v3error("VHDL: unknown signal '" + attrExpr.a->spelling + "' in 'event.");
                return nullptr;
            }
            Edge edge;
            edge.varp = varp;
            edge.type = level == '1' ? VEdgeType::ET_POSEDGE : VEdgeType::ET_NEGEDGE;
            m_edges.push_back(edge);
            if (m_initial) return bitConst(flp, '0');
            if (m_edgeAsLevel) return edgeLevel(flp, varp, level == '1');
            if (m_edgeAsPrev) return edgeChanged(flp, varp);
            return bitConst(flp, '1');
        }
    }
    if (expr.kind == Expr::INDEX && expr.a && expr.a->kind == Expr::NAME
        && (expr.a->text == "rising_edge" || expr.a->text == "falling_edge")) {
        return lowerEdgeCall(expr);
    }
    if (containsEdgeCall(expr)) {
        // A compound wait condition may test a level and one clock edge together
        AstNodeExpr* const compoundp = lowerExpr(expr, &boolT);
        if (!compoundp) return nullptr;
        if (compoundp->width() != 1) {
            flp->v3error("VHDL: condition is not a 1-bit value.");
            compoundp->deleteTree();
            return nullptr;
        }
        return compoundp;
    }
    AstNodeExpr* condp = lowerExpr(expr, &boolT);
    if (!condp) return nullptr;
    if (condp->width() != 1) {
        flp->v3error("VHDL: condition is not a 1-bit value.");
        condp->deleteTree();
        return nullptr;
    }
    return condp;
}

//! Type of a designator (name, selected name, index or slice) when it is known
bool Lowering::typeOfDesignator(const Expr& expr, VType& out) const {
    switch (expr.kind) {
    case Expr::NAME: {
        const VType* const typep = typeOfName(expr);
        if (typep) {
            out = *typep;
            return true;
        }
        // An alias has the bounds of its mark, else the type of its designator
        const auto aliasIt = m_aliases.find(expr.text);
        if (aliasIt == m_aliases.end()) return false;
        if (aliasIt->second.hasType) {
            out = aliasIt->second.type;
            return true;
        }
        if (!m_aliasBusy.insert(expr.text).second) return false;
        const Expr& designator = *aliasIt->second.designatorp;
        const AliasScope scope{*this, aliasIt->second};
        const bool ok = typeOfDesignator(designator, out);
        m_aliasBusy.erase(expr.text);
        return ok;
    }
    case Expr::SELECTED: {
        std::string pkgName;
        if (expr.a && packageNameOf(*expr.a, pkgName)) {
            const PackageInfo& info = m_packagesp->packages.at(pkgName);
            const auto constIt = info.constTypes.find(expr.text);
            const auto signalIt = info.signals.find(expr.text);
            if (constIt != info.constTypes.end()) {
                out = constIt->second;
            } else if (signalIt != info.signals.end()) {
                out = signalIt->second.type;
            } else {
                return false;
            }
            return true;
        }
        VType prefixType;
        if (!expr.a || !typeOfPrefix(*expr.a, prefixType)) return false;
        if (prefixType.kind != VType::RECORD) return false;
        const int position = prefixType.indexOf(expr.text);
        if (position < 0) return false;
        out = *prefixType.fields[static_cast<std::size_t>(position)].type;
        return out.dtp || !isPartOfCall(expr);
    }
    case Expr::INDEX:
    case Expr::SLICE: {
        VType prefixType;
        if (!expr.a || !typeOfPrefix(indexedPrefix(expr), prefixType)) return false;
        if (!prefixType.isVector()) return false;
        // A slice comes from an attribute range or from a subtype mark: `a'range`,
        // `a(a'range)`, `a(some_range_t)`
        const Expr* rangep = nullptr;
        if (expr.kind == Expr::INDEX && expr.args.size() == 1 && expr.args[0]->kind == Expr::ATTR
            && expr.args[0]->text == "range") {
            rangep = expr.args[0].get();
        } else if (expr.kind == Expr::SLICE && expr.b && expr.b->kind == Expr::ATTR
                   && expr.b->text == "range") {
            rangep = expr.b.get();
        }
        const VType* const markp = expr.kind == Expr::INDEX && expr.args.size() == 1
                                       ? discreteRangeType(*expr.args[0])
                                       : nullptr;
        if (expr.kind == Expr::INDEX && !rangep && !markp) {
            // One level per index: `m(i, j)` of a two-dimensional array names the
            // element, not the inner array
            VType current = prefixType;
            for (const ExprP& argp : expr.args) {
                if (!argp || argp->kind == Expr::SLICE
                    || (argp->kind == Expr::ATTR
                        && (argp->text == "range" || argp->text == "reverse_range"))
                    || discreteRangeType(*argp)) {
                    return false;  // A sliced dimension keeps its structure in the selection
                }
                if (!current.isVector()) return false;
                current = elementType(current, expr.flp);
            }
            out = current;
            return out.dtp || !isPartOfCall(expr);
        }
        // A slice keeps the element type over the sliced index range
        int64_t left = 0;
        int64_t right = 0;
        bool ascending = expr.text == "to";
        if (rangep) {
            if (!rangep->a || rangep->a->kind != Expr::NAME) return false;
            const VType* const prefixTypep = typeOfName(*rangep->a);
            if (!prefixTypep || !prefixTypep->isVector()) return false;
            left = prefixTypep->left;
            right = prefixTypep->right;
            ascending = prefixTypep->ascending;
        } else if (markp) {
            left = markp->left;
            right = markp->right;
            ascending = markp->ascending;
        } else {
            if (!staticIndexes(expr.b, expr.c, left, right)) return false;
        }
        out = prefixType;
        out.left = static_cast<int>(left);
        out.right = static_cast<int>(right);
        out.ascending = ascending;
        out.width = out.elemWidth * (std::abs(out.left - out.right) + 1);
        out.dtp = findVectorWidth(expr.flp, out.kwd, out.signing, out.width);
        return true;
    }
    default: return false;
    }
}

//! Type of an assignment target: the declared type keeps record and array structure
VType Lowering::typeOfTarget(const Expr& target, AstNodeExpr* lhsp) const {
    VType type;
    if (typeOfDesignator(target, type)) return type;
    return typeOfLowered(target, lhsp);
}

const VType* Lowering::typeOfName(const Expr& expr) const {
    if (expr.kind != Expr::NAME) return nullptr;
    const InlineEnv& bindings = activeEnv();
    const auto bindIt = bindings.find(expr.text);
    if (bindIt != bindings.end()) {
        if (!bindIt->second.type.dtp) return nullptr;
        return &bindIt->second.type;
    }
    const auto it = m_scope.find(expr.text);
    if (it != m_scope.end()) return &it->second.type;
    const auto constIt = m_constTypes.find(expr.text);
    if (constIt != m_constTypes.end()) return &constIt->second;
    // A type mark names no object, but `subtype'range` takes its bounds
    const auto typeIt = m_types.find(expr.text);
    if (typeIt != m_types.end()) return &typeIt->second;
    return nullptr;
}

//! Bounds a name denotes when it is used as a discrete range rather than a value, as in
//! `v(some_range_t)`. Null for an object name, so an ordinary index still resolves.
const VType* Lowering::discreteRangeType(const Expr& expr) const {
    if (expr.kind != Expr::NAME) return nullptr;
    const auto typeIt = m_types.find(expr.text);
    if (typeIt == m_types.end() || !typeIt->second.isInt()) return nullptr;
    return &typeIt->second;
}

bool Lowering::lowerIndexedEventAttr(FileLine* flp, const Expr& expr, AstNodeExpr*& resultp) {
    // `X(i)'event` is a transaction on one element of a signal. The whole-signal event
    // shortcut would miss a bit that did not change, so compare the element with its
    // previous value; sensitivity still comes from registering the base signal as an edge.
    const Expr* const basep = expr.a->a.get();
    AstVar* const varp = basep && basep->kind == Expr::NAME ? lookupVar(*basep) : nullptr;
    if (!varp) return false;
    m_edges.push_back({varp, VEdgeType::ET_CHANGED});
    if (m_initial) {
        resultp = bitConst(flp, '0');
        return true;
    }
    AstNodeExpr* const curp = lowerDesignator(*expr.a, false);
    if (!curp) {
        resultp = nullptr;
        return true;
    }
    AstVar*& prevp = m_edgePrevVars[varp];
    if (!prevp) {
        const std::string name = "__Vedge_" + std::to_string(++m_edgeSeq) + "__" + varp->name();
        prevp = new AstVar{flp, VVarType::VAR, name, varp->dtypep()};
        m_modp->addStmtsp(prevp);
    }
    AstNodeExpr* const prevExprp = curp->cloneTree(false);
    prevExprp->foreach([&](AstVarRef* const refp) {  //
        if (refp->varp() == varp) refp->varp(prevp);
    });
    AstNodeExpr* const changedp = new AstNeq{flp, curp, prevExprp};
    changedp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    resultp = changedp;
    return true;
}

//! Whether an expression is a call of a visible function, written `f(...)` or `f`
bool Lowering::isFunctionCall(const Expr& expr) const {
    if (expr.kind == Expr::CALL) return true;
    const Expr* const namep = expr.kind == Expr::INDEX ? expr.a.get() : &expr;
    return (expr.kind == Expr::INDEX || expr.kind == Expr::NAME) && namep
           && namep->kind == Expr::NAME && m_subprograms.count(namep->text)
           && !m_scope.count(namep->text);
}

//! Whether the prefix of an index, slice or record element is a function call, not an object
bool Lowering::isCallPrefix(const Expr& prefix) const {
    if (prefix.kind == Expr::NAME) return false;
    return isFunctionCall(prefix)
           || (prefix.kind == Expr::INDEX && prefix.a && namesPackageFunction(*prefix.a));
}

//! Whether an index, slice or record element selects from a function call. When the declared
//! type leaves its bounds open, only the value of the call has them.
bool Lowering::isPartOfCall(const Expr& expr) const {
    const Expr* prefixp = expr.a.get();
    while (prefixp && !isCallPrefix(*prefixp)) prefixp = prefixp->a.get();
    return prefixp;
}

//! The type of the prefix of an index, slice or record element. The value of a call has a packed
//! data type, which does not tell the elements of a nested array apart.
bool Lowering::typeOfPrefix(const Expr& prefix, VType& out) const {
    if (typeOfDesignator(prefix, out)) return true;
    if (!isCallPrefix(prefix)) return false;
    const ExprP indexedp = indexOfNoFormalCall(prefix);
    return indexedp ? typeOfDesignator(*indexedp, out) : actualType(prefix, out);
}

//! The type a function call returns, whose bounds only the call itself fixes
bool Lowering::typeOfCall(const Expr& call, VType& out) {
    if (!isFunctionCall(call)) return false;
    AstNodeExpr* const callp = lowerExpr(call, nullptr);
    if (!callp) return false;
    out = typeOfLowered(call, callp);
    callp->deleteTree();
    return true;
}

bool Lowering::resolveAttrDesignator(FileLine* flp, const Expr& prefix, AttrTypeInfo& info) {
    // A designator prefix such as a record element has no name to look up, but its
    // declared type fixes every static attribute, so resolve the type instead
    if (!typeOfDesignator(prefix, info.resolved) && !typeOfCall(prefix, info.resolved)) {
        if (!isFunctionCall(prefix)) unsupportedError(flp, "attribute of a non-name prefix");
        return false;
    }
    info.typep = &info.resolved;
    return true;
}

void Lowering::resolveAttrNameType(FileLine* flp, const Expr& prefix, AttrTypeInfo& info) {
    if (!info.typep) info.typep = typeOfName(prefix);
    if (!info.typep && m_aliases.count(prefix.text) && typeOfDesignator(prefix, info.resolved)) {
        info.typep = &info.resolved;
    }
    if (!info.typep) {
        const auto typeIt = m_types.find(prefix.text);
        if (typeIt != m_types.end()) {
            info.typep = &typeIt->second;
            info.typeMark = true;
        }
    }
    if (!info.typep && predefinedIntegerType(flp, prefix.text, info.predefined)) {
        info.typep = &info.predefined;
        info.typeMark = true;
    }
    if (!info.typep
        && (prefix.text == "character" || prefix.text == "boolean" || prefix.text == "bit"
            || prefix.text == "std_logic" || prefix.text == "std_ulogic")) {
        // These predefined types are modelled directly rather than as entries in m_types;
        // resolve them so their attributes reach below
        TypeSpec spec;
        spec.flp = flp;
        spec.mark = prefix.text;
        if (resolveType(spec, info.resolved)) {
            info.typep = &info.resolved;
            info.typeMark = true;
        }
    }
}

AstNodeExpr* Lowering::lowerEventAttr(FileLine* flp, const Expr& expr) {
    // `X'event` is true when X had a transaction this cycle, i.e. its value differs
    // from the previous evaluation. Register X as a sensitivity edge so the enclosing
    // process re-runs on it, then reduce like `lowerEdgeCall`: no event at time zero,
    // the level under a single-sensitivity always, else compare with the previous value
    AstVar* const varp = lookupVar(*expr.a);
    if (!varp) {
        unsupportedError(flp, "attribute 'event' on a non-signal prefix");
        return nullptr;
    }
    m_edges.push_back({varp, VEdgeType::ET_CHANGED});
    if (m_initial) return bitConst(flp, '0');
    if (m_waitEvents) {
        if (m_inWaitCond) {  // Checked against the sensitivity the condition gives
            m_waitEvents->inCondition = true;
            return bitConst(flp, '1');
        }
        return waitEvent(flp, varp);
    }
    if (m_edgeAsLevel) return bitConst(flp, '1');
    if (m_edgeAsPrev) return edgeChanged(flp, varp);
    return bitConst(flp, '1');
}

//! `varp`'s 'event in a wait process. Only a repeating process has several ways to resume;
//! see the single-wait paths
AstNodeExpr* Lowering::waitEvent(FileLine* flp, AstVar* varp) {
    AstVar*& flagp = m_waitEvents->flags[varp];
    if (!m_seqWait) return bitConst(flp, '1');
    if (!flagp) {
        flagp = new AstVar{flp, VVarType::VAR,
                           "__Vevent_" + std::to_string(++m_edgeSeq) + "__" + varp->name(),
                           findBasic(flp, VBasicDTypeKwd::LOGIC)};
        m_modp->addStmtsp(flagp);
    }
    return new AstVarRef{flp, flagp, VAccess::READ};
}

AstNodeExpr* Lowering::lowerLogicMarkAttr(FileLine* flp, const Expr& expr,
                                          const std::string& attribute, const VType& type) {
    // IEEE 1076-2008 16.2.2 gives every scalar type the discrete attribute set; the
    // predefined logic marks are one-bit scalars whose '0' is position 0
    if (attribute == "left" || attribute == "low") return bitConst(flp, '0');
    if (attribute == "right" || attribute == "high") return bitConst(flp, '1');
    if (attribute == "length") return makeIntConst(flp, 1);
    if (attribute == "ascending") return bitConst(flp, '1');
    if (expr.args.size() != 1) {
        unsupportedError(flp, "attribute '" + attribute + "' without one argument");
        return nullptr;
    }
    AstNodeExpr* const argp = lowerExpr(*expr.args[0], &type);
    if (!argp) return nullptr;
    if (attribute == "pos") return resizeExpr(argp, intType(flp), flp);
    if (attribute == "val") {
        const AstConst* const argConstp = VN_CAST(argp, Const);
        if (argConstp) {
            const int64_t position = static_cast<int64_t>(argConstp->num().toUInt());
            argp->deleteTree();
            if (position != 0 && position != 1) {
                flp->v3error("VHDL: 'val outside the range of the type.");
                return nullptr;
            }
            return bitConst(flp, position == 0 ? '0' : '1');
        }
        return resizeExpr(argp, type, flp);
    }
    unsupportedError(flp, "attribute '" + attribute + "' of a logic mark");
    return nullptr;
}

AstNodeExpr* Lowering::lowerCharacterAttr(FileLine* flp, const Expr& expr,
                                          const std::string& attribute, const VType& type) {
    // Discrete-type attributes of the predefined `character` type. It is an 8-bit
    // unsigned code, so a value's position and code coincide; succ/pred step the
    // code and wrap at 255 back to 0.
    if (attribute == "pos" || attribute == "val" || attribute == "succ" || attribute == "pred") {
        if (expr.args.size() != 1) {
            flp->v3error("VHDL: character attribute '" + attribute + "' needs one argument.");
            return nullptr;
        }
        AstNodeExpr* const argp = lowerExpr(*expr.args[0], &type);
        if (!argp) return nullptr;
        if (attribute == "pos") return resizeExpr(argp, intType(flp), flp);
        if (attribute == "val") return resizeExpr(argp, type, flp);
        AstNodeExpr* const onep = makeVectorConst(flp, type, 1);
        AstNodeExpr* const basep = resizeExpr(argp, type, flp);
        AstNodeExpr* const resultp = attribute == "succ"
                                         ? static_cast<AstNodeExpr*>(new AstAdd{flp, basep, onep})
                                         : static_cast<AstNodeExpr*>(new AstSub{flp, basep, onep});
        resultp->dtypep(type.dtp);
        return resultp;
    }
    if (attribute == "left" || attribute == "low") return makeIntConst(flp, 0);
    if (attribute == "right" || attribute == "high") return makeIntConst(flp, 255);
    if (attribute == "length") return makeIntConst(flp, 256);
    if (attribute == "ascending") return bitConst(flp, '1');
    unsupportedError(flp, "character attribute '" + attribute + "'");
    return nullptr;
}

AstNodeExpr* Lowering::lowerEnumAttr(FileLine* flp, const Expr& expr, const std::string& attribute,
                                     const VType& type) {
    const int count = static_cast<int>(type.literals.size());
    AstNodeDType* const enumDtp = type.dtp;
    auto enumConst = [&](int position) -> AstNodeExpr* {
        AstConst* const constp
            = new AstConst{flp, V3Number{flp, type.width, static_cast<uint32_t>(position)}};
        constp->dtypep(enumDtp);
        return constp;
    };
    if (attribute == "left" || attribute == "low") return enumConst(0);
    if (attribute == "right" || attribute == "high") return enumConst(count - 1);
    if (attribute == "length") return makeIntConst(flp, count);
    // The remaining enumeration attributes are functions of one value. An enumeration
    // ascends, so 'rightof and 'leftof are its 'succ and 'pred.
    const std::string step = attribute == "rightof"  ? "succ"
                             : attribute == "leftof" ? "pred"
                                                     : attribute;
    if (expr.args.size() != 1) {
        unsupportedError(flp, "enumeration attribute '" + attribute + "' without one argument");
        return nullptr;
    }
    AstNodeExpr* argp = lowerExpr(*expr.args[0], attribute == "val" ? nullptr : &type);
    if (!argp) return nullptr;
    // A static argument gives a constant result, which constants may use. The source
    // is evaluated, since narrowing the lowered value to the type hides the constant.
    int64_t staticPos = 0;
    const bool isStatic = evalAttrArgument(expr, type, staticPos);
    argp = resizeExpr(argp, type, flp);
    const bool constArg = isStatic;
    const int position = isStatic ? static_cast<int>(staticPos) : 0;
    if (attribute == "pos" || attribute == "to_integer") {
        if (constArg) {
            argp->deleteTree();
            return makeIntConst(flp, position);
        }
        return resizeExpr(argp, intType(flp), flp);
    }
    if (attribute == "val") {
        if (constArg) {
            argp->deleteTree();
            // IEEE 1076-2008 16.2.2: 'val outside the type's range is an error, not a
            // value that matches no literal
            if (position < 0 || position >= count) {
                flp->v3error("VHDL: 'val outside the range of the type.");
                return nullptr;
            }
            return enumConst(position);
        }
        return resizeExpr(argp, type, flp);
    }
    if ((step == "succ" || step == "pred") && constArg) {
        argp->deleteTree();
        if ((step == "succ" && position == count - 1) || (step == "pred" && position == 0)) {
            flp->v3error("VHDL: '" + attribute + "' of the " + (step == "succ" ? "last" : "first")
                         + " enumeration literal is outside the type.");
            return nullptr;
        }
        const int stepped = step == "succ" ? position + 1 : position - 1;
        return enumConst(stepped);
    }
    if (step == "succ" || step == "pred") {
        const bool succ = step == "succ";
        AstNodeExpr* const atLimitp
            = new AstEq{flp, argp->cloneTree(false), enumConst(succ ? count - 1 : 0)};
        atLimitp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        // Arithmetic on an enumeration type is not something the width pass accepts, so
        // step the position in the type's vector form and cast the result back
        AstNodeDType* const bitsDtp
            = findVectorWidth(flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED, type.width);
        AstNodeExpr* const argBitsp = new AstCast{flp, argp, bitsDtp};
        AstNodeExpr* const oneBitsp = new AstCast{flp, enumConst(1), bitsDtp};
        AstNodeExpr* const steppedp
            = succ ? static_cast<AstNodeExpr*>(new AstAdd{flp, argBitsp, oneBitsp})
                   : static_cast<AstNodeExpr*>(new AstSub{flp, argBitsp, oneBitsp});
        steppedp->dtypep(bitsDtp);
        AstNodeExpr* const steppedEnump = new AstCast{flp, steppedp, enumDtp};
        steppedEnump->dtypep(enumDtp);
        AstCond* const resultp = new AstCond{flp, atLimitp->cloneTree(false),
                                             enumConst(succ ? 0 : count - 1), steppedEnump};
        resultp->dtypep(enumDtp);
        if (!m_modp) {
            atLimitp->deleteTree();
            return resultp;
        }
        // A dynamic argument can reach the end literal at run time, where VHDL requires a
        // bound-check failure rather than a wrap. The check is part of the value, so it only
        // runs where the value is read.
        return new AstExprStmt{
            flp,
            makeRuntimeErrorStmt(flp, atLimitp,
                                 "VHDL: '" + attribute + "' of the " + (succ ? "last" : "first")
                                     + " enumeration literal is outside the type"),
            resultp};
    }
    unsupportedError(flp, "enumeration attribute '" + attribute + "'");
    return nullptr;
}

AstNodeExpr* Lowering::lowerAttrWithArgs(FileLine* flp, const Expr& expr,
                                         const std::string& attribute, const VType& type) {
    // An attribute of a type mark with an argument folds statically, so a value path can
    // use the same answer a constant gets
    int64_t folded = 0;
    if (evalInt(expr, folded)) return makeIntConst(flp, folded);
    // The value as written: the decimal of an integer, the literal of a Boolean or
    // enumeration value, IEEE 1076-2008 16.2.2
    if (attribute == "image" && expr.args[0]) {
        std::string text;
        bool foldedAll = false;
        if (expr.a->text == "boolean") {  // Resolves as a 1-bit logic type
            bool condValue = false;
            foldedAll = evalCond(*expr.args[0], condValue);
            text = condValue ? "true" : "false";
        } else if (evalInt(*expr.args[0], folded)) {
            foldedAll = true;
            if (type.kind == VType::ENUM && folded >= 0
                && static_cast<size_t>(folded) < type.literals.size()) {
                text = type.literals[static_cast<size_t>(folded)];
            } else {
                text = std::to_string(folded);
                if (expr.a->text == "time") text += " fs";
            }
        }
        if (foldedAll) return makeStringConst(flp, text);
    }
    const bool stepAttr = attribute == "succ" || attribute == "pred" || attribute == "leftof"
                          || attribute == "rightof";
    const bool boolType = type.kind == VType::LOGIC && type.typeName == "boolean";
    if (expr.args.size() == 1 && (type.kind == VType::INT || boolType)
        && (attribute == "pos" || attribute == "val")) {
        AstNodeExpr* const argp = lowerExpr(*expr.args[0], &type);
        if (!argp) return nullptr;
        return resizeExpr(argp, attribute == "pos" ? intType(flp) : type, flp);
    }
    if (expr.args.size() == 1 && stepAttr && type.kind == VType::INT && type.width == 32) {
        AstNodeExpr* argp = lowerExpr(*expr.args[0], &type);
        if (!argp) return nullptr;
        argp = resizeExpr(argp, type, flp);
        const bool up = attribute == "succ" || (attribute == "rightof" && type.ascending)
                        || (attribute == "leftof" && !type.ascending);
        AstNodeExpr* const atLimitp
            = new AstEq{flp, argp->cloneTree(false),
                        makeIntConst(flp, up ? std::max(type.left, type.right)
                                             : std::min(type.left, type.right))};
        atLimitp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
        AstNodeExpr* const resultp
            = up ? static_cast<AstNodeExpr*>(new AstAdd{flp, argp, makeIntConst(flp, 1)})
                 : static_cast<AstNodeExpr*>(new AstSub{flp, argp, makeIntConst(flp, 1)});
        resultp->dtypep(type.dtp);
        if (!m_modp) {
            atLimitp->deleteTree();
            return resultp;
        }
        // The neighbour of the last value is outside the type, a bound-check failure in VHDL
        // rather than a wrap. The check runs only where the value is read.
        return new AstExprStmt{flp,
                               makeRuntimeErrorStmt(flp, atLimitp,
                                                    "VHDL: '" + attribute + "' of the "
                                                        + (up ? "last" : "first")
                                                        + " value is outside the type"),
                               resultp};
    }
    unsupportedError(flp, "attribute '" + attribute + "' with arguments");
    return nullptr;
}

AstNodeExpr* Lowering::lowerRangeAttr(FileLine* flp, const std::string& attribute,
                                      const VType& type) {
    int64_t value = 0;
    if (attribute == "low") {
        value = std::min(type.left, type.right);
    } else if (attribute == "high") {
        value = std::max(type.left, type.right);
    } else if (attribute == "left") {
        value = type.left;
    } else if (attribute == "right") {
        value = type.right;
    } else if (attribute == "length") {
        if (!type.isVector()) {
            flp->v3error("VHDL: 'length is only defined for an array type.");
            return nullptr;
        }
        value = type.length();
    } else if (attribute == "ascending") {
        return bitConst(flp, type.ascending ? '1' : '0');
    } else {
        unsupportedError(flp, "attribute '" + attribute + "'");
        return nullptr;
    }
    return makeIntConst(flp, value);
}

AstNodeExpr* Lowering::lowerAttr(const Expr& expr) {
    FileLine* const flp = expr.flp;
    const std::string& attribute = expr.text;
    if (attribute == "event" && expr.a
        && (expr.a->kind == Expr::INDEX || expr.a->kind == Expr::SLICE)) {
        if (m_waitEvents) {
            unsupportedError(flp, "'event of an element in a process with wait statements");
            return nullptr;
        }
        AstNodeExpr* eventp = nullptr;
        if (lowerIndexedEventAttr(flp, expr, eventp)) return eventp;
    }
    // The process runs on an event of the signal, and the value it had at the previous run is
    // the one before that event
    if (attribute == "last_value" && m_prevTracked && expr.a && expr.a->kind == Expr::NAME) {
        if (AstVar* const varp = lookupVar(*expr.a)) {
            m_edges.push_back({varp, VEdgeType::ET_CHANGED});
            AstVar* const readp = m_initial ? varp : edgePrevVar(flp, varp);
            return new AstVarRef{flp, readp, VAccess::READ};
        }
    }
    AttrTypeInfo info;
    if (!expr.a) {
        unsupportedError(flp, "attribute of a non-name prefix");
        return nullptr;
    }
    if (expr.a->kind != Expr::NAME && !resolveAttrDesignator(flp, *expr.a, info)) return nullptr;
    if (attribute == "event") return lowerEventAttr(flp, expr);
    if (attribute == "stable" || attribute == "active" || attribute == "last_event"
        || attribute == "last_active") {
        unsupportedError(flp, "signal attribute '" + attribute + "'");
        return nullptr;
    }
    // Otherwise the prefix is either a declared name or a type mark
    resolveAttrNameType(flp, *expr.a, info);
    if (info.typeMark
        && (expr.a->text == "bit" || expr.a->text == "std_logic"
            || expr.a->text == "std_ulogic")) {
        return lowerLogicMarkAttr(flp, expr, attribute, *info.typep);
    }
    if (!info.typep) {
        unsupportedError(flp, "attribute '" + attribute + "' of an unresolved name");
        return nullptr;
    }
    if (info.typeMark && expr.a->text == "character") {
        return lowerCharacterAttr(flp, expr, attribute, *info.typep);
    }
    // An image has text, not a value, so it takes the argument path that folds it
    if (info.typep->kind == VType::ENUM && attribute != "image") {
        return lowerEnumAttr(flp, expr, attribute, *info.typep);
    }
    const bool indexRange = isIndexRangeAttribute(attribute);
    if (indexRange) {
        // The bracketed index selects one index range of the prefix, not a value argument
        const VType* const levelp = indexRangeLevel(expr, *info.typep);
        if (!levelp) {
            unsupportedError(flp, "index of attribute '" + attribute + "'");
            return nullptr;
        }
        info.typep = levelp;
    }
    if (!expr.args.empty() && !indexRange) {
        return lowerAttrWithArgs(flp, expr, attribute, *info.typep);
    }
    return lowerRangeAttr(flp, attribute, *info.typep);
}

//! Slice elements hi..lo (inclusive, hi >= lo) out of an array-typed value
AstNodeExpr* Lowering::sliceOf(FileLine* flp, AstNodeExpr* basep, const VType& baseType,
                               int elemWidth, int hi, int lo, bool ascending) {
    if (originOf(hi) != originOf(baseType.right)) {
        // Where the slice is in the array is only known at run time
        if (ascending != baseType.ascending) {
            unsupportedError(flp, "slice against the array direction with non-static bounds");
            basep->deleteTree();
            return nullptr;
        }
        AstNodeExpr* const lsbp
            = elementOffset(flp, makeIndex(flp, ascending ? hi : lo), baseType);
        AstSel* const selp = new AstSel{flp, basep, lsbp, (hi - lo + 1) * elemWidth};
        selp->dtypep(findVectorWidth(flp, baseType.kwd, baseType.signing, selp->widthConst()));
        return selp;
    }
    // Element offsets from the least significant end; the higher index is not
    // necessarily the more significant element for an ascending array
    const int offsetHi = baseType.indexOffset(hi);
    const int offsetLo = baseType.indexOffset(lo);
    const int offset = std::min(offsetHi, offsetLo) * elemWidth;
    const int count = hi - lo + 1;
    const int width = count * elemWidth;
    if (offset < 0 || offset + width > baseType.width) {
        flp->v3error("VHDL: slice is out of range of the array.");
        basep->deleteTree();
        return nullptr;
    }
    AstNodeExpr* slicep = new AstSel{flp, basep, offset, width};
    VType sliceType;
    if (baseType.kind == VType::ARRAY) {
        sliceType = baseType;
        sliceType.left = hi;
        sliceType.right = lo;
        sliceType.ascending = false;
        sliceType.width = width;
        sliceType.dtp = findVectorWidth(flp, baseType.kwd, baseType.signing, width);
    } else {
        sliceType = vectorType(flp, baseType.kwd, baseType.signing, width);
    }
    slicep->dtypep(sliceType.dtp);
    if (ascending != baseType.ascending) {
        // The slice's left bound is its most significant element. When its
        // direction differs from the base's, the selected elements are reversed.
        AstNodeDType* const elemDtp = baseType.kind == VType::ARRAY && baseType.elemp
                                          ? baseType.elemp->dtp
                                          : findBasic(flp, baseType.kwd);
        AstNodeExpr* reversedp = nullptr;
        for (int unit = 0; unit < count; ++unit) {
            AstNodeExpr* const unitp = new AstSel{flp, slicep->cloneTree(false),
                                                  (count - 1 - unit) * elemWidth, elemWidth};
            unitp->dtypep(elemDtp);
            reversedp = reversedp ? static_cast<AstNodeExpr*>(new AstConcat{flp, unitp, reversedp})
                                  : unitp;
        }
        slicep->deleteTree();
        reversedp->dtypep(sliceType.dtp);
        return reversedp;
    }
    return slicep;
}

Lowering::AliasScope::AliasScope(const Lowering& lowering, const AliasInfo& alias)
    : m_lowering{const_cast<Lowering&>(lowering)}
    , m_saved{m_lowering.saveScope()}
    , m_inlinep{lowering.m_inlinep} {
    ScopeSave scope;
    if (!alias.unit.empty() && alias.unit != lowering.m_unitName) {
        scope = lowering.packageScope(alias.unit);
    } else if (alias.inlined
               || (lowering.m_inlineFrames.empty()
                   && alias.part == static_cast<int>(lowering.m_localParts.size()) - 1)) {
        return;  // Nothing hides a name since the declaration
    } else {
        scope = alias.part >= 0 ? lowering.m_localParts[alias.part] : lowering.m_moduleScope;
    }
    m_lowering.restoreScope(scope);
    m_lowering.m_inlinep = &m_lowering.m_ownEnv;
}

Lowering::AliasScope::~AliasScope() {
    m_lowering.restoreScope(m_saved);
    m_lowering.m_inlinep = m_inlinep;
}

//! An alias takes the index bounds its mark declares; the bits come from the designator.
//! An alias with a signature renames a subprogram instead, so it is registered as one.
void Lowering::registerAlias(const AliasDecl& alias) {
    m_actualTypes.clear();
    if (!alias.designator) return;
    if (alias.hasSignature) {
        registerSubprogramAlias(alias);
        return;
    }
    AliasInfo info;
    info.designatorp = alias.designator.get();
    info.part = static_cast<int>(m_localParts.size()) - 1;
    info.inlined = !m_inlineFrames.empty();
    if (alias.mark.flp && resolveType(alias.mark, info.type)) {
        info.hasType = true;
    } else if (alias.designator->kind == Expr::EXTERNAL
               && resolveType(*alias.designator->typeSpec, info.type)) {
        // The subtype of an external name is its declared type, which a field or index
        // of the alias needs
        info.hasType = true;
    }
    declareName(alias.name);  // The alias hides a use-visible homograph
    m_aliases[alias.name] = info;
}

//! `alias name is pkg.designator[signature];` is a synonym: it takes the designator's
//! declarations, so calls of the alias resolve like calls of the designator. Those with the
//! base types the signature lists come along (IEEE 1076-2008 4.5.3), or all of them when a
//! type is not modelled well enough to find one.
void Lowering::registerSubprogramAlias(const AliasDecl& alias) {
    m_actualTypes.clear();
    const Expr& designator = *alias.designator;
    if (designator.kind == Expr::SELECTED && designator.a) {
        std::string pkg;
        if (packageNameOf(*designator.a, pkg)) importPackage(pkg);
    }
    const auto it = m_subprograms.find(designator.text);
    if (!it) return;  // A standard-package name has no declaration
    if (alias.name == designator.text) return;  // An alias may not rename its own designator
    const auto named = [&](const SubprogramRef& ref) {
        const std::vector<std::pair<const FormalDecl*, std::string>> slots
            = formalSlots(*ref.declp);
        const auto same = [this](const TypeSpec& declared, const TypeSpec& listed) {
            VType declaredType;
            VType listedType;
            return formalType(declared, declaredType) && formalType(listed, listedType)
                   && sameBaseType(declaredType, listedType);
        };
        const bool function = ref.declp->kind == SubprogramDecl::FUNCTION;
        if (slots.size() != alias.signature.size()
            || function == alias.signatureReturn.mark.empty()
            || (function && !same(ref.declp->returnType, alias.signatureReturn))) {
            return false;
        }
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (!same(slots[i].first->type, alias.signature[i])) return false;
        }
        return true;
    };
    const bool anyNamed = std::any_of(it->second.begin(), it->second.end(), named);
    std::vector<SubprogramRef>& refs = m_subprograms[alias.name];
    for (const SubprogramRef& ref : it->second) {
        if (anyNamed && !named(ref)) continue;
        const bool known = std::any_of(refs.begin(), refs.end(), [=](const SubprogramRef& r) {
            return r.declp == ref.declp;
        });
        if (known) continue;
        refs.push_back(ref);
        m_imported.insert(alias.name);
    }
}

//! Lower a use of an alias by lowering the designator it renames
AstNodeExpr* Lowering::lowerAlias(const Expr& nameExpr, bool write) {
    const auto it = m_aliases.find(nameExpr.text);
    if (it == m_aliases.end()) return nullptr;
    if (!m_aliasBusy.insert(nameExpr.text).second) {
        nameExpr.flp->v3error("VHDL: alias '" + nameExpr.spelling + "' refers to itself.");
        return nullptr;
    }
    const AliasInfo info = it->second;
    const AliasScope scope{*this, info};
    AstNodeExpr* resultp = lowerDesignator(*info.designatorp, write);
    m_aliasBusy.erase(nameExpr.text);
    if (resultp && info.hasType && info.type.dtp) resultp->dtypep(info.type.dtp);
    return resultp;
}

//! Package name when a prefix denotes one, e.g. `pkg` or `work.pkg`
bool Lowering::packageNameOf(const Expr& prefix, std::string& name) const {
    if (!m_packagesp) return false;
    const auto isPackage = [&](const std::string& candidate) {
        return m_packagesp->packages.count(candidate) != 0;
    };
    if (prefix.kind == Expr::NAME) {
        if (!isPackage(prefix.text)) return false;
        name = prefix.text;
        return true;
    }
    if (prefix.kind == Expr::SELECTED && prefix.a && prefix.a->kind == Expr::NAME
        && isPackage(prefix.text)) {
        // Library-qualified package name: the library is not modelled
        name = prefix.text;
        return true;
    }
    return false;
}

//! Whether an expanded name denotes a subprogram the package declares, or an alias of one, and
//! not an object. A homograph visible here hides the declaration from the tables, so this
//! checks the package's own lists.
bool Lowering::namesPackageFunction(const Expr& expr) const {
    std::string pkgName;
    if (expr.kind != Expr::SELECTED || !expr.a || !packageNameOf(*expr.a, pkgName)) return false;
    const PackageInfo& info = m_packagesp->packages.at(pkgName);
    return std::any_of(info.subprograms.begin(), info.subprograms.end(),
                       [&](const SubprogramDecl* const subp) { return subp->name == expr.text; })
           || std::any_of(
               info.subprogramAliases.begin(), info.subprogramAliases.end(),
               [&](const AliasDecl* const aliasp) { return aliasp->name == expr.text; });
}

//! A name declared by a package
AstNodeExpr* Lowering::lowerPackageMember(const Expr& expr, const std::string& pkgName) {
    FileLine* const flp = expr.flp;
    const PackageInfo& info = m_packagesp->packages.at(pkgName);
    const auto constIt = info.consts.find(expr.text);
    if (constIt != info.consts.end()) return makeIntConst(flp, constIt->second);
    const auto realIt = info.realConsts.find(expr.text);
    if (realIt != info.realConsts.end()) {
        AstConst* const constp = new AstConst{flp, AstConst::RealDouble{}, realIt->second};
        constp->dtypep(findBasic(flp, VBasicDTypeKwd::DOUBLE));
        return constp;
    }
    const auto valueIt = info.constValues.find(expr.text);
    if (valueIt != info.constValues.end()) return valueIt->second->cloneTree(false);
    const auto enumIt = info.enumConsts.find(expr.text);
    if (enumIt != info.enumConsts.end()) return enumIt->second->cloneTree(false);
    const auto sigIt = info.signals.find(expr.text);
    if (sigIt != info.signals.end()) return new AstVarRef{flp, sigIt->second.varp, VAccess::READ};
    if (namesPackageFunction(expr)) {
        // A function of the package called without parentheses, as a qualified call
        Expr call{Expr::CALL};
        call.flp = flp;
        call.text = expr.text;
        call.spelling = expr.spelling;
        call.a = cloneExpr(expr);
        return lowerFunctionCall(call, nullptr);
    }
    if (info.aliases.count(expr.text)) {
        unsupportedError(flp, "expanded name of the alias '" + expr.spelling + "'");
        return nullptr;
    }
    flp->v3error("VHDL: package '" + pkgName + "' has no declaration '" + expr.spelling + "'.");
    return nullptr;
}

AstNodeExpr* Lowering::lowerSelectedExpr(const Expr& expr) {
    FileLine* const flp = expr.flp;
    if (!expr.a) {
        unsupportedError(flp, "selected name without a prefix");
        return nullptr;
    }
    std::string pkgName;
    if (packageNameOf(*expr.a, pkgName)) return lowerPackageMember(expr, pkgName);
    VType prefixType;
    if (!typeOfPrefix(*expr.a, prefixType) || prefixType.kind != VType::RECORD) {
        unsupportedError(flp, "selected name '" + expr.spelling + "'");
        return nullptr;
    }
    const int position = prefixType.indexOf(expr.text);
    if (position < 0) {
        flp->v3error("VHDL: record has no element '" + expr.spelling + "'.");
        return nullptr;
    }
    const VField& field = prefixType.fields[static_cast<std::size_t>(position)];
    AstNodeExpr* const basep = lowerExpr(*expr.a, nullptr);
    if (!basep) return nullptr;
    if (!field.type->dtp) {
        unsupportedError(flp, "record element of an unconstrained array type");
        basep->deleteTree();
        return nullptr;
    }
    AstSel* const selp = new AstSel{flp, basep, field.offset, field.width};
    return packedElementValue(flp, selp, *field.type);
}

//! Value of a lowered expression that has no run-time input, or null when one operand is
//! not known. The expression is left as it is, so a caller that needs a value keeps the
//! run-time form. This is the frontend's own fold: VHDL is lowered while
//! V3Global::readFiles holds the user4 slot V3Const claims, and a nested claim aborts.
AstConst* Lowering::foldStatic(AstNodeExpr* exprp) {
    if (!exprp) return nullptr;
    const auto result = [&](const V3Number& num) {
        AstConst* const constp = new AstConst{exprp->fileline(), num};
        constp->dtypep(exprp->dtypep());
        // A later read of the constant takes its sign from the number
        constp->num().isSigned(exprp->dtypep() && exprp->dtypep()->isSigned());
        return constp;
    };
    if (AstConst* const constp = VN_CAST(exprp, Const)) { return constp->cloneTree(false); }
    V3Number lhs{exprp, 1};
    V3Number rhs{exprp, 1};
    const auto operand = [&](AstNodeExpr* operandp, V3Number& out) {
        AstConst* const constp = foldStatic(operandp);
        if (!constp) return false;
        out = constp->num();
        constp->deleteTree();
        return true;
    };
    if (AstNodeUniop* const nodep = VN_CAST(exprp, NodeUniop)) {
        if (!operand(nodep->lhsp(), lhs)) return nullptr;
        V3Number num{nodep, nodep->width()};
        nodep->numberOperate(num, lhs);
        return result(num);
    }
    if (AstNodeBiop* const nodep = VN_CAST(exprp, NodeBiop)) {
        if (!operand(nodep->lhsp(), lhs) || !operand(nodep->rhsp(), rhs)) return nullptr;
        V3Number num{nodep, nodep->width()};
        nodep->numberOperate(num, lhs, rhs);
        return result(num);
    }
    if (AstCond* const nodep = VN_CAST(exprp, Cond)) {
        // A condition that is known picks the arm, as the run-time form would
        AstConst* const testp = foldStatic(nodep->condp());
        if (!testp) return nullptr;
        const bool taken = testp->num().isTrue();
        testp->deleteTree();
        return foldStatic(taken ? nodep->thenp() : nodep->elsep());
    }
    if (AstSel* const nodep = VN_CAST(exprp, Sel)) {
        AstConst* const basep = foldStatic(nodep->fromp());
        AstConst* const lsbp = foldStatic(nodep->lsbp());
        if (!basep || !lsbp) {
            if (basep) basep->deleteTree();
            if (lsbp) lsbp->deleteTree();
            return nullptr;
        }
        const int lsb = lsbp->num().toSInt();
        lsbp->deleteTree();
        V3Number num{nodep, nodep->width()};
        num.opSel(basep->num(), lsb + nodep->widthConst() - 1, lsb);
        basep->deleteTree();
        return result(num);
    }
    return nullptr;
}
//! Type of an aggregate with no target type: the element comes from its values and the bounds
//! from its choices. Only a bit vector can be derived, since a wider element would need the
//! array type its element names, which an operand position does not give
bool Lowering::deriveAggregateType(const Expr& expr, VType& out) {
    FileLine* const flp = expr.flp;
    const auto refuse = [flp] {
        unsupportedError(flp, "aggregate without a known target type");
        return false;
    };
    if (expr.args.empty() || expr.kind == Expr::AGG_OTHERS) return refuse();
    int64_t lo = 0;
    int64_t hi = -1;
    // The index direction of the aggregate is the direction of a range choice whose value
    // is of the aggregate's type (IEEE 1076-2008 9.3.3.3); no such choice leaves it ascending
    bool ascending = true;
    VBasicDTypeKwd elemKwd = VBasicDTypeKwd::LOGIC;
    bool haveElem = false;
    if (expr.kind == Expr::AGG_POSITIONAL) {
        // Each positional association covers one element, or the bits of one literal
        int count = 0;
        for (const ExprP& argp : expr.args) {
            count += (argp && argp->kind == Expr::BITS_LIT) ? static_cast<int>(argp->bits.size())
                                                            : 1;
        }
        hi = count - 1;
        AstNodeExpr* const valuep = lowerExpr(*expr.args.front(), nullptr);
        if (!valuep) return false;  // The value reported its own error
        const VType elem = typeOfDType(valuep->dtypep());
        valuep->deleteTree();
        if (elem.kind != VType::LOGIC && elem.kind != VType::BIT) return refuse();
        elemKwd = elem.kwd;
    } else {
        bool haveDirection = false;
        for (size_t i = 0; i < expr.args.size(); ++i) {
            AstNodeExpr* const sidep = lowerExpr(*expr.args[i], nullptr);
            if (!sidep) return false;  // The value reported its own error
            const int valueWidth = sidep->width();
            const VType valueType = typeOfLowered(*expr.args[i], sidep);
            sidep->deleteTree();
            for (const ExprP& choicep : expr.choices[i]) {
                int64_t low = 0;
                int64_t high = 0;
                bool range = false;
                bool rangeAscending = true;
                if (choicep->kind == Expr::SLICE) {
                    // The bounds may be folded calls, e.g. `(log2(SIZE) - 1 downto 0 => '0')`
                    if (!staticIndexesFold(choicep->b, choicep->c, low, high)) { return refuse(); }
                    range = true;
                    rangeAscending = choicep->text == "to";
                } else if (choicep->kind == Expr::ATTR
                           && (choicep->text == "range" || choicep->text == "reverse_range")
                           && choicep->a) {
                    // The range of an object, e.g. `a'range`: its bounds come from the
                    // prefix's own type, just as they do for a lowered choice
                    VType rangeType;
                    if (!typeOfDesignator(*choicep->a, rangeType) || !rangeType.isVector()) {
                        return refuse();
                    }
                    low = std::min(rangeType.left, rangeType.right);
                    high = std::max(rangeType.left, rangeType.right);
                    range = true;
                    rangeAscending = rangeType.ascending == (choicep->text == "range");
                } else if (choicep->kind == Expr::NAME && choicep->text == "others") {
                    return refuse();
                } else if (!staticIntFold(choicep, high)) {
                    return refuse();
                } else {
                    low = high;
                }
                // A choice names its bounds in its own direction: `7 downto 4` covers
                // the same elements as `4 to 7`, so only the span fixes the width
                if (low > high) std::swap(low, high);
                const int64_t span = high - low + 1;
                // A range choice covering exactly the value's elements makes that value one
                // of the aggregate's type; any other wide value is an element that a wider
                // element type would need, which this position does not give
                const bool arrayValue = range && span > 1 && span == valueWidth;
                if (range && valueWidth > 1 && !arrayValue) return refuse();
                if (arrayValue) {
                    if (!haveDirection) {
                        haveDirection = true;
                        ascending = rangeAscending;
                    }
                    if (!haveElem) {
                        elemKwd = elementType(valueType, flp).kwd;
                        haveElem = true;
                    }
                } else if (!haveElem) {
                    if (valueType.kind != VType::LOGIC && valueType.kind != VType::BIT) {
                        return refuse();
                    }
                    elemKwd = valueType.kwd;
                    haveElem = true;
                }
                if (hi < 0) {
                    lo = low;
                    hi = high;
                } else {
                    lo = std::min(lo, low);
                    hi = std::max(hi, high);
                }
            }
        }
        if (!haveElem || hi < 0) return refuse();
    }
    out = vectorType(flp, elemKwd, VSigning::UNSIGNED, static_cast<int>(hi - lo + 1));
    out.left = static_cast<int>(ascending ? lo : hi);
    out.right = static_cast<int>(ascending ? hi : lo);
    out.ascending = ascending;
    if (originOf(lo) < 0) {
        out.dtp = findVector(flp, elemKwd, VSigning::UNSIGNED, out.left, out.right, ascending);
    }
    return true;
}

AstNodeExpr* Lowering::repeatValue(FileLine* flp, AstNodeExpr* valuep, int count,
                                   AstNodeDType* dtp) {
    if (count <= 1) {
        if (dtp) valuep->dtypep(dtp);
        return valuep;
    }
    if (AstConst* const constp = VN_CAST(valuep, Const)) {
        // A constant aggregate is one value, not a chain of concatenations. Copy
        // directly: V3Number::opRepl warns above --replication-limit, which does not
        // apply to an aggregate.
        V3Number num{flp, constp->width() * count, 0u};
        for (int i = 0; i < count; ++i) {
            num.opSelInto(constp->num(), i * constp->width(), constp->width());
        }
        AstConst* const resultp = new AstConst{flp, num};
        resultp->dtypep(dtp);
        valuep->deleteTree();
        return resultp;
    }
    // V3Width warns on a replication above --replication-limit, which is a heuristic
    // for hand-written RTL; an aggregate legitimately repeats many times. Chunk it,
    // and combine the chunks in a balanced tree.
    const int limit = v3Global.opt.replicationLimit();
    const int chunkSize = limit > 0 ? std::min(limit, count) : count;
    std::vector<AstNodeExpr*> parts;
    for (int remaining = count; remaining > 0;) {
        const int n = std::min(chunkSize, remaining);
        AstNodeExpr* const srcp = parts.empty() ? valuep : valuep->cloneTree(false);
        parts.push_back(new AstReplicate{flp, srcp, static_cast<uint32_t>(n)});
        remaining -= n;
    }
    while (parts.size() > 1) {
        std::vector<AstNodeExpr*> next;
        for (std::size_t i = 0; i + 1 < parts.size(); i += 2) {
            next.push_back(new AstConcat{flp, parts[i], parts[i + 1]});
        }
        if (parts.size() % 2) next.push_back(parts.back());
        parts = std::move(next);
    }
    parts.front()->dtypep(dtp);
    return parts.front();
}

//! Whether positional associations can be concatenated as whole bit-string literals
bool Lowering::packedBitAggregateApplies(const Expr& expr, const VType& type) {
    if (expr.kind != Expr::AGG_POSITIONAL || !type.isVector() || expr.args.empty()) return false;
    int total = 0;
    bool allBits = true;
    for (const ExprP& argp : expr.args) {
        if (!argp || argp->kind != Expr::BITS_LIT) {
            allBits = false;
            break;
        }
        total += static_cast<int>(argp->bits.size());
    }
    return allBits && total == type.width
           && total != static_cast<int>(expr.args.size()) * type.elemWidth;
}

AstNodeExpr* Lowering::lowerPackedBitAggregate(FileLine* flp, const Expr& expr,
                                               const VType& type) {
    AstNodeExpr* resultp = nullptr;
    for (const ExprP& argp : expr.args) {
        AstNodeExpr* const valuep = lowerExpr(*argp, nullptr);
        if (!valuep) {
            if (resultp) resultp->deleteTree();
            return nullptr;
        }
        resultp
            = resultp ? static_cast<AstNodeExpr*>(new AstConcat{flp, resultp, valuep}) : valuep;
    }
    resultp->dtypep(type.dtp);
    return resultp;
}

bool Lowering::collectRecordAggregateSegments(FileLine* flp, const Expr& expr, const VType& type,
                                              std::vector<AggregateSegment>& segments,
                                              const Expr*& othersValuep) {
    if (expr.kind == Expr::AGG_POSITIONAL) {
        // Positional association fills record elements in declaration order
        if (expr.args.size() != type.fields.size()) {
            flp->v3error(
                "VHDL: record aggregate needs one value per element (IEEE 1076-2008 9.3.3.1).");
            return false;
        }
        for (size_t i = 0; i < expr.args.size(); ++i) {
            AggregateSegment segment;
            segment.offset = type.fields[i].offset;
            segment.width = type.fields[i].width;
            segment.exprp = expr.args[i].get();
            segments.push_back(segment);
        }
    } else {
        // Named association: each choice names one record element, or is `others`
        for (size_t i = 0; i < expr.args.size(); ++i) {
            for (const ExprP& choicep : expr.choices[i]) {
                if (choicep->kind == Expr::NAME && choicep->text == "others") {
                    othersValuep = expr.args[i].get();
                    continue;
                }
                if (choicep->kind != Expr::NAME) {
                    flp->v3error("VHDL: record aggregate choice must be an element name "
                                 "(IEEE 1076-2008 9.3.3.2).");
                    return false;
                }
                const int position = type.indexOf(choicep->text);
                if (position < 0) {
                    flp->v3error("VHDL: record has no element '" + choicep->spelling + "'.");
                    return false;
                }
                const VField& field = type.fields[static_cast<std::size_t>(position)];
                AggregateSegment segment;
                segment.offset = field.offset;
                segment.width = field.width;
                segment.exprp = expr.args[i].get();
                segments.push_back(segment);
            }
        }
    }
    return true;
}

bool Lowering::collectArrayAggregateSegments(FileLine* flp, const Expr& expr, const VType& type,
                                             std::vector<AggregateSegment>& segments,
                                             const Expr*& othersValuep) {
    const int elemWidth = type.elemWidth;
    int64_t position = 0;  // Elements the positional associations have filled so far
    for (size_t i = 0; i < expr.args.size(); ++i) {
        const std::vector<ExprP>& choiceList = expr.choices[i];
        if (choiceList.size() == 1 && choiceList.front()->kind == Expr::NAME
            && choiceList.front()->text == "others") {
            othersValuep = expr.args[i].get();
            continue;
        }
        auto addIndex = [&](int64_t index, const Expr* valuep) {
            AggregateSegment segment;
            segment.offset = type.indexOffset(static_cast<int>(index)) * elemWidth;
            segment.width = elemWidth;
            segment.exprp = valuep;
            segments.push_back(segment);
        };
        auto addRange = [&](int64_t left, int64_t right, const Expr* valuep) {
            const int offsetLeft = type.indexOffset(static_cast<int>(left));
            const int offsetRight = type.indexOffset(static_cast<int>(right));
            AggregateSegment segment;
            segment.offset = std::min(offsetLeft, offsetRight) * elemWidth;
            segment.width = (std::abs(offsetLeft - offsetRight) + 1) * elemWidth;
            segment.exprp = valuep;
            segments.push_back(segment);
        };
        if (choiceList.empty()) {
            // Positional: the next element in declaration order, or the next run of elements
            // when the value is an array of the aggregate's own type (IEEE 1076-2008 9.3.3.3)
            int64_t count = 1;
            VType valueType;
            if (!(type.elemp && type.elemp->isVector())) {
                const Expr::Kind kind = expr.args[i]->kind;
                if (kind == Expr::BITS_LIT) {
                    count = expr.args[i]->bits.size();
                } else if (typeOfDesignator(*expr.args[i], valueType)) {
                    if (valueType.isVector() && valueType.elemWidth == elemWidth) {
                        count = valueType.length();
                    }
                } else if (kind == Expr::INDEX || kind == Expr::CALL
                           || (elemWidth == 1 && (kind == Expr::BINARY || kind == Expr::UNARY))) {
                    // Only the lowered value knows the width of a conversion of a slice with a
                    // run-time position; an aggregate element has no type to lower with yet
                    AstNodeExpr* const valuep = lowerExpr(*expr.args[i], nullptr);
                    if (!valuep) return false;
                    count = std::max(1, valuep->width() / elemWidth);
                    valuep->deleteTree();
                }
            }
            const int64_t step = type.ascending ? 1 : -1;
            addRange(type.left + step * position, type.left + step * (position + count - 1),
                     expr.args[i].get());
            position += count;
            continue;
        }
        for (const ExprP& choicep : choiceList) {
            if (choicep->kind == Expr::SLICE) {
                int64_t left = 0;
                int64_t right = 0;
                // A bound may be a folded call, e.g. `(log2(SIZE) - 1 downto 0 => '0')`
                if (!staticIndexesFold(choicep->b, choicep->c, left, right)
                    || originOf(left) != originOf(type.right)) {
                    unsupportedError(flp, "non-static aggregate choice range");
                    return false;
                }
                addRange(left, right, expr.args[i].get());
                continue;
            }
            if (choicep->kind == Expr::ATTR
                && (choicep->text == "range" || choicep->text == "reverse_range") && choicep->a) {
                // The range of an object, e.g. `a'range`
                VType rangeType;
                if (!typeOfDesignator(*choicep->a, rangeType) || !rangeType.isVector()
                    || originOf(rangeType.right) != originOf(type.right)) {
                    unsupportedError(flp, "non-static aggregate choice range");
                    return false;
                }
                addRange(rangeType.left, rangeType.right, expr.args[i].get());
                continue;
            }
            int64_t index = 0;
            if (!evalIndex(*choicep, index) || originOf(index) != originOf(type.right)) {
                unsupportedError(flp, "non-static aggregate choice");
                return false;
            }
            addIndex(index, expr.args[i].get());
        }
    }
    return true;
}

void Lowering::fillAggregateOthers(const VType& type, std::vector<AggregateSegment>& segments,
                                   const Expr* othersValuep) {
    // Fill the elements no association names: a record fills whole fields, an array
    // element-sized pieces
    if (type.kind == VType::RECORD && othersValuep) {
        for (const VField& field : type.fields.data()) {
            const bool covered
                = std::any_of(segments.begin(), segments.end(), [&](const AggregateSegment& seg) {
                      return field.offset >= seg.offset && field.offset < seg.offset + seg.width;
                  });
            if (covered) continue;
            AggregateSegment segment;
            segment.offset = field.offset;
            segment.width = field.width;
            segment.exprp = othersValuep;
            segments.push_back(segment);
        }
    }
    const int elemSpan = type.kind == VType::RECORD ? 1 : std::max(1, type.elemWidth);
    const int elementCount = elemSpan > 0 ? type.width / elemSpan : 0;
    if (type.kind != VType::RECORD && !othersValuep) {
        // No `others`: every element must be covered by an association
    } else if (othersValuep && type.kind != VType::RECORD) {
        for (int element = 0; element < elementCount; ++element) {
            const int offset = element * elemSpan;
            const bool covered
                = std::any_of(segments.begin(), segments.end(), [&](const AggregateSegment& seg) {
                      return offset >= seg.offset && offset < seg.offset + seg.width;
                  });
            if (covered) continue;
            AggregateSegment segment;
            segment.offset = offset;
            segment.width = elemSpan;
            segment.exprp = othersValuep;
            segments.push_back(segment);
        }
    }
}

bool Lowering::verifyAggregateCoverage(FileLine* flp, const VType& type,
                                       std::vector<AggregateSegment>& segments) {
    // The association must cover the whole type exactly once
    std::sort(
        segments.begin(), segments.end(),
        [](const AggregateSegment& l, const AggregateSegment& r) { return l.offset < r.offset; });
    int covered = 0;
    for (const AggregateSegment& segment : segments) {
        if (segment.offset != covered) {
            unsupportedError(flp, "aggregate that does not cover every element");
            return false;
        }
        covered += segment.width;
    }
    if (covered != type.width) {
        unsupportedError(flp, "aggregate that does not cover every element");
        return false;
    }
    return true;
}

AstNodeExpr* Lowering::lowerAggregateSegment(FileLine* flp, const VType& type,
                                             const AggregateSegment& segment) {
    // Value of one segment, typed and widened to the segment
    VType segType;
    if (segment.width == type.elemWidth && type.kind == VType::ARRAY && type.elemp) {
        segType = *type.elemp;
    } else if (type.kind == VType::RECORD) {
        const std::vector<VField>& fields = type.fields.data();
        const auto fieldIt = std::find_if(fields.begin(), fields.end(), [&](const VField& field) {
            return field.offset == segment.offset;
        });
        if (fieldIt != fields.end()) segType = *fieldIt->type;
    }
    if (segType.dtp == nullptr) {
        segType = type.kind == VType::RECORD
                      ? vectorType(flp, type.kwd, VSigning::UNSIGNED, segment.width)
                      : vectorType(flp, type.kwd, type.signing, segment.width);
    }
    if (segType.kind == VType::REAL) {
        // A real element is the bit pattern of its double, so the aggregate stays packed
        double realValue = 0.0;
        if (!evalReal(*segment.exprp, realValue)) {
            unsupportedError(flp, "real element that is not static");
            return nullptr;
        }
        uint64_t bits = 0;
        static_assert(sizeof(bits) == sizeof(realValue), "double is 64 bits");
        std::memcpy(&bits, &realValue, sizeof(bits));
        V3Number num{flp, 64, 0u};
        num.setQuad(bits);
        AstConst* const constp = new AstConst{flp, num};
        constp->dtypep(findVectorWidth(flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED, 64));
        return constp;
    }
    AstNodeExpr* valuep = nullptr;
    if (type.isVector() && segment.width > type.elemWidth) {
        // A range association's value is either one element, repeated over the
        // whole range, or spans the range itself
        const VType elemType = elementType(type, flp);
        if (elemType.width <= 0) return nullptr;
        valuep = lowerExpr(*segment.exprp, &elemType);
        if (!valuep) return nullptr;
        if (type.elemWidth == 1 && !(type.elemp && type.elemp->isVector()) && valuep->width() != 1
            && valuep->width() != segment.width) {
            flp->v3error("VHDL: aggregate element does not have the length of its choice range"
                         " (IEEE 1076-2008 9.3.3.3).");
            valuep->deleteTree();
            return nullptr;
        }
        if (valuep->width() == elemType.width) {
            AstNodeExpr* const elemp = valuep;
            valuep = elemp->cloneTree(false);
            for (int width = elemType.width; width < segment.width; width += elemType.width) {
                valuep = new AstConcat{flp, elemp->cloneTree(false), valuep};
            }
            elemp->deleteTree();
        }
        if (valuep->width() != segment.width) valuep = resizeExpr(valuep, segType, flp);
    }
    if (!valuep) {
        valuep = lowerExpr(*segment.exprp, &segType);
        if (!valuep) return nullptr;
        valuep = resizeExpr(valuep, segType, flp);
    }
    return valuep;
}

AstNodeExpr* Lowering::assembleAggregate(FileLine* flp, const VType& type,
                                         const std::vector<AggregateSegment>& segments) {
    // `(others => value)` gives every uncovered element the same value: lower it once
    // and replicate. Expanding it into one concatenation per element made a large
    // memory image quadratic in the array size.
    bool uniform = segments.size() > 1;
    for (std::size_t i = 1; uniform && i < segments.size(); ++i) {
        uniform = segments[i].exprp == segments.front().exprp
                  && segments[i].width == segments.front().width
                  && segments[i].offset == static_cast<int>(i) * segments.front().width;
    }
    if (uniform && type.isVector()) {
        AstNodeExpr* const valuep = lowerAggregateSegment(flp, type, segments.front());
        if (!valuep) return nullptr;
        return repeatValue(flp, valuep, static_cast<int>(segments.size()), type.dtp);
    }
    // Assemble from the least significant segment up
    AstNodeExpr* resultp = nullptr;
    bool allConst = true;
    for (const AggregateSegment& segment : segments) {
        AstNodeExpr* valuep = lowerAggregateSegment(flp, type, segment);
        if (!valuep) {
            if (resultp) resultp->deleteTree();
            return nullptr;
        }
        if (!VN_IS(valuep, Const)) allConst = false;
        resultp
            = resultp ? static_cast<AstNodeExpr*>(new AstConcat{flp, valuep, resultp}) : valuep;
    }
    if (allConst) {
        // Fold an aggregate of constants down to a single constant
        if (AstConst* const constp = foldStatic(resultp)) {
            constp->dtypep(type.dtp);
            resultp->deleteTree();
            return constp;
        }
    }
    resultp->dtypep(type.dtp);
    return resultp;
}

AstNodeExpr* Lowering::lowerAggregate(const Expr& expr, const VType& type) {
    AstNodeExpr* const nodep = lowerAggregateValue(expr, type);
    // typeOfLowered sees only the packed dtype, so keep the structure for it
    if (nodep) m_exprTypes[&expr] = LoweredType{nodep, type};
    return nodep;
}

AstNodeExpr* Lowering::lowerAggregateValue(const Expr& expr, const VType& type) {
    FileLine* const flp = expr.flp;
    if (!type.isVector() && type.kind != VType::RECORD) {
        unsupportedError(flp, "aggregate for a non-composite type");
        return nullptr;
    }
    if (packedBitAggregateApplies(expr, type)) return lowerPackedBitAggregate(flp, expr, type);
    std::vector<AggregateSegment> segments;
    const Expr* othersValuep = nullptr;  // Value of an `others` association
    if (type.kind == VType::RECORD) {
        if (!collectRecordAggregateSegments(flp, expr, type, segments, othersValuep))
            return nullptr;
    } else {
        if (!collectArrayAggregateSegments(flp, expr, type, segments, othersValuep))
            return nullptr;
    }
    fillAggregateOthers(type, segments, othersValuep);
    if (!verifyAggregateCoverage(flp, type, segments)) return nullptr;
    return assembleAggregate(flp, type, segments);
}

AstNodeExpr* Lowering::lowerMatching(const Expr& expr, AstNodeExpr* lp, AstNodeExpr* rp) {
    FileLine* const flp = expr.flp;
    const int width = lp->dtypep()->width();
    // A '-' character in a literal is a don't-care position for matching
    std::vector<bool> wildcard(static_cast<size_t>(width), false);
    bool anyWildcard = false;
    for (const Expr* const sidep : {expr.a.get(), expr.b.get()}) {
        if (!sidep || sidep->kind != Expr::BITS_LIT) continue;
        const std::string& bits = sidep->bits;
        for (size_t i = 0; i < bits.size() && static_cast<int>(i) < width; ++i) {
            if (bits[i] != '-') continue;
            const int bit = width - 1 - static_cast<int>(i);
            if (bit < 0 || bit >= width) continue;
            wildcard[static_cast<size_t>(bit)] = true;
            anyWildcard = true;
        }
    }
    // A don't-care can also arrive through a constant: the pattern operand is a
    // lowered constant whose '-' bits are x bits (IEEE 1076-2008 16.8.3)
    bool highZ = false;
    for (const AstNodeExpr* const sidep : {lp, rp}) {
        const AstConst* const constp = VN_CAST(sidep, Const);
        if (!constp) continue;
        highZ |= constp->num().hasZ();
        for (int bit = 0; bit < width; ++bit) {
            if (!constp->num().bitIsX(bit)) continue;
            wildcard[static_cast<size_t>(bit)] = true;
            anyWildcard = true;
        }
    }
    if (highZ && width == 1 && !anyWildcard) {
        // 'Z' matches nothing but '-' for certain (IEEE 1076-2008 9.2.3)
        lp->deleteTree();
        rp->deleteTree();
        return bitConst(flp, 'x');
    }
    AstNodeDType* const dtp = lp->dtypep();
    AstNodeExpr* matchp = nullptr;
    if (anyWildcard) {
        // Keep the compared positions and clear the don't-care ones
        V3Number keep{flp, width, 0u};
        bool kept = false;
        for (int bit = 0; bit < width; ++bit) {
            if (wildcard[static_cast<size_t>(bit)]) continue;
            keep.setBit(bit, '1');
            kept = true;
        }
        if (!kept) {
            // Every position is a don't-care: the pattern matches any value
            lp->deleteTree();
            rp->deleteTree();
            return bitConst(flp, '1');
        }
        AstNodeExpr* const xorp = new AstXor{flp, lp, rp};
        xorp->dtypep(dtp);
        AstConst* const keepp = new AstConst{flp, keep};
        keepp->dtypep(dtp);
        AstNodeExpr* const andp = new AstAnd{flp, xorp, keepp};
        andp->dtypep(dtp);
        AstConst* const zerop = new AstConst{flp, V3Number{flp, width, 0u}};
        zerop->dtypep(dtp);
        matchp = new AstEqCase{flp, andp, zerop};
    } else {
        // Without a wildcard literal, matching is same-value equality
        matchp = new AstEqCase{flp, lp, rp};
    }
    matchp->dtypep(findBasic(flp, VBasicDTypeKwd::LOGIC));
    return matchp;
}

//! Whether a conditional assignment is gated by a clock edge

}  // namespace vhdlnative
