// -*- mode: C++; c-file-style: "cc-mode" -*-
//*************************************************************************
// DESCRIPTION: Verilator: VHDL frontend lowering: shared value types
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
#ifndef VERILATOR_V3VHDLNATIVETYPES_H_
#define VERILATOR_V3VHDLNATIVETYPES_H_

#include "config_build.h"
#include "verilatedos.h"

#include "V3Ast.h"
#include "V3VhdlNativeLower.h"

#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace vhdlnative {

struct VType;
struct ViewInfo;
using VTypeP = std::shared_ptr<VType>;

//! One record element: its bit offset from the least significant bit of the record
struct VField final {
    std::string name;  // Folded
    int offset = 0;  // Bit offset of the element
    int width = 1;  // Bit width of the element
    VTypeP type;  // Subtype of the element
};

//! A list of names shared between copies of a VType, so copying a type stays O(1) and a
//! name lookup is a hash lookup however many names the list holds. The list is built
//! before any lookup and never written, so its name index is built once and shared too.
template <typename T>
class VSharedList final {
    using Vect = std::vector<T>;
    using NameIndex = std::unordered_map<std::string, int>;
    struct Impl final {
        Vect vect;
        mutable NameIndex index;  // Name -> first position, built by ensureIndex
        mutable bool indexed = false;
        static std::string keyOf(const VField& field) { return field.name; }
        static std::string keyOf(const std::string& name) { return name; }
        void ensureIndex() const {
            if (indexed) return;
            index.clear();
            index.reserve(vect.size());
            for (std::size_t position = 0; position < vect.size(); ++position) {
                index.emplace(keyOf(vect[position]), static_cast<int>(position));
            }
            indexed = true;
        }
    };
    std::shared_ptr<Impl> m_implp;  // Null for an empty list

public:
    VSharedList() = default;
    VSharedList(const VSharedList&) = default;
    VSharedList& operator=(const VSharedList&) = default;
    //! Take over a list the caller built
    void assign(Vect values) {
        if (values.empty()) {
            m_implp.reset();
        } else {
            m_implp = std::make_shared<Impl>();
            m_implp->vect = std::move(values);
        }
    }
    //! The list for in-place editing, detached from any other owner
    Vect& mutate() {
        if (!m_implp) {
            m_implp = std::make_shared<Impl>();
        } else if (m_implp.use_count() > 1) {
            m_implp = std::make_shared<Impl>(*m_implp);
        }
        m_implp->indexed = false;
        return m_implp->vect;
    }
    //! Position of the element named `key`, or -1. Identifiers are stored folded, and a
    //! character literal's name keeps its case, so an exact key is what the caller passes.
    int find(const std::string& key) const {
        if (!m_implp) return -1;
        m_implp->ensureIndex();
        const auto found = m_implp->index.find(key);
        return found == m_implp->index.end() ? -1 : found->second;
    }
    std::size_t size() const { return data().size(); }
    bool empty() const { return data().empty(); }
    const T& operator[](std::size_t index) const { return data()[index]; }
    //! The elements, shared with every copy and empty when none wrote any. Callers keep
    //! the reference (and any iterator) for as long as they read, not across a mutate()
    const Vect& data() const {
        static const Vect kEmpty;
        return m_implp ? m_implp->vect : kEmpty;
    }
};

//! VHDL type as it survives into the committed AST
struct VType final {
    enum Kind : uint8_t {
        LOGIC, BIT, BOOLEAN, INT, VECTOR, ARRAY, RECORD, ENUM, REAL, FILE, LINE
    } kind = LOGIC;
    AstNodeDType* dtp = nullptr;  // AST data type of the committed type
    int width = 1;  // Bit width of the type
    VBasicDTypeKwd kwd = VBasicDTypeKwd::LOGIC;  // Keyword of the basic AST data type
    VSigning signing = VSigning::UNSIGNED;  // Signedness of the basic AST data type
    std::string typeName;  // Base type identity for overload resolution
    int left = 0;  // Index range left bound
    int right = 0;  // Index range right bound
    bool ascending = false;  // Index range is `to`, not `downto`
    bool runtimeBounds = false;  // Of a slice with run-time bounds: these count from zero
    bool unconstrainedBase = false;  // ARRAY: the base type's index range is open, as in `<>`
    int intLow = 0;  // INTEGER subtype bounds
    int intHigh = 0;  // Upper bound of the INTEGER subtype
    // Scalar T'left as the model encodes it, where an object with no initializer starts
    // (IEEE 1076-2008 6.4.2.3, 6.4.2.4). A double holds every 32-bit integer exactly.
    double leftValue = 0;
    VTypeP elemp;  // ARRAY: element type
    int elemWidth = 1;  // ARRAY: width of one element
    VSharedList<VField> fields;  // RECORD: most significant element first
    VSharedList<std::string> literals;  // ENUM: literal names in declaration order
    // A mode view declaration: the record is this type and viewp says how each element is driven
    std::shared_ptr<const ViewInfo> viewp;

