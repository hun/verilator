// -*- mode: C++; c-file-style: "cc-mode" -*-
//*************************************************************************
// DESCRIPTION: Verilator: VHDL frontend lowering: std.textio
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
// Lowers the run-time use of std.textio in a process. A `line` is a string
// variable and a `text` file is the integer descriptor $fopen returns. Each
// operation is built from the file and string system functions the SystemVerilog
// front end also produces, so nothing below the frontend knows about textio.
// `read` and `hread` take the front of the line with a loop over its characters.
//
//*************************************************************************

#include "V3PchAstNoMT.h"  // VL_MT_DISABLED_CODE_UNIT

#include "V3VhdlNativeLowerImpl.h"

#include <algorithm>

namespace vhdlnative {

//! Whether a value is a BOOLEAN, which a one-bit lowered value does not show
bool Lowering::isBooleanValue(const Expr& expr) {
    if (expr.kind == Expr::TRUE_LIT || expr.kind == Expr::FALSE_LIT) return true;
    if (expr.kind == Expr::PAREN) return expr.a && isBooleanValue(*expr.a);
    if (expr.kind == Expr::UNARY && expr.text == "not") return expr.a && isBooleanValue(*expr.a);
    if (expr.kind == Expr::BINARY && expr.a) {
        const std::string& op = expr.text;
        if (op == "=" || op == "/=" || op == "<" || op == "<=" || op == ">" || op == ">=") {
            return true;
        }
        if (op == "and" || op == "or" || op == "xor" || op == "nand" || op == "nor"
            || op == "xnor") {
            return isBooleanValue(*expr.a);
        }
    }
    VType type;
    return actualType(expr, type) && type.typeName == "boolean";
}

bool Lowering::appendWriteValue(const Expr& expr, std::string& fmt, AstNodeExpr*& argsp, int field,
                                bool left) {
    FileLine* const flp = expr.flp;
    if ((expr.kind == Expr::PAREN || expr.kind == Expr::QUAL) && expr.a) {
        return appendWriteValue(*expr.a, fmt, argsp, field, left);
    }
    // to_string of a boolean is its image, whose length only the value gives
    if (expr.kind == Expr::INDEX && expr.a && expr.a->kind == Expr::NAME
        && expr.a->text == "to_string" && expr.args.size() == 1 && expr.args[0]
        && !userDeclarationShadows(expr) && isBooleanValue(*expr.args[0])) {
        return appendWriteValue(*expr.args[0], fmt, argsp, field, left);
    }
    std::string staticFmt;
    if (appendStaticReportText(expr, staticFmt)) {
        // A field wider than the text pads it to that width (IEEE 1076-2008 16.4)
        size_t length = 0;
        for (const char c : staticFmt) length += c == '%' ? 0 : 1;
        length += std::count(staticFmt.begin(), staticFmt.end(), '%') / 2;
        const std::string padding(field > static_cast<int>(length) ? field - length : 0, ' ');
        fmt += left ? staticFmt + padding : padding + staticFmt;
        return true;
    }
    // The image of an enumeration or character value is written from its literals (IEEE
    // 1076-2008 16.2.2)
    VType enumType;
    bool enumImage = false;
    if (expr.kind == Expr::ATTR && expr.text == "image" && expr.args.size() == 1 && expr.a
        && expr.a->kind == Expr::NAME) {
        TypeSpec markSpec;
        markSpec.flp = flp;
        markSpec.mark = expr.a->text;
        enumImage = formalType(markSpec, enumType)
                    && (enumType.kind == VType::ENUM || enumType.typeName == "character");
    }
    AstNodeExpr* const valuep
        = enumImage ? lowerEnumImage(expr, enumType) : lowerExpr(expr, nullptr);
    if (!valuep) return false;
    VType type;
    if (!actualType(expr, type)) type = typeOfLowered(expr, valuep);
    const auto take = [&](char conv, AstNodeExpr* argp) {
        // %b pads with zeros, where a field pads with spaces
        if (field > 0 && conv == 'b') {
            argp->deleteTree();
            unsupportedError(flp, "write of a bit value with a field width");
            return false;
        }
        AstConst* const constp = conv == 'b' ? foldStatic(argp) : nullptr;
        if (constp) {
            argp->deleteTree();
            fmt += logicTextOfConst(constp);
            constp->deleteTree();
            return true;
        }
        if (field > 0) {
            fmt += std::string{left ? "%-" : "%"} + std::to_string(field) + conv;
        } else {
            fmt += conv == 'd' ? "%0d" : std::string{'%', conv};
        }
        argsp = AstNode::addNext<AstNodeExpr, AstNodeExpr>(argsp, argp);
        return true;
    };
    if (type.kind == VType::INT) return take('d', valuep);
    // %c ignores a width
    if (type.typeName == "character" && type.width == 8) {
        return take(field > 0 ? 's' : 'c', valuep);
    }
    if ((type.kind == VType::LOGIC || type.kind == VType::BIT || type.kind == VType::BOOLEAN)
        && type.width == 1) {
        if (type.kind != VType::BOOLEAN && !isBooleanValue(expr)) return take('b', valuep);
        const auto textOf = [&](const char* text) -> AstNodeExpr* {
            AstNodeExpr* const stringp = new AstCvtPackString{flp, makeStringConst(flp, text)};
            stringp->dtypep(findBasic(flp, VBasicDTypeKwd::STRING));
            return stringp;
        };
        AstNodeExpr* const truep = textOf("true");
        AstNodeExpr* const falsep = textOf("false");
        AstNodeExpr* const condp = new AstCond{flp, valuep, truep, falsep};
        condp->dtypep(truep->dtypep());
        return take('s', condp);
    }
    // A string is a vector of character codes, which %s prints as text
    if (type.typeName == "string" && type.elemWidth == 8) return take('s', valuep);
    if (type.kind == VType::VECTOR && type.typeName != "string") return take('b', valuep);
    valuep->deleteTree();
    unsupportedError(flp, "write of a value of this type to a line");
    return false;
}

bool Lowering::isTextioProcedure(const std::string& name) {
    static const std::set<std::string> names{"write", "writeline", "readline",  "read",
                                             "hread", "file_open", "file_close"};
    return names.count(name) != 0;
}

//! A module variable that holds a value the lowered textio statements pass along
AstVar* Lowering::textioVar(FileLine* flp, const char* role, AstNodeDType* dtp) {
    AstVar* const varp = new AstVar{flp, VVarType::VAR,
                                    "__Vtio_" + std::to_string(++m_loopSeq) + "__" + role, dtp};
    m_modp->addStmtsp(varp);
    return varp;
}

//! The variable a name of a `line` or a `text` file denotes, or null with a diagnostic
AstVar* Lowering::textioObject(const Expr& expr, VType::Kind kind, FileLine* flp) {
    AstVar* const varp = expr.kind == Expr::NAME ? visibleVar(expr.text) : nullptr;
    const auto it = m_scope.find(expr.text);
    if (!varp || it == m_scope.end() || it->second.type.kind != kind) {
        unsupportedError(flp, std::string{"textio operation on an object that is not "}
                                  + (kind == VType::LINE ? "a line variable" : "a file"));
        return nullptr;
    }
    return varp;
}

AstNodeStmt* Lowering::lowerTextioCall(const Stmt& stmt, const std::string& name) {
    const Expr& call = *stmt.value;
    if (name == "write") return lowerTextWrite(stmt, call);
    if (name == "writeline") return lowerWriteline(stmt, call);
    if (name == "readline") return lowerReadline(stmt, call);
    if (name == "read" || name == "hread") return lowerTextRead(stmt, call, name == "hread");
    return lowerFileOpenClose(stmt, call, name == "file_open");
}

AstNodeStmt* Lowering::lowerTextWrite(const Stmt& stmt, const Expr& call) {
    FileLine* const flp = stmt.flp;
    if (call.args.size() < 2 || call.args.size() > 4) {
        unsupportedError(flp, "'write' with this argument list");
        return nullptr;
    }
    AstVar* const linep = textioObject(*call.args[0], VType::LINE, flp);
    if (!linep) return nullptr;
    std::string fmt = "%s";
    AstNodeExpr* argsp = new AstVarRef{flp, linep, VAccess::READ};
    // write (L, VALUE, JUSTIFIED := RIGHT, FIELD := 0)
    bool left = false;
    int64_t field = 0;
    if (call.args.size() > 2) {
        const Expr& just = *call.args[2];
        if (just.kind != Expr::NAME || (just.text != "left" && just.text != "right")) {
            unsupportedError(flp, "'write' with a justification that is not left or right");
            argsp->deleteTree();
            return nullptr;
        }
        left = just.text == "left";
    }
    if (call.args.size() > 3 && (!evalInt(*call.args[3], field) || field < 0)) {
        unsupportedError(flp, "'write' with a field width that is not a constant");
        argsp->deleteTree();
        return nullptr;
    }
    if (!appendWriteValue(*call.args[1], fmt, argsp, static_cast<int>(field), left)) {
        argsp->deleteTree();
        return nullptr;
    }
    AstNodeStmt* const pendingp = takePendingStmts();
    AstNodeStmt* const writep = new AstSFormat{flp, new AstSFormatF{flp, fmt, false, argsp},
                                               new AstVarRef{flp, linep, VAccess::WRITE}};
    return pendingp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(pendingp, writep) : writep;
}

AstNodeStmt* Lowering::lowerWriteline(const Stmt& stmt, const Expr& call) {
    FileLine* const flp = stmt.flp;
    if (call.args.size() != 2) {
        unsupportedError(flp, "'writeline' with this argument list");
        return nullptr;
    }
    // Printing the line empties it
    AstVar* const linep = textioObject(*call.args[1], VType::LINE, flp);
    if (!linep) return nullptr;
    AstNodeExpr* filep = nullptr;  // Null prints to the standard output
    if (call.args[0]->text != "output") {
        AstVar* const filevarp = textioObject(*call.args[0], VType::FILE, flp);
        if (!filevarp) return nullptr;
        filep = new AstVarRef{flp, filevarp, VAccess::READ};
    }
    AstNodeStmt* const displayp = new AstDisplay{flp, VDisplayType::DT_DISPLAY, "%s", filep,
                                                 new AstVarRef{flp, linep, VAccess::READ}};
    AstNodeStmt* const clearp = new AstSFormat{flp, new AstSFormatF{flp, "", false, nullptr},
                                               new AstVarRef{flp, linep, VAccess::WRITE}};
    return AstNode::addNext<AstNodeStmt, AstNodeStmt>(displayp, clearp);
}

//! `file_open (f, name, mode)` and `file_close (f)`
AstNodeStmt* Lowering::lowerFileOpenClose(const Stmt& stmt, const Expr& call, bool open) {
    FileLine* const flp = stmt.flp;
    if (call.args.size() != (open ? 3U : 1U)) {
        unsupportedError(flp, std::string{"'"} + (open ? "file_open" : "file_close")
                                  + "' with this argument list");
        return nullptr;
    }
    AstVar* const filevarp = textioObject(*call.args[0], VType::FILE, flp);
    if (!filevarp) return nullptr;
    if (!open) { return new AstFClose{flp, new AstVarRef{flp, filevarp, VAccess::READ}}; }
    return makeFileOpen(flp, filevarp, *call.args[1], call.args[2]->text);
}

//! `f = $fopen (name, mode)` for the VHDL file open mode `modeName`
AstNodeStmt* Lowering::makeFileOpen(FileLine* flp, AstVar* filevarp, const Expr& nameExpr,
                                    const std::string& modeName) {
    const char* mode = nullptr;
    if (modeName == "read_mode") mode = "r";
    if (modeName == "write_mode") mode = "w";
    if (modeName == "append_mode") mode = "a";
    if (!mode) {
        unsupportedError(flp, "file open mode '" + modeName + "'");
        return nullptr;
    }
    AstNodeExpr* const namep = lowerExpr(nameExpr, nullptr);
    if (!namep) return nullptr;
    AstNodeStmt* const pendingp = takePendingStmts();
    AstNodeStmt* const openp = new AstAssign{flp, new AstVarRef{flp, filevarp, VAccess::WRITE},
                                             new AstFOpen{flp, namep, makeStringConst(flp, mode)}};
    return pendingp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(pendingp, openp) : openp;
}

AstNodeStmt* Lowering::lowerReadline(const Stmt& stmt, const Expr& call) {
    FileLine* const flp = stmt.flp;
    if (call.args.size() != 2) {
        unsupportedError(flp, "'readline' with this argument list");
        return nullptr;
    }
    AstVar* const filevarp = textioObject(*call.args[0], VType::FILE, flp);
    AstVar* const linep = textioObject(*call.args[1], VType::LINE, flp);
    if (!filevarp || !linep) return nullptr;
    AstNodeDType* const intDtp = findBasic(flp, VBasicDTypeKwd::INT);
    AstNodeDType* const bitDtp = findBasic(flp, VBasicDTypeKwd::LOGIC);
    const auto typed = [](AstNodeExpr* nodep, AstNodeDType* dtp) {
        nodep->dtypep(dtp);
        return nodep;
    };
    const auto lineRef = [&](VAccess access) { return new AstVarRef{flp, linep, access}; };
    const auto lenp = [&]() { return new AstLenN{flp, lineRef(VAccess::READ)}; };
    AstVar* const countp = textioVar(flp, "count", intDtp);
    // $fgets keeps the newline that ends the line, which VHDL leaves out
    AstNodeStmt* const getp = new AstAssign{
        flp, new AstVarRef{flp, countp, VAccess::WRITE},
        new AstFGetS{flp, lineRef(VAccess::WRITE), new AstVarRef{flp, filevarp, VAccess::READ}}};
    AstNodeExpr* const endsLinep = typed(
        new AstLogAnd{
            flp, typed(new AstGtS{flp, lenp(), makeIntConst(flp, 0)}, bitDtp),
            typed(new AstEq{flp,
                            new AstExtend{
                                flp,
                                new AstGetcN{
                                    flp, lineRef(VAccess::READ),
                                    typed(new AstSub{flp, lenp(), makeIntConst(flp, 1)}, intDtp)},
                                32},
                            makeIntConst(flp, '\n')},
                  bitDtp)},
        bitDtp);
    AstNodeStmt* const trimp = new AstAssign{
        flp, lineRef(VAccess::WRITE),
        new AstSubstrN{flp, lineRef(VAccess::READ), makeIntConst(flp, 0),
                       typed(new AstSub{flp, lenp(), makeIntConst(flp, 2)}, intDtp)}};
    return AstNode::addNext<AstNodeStmt, AstNodeStmt>(getp,
                                                      new AstIf{flp, endsLinep, trimp, nullptr});
}

//! `endfile (f)`: the next character is peeked, as $feof is true only after a read hit the end
AstNodeExpr* Lowering::lowerEndfile(const Expr& expr) {
    FileLine* const flp = expr.flp;
    if (expr.args.size() != 1) {
        unsupportedError(flp, "'endfile' with this argument list");
        return nullptr;
    }
    AstVar* const filevarp = textioObject(*expr.args[0], VType::FILE, flp);
    if (!filevarp) return nullptr;
    AstNodeDType* const intDtp = findBasic(flp, VBasicDTypeKwd::INT);
    AstNodeDType* const bitDtp = findBasic(flp, VBasicDTypeKwd::LOGIC);
    AstVar* const charp = textioVar(flp, "peek", intDtp);
    AstVar* const unusedp = textioVar(flp, "unget", intDtp);
    const auto charRef = [&](VAccess access) { return new AstVarRef{flp, charp, access}; };
    addPendingStmt(new AstAssign{flp, charRef(VAccess::WRITE),
                                 new AstFGetC{flp, new AstVarRef{flp, filevarp, VAccess::READ}}});
    AstNodeExpr* const hasCharp = new AstNeq{flp, charRef(VAccess::READ), makeIntConst(flp, -1)};
    hasCharp->dtypep(bitDtp);
    addPendingStmt(
        new AstIf{flp, hasCharp,
                  new AstAssign{flp, new AstVarRef{flp, unusedp, VAccess::WRITE},
                                new AstFUngetC{flp, new AstVarRef{flp, filevarp, VAccess::READ},
                                               charRef(VAccess::READ)}},
                  nullptr});
    AstNodeExpr* const atEndp = new AstEq{flp, charRef(VAccess::READ), makeIntConst(flp, -1)};
    atEndp->dtypep(bitDtp);
    return atEndp;
}

//! `read (l, v)` and `hread (l, v)`: skip blanks, then take the characters of one value
//! from the front of the line (IEEE 1076-2008 16.4)
AstNodeStmt* Lowering::lowerTextRead(const Stmt& stmt, const Expr& call, bool hex) {
    FileLine* const flp = stmt.flp;
    if (call.args.size() != 2 || call.args[1]->kind != Expr::NAME) {
        unsupportedError(flp, std::string{"'"} + (hex ? "hread" : "read")
                                  + "' with this argument list");
        return nullptr;
    }
    AstVar* const linep = textioObject(*call.args[0], VType::LINE, flp);
    AstVar* const targetp = visibleVar(call.args[1]->text);
    VType type;
    if (!linep) return nullptr;
    if (!targetp || !actualType(*call.args[1], type) || !type.dtp
        || !(type.kind == VType::INT || type.kind == VType::LOGIC || type.kind == VType::BIT
             || type.kind == VType::VECTOR)
        || type.typeName == "string") {
        unsupportedError(flp, "'read' into this type");
        return nullptr;
    }
    const bool isInt = type.kind == VType::INT;
    if (isInt && hex) {
        unsupportedError(flp, "'hread' into an integer");
        return nullptr;
    }
    if (hex && (type.kind != VType::VECTOR || type.width % 4 != 0)) {
        unsupportedError(flp, "'hread' into a value whose width is not a multiple of 4");
        return nullptr;
    }
    AstNodeDType* const intDtp = findBasic(flp, VBasicDTypeKwd::INT);
    AstNodeDType* const bitDtp = findBasic(flp, VBasicDTypeKwd::LOGIC);
    const auto typed = [](AstNodeExpr* nodep, AstNodeDType* dtp) {
        nodep->dtypep(dtp);
        return nodep;
    };
    const auto ic = [&](int64_t value) -> AstNodeExpr* { return makeIntConst(flp, value); };
    AstVar* const posp = textioVar(flp, "pos", intDtp);
    AstVar* const lenvarp = textioVar(flp, "len", intDtp);
    AstVar* const accp = textioVar(flp, "value", type.dtp);
    const auto ref = [&](AstVar* varp, VAccess access = VAccess::READ) -> AstNodeExpr* {
        return new AstVarRef{flp, varp, access};
    };
    const auto lineRead = [&]() -> AstNodeExpr* { return ref(linep); };
    const auto assign = [&](AstVar* varp, AstNodeExpr* valuep) -> AstNodeStmt* {
        return new AstAssign{flp, ref(varp, VAccess::WRITE), valuep};
    };
    const auto bump = [&](AstVar* varp, int64_t by) -> AstNodeStmt* {
        return assign(varp, typed(new AstAdd{flp, ref(varp), ic(by)}, intDtp));
    };
    // The character at `pos`, plus an offset
    const auto charAt = [&](AstNodeExpr* indexp) -> AstNodeExpr* {
        return new AstExtend{flp, new AstGetcN{flp, lineRead(), indexp}, 32};
    };
    const auto isChar = [&](AstNodeExpr* charp, int64_t code) -> AstNodeExpr* {
        return typed(new AstEq{flp, charp, ic(code)}, bitDtp);
    };
    const auto both = [&](AstNodeExpr* lhsp, AstNodeExpr* rhsp) -> AstNodeExpr* {
        return typed(new AstLogAnd{flp, lhsp, rhsp}, bitDtp);
    };
    const auto anyOf = [&](AstNodeExpr* lhsp, AstNodeExpr* rhsp) -> AstNodeExpr* {
        return typed(new AstLogOr{flp, lhsp, rhsp}, bitDtp);
    };
    const auto inLine = [&]() -> AstNodeExpr* {
        return typed(new AstLtS{flp, ref(posp), ref(lenvarp)}, bitDtp);
    };
    const auto loop = [&](AstNodeExpr* testp, AstNodeStmt* bodyp) -> AstNodeStmt* {
        AstLoop* const loopp = new AstLoop{flp};
        loopp->addStmtsp(new AstLoopTest{flp, loopp, testp});
        loopp->addStmtsp(bodyp);
        return loopp;
    };
    AstNodeStmt* stmtsp = assign(posp, ic(0));
    const auto add = [&](AstNodeStmt* nodep) {
        stmtsp = AstNode::addNext<AstNodeStmt, AstNodeStmt>(stmtsp, nodep);
    };
    add(assign(lenvarp, new AstLenN{flp, lineRead()}));
    // Blanks and tabs before the value
    add(loop(
        both(inLine(), anyOf(isChar(charAt(ref(posp)), ' '), isChar(charAt(ref(posp)), '\t'))),
        bump(posp, 1)));
    if (isInt) {
        // An optional sign, then decimal digits
        AstVar* const negp = textioVar(flp, "neg", bitDtp);
        add(assign(negp, bitConst(flp, '0')));
        add(new AstIf{flp, both(inLine(), isChar(charAt(ref(posp)), '-')),
                      AstNode::addNext<AstNodeStmt, AstNodeStmt>(assign(negp, bitConst(flp, '1')),
                                                                 bump(posp, 1)),
                      new AstIf{flp, both(inLine(), isChar(charAt(ref(posp)), '+')), bump(posp, 1),
                                nullptr}});
        add(assign(accp, ic(0)));
        AstNodeExpr* const digitp
            = both(inLine(), both(typed(new AstGte{flp, charAt(ref(posp)), ic('0')}, bitDtp),
                                  typed(new AstLte{flp, charAt(ref(posp)), ic('9')}, bitDtp)));
        AstNodeExpr* const nextp
            = typed(new AstAdd{flp, typed(new AstMul{flp, ref(accp), ic(10)}, intDtp),
                               typed(new AstSub{flp, charAt(ref(posp)), ic('0')}, intDtp)},
                    intDtp);
        add(loop(digitp,
                 AstNode::addNext<AstNodeStmt, AstNodeStmt>(assign(accp, nextp), bump(posp, 1))));
        add(new AstIf{flp, ref(negp), assign(accp, typed(new AstNegate{flp, ref(accp)}, intDtp)),
                      nullptr});
    } else {
        // One character per bit, or per hex digit
        const int bitsPer = hex ? 4 : 1;
        const int count = hex ? type.width / 4 : type.width;
        AstVar* const indexp = textioVar(flp, "index", intDtp);
        add(assign(accp, makeVectorConst(flp, type, 0)));
        add(assign(indexp, ic(0)));
        const auto chAt = [&]() -> AstNodeExpr* {
            return charAt(typed(new AstAdd{flp, ref(posp), ref(indexp)}, intDtp));
        };
        AstNodeExpr* digitp = nullptr;
        if (hex) {
            // '0'-'9' are 48-57 and 'A'-'F' or 'a'-'f' are 65-70 or 97-102, whose low four
            // bits are 0-9 and 1-6 (plus 9 for a letter)
            AstNodeExpr* const letterp = typed(
                new AstCond{flp, typed(new AstGt{flp, chAt(), ic('9')}, bitDtp), ic(9), ic(0)},
                intDtp);
            digitp = typed(
                new AstAdd{flp, typed(new AstAnd{flp, chAt(), ic(15)}, intDtp), letterp}, intDtp);
        } else {
            // '1' and the weak 'H' are one; every other character is zero
            digitp = typed(new AstCond{flp,
                                       anyOf(isChar(chAt(), '1'),
                                             anyOf(isChar(chAt(), 'H'), isChar(chAt(), 'h'))),
                                       ic(1), ic(0)},
                           intDtp);
        }
        AstNodeExpr* const shiftedp
            = typed(new AstShiftL{flp, ref(accp), ic(bitsPer), type.width}, type.dtp);
        AstNodeExpr* const mergedp
            = typed(new AstOr{flp, shiftedp, resizeExpr(digitp, type, flp)}, type.dtp);
        add(loop(
            typed(new AstLtS{flp, ref(indexp), ic(count)}, bitDtp),
            AstNode::addNext<AstNodeStmt, AstNodeStmt>(assign(accp, mergedp), bump(indexp, 1))));
        add(assign(posp, typed(new AstAdd{flp, ref(posp), ic(count)}, intDtp)));
    }
    // The rest of the line stays for the next read
    add(assign(linep, new AstSubstrN{flp, lineRead(), ref(posp),
                                     typed(new AstSub{flp, ref(lenvarp), ic(1)}, intDtp)}));
    add(assign(targetp, ref(accp)));
    m_varVals.erase(call.args[1]->text);
    return stmtsp;
}

}  // namespace vhdlnative