    //! Position of the element or literal `name`, or -1. The list builds its name index
    //! once and shares it between every copy, so a lookup costs a hash lookup.
    int indexOf(const std::string& name) const {
        if (kind == RECORD) return fields.find(name);
        if (kind == ENUM) return literals.find(name);
        return -1;
    }
    bool declares(const std::string& name) const { return indexOf(name) >= 0; }

    bool isVector() const { return kind == VECTOR || kind == ARRAY; }
    bool isInt() const { return kind == INT; }
    bool isSigned() const { return signing == VSigning::SIGNED; }
    //! A VHDL array type, as opposed to a numeric_std unsigned/signed vector
    bool isVhdlArray() const {
        return signing == VSigning::NOSIGN && (kind == VECTOR || kind == ARRAY);
    }
    //! A predefined 1-D array type such as std_logic_vector or bit_vector (or a
    //! user-declared array of a one-bit element, which compares the same way)
    bool isPredefinedVector() const {
        return (kind == VECTOR && signing == VSigning::NOSIGN)
               || (kind == ARRAY && signing == VSigning::NOSIGN && elemWidth == 1);
    }
    //! Number of elements of an array, or 1 for a scalar
    int length() const {
        if (!isVector()) return 1;
        // An ascending range that ends below its start (or a descending one that ends
        // above it) has no elements: IEEE 1076-2008 5.2.1 calls it a null range
        if (ascending ? right < left : right > left) return 0;
        return std::abs(left - right) + 1;
    }
    //! Bit offset of a declared array index from the least significant element;
    //! the right bound is the least significant element in either direction
    int indexOffset(int index) const { return ascending ? right - index : index - right; }
};

//! An interface view of a record: one leaf for each scalar-mode element, however deep it is
//! nested in views of records and arrays of records. A leaf is a port of its own.
struct ViewInfo final {
    //! One step from the viewed object to a leaf: a record element or an array index
    struct Step final {
        std::string name;  // Folded element name; unused for an index
        bool isIndex = false;
        int64_t index = 0;
    };
    struct Leaf final {
        std::vector<Step> path;  // From the viewed object down to the leaf
        VDirection dir;  // Direction seen from the entity that declares the port
        int offset = 0;  // Bit offset of the leaf in the viewed object
        int width = 1;  // Bit width of the leaf
        AstNodeDType* dtp = nullptr;  // Data type of the leaf, null when it is unconstrained
    };
    std::vector<Leaf> leaves;  // In the order the view declares them
    //! The view seen from the other end of the connection
    ViewInfo converse() const {
        ViewInfo out = *this;
        for (Leaf& leaf : out.leaves) {
            if (leaf.dir.isInput()) {
                leaf.dir = VDirection::OUTPUT;
            } else if (leaf.dir.isOutput()) {
                leaf.dir = VDirection::INPUT;
            }
        }
        return out;
    }
};

//! Code of a control character named by an enumeration literal of the predefined
//! `character` type (IEEE 1076-2008 16.3), or -1 when the lower-cased name is not one
int controlCharacterCode(const std::string& name);
//! The image of a character: its literal, or the name of a control character
std::string characterImage(int code);
bool baseTypesRelated(const std::string& a, const std::string& b);
bool arrayBaseTypesRelated(const std::string& a, const std::string& b);
bool literalIntegerExpr(const Expr& expr);
bool discreteSelectorType(const VType& type);
bool charLiteralFits(const VType& target, char ch);

}  // namespace vhdlnative
#endif  // Guard
