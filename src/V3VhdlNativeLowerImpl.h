// -*- mode: C++; c-file-style: "cc-mode" -*-
//*************************************************************************
// DESCRIPTION: Verilator: VHDL frontend lowering: internal declarations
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
#ifndef VERILATOR_V3VHDLNATIVELOWERIMPL_H_
#define VERILATOR_V3VHDLNATIVELOWERIMPL_H_

#include "config_build.h"
#include "verilatedos.h"

#include "V3Global.h"
#include "V3VhdlNativeLower.h"
#include "V3VhdlNativeTypes.h"

#include <array>
#include <cstdio>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace vhdlnative {

//! Maximum iterations folded out of a static loop or generate
static constexpr int64_t MAX_FOLD_ITERATIONS = 4096;
//! Maximum loop iterations one function call runs in place (Lowering::execFuncStatic)
static constexpr int64_t MAX_EXEC_ITERATIONS = 1 << 20;
//! Placeholder of the first run-time origin of an index range (Lowering::m_origins)
static constexpr int64_t FIRST_ORIGIN = 1713500000;
//! Distance between two placeholders, which bounds the length of the ranges
static constexpr int64_t ORIGIN_SPAN = 1 << 16;
static constexpr int MAX_RECURSION_DEPTH = 64;  // Nested inlinings of one function
//! Largest value of a function local kept as an expression where its call has a statement
//! sink; a larger one is held in a temporary
static constexpr int MAX_LOCAL_VALUE_NODES = 32;
//! Largest tracked variable value, in expression nodes; a variable that reads itself in
//! each assignment would otherwise double its tracked value per statement
static constexpr std::size_t MAX_TRACKED_VALUE_NODES = 256;
//! Maximum width of a constant folded into a memory image
static constexpr int MAX_FOLD_CONST_WIDTH = 1 << 20;
//! Maximum width of one array object, so a size the model cannot hold fails at its declaration
static constexpr int64_t MAX_TYPE_WIDTH = 1 << 28;
//! Maximum number of values an integer choice range expands to; a wider one is a comparison,
//! so a design with many wide ranges does not turn into that many case items
static constexpr int64_t MAX_EXPANDED_RANGE_VALUES = 16;
//! Maximum number of case items one choice range expands to on any other selector
static constexpr int64_t MAX_CHOICE_RANGE_VALUES = 1 << 16;
//! Maximum AST cost of the element writes folded into one function body
static constexpr int64_t MAX_FOLD_WRITE_COST = 1 << 18;

struct AliasInfo final {
    const Expr* designatorp = nullptr;  // Aliased object, slice or subprogram
    VType type;  // Subtype of the alias; see hasType
    bool hasType = false;  // The alias has a subtype indication
    // Where the designator is written, which gives its names their meaning
    std::string unit;  // Package that publishes the alias, or empty
    int part = -1;  // Index in m_localParts of the nested part that declares it, or -1
    bool inlined = false;  // An inlined body declares it, whose scope is the current one
};

//! A signal a package declares. The variable lives in the package's own module, so
//! every unit that sees the signal reads and drives that one variable.
struct PackageSignal final {
    AstVar* varp = nullptr;  // The signal
    AstPackage* pkgp = nullptr;  // Package holding the signal
    VType type;  // Resolved type of the signal
};

struct PackageInfo final {
    std::map<std::string, AliasInfo> aliases;  // Aliases by folded name
    std::map<std::string, PackageSignal> signals;  // Signals by folded name
    std::map<std::string, VType> types;  // Declared types by folded name
    std::map<std::string, int64_t> consts;  // Integer constants by folded name
    std::map<std::string, AstConst*> constValues;  // Typed constants by folded name
    std::map<std::string, VType> constTypes;  // Type of each typed constant
    std::map<std::string, AstConst*> enumConsts;  // Enumeration literals by folded name
    std::set<std::string> ambiguousLiterals;  // Literals declared by more than one type
    std::map<std::string, double> realConsts;  // Elaboration-time reals, by folded name
    std::vector<const SubprogramDecl*> subprograms;  // Prototypes and bodies, by declaration
    std::map<std::string, const ComponentDecl*> components;  // Folded name -> declaration
    std::vector<std::pair<std::string, std::string>> uses;  // Packages its `use` made visible
    std::vector<const AliasDecl*> subprogramAliases;  // Synonyms, re-registered on import
    std::vector<std::unique_ptr<AstConst>> owned;  // Owns the constants above
    std::set<std::string> declared;  // Names the specification declares, which are the public ones
    // What only the body declares: visible in the package's own bodies and to no user of the
    // package (IEEE 1076-2008 12.2)
    std::unique_ptr<PackageInfo> privatep;
};

struct PackageTable::Impl final {
    std::map<std::string, PackageInfo> packages;  // Folded package name -> contents
};

//! Statically bound value of one generic actual
struct GenericBinding final {
    bool isInt = false;  // Value is an integer, in intValue
    int64_t intValue = 0;  // Integer value, when isInt
    bool isReal = false;  // Value is a real, in realValue
    double realValue = 0.0;  // Real value, when isReal
    bool isString = false;  // Value is a string, in stringValue
    std::string stringValue;  // String value, when isString
    bool isType = false;  // Actual is a type mark, in typeValue
    VType typeValue;  // The actual type mark of a generic type parameter
    bool hasValueType = false;  // Whether valueType is set
    VType valueType;  // The declared type, specialized by the actual's bounds
    AstConst* valuep = nullptr;  // Typed constant; cloned when registered, else owned here
    const SubprogramDecl* subp = nullptr;  // The actual of a generic subprogram parameter
};
using GenericBindings = std::map<std::string, GenericBinding>;

//! A serial no layer ever reuses, so an identity names a layer even after it is freed.
//! Serials start at 1: 0 is the identity of a table with no frozen entries.
inline size_t nextLayerSerial() {
    static size_t next = 1;
    return next++;  // The lowerer is single-threaded
}

//! A table whose snapshot costs O(written): the entries in force are an immutable chain of
//! layers plus an overlay of entries written since the last snapshot. A snapshot moves the
//! overlay into a new layer the snapshot and the table share, so neither copies entries.
template <typename Map>
class LayeredMap final {
public:
    using Key = typename Map::key_type;
    using Value = typename Map::mapped_type;

    using Entry = typename Map::value_type;  //!< A key and its value, as find returns it
    using const_iterator = const Entry*;  //!< find result; null is end()

    LayeredMap() = default;

    //! The entry `key` names, or end() if the table has none
    const_iterator find(const Key& key) const {
        const auto overlayIt = m_overlay.find(key);
        if (overlayIt != m_overlay.end()) return &*overlayIt;
        if (m_erased.count(key)) return end();
        for (const Layer* layerp = m_basep.get(); layerp; layerp = layerp->parentp.get()) {
            const auto it = layerp->entries.find(key);
            if (it != layerp->entries.end()) return &*it;
            if (layerp->erased.count(key)) return end();
        }
        return end();
    }
    static constexpr const_iterator end() { return nullptr; }
    size_t count(const Key& key) const { return find(key) ? 1 : 0; }
    //! A writable entry, seeded with the value the table shows so that a caller mutating
    //! it through the reference builds on that value; an erased key has none to seed from
    Value& operator[](const Key& key) {
        const auto overlayIt = m_overlay.find(key);
        if (overlayIt != m_overlay.end()) return overlayIt->second;
        const_iterator const basep = find(key);
        Value& value
            = basep ? m_overlay.emplace(key, basep->second).first->second : m_overlay[key];
        m_erased.erase(key);
        return value;
    }
    void erase(const Key& key) {
        m_overlay.erase(key);
        if (find(key)) m_erased.insert(key);
    }
    void clear() {
        m_basep.reset();
        m_overlay.clear();
        m_erased.clear();
    }
    //! Whether a write since the last snapshot has not been frozen yet
    bool pending() const { return !m_overlay.empty() || !m_erased.empty(); }
    //! Snapshot the entries in force; this table and the snapshot both continue from them
    LayeredMap snapshot() {
        LayeredMap snap;
        if (m_overlay.empty() && m_erased.empty()) {
            snap.m_basep = m_basep;  // Nothing was written since the last snapshot
            return snap;
        }
        auto layerp = std::make_shared<Layer>();
        layerp->serial = nextLayerSerial();
        layerp->parentp = std::move(m_basep);
        layerp->entries = std::move(m_overlay);
        layerp->erased = std::move(m_erased);
        layerp->depth = (layerp->parentp ? layerp->parentp->depth : 0) + 1;
        if (layerp->depth > MAX_LAYERS) {
            // Lookups walk the chain, so collapse it before it grows long. The collapsed
            // chain stays owned here: an entry pointer taken before this snapshot must
            // not dangle.
            auto flattenedp = std::make_shared<Layer>();
            flattenedp->serial = nextLayerSerial();
            flattenedp->entries = layerp->merge();
            flattenedp->retiredp = std::move(layerp);
            layerp = std::move(flattenedp);
        }
        m_basep = layerp;
        snap.m_basep = std::move(layerp);
        m_overlay.clear();
        m_erased.clear();
        return snap;
    }
    //! Visit every entry in force, in key order. `fn` must not keep a reference to an
    //! entry: the merged view it walks is a temporary.
    template <typename Fn>
    void forEach(Fn fn) const {
        const Map merged = materialize();
        for (const auto& entry : merged) fn(entry);
    }
    //! Identity of the frozen entries: equal only for tables that share them, and never
    //! reused by a later layer, so a freed layer cannot impersonate one
    size_t identity() const { return m_basep ? m_basep->serial : 0; }
    //! The entries in force, in key order
    Map materialize() const {
        Map merged = m_basep ? m_basep->merge() : Map{};
        for (const Key& key : m_erased) merged.erase(key);
        for (const auto& entry : m_overlay) merged[entry.first] = entry.second;
        return merged;
    }

private:
    struct Layer final {
        std::shared_ptr<const Layer> parentp;  // Entries this layer was written over
        //! The chain this layer collapsed, kept alive so pointers into it stay valid
        std::shared_ptr<const Layer> retiredp;
        size_t serial = 0;  // Identity of this layer, unique for the whole run
        Map entries;  // Entries written since the parent
        std::set<Key> erased;  // Keys this layer hides from the parent
        int depth = 1;  // Layers to the root of the chain
        //! The entries of this layer's chain, in key order
        Map merge() const {
            std::vector<const Layer*> chain;
            for (const Layer* layerp = this; layerp; layerp = layerp->parentp.get()) {
                chain.push_back(layerp);
            }
            Map merged;
            std::set<Key> shadowed;
            for (const Layer* layerp : chain) {
                for (const auto& entry : layerp->entries) {
                    if (!shadowed.count(entry.first)) merged.emplace(entry.first, entry.second);
                }
                for (const auto& entry : layerp->entries) shadowed.insert(entry.first);
                shadowed.insert(layerp->erased.begin(), layerp->erased.end());
            }
            return merged;
        }
    };
    static constexpr int MAX_LAYERS = 32;  // A deeper chain is collapsed at the next snapshot
    std::shared_ptr<const Layer> m_basep;  // Entries frozen by earlier snapshots
    Map m_overlay;  // Entries written since the last snapshot
    std::set<Key> m_erased;  // Keys erased from the layers
};

//! The set counterpart of LayeredMap
template <typename Set>
class LayeredSet final {
public:
    using Key = typename Set::value_type;

    LayeredSet() = default;

    size_t count(const Key& key) const {
        if (m_inserted.count(key)) return 1;
        if (m_erased.count(key)) return 0;
        for (const Layer* layerp = m_basep.get(); layerp; layerp = layerp->parentp.get()) {
            if (layerp->entries.count(key)) return 1;
            if (layerp->erased.count(key)) return 0;
        }
        return 0;
    }
    template <typename It>
    void insert(It first, It last) {
        for (; first != last; ++first) insert(*first);
    }
    void insert(const Key& key) {
        m_erased.erase(key);
        m_inserted.insert(key);
    }
    void erase(const Key& key) {
        m_inserted.erase(key);
        if (count(key)) m_erased.insert(key);
    }
    void clear() {
        m_basep.reset();
        m_inserted.clear();
        m_erased.clear();
    }
    //! Whether a write since the last snapshot has not been frozen yet
    bool pending() const { return !m_inserted.empty() || !m_erased.empty(); }
    LayeredSet snapshot() {
        LayeredSet snap;
        if (m_inserted.empty() && m_erased.empty()) {
            snap.m_basep = m_basep;
            return snap;
        }
        auto layerp = std::make_shared<Layer>();
        layerp->serial = nextLayerSerial();
        layerp->parentp = std::move(m_basep);
        layerp->entries = std::move(m_inserted);
        layerp->erased = std::move(m_erased);
        layerp->depth = (layerp->parentp ? layerp->parentp->depth : 0) + 1;
        if (layerp->depth > MAX_LAYERS) {
            auto flattenedp = std::make_shared<Layer>();
            flattenedp->serial = nextLayerSerial();
            flattenedp->entries = layerp->merge();
            flattenedp->retiredp = std::move(layerp);
            layerp = std::move(flattenedp);
        }
        m_basep = layerp;
        snap.m_basep = std::move(layerp);
        m_inserted.clear();
        m_erased.clear();
        return snap;
    }
    //! Identity of the frozen entries: equal only for tables that share them, and never
    //! reused by a later layer, so a freed layer cannot impersonate one
    size_t identity() const { return m_basep ? m_basep->serial : 0; }
    //! The entries in force, in key order
    Set materialize() const {
        Set merged = m_basep ? m_basep->merge() : Set{};
        for (const Key& key : m_erased) merged.erase(key);
        merged.insert(m_inserted.begin(), m_inserted.end());
        return merged;
    }

private:
    struct Layer final {
        std::shared_ptr<const Layer> parentp;  // Entries this layer was written over
        //! The chain this layer collapsed, kept alive so pointers into it stay valid
        std::shared_ptr<const Layer> retiredp;
        size_t serial = 0;  // Identity of this layer, unique for the whole run
        Set entries;  // Entries written since the parent
        std::set<Key> erased;  // Keys this layer hides from the parent
        int depth = 1;  // Layers to the root of the chain
        Set merge() const {
            std::vector<const Layer*> chain;
            for (const Layer* layerp = this; layerp; layerp = layerp->parentp.get()) {
                chain.push_back(layerp);
            }
            Set merged;
            std::set<Key> shadowed;
            for (const Layer* layerp : chain) {
                for (const Key& key : layerp->entries) {
                    if (!shadowed.count(key)) merged.insert(key);
                }
                shadowed.insert(layerp->entries.begin(), layerp->entries.end());
                shadowed.insert(layerp->erased.begin(), layerp->erased.end());
            }
            return merged;
        }
    };
    static constexpr int MAX_LAYERS = 32;  // A deeper chain is collapsed at the next snapshot
    std::shared_ptr<const Layer> m_basep;  // Entries frozen by earlier snapshots
    Set m_inserted;  // Entries written since the last snapshot
    std::set<Key> m_erased;  // Keys erased from the layers
};

class Lowering final {
    AstNetlist* const m_rootp;  // Netlist to emit into
    AstModule* m_modp = nullptr;  // Module being emitted
    struct VarInfo final {
        AstVar* varp = nullptr;  // Signal or variable this name denotes
        VType type;  // Resolved type of the name
        bool constant = false;  // A constant with a value only elaboration gives
    };
    struct ScopeSave;
    //! A visible subprogram: its declaration and whether a process declared it
    struct SubprogramRef final {
        const SubprogramDecl* declp = nullptr;  // Declaration of the subprogram
        int part = -1;  // Index in m_localParts of the nested part that declares it, or -1
        int frame = -1;  // Active inline frame that owns it, or -1
        bool imported = false;  // Came from another unit, so a local homograph hides it
        bool ownSpec = false;  // This unit's own specification: the body completes it
        std::string unit;  // Package or package instance that publishes it, or empty
        //! What its body sees where a declarative part of an entity or process declares it.
        //! The actual of a generic subprogram points into the lowering of the parent.
        const ScopeSave* scopep = nullptr;
    };
    //! Module-level declarations a process hides, restored when it ends
    struct ScopeSave final {
        LayeredMap<std::map<std::string, VarInfo>> scope;  // Visible signals and ports
        LayeredMap<std::map<std::string, int64_t>> consts;  // Integer constants
        // Integer constants visible while registering types
        LayeredMap<std::map<std::string, int64_t>> preConsts;
        LayeredMap<std::map<std::string, double>> realConsts;  // Real constants
        LayeredMap<std::map<std::string, VType>> types;  // Declared types by folded name
        LayeredSet<std::set<std::string>> ambiguousTypes;  // Type names from two packages
        // Objects more than one use clause made visible, and the package each name came from
        LayeredSet<std::set<std::string>> ambiguousObjects;
        LayeredMap<std::map<std::string, std::string>> objectFrom;
        LayeredSet<std::set<std::string>> ambiguousLiterals;  // Literals from two types
        LayeredSet<std::set<std::string>> useImported;  // Names a use clause made visible
        LayeredMap<std::map<std::string, AstConst*>> constValues;  // Typed constants
        LayeredMap<std::map<std::string, VType>> constTypes;  // Type of each typed constant
        LayeredMap<std::map<std::string, AstConst*>> enumConsts;  // Enumeration literals
        // Visible subprograms by folded name
        LayeredMap<std::map<std::string, std::vector<SubprogramRef>>> subprograms;
        // Visible component declarations by folded name
        LayeredMap<std::map<std::string, const ComponentDecl*>> components;
        LayeredSet<std::set<std::string>> stdUses;  // Standard packages the clause names
        LayeredMap<std::map<std::string, AliasInfo>> aliases;  // Visible aliases
        LayeredSet<std::set<std::string>> imported;  // Names that came from a used package
    };
    //! What the bodies of a package see, valid only for the exports it came from
    struct PackageScope final {
        size_t serial = 0;  // Exports serial of the package table when it was built
        ScopeSave scope;  // The declarations a body of the package sees
    };
    //! One name bound during subprogram inlining: an expression value, or an lvalue
    struct InlineBinding final {
        AstNodeExpr* exprp = nullptr;  // Bound expression; cloned at each use
        bool lvalue = false;  // exprp denotes a writable location (an out/inout parameter)
        bool readable = true;  // False for an out signal parameter, whose reads are rejected
        VType type;  // Resolved type of the bound value, for attributes of the name
        AstVar* materializedp = nullptr;  // A local held by a real variable, not an expression
        bool constant = false;  // An in parameter, which the body may not assign
    };
    using InlineEnv = std::map<std::string, InlineBinding>;  // Bindings while inlining
    using InlineCont = std::function<AstNodeExpr*(InlineEnv&)>;  // Continuation for inlining
    //! Continuations of active static function loops, for labeled exit/next
    struct FuncLoopTarget final {
        std::string label;  // Loop label, empty when unlabeled
        const InlineCont* nextp = nullptr;  // Continue with the following iteration
        const InlineCont* exitp = nullptr;  // Continue after the loop
    };
    //! An active inlining: the body, the scope its callee captures, and its bindings
    struct InlineFrame final {
        const SubprogramDecl* declp = nullptr;  // The subprogram body being inlined
        ScopeSave liveScope;  // Grows with procedure locals
        InlineEnv* envp = nullptr;  // Bindings of this inlining
        //! Structure of the array the body returns, when every return agrees on it
        VType returnedType = VType{};
        bool hasReturnedType = false;
        bool returnedTypeMixed = false;  // Two returns gave arrays of different shape
    };
    //! Active bindings, referenced before the scope tables: a callee owns its map while
    //! its body lowers, so nested lowering sees it
    InlineEnv m_ownEnv;  // Bindings outside any inlining: always empty
    InlineEnv* m_inlinep = &m_ownEnv;  // Bindings of the innermost active inlining
    InlineEnv& activeEnv() { return *m_inlinep; }
    const InlineEnv& activeEnv() const { return *m_inlinep; }
    std::deque<InlineFrame> m_inlineFrames;  // Active inlinings, innermost last
    // Loops of the active static function inlinings, innermost last
    std::vector<FuncLoopTarget> m_funcLoopTargets;
    std::set<const SubprogramDecl*> m_inlineBodies;  // Recursion guard of procedures
    std::map<const SubprogramDecl*, int> m_functionDepth;  // Active inlinings of a function
    std::set<std::string> m_foldedLines;  // Names of the line locals of folded functions
    int m_recursiveCalls = 0;  // Recursive inlinings under the outermost call
    //! Cost of the element writes folded into one inlined body; each rebuilds the local value
    int64_t m_funcWriteCost = 0;
    //! How a statement run in place by execFuncStatic ended
    enum class FuncExec : uint8_t { NORMAL, EXIT, NEXT, RETURN, ABORT };
    int64_t m_execIterations = 0;  // Loop iterations run in place under the outermost call
    std::string m_execLabel;  // Loop label of the EXIT/NEXT being taken, empty for innermost
    AstNodeExpr* m_execResultp = nullptr;  // Value of the RETURN being taken
    // Visible subprograms by folded name
    LayeredMap<std::map<std::string, std::vector<SubprogramRef>>> m_subprograms;
    // Visible components by folded name
    LayeredMap<std::map<std::string, const ComponentDecl*>> m_components;
    int m_concurrentProc = 0;  // Lowering a concurrent procedure call body
    bool m_passive = false;  // Lowering the entity statement part, which may not assign
    ScopeSave m_moduleScope;  // Module declarative part, hidden by processes
    //! Scopes of the enclosing block, generate and process declarative parts, innermost last;
    //! a subprogram such a part declares evaluates against it
    std::deque<ScopeSave> m_localParts;
    //! Subprograms bound to this unit's generics, by the folded name of the generic
    std::map<std::string, SubprogramRef> m_genericActuals;
    int m_procVarSeq = 0;  // Disambiguates procedure local variables
    const VType* m_funcRetp = nullptr;  // Return-type context for function bodies
    // Signals and ports by folded name
    LayeredMap<std::map<std::string, VarInfo>> m_scope;
    //! Statements produced while lowering an expression, emitted before the statement
    AstNodeStmt* m_pendingStmtp = nullptr;
    //! Whether this point has a statement sink, so a local array can become a variable
    bool m_materializeLocals = false;
    int m_localVarSeq = 0;  // Distinguishes materialized locals of separate calls
    //! Non-zero while the evaluator lowers several continuations of one statement
    int m_runtimeBranchDepth = 0;
    int m_unusedDepth = 0;  // For a scope that has to exist unconditionally
    struct RuntimeBranchScope final {
        int& depth;  // Counter incremented while this scope is alive
        explicit RuntimeBranchScope(int& d)
            : depth(d) {
            ++depth;
        }
        ~RuntimeBranchScope() { --depth; }
    };
    void addPendingStmt(AstNodeStmt* nodep) {
        m_pendingStmtp = m_pendingStmtp
                             ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(m_pendingStmtp, nodep)
                             : nodep;
    }
    AstNodeStmt* takePendingStmts() {
        AstNodeStmt* const pendingp = m_pendingStmtp;
        m_pendingStmtp = nullptr;
        return pendingp;
    }
    //! Prepend the statements an inlined call produced to `bodyp`
    AstNodeStmt* takePendingFor(AstNodeStmt* bodyp) {
        AstNodeStmt* const pendingp = takePendingStmts();
        if (!pendingp) return bodyp;
        return bodyp ? AstNode::addNext<AstNodeStmt, AstNodeStmt>(pendingp, bodyp) : pendingp;
    }
    void discardPendingStmts() {
        if (m_pendingStmtp) m_pendingStmtp->deleteTree();
        m_pendingStmtp = nullptr;
    }
    // Symbolic values of process variables, for slice widths from their relations
    std::map<std::string, ExprP> m_varVals;
    LayeredMap<std::map<std::string, int64_t>> m_consts;  // Integer constants by name
    //! Integer constants needed while registering types, before full declaration emission
    LayeredMap<std::map<std::string, int64_t>> m_preConsts;
    //! Elaboration-time real constants by folded name
    LayeredMap<std::map<std::string, double>> m_realConsts;
    //! A package specification constant whose initializer calls a subprogram with no body
    //! yet: the body's pass completes it
    struct DeferredConst final {
        // Declared (folded, spelling) names
        std::vector<std::pair<std::string, std::string>> names;
        const TypeSpec* typep = nullptr;  // Declared subtype indication
        const Expr* initp = nullptr;  // Initial value expression
        FileLine* flp = nullptr;  // Source location
        std::string owner;  // Unit that declared it: only that unit completes it
    };
    //! An object whose value before its first driver depends on what drives it
    struct DefaultObject final {
        AstVar* varp;
        VType type;
        AstNodeStmt* initp;  // Assignment of a port's declared default, null for the implicit one
    };
    std::vector<DefaultObject> m_defaultObjects;  // Of the module, until its drivers are known
    std::unordered_set<const AstNode*> m_concurrentCalls;  // Processes of concurrent calls
    // Package constants whose initialization is deferred
    std::vector<DeferredConst> m_deferredConsts;
    std::string m_unitName;  // Unit being emitted, which owns its deferred constants
    //! Counts the packages emitted into the table, so a frozen inline visibility of one
    //! knows whether the package exports changed after it was taken
    size_t m_packageSerial = 1;
    int m_blockDepth = 0;  // Block statements around the construct being emitted
    std::string m_entityName;  // Folded name of the entity whose architecture is emitted
    //! A pure function call the elaboration-time folders are evaluating: its formals
    //! bound to the values of the actuals, plus the declaration to stop a body folding
    //! into itself. Only the innermost frame is in scope and every actual is already
    //! valued, so an evaluation over a body cannot re-enter itself. Pushed and popped
    //! around one evaluation, so this is empty outside a fold.
    struct PureCall final {
        std::map<std::string, ExprP> args;  // Formal values bound to the actuals, by folded name
        const SubprogramDecl* subp = nullptr;  // Subprogram being folded
        ScopeSave callerScope;  // Restored when the fold ends
        InlineEnv* callerInlinep = nullptr;  // Bindings restored when the fold ends
    };
    mutable std::vector<PureCall> m_pureCalls;  // Pure calls being folded, innermost last
    LayeredMap<std::map<std::string, VType>> m_types;  // Declared types by folded name
    //! A type the declarative part deferred, with the sequence number of the part that
    //! deferred it: `resolveType` registers one at its first use, once the emitter has
    //! computed the constant its constraint names, and only its own part may finish it
    struct DeferredType final {
        const TypeDecl* declp;  // Type declaration that was deferred
        size_t seq;  // Sequence number of the part that deferred it
    };
    std::map<std::string, DeferredType> m_deferredTypes;  // Deferred types by folded name
    size_t m_deferSeq = 0;  // Sequence number of the part being registered
    LayeredMap<std::map<std::string, AstConst*>> m_constValues;  // Typed constants
    LayeredMap<std::map<std::string, VType>> m_constTypes;  // Type of each typed constant
    //! The generic bindings of the instance whose port map lowers, so a port default
    //! that names the entity's own generics sees the values this instance binds
    GenericBindings m_instanceBindings;
    //! One value inside a subprogram that reads a file at elaboration
    struct FileVal final {
        int64_t i = 0;  // INTEGER value, or a line's read cursor
        int width = 0;  // Width of a vector value
        std::string bits;  // Vector value, most significant bit first
        std::string text;  // STRING or LINE value
        std::map<size_t, std::string> elems;  // Image elements by index
    };
    struct FileReader final {
        std::ifstream in;  // Stream reading the file
        bool eof = false;  // End of file reached
    };
    using FileVals = std::map<std::string, FileVal>;
    using FileReaders = std::map<std::string, FileReader>;
    AstNodeExpr* evalFileInit(const SubprogramDecl& subp, const Expr& call, const ScopeSave& base);
    bool evalFileExpr(const Expr& expr, FileVal& out, FileVals& vals, FileReaders& files);
    bool evalFileStmts(const std::vector<StmtP>& stmts, FileVal& result, bool& returned,
                       bool& exited, FileVals& vals, FileReaders& files);
    bool fileAssign(const Stmt& stmt, FileVal& value, FileVals& vals, FileReaders& files);
    bool fileCall(const Stmt& stmt, FileVals& vals, FileReaders& files);
    LayeredMap<std::map<std::string, AstConst*>> m_enumConsts;  // Enumeration literals
    std::vector<std::unique_ptr<AstConst>> m_ownedConsts;  // Owns constants in the tables
    struct Edge final {
        AstVar* varp = nullptr;  // Signal whose edge is tested
        VEdgeType type = VEdgeType::ET_CHANGED;  // Edge kind tested on varp
    };
    std::vector<Edge> m_edges;  // Clock edges collected while lowering a process
    bool m_initial = false;  // Emitting the time-zero evaluation
    //! The process has one sensitivity signal, so it runs on every event of that signal
    //! and an edge call is that signal's level rather than a constant
    bool m_edgeAsLevel = false;
    //! The process has several sensitivity signals, so an edge call must compare the
    //! signal with its value at the previous run of the process
    bool m_edgeAsPrev = false;
    //! Order previous-value variables by source position, then name, for stable emission
    struct AstVarLess final {
        bool operator()(const AstVar* const ap, const AstVar* const bp) const {
            const int cmp = ap->fileline()->operatorCompare(*bp->fileline());
            if (cmp != 0) return cmp < 0;
            if (ap->name() != bp->name()) return ap->name() < bp->name();
            return std::less<const AstVar*>{}(ap, bp);
        }
    };
    std::map<AstVar*, AstVar*, AstVarLess> m_edgePrevVars;  // Edge signal -> its previous value
    int m_edgeSeq = 0;  // Disambiguates the previous-value variables
    bool m_prevTracked = false;  // The process body being lowered updates the previous values
    //! Set while a wait process lowers its body: a bare `wait;` reached at run time
    //! sets this flag, which gates every later activation
    AstVar* m_suspendFlagp = nullptr;
    AstVar* m_deltaTogglep = nullptr;  // Resumes the process being lowered from a zero wait
    //! Set while a process with several waits lowers: each wait becomes a timing control
    //! in place
    bool m_seqWait = false;
    //! The waits and 'event reads of the wait process being lowered
    struct WaitEvents final {
        std::map<AstVar*, AstVar*, AstVarLess> flags;  // Signal -> its 'event, null if constant
        // Timing control of each wait of a repeating process, and whether it is `for 0`
        std::vector<std::pair<AstNode*, bool>> waits;
        bool inCondition = false;  // The wait condition being lowered reads an 'event
    };
    WaitEvents* m_waitEvents = nullptr;
    bool m_inWaitCond = false;  // Lowering the condition that names a wait's sensitivity
    //! Set each 'event flag at every wait; false after a diagnostic
    bool emitEventFlags(FileLine* flp, const WaitEvents& events, const AstNode* rootp);
    bool checkConditionEvent(FileLine* flp, const AstSenItem* itemsp);
    bool mixedEventCondition(const Expr& condition) const;
    AstNodeExpr* waitEvent(FileLine* flp, AstVar* varp);
    //! Nesting of if branches that a condition over elaboration constants guards but the
    //! frontend could not fold: such a branch may never run, so a length mismatch in it is
    //! a run-time matter
    int m_unfoldedBranch = 0;
    // Whether a port or generic of the unit takes its index range from the actual
    bool m_actualDirection = false;
    int m_varSeq = 0;  // Disambiguates a process's own variables module-wide
    //! Active loop, with the flags its exit/next conditions latch
    struct LoopFrame final {
        AstVar* exitp = nullptr;  // Set when an exit condition fired
        AstVar* nextp = nullptr;  // Set when a next condition fired
        std::string label;  // Loop label, empty when unlabeled
        bool guard = false;  // The body uses exit/next, so statements need guarding
    };
    std::vector<LoopFrame> m_loops;  // Active loops, innermost last
    //! Subprogram body being expanded as statements, where a return lands
    struct ReturnFrame final {
        AstVar* resultp;  // Result variable of a function, null for a procedure
        VType type;  // Type of the result
        AstVar* flagp;  // Set by a return inside a loop of this body, once one is lowered
        std::size_t loopBase;  // Loops of this body start at this depth of m_loops
        bool function;  // The body returns a value
        bool sized;  // The result type is the declared one
    };
    AstVar* newResultVar(FileLine* flp, const std::string& name, const VType& type);
    std::vector<ReturnFrame> m_retFrames;
    int m_loopSeq = 0;  // Disambiguates the loop flag variables
    int m_genSeq = 0;  // Disambiguates sibling generate bodies
    std::string m_genSuffix;  // Suffix for names created inside a generate
    const ModuleMap* m_modulesp = nullptr;  // Modules of the instantiated entities
    const PackageTable::Impl* m_packagesp = nullptr;  // Packages visible to this unit
    AstPackage* m_pkgp = nullptr;  // Package whose signals are being emitted
    std::map<std::string, PackageSignal> m_packageSignals;  // Signals of the package emitted
    LayeredSet<std::set<std::string>> m_imported;  // Names that came from a used package
    // Names a `use` clause or a selected name made visible; a package does not re-export
    // them (IEEE 1076-2008 12.4)
    LayeredSet<std::set<std::string>> m_useImported;
    // Package that made each imported object name visible, so a second package's
    // homograph of that name is caught (IEEE 1076-2008 12.4)
    LayeredMap<std::map<std::string, std::string>> m_objectFrom;
    // Names more than one `use` clause made visible; a reference to one is an error
    LayeredSet<std::set<std::string>> m_ambiguousObjects;
    std::map<std::string, PackageScope> m_packageScopes;  // Built by packageScope
    std::map<const EntityUnit*, ScopeSave> m_entityScopes;  // Built by entityScope
    LayeredSet<std::set<std::string>> m_ambiguousTypes;  // Type names from two packages
    LayeredSet<std::set<std::string>> m_ambiguousLiterals;  // Literals from two types
    //! Standard packages the unit's `use` clauses name, as `pkg` for `.all` or `pkg.decl`
    LayeredSet<std::set<std::string>> m_stdUses;
    //! Element structure of an array dtype, including a function result's return type
    std::map<AstNodeDType*, VType> m_arrayDtypes;
    //! The low bounds that are only known at run time of formals whose actual is a slice
    //! `v(i to i + 3)`. A folded integer near the placeholder of an origin is that origin
    //! plus a constant, so the bounds and what is computed from them stay static: an index
    //! relative to them selects a static element. Any other use adds the origin's value.
    std::vector<AstNodeExpr*> m_origins;
    //! The enumeration type behind a dtype; its literal list is built once per dtype
    mutable std::map<AstNodeDType*, VType> m_enumDtypes;
    //! The array structure of one lowering of an expression, which its packed dtype loses
    struct LoweredType final {
        const AstNodeExpr* nodep;  // The lowered expression the type belongs to
        VType type;  // Its array structure
    };
    //! Latest lowering of each aggregate or concatenation; an earlier one does not match
    std::map<const Expr*, LoweredType> m_exprTypes;
    std::set<const AstVar*> m_variables;  // Declared variables, which are not signals
    std::set<const AstVar*> m_paddedVarps;  // Variables assigned a padded string
    std::vector<AstNode*> m_firstRuns;  // What each process does at time zero
    LayeredMap<std::map<std::string, AliasInfo>> m_aliases;  // Aliases visible in the unit
    // Port associations of an instance whose entity has view ports, one per element
    std::map<const Concurrent*, std::vector<PortAssoc>> m_viewAssocs;
    mutable std::set<std::string> m_aliasBusy;  // Aliases being expanded (recursion guard)
    Design* const m_designp;  // Design context for generic specialization

    //! Trace a declared object, as the SystemVerilog grammar does for its variables
    static void traceDeclared(AstVar* varp) {
        varp->trace(v3Global.opt.trace() && varp->fileline()->tracingOn());
    }
    AstNodeDType* findBasic(FileLine* flp, VBasicDTypeKwd kwd) const {
        return m_rootp->typeTablep()->findBasicDType(flp, kwd);
    }
    AstNodeDType* findVector(FileLine* flp, VBasicDTypeKwd kwd, VSigning signing, int left,
                             int right, bool ascending) const {
        const int width = std::abs(left - right) + 1;
        if (signing == VSigning::NOSIGN) {
            // AstBasicDType normalizes NOSIGN to UNSIGNED for a logic keyword, which would
            // make a VHDL array indistinguishable from numeric_std unsigned. Keep a
            // separate dtype instance so the frontend can tell the two apart.
            AstBasicDType* const dtp = new AstBasicDType{flp, kwd, VSigning::UNSIGNED,
                                                         VNumRange{left, right, ascending}, width};
            dtp->numeric(VSigning::NOSIGN);
            m_rootp->typeTablep()->addTypesp(dtp);
            return dtp;
        }
        return m_rootp->typeTablep()->findLogicBitDType(
            flp, kwd, VNumRange{left, right, ascending}, width, signing);
    }
    AstNodeDType* findVectorWidth(FileLine* flp, VBasicDTypeKwd kwd, VSigning signing,
                                  int width) const {
        return findVector(flp, kwd, signing, width - 1, 0, false);
    }
    VType vectorType(FileLine* flp, VBasicDTypeKwd kwd, VSigning signing, int width) const {
        VType type;
        type.kind = VType::VECTOR;
        type.width = width;
        type.kwd = kwd;
        type.signing = signing;
        type.left = width - 1;
        type.right = 0;
        type.ascending = false;
        type.dtp = findVectorWidth(flp, kwd, signing, width);
        return type;
    }
    //! Element type of an array or vector; a vector's element is a scalar of its kind
    VType elementType(const VType& type, FileLine* flp) const {
        if (type.kind == VType::ARRAY && type.elemp) return *type.elemp;
        VType elem;
        elem.kind = type.kwd == VBasicDTypeKwd::BIT ? VType::BIT : VType::LOGIC;
        elem.dtp = findBasic(flp, type.kwd);
        // Named, so an element is no longer a logic value that boolean's overload would take
        elem.typeName = type.kwd == VBasicDTypeKwd::BIT ? "bit" : "std_logic";
        return elem;
    }
    VType intType(FileLine* flp) const {
        VType type;
        type.kind = VType::INT;
        type.width = 32;
        type.dtp = findBasic(flp, VBasicDTypeKwd::INT);
        type.typeName = "integer";
        return type;
    }

    //! The predefined integer types, modeled directly rather than as a declared entry in
    //! m_types, so a discrete attribute of one needs their bounds here. All three ascend
    //! from -2^31, 0 and 1 to the high bound of the 32-bit signed model of intType
    static bool isPredefinedIntegerMark(const std::string& mark) {
        return mark == "integer" || mark == "natural" || mark == "positive";
    }
    bool predefinedIntegerType(FileLine* flp, const std::string& mark, VType& out) const {
        if (!isPredefinedIntegerMark(mark)) return false;
        out = intType(flp);
        out.left = mark == "integer" ? -0x80000000 : (mark == "natural" ? 0 : 1);
        out.leftValue = out.left;
        out.right = 0x7fffffff;
        out.ascending = true;
        return true;
    }
    VType timeType(FileLine* flp) const {
        // A physical type has no modelled delay here, so it is a 64-bit count of the step
        // unit (femtoseconds for 'time'); 64 bits are needed for values like 2 sec = 2e15 fs
        VType type;
        type.kind = VType::INT;
        type.width = 64;
        type.kwd = VBasicDTypeKwd::LONGINT;
        type.dtp = findBasic(flp, VBasicDTypeKwd::LONGINT);
        type.typeName = "time";
        return type;
    }
    VType logicType(FileLine* flp) const {
        VType type;
        type.kind = VType::LOGIC;
        type.dtp = findBasic(flp, VBasicDTypeKwd::LOGIC);
        type.typeName = "std_ulogic";
        return type;
    }
    static VType typeOfDType(AstNodeDType* dtp) {
        VType type;
        type.dtp = dtp;
        type.width = dtp->width();
        const AstBasicDType* const basicp = VN_CAST(dtp->skipRefp(), BasicDType);
        if (!basicp) {
            type.kind = VType::VECTOR;
            return type;
        }
        type.kwd = basicp->keyword();
        if (basicp->keyword() == VBasicDTypeKwd::INT
            || basicp->keyword() == VBasicDTypeKwd::LONGINT) {
            type.kind = VType::INT;
            type.typeName = "integer";
        } else if (basicp->keyword() == VBasicDTypeKwd::DOUBLE) {
            type.kind = VType::REAL;
            type.typeName = "real";
        } else if (basicp->isRanged()) {
            // A ranged width-1 dtype is a one-element vector, not a scalar
            type.kind = VType::VECTOR;
            type.left = basicp->left();
            type.right = basicp->right();
            type.ascending = basicp->ascending();
            type.signing = basicp->isNosign()
                               ? VSigning::NOSIGN
                               : (dtp->isSigned() ? VSigning::SIGNED : VSigning::UNSIGNED);
            if (basicp->keyword() == VBasicDTypeKwd::BIT) {
                type.typeName = "bit_vector";
            } else if (type.signing == VSigning::SIGNED) {
                type.typeName = "signed";
            } else if (type.signing == VSigning::UNSIGNED) {
                type.typeName = "unsigned";
            }
        } else {
            type.kind = basicp->keyword() == VBasicDTypeKwd::BIT ? VType::BIT : VType::LOGIC;
            type.typeName = type.kind == VType::BIT ? "bit" : "std_ulogic";
        }
        return type;
    }
    //! The enumeration type behind a dtype, with its literal order, if it has one. A dtype
    //! keeps its items, so the list is built once and its name index shared thereafter.
    bool enumTypeOfDType(AstNodeDType* dtp, VType& out) const {
        AstEnumDType* const enump = VN_CAST(dtp->skipRefToEnump(), EnumDType);
        if (!enump) return false;
        const auto cached = m_enumDtypes.find(dtp);
        if (cached != m_enumDtypes.end()) {
            out = cached->second;
            return true;
        }
        out = VType{};
        out.kind = VType::ENUM;
        out.dtp = dtp;
        out.width = dtp->width();
        std::vector<std::string> literals;
        for (AstEnumItem* itemp = enump->itemsp(); itemp;
             itemp = VN_CAST(itemp->nextp(), EnumItem)) {
            literals.push_back(itemp->name());
        }
        out.literals.assign(std::move(literals));
        m_enumDtypes[dtp] = out;
        return true;
    }
    //! Type of a lowered operand. A designator keeps the declared array structure,
    //! which a packed dtype does not carry.
    VType typeOfLowered(const Expr& expr, AstNodeExpr* nodep) const {
        UASSERT_OBJ(nodep->dtypep(), nodep, "VHDL expression has no data type");
        VType type;
        // A null array is one placeholder bit wide in the packed model, so its declared
        // zero length is the type to keep (IEEE 1076-2008 5.2.1)
        if (typeOfDesignator(expr, type)
            && (type.width == nodep->width() || (type.isVector() && type.width == 0))) {
            return type;
        }
        const Expr* structp = &expr;
        while (structp->kind == Expr::PAREN && structp->a) structp = structp->a.get();
        const auto exprIt = m_exprTypes.find(structp);
        if (exprIt != m_exprTypes.end() && exprIt->second.nodep == nodep) {
            return exprIt->second.type;
        }
        // An enumeration value has the ENUM type its declared objects have
        if (enumTypeOfDType(nodep->dtypep(), type)) return type;
        const auto arrayIt = m_arrayDtypes.find(nodep->dtypep());
        if (arrayIt != m_arrayDtypes.end() && arrayIt->second.width == nodep->width()) {
            return arrayIt->second;
        }
        return typeOfDType(nodep->dtypep());
    }

    //! Whether a value of this type is an aggregate, which never folds as an integer
    static bool isAggregateType(const VType& type) {
        return type.kind == VType::ARRAY || type.kind == VType::RECORD;
    }

    //! A constructed constant takes the sign of its data type: a later reader of the
    //! number's own flag then reads a negative value back as negative, not as its pattern
    static AstConst* signedConst(AstConst* constp) {
        constp->num().isSigned(constp->dtypep()->isSigned());
        return constp;
    }
    AstConst* makeIntConst(FileLine* flp, int64_t value) const {
        const VType type = intType(flp);
        V3Number num{flp, type.width, static_cast<uint32_t>(value)};
        AstConst* const constp = new AstConst{flp, num};
        constp->dtypep(type.dtp);
        return signedConst(constp);
    }
    //! A folded constant of the type recorded for its name: an enumeration literal for an
    //! enumeration loop parameter, a 64-bit value for a time, an integer otherwise
    AstConst* makeNamedConst(FileLine* flp, const std::string& name, int64_t value) const {
        const auto typeIt = m_constTypes.find(name);
        if (typeIt == m_constTypes.end()) return makeIntConst(flp, value);
        if (typeIt->second.kind == VType::ENUM) return makeEnumConst(flp, typeIt->second, value);
        // A 64-bit integer, such as a time constant, is not narrowed to 32 bits
        if (typeIt->second.width == 64) return makeTimeConst(flp, value);
        return makeIntConst(flp, value);
    }
    AstConst* makeEnumConst(FileLine* flp, const VType& type, int64_t value) const {
        AstConst* const constp
            = new AstConst{flp, V3Number{flp, type.width, static_cast<uint32_t>(value)}};
        constp->dtypep(type.dtp);
        return signedConst(constp);
    }
    AstConst* loopConst(FileLine* flp, int64_t value, const VType* enump) const {
        return enump ? makeEnumConst(flp, *enump, value) : makeIntConst(flp, value);
    }
    AstConst* makeTimeConst(FileLine* flp, int64_t value) const {
        const VType type = timeType(flp);
        V3Number num{flp, type.width, static_cast<uint32_t>(value)};
        num.setQuad(static_cast<uint64_t>(value));
        AstConst* const constp = new AstConst{flp, num};
        constp->dtypep(type.dtp);
        return signedConst(constp);
    }
    //! Constant from a logic bit string; '1' sets, 'x'/'-' are don't-care, 'z' resolves low
    AstConst* makeBitsConst(FileLine* flp, AstNodeDType* dtp, const std::string& bits) const {
        const int width = static_cast<int>(bits.size());
        V3Number num{flp, width, 0u};
        for (int i = 0; i < width; ++i) {
            const char bit = bits[width - 1 - i];  // bits[0] is the most significant bit
            if (bit == '1') {
                num.setBit(i, '1');
            } else if (bit == 'x' || bit == '-') {
                num.setBit(i, 'x');
            } else if (bit == 'z') {
                // Keep the high-impedance value: V3Tristate lowers it for a tristate
                // driver, and any other destination resolves it to 0 (as a real 'Z' does)
                num.setBit(i, 'z');
            }
        }
        AstConst* const constp = new AstConst{flp, num};
        constp->dtypep(dtp);
        return constp;
    }
    AstConst* makeRepeatedConst(FileLine* flp, const VType& type, char bit) const {
        return makeBitsConst(flp, type.dtp, std::string(static_cast<size_t>(type.width), bit));
    }
    AstNodeExpr* makeVectorConst(FileLine* flp, const VType& type, int64_t value) const {
        V3Number num{flp, type.width, static_cast<uint32_t>(value)};
        AstConst* const constp = new AstConst{flp, num};
        constp->dtypep(type.dtp);
        return signedConst(constp);
    }
    //! The value an object of this type with no initializer starts at
    AstNodeExpr* makeDefaultValue(FileLine* flp, const VType& type) const;
    //! Constant from a character string: an unsigned vector of 8-bit codes with the
    //! first character in the most significant byte, matching a string generic's layout
    AstConst* makeStringConst(FileLine* flp, const std::string& text) const {
        const int length = static_cast<int>(text.size());
        const int width = 8 * length;
        AstNodeDType* const dtp
            = findVectorWidth(flp, VBasicDTypeKwd::LOGIC, VSigning::UNSIGNED, width);
        V3Number num{flp, width, 0u};
        for (int i = 0; i < length; ++i) {
            const unsigned char code = static_cast<unsigned char>(text[static_cast<size_t>(i)]);
            const int base = (length - 1 - i) * 8;
            for (int bit = 0; bit < 8; ++bit) {
                if ((code >> bit) & 1U) num.setBit(base + bit, '1');
            }
        }
        AstConst* const constp = new AstConst{flp, num};
        constp->dtypep(dtp);
        return constp;
    }
    AstNodeExpr* bitConst(FileLine* flp, char bit) const {
        return makeBitsConst(flp, findBasic(flp, VBasicDTypeKwd::LOGIC), std::string(1, bit));
    }
    //! Whether `use ieee.<package>.all` is in effect
    bool usesStd(const char* package) const { return m_stdUses.count(package) != 0; }
    //! A std_logic_vector that std_logic_signed makes a two's complement number
    bool isSignedLogicVector(const VType& type) const {
        return usesStd("std_logic_signed") && !usesStd("std_logic_unsigned")
               && type.isPredefinedVector() && type.kwd == VBasicDTypeKwd::LOGIC;
    }
    //! A std_logic_vector that std_logic_unsigned or numeric_std_unsigned makes an
    //! unsigned number in the arithmetic and relational operators
    bool isUnsignedLogicVector(const VType& type) const {
        return (usesStd("std_logic_unsigned") || usesStd("numeric_std_unsigned"))
               && type.isPredefinedVector() && type.kwd == VBasicDTypeKwd::LOGIC;
    }
    //! Like resizeExpr, but widening copies the sign bit whatever the operand's type
    AstNodeExpr* signExtendExpr(AstNodeExpr* exprp, const VType& to, FileLine* flp) const {
        if (exprp->width() >= to.width) return resizeExpr(exprp, to, flp);
        AstNodeExpr* const resultp = new AstExtendS{flp, exprp, to.width};
        resultp->dtypep(to.dtp);
        return resultp;
    }
    AstNodeExpr* resizeExpr(AstNodeExpr* exprp, const VType& to, FileLine* flp) const {
        AstNodeExpr* resultp = exprp;
        const int fromWidth = exprp->width();
        if (fromWidth < to.width) {
            const bool sign = exprp->dtypep()->isSigned();
            resultp = sign ? static_cast<AstNodeExpr*>(new AstExtendS{flp, exprp, to.width})
                           : static_cast<AstNodeExpr*>(new AstExtend{flp, exprp, to.width});
        } else if (fromWidth > to.width) {
            resultp = new AstSel{flp, exprp, 0, to.width};
        } else if (exprp->dtypep() && to.dtp
                   && exprp->dtypep()->isSigned() != to.dtp->isSigned()) {
            // A new dtype alone does not last: the width pass gives a reference back its
            // variable's signedness, so `signed(slv)` is marked as a signed operand
            resultp = to.dtp->isSigned() ? static_cast<AstNodeExpr*>(new AstSigned{flp, exprp})
                                         : static_cast<AstNodeExpr*>(new AstUnsigned{flp, exprp});
        }
        resultp->dtypep(to.dtp);
        return resultp;
    }

    //! numeric_std's signed resize to a narrower width: the sign bit over the low bits
    static AstNodeExpr* signedNarrow(FileLine* flp, AstNodeExpr* exprp, const VType& to) {
        AstNodeExpr* resultp = new AstSel{flp, exprp, exprp->width() - 1, 1};
        if (to.width > 1) {
            AstSel* const lowp = new AstSel{flp, exprp->cloneTree(false), 0, to.width - 1};
            resultp = new AstConcat{flp, resultp, lowp};
        }
        resultp->dtypep(to.dtp);
        AstSigned* const signedp = new AstSigned{flp, resultp};
        signedp->dtypep(to.dtp);
        return signedp;
    }
    //! Whether a numeric vector of this type can hold the value
    static bool fitsVector(int64_t value, const VType& type) {
        int bits = type.width;
        if (type.signing == VSigning::SIGNED) {
            --bits;
            if (value < 0) value = ~value;
        }
        return value >= 0 && (bits >= 63 || (value >> bits) == 0);
    }

    //! A selected element or field of a packed value: a real holds the bits of its double
    static AstNodeExpr* packedElementValue(FileLine* flp, AstNodeExpr* selp, const VType& elem) {
        if (elem.kind != VType::REAL) {
            selp->dtypep(elem.dtp);
            return selp;
        }
        return new AstBitsToRealD{flp, selp};
    }

    bool resolveType(const TypeSpec& spec, VType& out);
    bool resolveTypePredefined(const TypeSpec& spec, const std::string& mark, VType& out);
    //! Whether a use clause or a qualified name makes a type of a standard package visible
    bool checkStdTypeVisible(const TypeSpec& spec, const std::string& mark);
    bool checkStdTypeVisible(const TypeSpec& spec);
    void registerType(const TypeDecl& decl);
    bool registerViewType(const TypeDecl& decl, VType& type);
    static bool notATypeView(FileLine* flp, const std::string& mark);
    static bool viewUnconstrained(const VType& obj, const ViewInfo& leaves);
    void registerEnumType(FileLine* flp, const TypeDecl& decl, VType& type);
    bool resolveArrayElement(const TypeDecl& decl, VType& elem);
    bool registerArrayType(const TypeDecl& decl, VType& type);
    bool registerRecordType(const TypeDecl& decl, VType& type);
    void emitPackage(const PackageUnit& pkg);
    //! Register a declarative part's types, deferring one whose constraint names a constant
    //! of the same part written above it that the pre-scan did not fold: the part's
    //! constants are emitted after all of its types, so only a first use can see the value
    void registerTypes(const std::vector<TypeDecl>& types, const std::vector<Decl>& decls);
    //! Register the deferred types, reporting one whose constraint still cannot resolve
    void finishDeferredTypes();
    //! Register the deferred types whose constants have values now, so a declaration that
    //! follows, such as an initializer calling a subprogram, can use them
    void registerReadyDeferredTypes(const std::vector<Decl>& decls);
    static bool exprNamesAny(const Expr& expr, const std::set<std::string>& names);
    static bool typeDeclNamesAny(const TypeDecl& decl, const std::set<std::string>& names);
    static bool typeDeclMarksAny(const TypeDecl& decl, const std::set<std::string>& names);
    //! Whether a range attribute of the type names an object the part has not declared yet
    bool typeDeclNeedsLaterObject(const TypeDecl& decl) const;
    bool exprNeedsLaterObject(const Expr& expr) const;
    //! Make a package visible; `only` names one declaration to import instead. `direct`
    //! records the import against `use` clauses, so two of them can make a name ambiguous
    void importPackage(const std::string& name, const std::string& only = "", bool direct = false);
    void importInfo(const PackageInfo& info, const std::string& name, const std::string& only,
                    bool direct);
    //! What the bodies of a package or package instance see
    const ScopeSave& packageScope(const std::string& name) const;
    const ScopeSave& entityScope(const EntityUnit& entity) const;
    //! What the body and the declaration of a visible subprogram see
    const ScopeSave& declaredScope(const SubprogramRef& ref) const;
    //! Makes the scope an alias is declared in current, for its designator; a const folder
    //! may use it too, as the tables are the same again afterwards
    class AliasScope final {
        Lowering& m_lowering;  // Lowering whose scope is switched
        const ScopeSave m_saved;  // Scope to return to
        InlineEnv* const m_inlinep;  // Bindings to return to

    public:
        AliasScope(const Lowering& lowering, const AliasInfo& alias);
        ~AliasScope();
    };
    //! True when two use clauses left this non-overloadable name not directly visible
    //! (IEEE 1076-2008 12.4); reports the error at the reference and returns true
    bool rejectAmbiguous(FileLine* flp, const std::string& folded, const std::string& spelling);
    //! A declaration hides a use-visible homograph and the ambiguity between such homographs
    //! (IEEE 1076-2008 12.4). A subprogram or literal overloads the ones already visible
    void declareName(const std::string& folded, bool overloadable = false);
    //! Remove a name from the object and type tables, leaving what it may overload
    void eraseObject(const std::string& folded);
    //! Record integer constants that a type declaration may depend on
    void preScanIntConstants(const std::vector<Decl>& decls);
    //! A constant whose value is known only at run time, such as one initialized from a
    //! subprogram's formal: the caller declares it as a variable set on entry
    struct RuntimeConst final {
        std::vector<std::pair<std::string, std::string>> names;  // Declared (folded, spelling)
        VType type;  // Resolved type
        AstNodeExpr* valuep = nullptr;  // Initial value, owned by the receiver
        FileLine* flp = nullptr;  // Source location
    };
    //! Emit a constant; a non-static value goes to `runtimeOut` when given, else is refused
    //! Integer constants of package bodies by package name, folded before any package is
    //! emitted so a type that names a deferred constant resolves before its body is read
    std::map<std::string, std::map<std::string, int64_t>> m_bodyIntConsts;
    void emitConstant(const std::vector<std::pair<std::string, std::string>>& names,
                      const TypeSpec& type, const Expr* initp, FileLine* flp, bool deferredOk,
                      std::vector<RuntimeConst>* runtimeOut = nullptr);
    //! Emit a constant declared outside a subprogram; a value known only when the declaration
    //! is elaborated becomes a variable initialized then
    void emitModuleConstant(const Decl& decl, const std::string& prefix);
    void foldInitialReads();
    //! Resolved type of a constant, with a value lowered early when the type needed it
    struct ConstantTypeInfo final {
        VType type;  // Resolved type of the constant
        bool intConstant = true;  // The constant has an integer type
        bool realConstant = false;  // The constant has type real
        AstNodeExpr* valuep = nullptr;  // A value lowered early, when the type needed it
    };
    bool deferUnresolvedConstant(const std::vector<std::pair<std::string, std::string>>& names,
                                 const TypeSpec& type, const Expr& init, FileLine* flp);
    bool resolveConstantType(const TypeSpec& type, const Expr& init, FileLine* flp,
                             ConstantTypeInfo& info);
    bool storeIntConstant(const std::vector<std::pair<std::string, std::string>>& names,
                          const TypeSpec& type, const Expr& init, FileLine* flp,
                          const VType& constType);
    bool registerGenerics(const std::vector<GenericDecl>& generics,
                          const GenericBindings* bindingsp, bool probe);
    void freeInstanceBindings();  // Releases the bindings kept for one instance's ports
    AstModule* specializeInstance(const Concurrent& conc, const EntityUnit& entity,
                                  AstModule* basep, const PortBoundsMap& portBounds);
    //! Whether a port's index range comes from the instance rather than the entity
    static bool unconstrainedPort(const PortDecl& port) {
        const std::string& mark = port.type.mark;
        const bool unconstrainedMark = mark == "std_logic_vector" || mark == "std_ulogic_vector"
                                       || mark == "bit_vector" || mark == "unsigned"
                                       || mark == "signed";
        return unconstrainedMark && !port.type.hasRange && port.type.constraintMark.empty();
    }
    //! Derive an unconstrained port's range from its associations at one instance
    bool derivePortBounds(const EntityUnit& entity, const Concurrent& conc, const PortDecl& port,
                          PortBounds& out);
    //! Derive an unconstrained record port's element ranges from its associations
    bool deriveRecordBounds(const EntityUnit& entity, const Concurrent& conc, const PortDecl& port,
                            PortBounds& out);
    //! The record type a port declares, from the parent's scope or the child's packages
    bool resolvePortRecordType(const EntityUnit& entity, const PortDecl& port, VType& out) const;
    //! Resolve a generic type association such as `std_logic_vector(3 downto 0)`
    bool resolveTypeActual(const Expr& actual, VType& out);
    bool reserveName(const std::string& folded, const std::string& spelling, FileLine* flp);
    //! The assignment of an initial value to `varp`, or null with the reason reported
    AstNodeStmt* makeInitialAssign(AstVar* varp, const VType& type, const Expr& init);
    //! Give a declared object of the module its initial value, or note that it starts at the
    //! default of its type
    void emitInitialValue(AstNodeModule* modp, AstVar* varp, const VType& type, const Expr* initp);
    //! Emit the default values noted for the module, once all its drivers are known
    void emitDefaultValues(AstNodeModule* modp);
    //! What drives an object of the module that has no initial value
    struct Drivers final {
        std::vector<bool> continuous;  // Bits a continuous assignment or an instance drives
        bool other = false;  // Something else writes the variable
        bool continuousOnly() const { return !continuous.empty() && !other; }
    };
    //! Append the assignments that give the part of `varp` at bit `offset` past the value of
    //! `basep`, when set, the default value of `type`, but for the bits driven continuously
    void addDefaults(AstNodeModule* modp, AstVar* varp, const VType& type, AstVar* basep,
                     int offset, const Drivers* driversp, AstNodeStmt*& stmtsp);
    //! A variable of the frontend's own, which gets no unused or undriven warning
    static AstVar* newInternalVar(FileLine* flp, const std::string& name, AstNodeDType* dtp);
    AstNodeDType* enumDType(FileLine* flp, const TypeDecl& decl, int width);
    bool applyRange(const TypeSpec& spec, VType& type);
    //! Whether an array of this length and element width stays within MAX_TYPE_WIDTH
    bool arrayWidthFits(FileLine* flp, const VType& type);
    //! Constrain a nested-array subtype `t(r1)(r2, ...)` by descending one level per
    //! constraint; a fresh copy, and any residual unconstrained level is rejected
    bool applyIndexConstraints(const TypeSpec& spec, VType& out);
    //! Apply a record subtype's per-member ranges, widening each constrained element
    bool applyMemberConstraints(const TypeSpec& spec, VType& out);
    //! Complete a record type with unconstrained members from a constant's aggregate
    void completeRecordType(TypeSpec& spec, const Expr& init);
    //! Deep copy of a subtype indication, for a constraint completed from a value
    static TypeSpec copySpec(const TypeSpec& spec);
    //! Constrain one record element to a fixed vector range
    void setRecordField(FileLine* flp, VField& field, int left, int right, bool ascending);
    //! Recompute a record's total width, MSB-first offsets and packed dtype
    void finalizeRecordFields(FileLine* flp, VType& rec);
    static std::vector<TypeSpec::MemberConstraint>
    copyMemberConstraints(const std::vector<TypeSpec::MemberConstraint>& members);
    bool constraintBounds(const TypeSpec& spec, int64_t& left, int64_t& right, bool& ascending);
    bool discreteTypeRange(const Expr& range, int64_t& left, int64_t& right, bool& up);
    bool loopEnumType(const Stmt& loop, VType& out) const;
    //! The index range an array attribute names: `A'HIGH(2)` is the second one, and an
    //! attribute written without an index is the first, IEEE 1076-2008 16.2.3
    const VType* indexRangeLevel(const Expr& expr, const VType& type) const;
    //! The origin that a folded index is relative to, or -1
    int originOf(int64_t value) const {
        const int64_t offset = value - (FIRST_ORIGIN - ORIGIN_SPAN / 2);
        if (offset < 0 || offset >= static_cast<int64_t>(m_origins.size()) * ORIGIN_SPAN)
            return -1;
        return static_cast<int>(offset / ORIGIN_SPAN);
    }
    //! Integer value, which may be relative to an origin
    bool evalIndex(const Expr& expr, int64_t& value) const;
    //! Two static bounds that both are relative to the same origin, or to none
    bool staticIndexesFold(const ExprP& leftp, const ExprP& rightp, int64_t& left, int64_t& right);
    bool staticIndexes(const ExprP& leftp, const ExprP& rightp, int64_t& left,
                       int64_t& right) const {
        return leftp && rightp && evalIndex(*leftp, left) && evalIndex(*rightp, right)
               && originOf(left) == originOf(right);
    }
    //! The value of a folded index at run time
    AstNodeExpr* makeIndex(FileLine* flp, int64_t value) const;
    //! A folded index to bind to a local, null when the expression is relative to no origin
    AstConst* relativeIndex(const Expr& expr) const;
    bool takeOrigin(const Expr& actual, VType& type);
    //! Type of a lowered value, with its bounds also when they are only known at run time
    VType typeOfValue(const Expr& expr, AstNodeExpr* nodep) {
        VType type = typeOfLowered(expr, nodep);
        takeOrigin(expr, type);
        return type;
    }
    bool evalInt(const Expr& expr, int64_t& value) const {
        return evalIndex(expr, value) && originOf(value) < 0;
    }
    bool evalIntName(const Expr& expr, int64_t& value) const;
    bool evalIntAttribute(const Expr& expr, int64_t& value) const;
    bool evalAttrArgument(const Expr& expr, const VType& type, int64_t& value) const;
    bool evalIntBinary(const Expr& expr, int64_t& value) const;
    bool evalIntIndex(const Expr& expr, int64_t& value) const;
    //! Text of a string operand whose characters are fixed at elaboration
    bool stringOperandText(const Expr& expr, std::string& out) const;
    //! Text of a string constant or string generic visible here
    bool stringConstText(const std::string& name, std::string& out) const;
    //! Evaluate a locally static real-valued expression
    bool evalReal(const Expr& expr, double& value) const;
    //! A real constant visible here, with its value when `value` is given
    bool isRealConst(const std::string& name, double* value = nullptr) const;
    //! Evaluate a locally static condition: a literal, a comparison of literals, or a
    //! pure function of literals returning one. An elaboration-time check such as
    //! `assert is_power_of_two(n)` folds, so its callee's body is never lowered.
    bool evalCond(const Expr& expr, bool& value) const;
    bool mentionsReal(const Expr& expr) const;
    //! Whether an expression names a signal, port or variable, so no value folds from it
    bool readsObject(const Expr& expr) const;
    bool rejectUnmodelledObject(const VType& type, FileLine* flp, bool allowUnconstrained = false);
    bool staticInt(const ExprP& exprp, int64_t& value) const {
        return exprp && evalInt(*exprp, value);
    }
    //! Static integer value, also folding a call to a pure function
    bool staticIntFold(const ExprP& exprp, int64_t& value);
    //! Whether a delay expression is a static zero, which a cycle model already has
    bool staticZeroDelay(const ExprP& delayp) {
        int64_t value = 0;
        return delayp && staticIntFold(delayp, value) && value == 0;
    }
    bool pushPureCall(const Expr& call, VType::Kind kind, const Expr*& returnp) const;
    //! Whether every name a pure body's return expression holds is a literal, a formal or
    //! a type mark, so the value is closed over the call
    bool closedOverFormals(const Expr& expr, const std::map<std::string, ExprP>& args) const;
    void popPureCall() const;
    //! Deep copy of a frontend expression, for a synthesized type constraint
    static ExprP cloneExpr(const Expr& expr) { return vhdlnative::cloneExpr(expr); }
    //! Whether two expressions are structurally the same
    static bool sameExpr(const Expr& l, const Expr& r) {
        if (l.kind != r.kind || l.text != r.text || l.intValue != r.intValue
            || l.charValue != r.charValue || l.bits != r.bits || l.args.size() != r.args.size()
            || l.choices.size() != r.choices.size()) {
            return false;
        }
        for (size_t i = 0; i < l.args.size(); ++i) {
            if (static_cast<bool>(l.args[i]) != static_cast<bool>(r.args[i])) return false;
            if (l.args[i] && !sameExpr(*l.args[i], *r.args[i])) return false;
        }
        for (size_t i = 0; i < l.choices.size(); ++i) {
            if (l.choices[i].size() != r.choices[i].size()) return false;
            for (size_t j = 0; j < l.choices[i].size(); ++j) {
                if (static_cast<bool>(l.choices[i][j]) != static_cast<bool>(r.choices[i][j])) {
                    return false;
                }
                if (l.choices[i][j] && !sameExpr(*l.choices[i][j], *r.choices[i][j])) {
                    return false;
                }
            }
        }
        const auto sameChild = [](const ExprP& lc, const ExprP& rc) {
            return static_cast<bool>(lc) == static_cast<bool>(rc) && (!lc || sameExpr(*lc, *rc));
        };
        return sameChild(l.a, r.a) && sameChild(l.b, r.b) && sameChild(l.c, r.c);
    }
    //! Add or subtract two linear forms (coef * atom + const); atoms must match to keep
    //! a single dynamic term, otherwise the sum is not linear in one unknown
    static bool combineLinear(const Expr* atomAp, int64_t coefA, int64_t conA, const Expr* atomBp,
                              int64_t coefB, int64_t conB, int64_t sign, const Expr*& atomOut,
                              int64_t& coefOut, int64_t& conOut) {
        const int64_t bCoef = coefB * sign;
        const int64_t bCon = conB * sign;
        if (coefA == 0) {
            atomOut = atomBp;
            coefOut = bCoef;
            conOut = conA + bCon;
            return true;
        }
        if (bCoef == 0) {
            atomOut = atomAp;
            coefOut = coefA;
            conOut = conA + bCon;
            return true;
        }
        if (!sameExpr(*atomAp, *atomBp)) return false;  // two distinct dynamic terms
        atomOut = atomAp;
        coefOut = coefA + bCoef;
        conOut = conA + bCon;
        return true;
    }
    //! Parse an expression into coef * atom + const: fold constants, add/subtract like
    //! terms and scale by a constant multiplicand; atomOut is null for a pure constant
    bool linearForm(const Expr& expr, const Expr*& atomOut, int64_t& coefOut,
                    int64_t& conOut) const {
        const Expr* ep = &expr;
        while (ep->kind == Expr::PAREN && ep->a) ep = ep->a.get();
        atomOut = nullptr;
        coefOut = 0;
        conOut = 0;
        int64_t value = 0;
        if (evalInt(*ep, value)) {
            conOut = value;
            return true;
        }
        if (ep->kind == Expr::BINARY && ep->a && ep->b) {
            const Expr* aAtomp = nullptr;
            const Expr* bAtomp = nullptr;
            int64_t aCoef = 0;
            int64_t aCon = 0;
            int64_t bCoef = 0;
            int64_t bCon = 0;
            const int sign = ep->text == "+" ? 1 : ep->text == "-" ? -1 : 0;
            if (sign != 0 && linearForm(*ep->a, aAtomp, aCoef, aCon)
                && linearForm(*ep->b, bAtomp, bCoef, bCon)) {
                return combineLinear(aAtomp, aCoef, aCon, bAtomp, bCoef, bCon, sign, atomOut,
                                     coefOut, conOut);
            }
            if (ep->text == "*") {
                if (evalInt(*ep->b, value) && linearForm(*ep->a, aAtomp, aCoef, aCon)) {
                    atomOut = aAtomp;
                    coefOut = aCoef * value;
                    conOut = aCon * value;
                    return true;
                }
                if (evalInt(*ep->a, value) && linearForm(*ep->b, bAtomp, bCoef, bCon)) {
                    atomOut = bAtomp;
                    coefOut = bCoef * value;
                    conOut = bCon * value;
                    return true;
                }
            }
        }
        // An opaque dynamic term: 1 * e + 0
        atomOut = ep;
        coefOut = 1;
        conOut = 0;
        return true;
    }
    static std::size_t exprNodes(const Expr& expr) {
        std::size_t count = 1;
        for (const Expr* const childp : {expr.a.get(), expr.b.get(), expr.c.get()}) {
            if (childp) count += exprNodes(*childp);
        }
        for (const ExprP& argp : expr.args) {
            if (argp) count += exprNodes(*argp);
        }
        for (const auto& choiceList : expr.choices) {
            for (const ExprP& choicep : choiceList) {
                if (choicep) count += exprNodes(*choicep);
            }
        }
        return count;
    }
    //! Clone an expression, replacing variables with their tracked values
    ExprP substVars(const Expr& expr, int depth = 0) const {
        ExprP copy = std::make_unique<Expr>(expr.kind);
        copy->flp = expr.flp;
        copy->text = expr.text;
        copy->spelling = expr.spelling;
        copy->intValue = expr.intValue;
        copy->charValue = expr.charValue;
        copy->bits = expr.bits;
        copy->formalNames = expr.formalNames;
        // A type attribute reads the declared type, not the tracked value, so its prefix
        // keeps its name: `v(v'high downto 1)` after `v := f(x)` still names `v`
        const bool staticAttr
            = expr.kind == Expr::ATTR
              && (expr.text == "range" || expr.text == "reverse_range" || expr.text == "high"
                  || expr.text == "low" || expr.text == "left" || expr.text == "right"
                  || expr.text == "length" || expr.text == "ascending");
        if (expr.a) copy->a = staticAttr ? cloneExpr(*expr.a) : substVars(*expr.a, depth + 1);
        if (expr.b) copy->b = substVars(*expr.b, depth + 1);
        if (expr.c) copy->c = substVars(*expr.c, depth + 1);
        for (const ExprP& argp : expr.args) {
            copy->args.push_back(argp ? substVars(*argp, depth + 1) : nullptr);
        }
        for (const auto& choiceList : expr.choices) {
            copy->choices.emplace_back();
            for (const ExprP& choicep : choiceList) {
                copy->choices.back().push_back(choicep ? substVars(*choicep, depth + 1) : nullptr);
            }
        }
        if (expr.kind == Expr::NAME && depth < 8 && !activeEnv().count(expr.text)) {
            const auto it = m_varVals.find(expr.text);
            if (it != m_varVals.end()) return substVars(*it->second, depth + 1);
        }
        return copy;
    }
    //! Copy the tracked variable values, for a sibling branch to start from the same ones
    std::map<std::string, ExprP> saveVarVals() const {
        std::map<std::string, ExprP> out;
        for (const auto& entry : m_varVals) out[entry.first] = substVars(*entry.second);
        return out;
    }
    void restoreVarVals(const std::map<std::string, ExprP>& saved) {
        m_varVals.clear();
        for (const auto& entry : saved) m_varVals[entry.first] = substVars(*entry.second);
    }
    //! Record or invalidate a variable's tracked value after a statement
    void updateVarVals(const Stmt& stmt) {
        if (stmt.kind == Stmt::VAR_ASSIGN) {
            const Expr* basep = stmt.target.get();
            while (basep
                   && (basep->kind == Expr::INDEX || basep->kind == Expr::SLICE
                       || basep->kind == Expr::SELECTED)) {
                basep = basep->a.get();
            }
            if (basep && basep->kind == Expr::NAME) {
                if (stmt.target->kind == Expr::NAME && stmt.value) {
                    ExprP valuep = substVars(*stmt.value);
                    if (exprNodes(*valuep) > MAX_TRACKED_VALUE_NODES) {
                        m_varVals.erase(basep->text);  // Too large to be worth tracking
                    } else {
                        m_varVals[basep->text] = std::move(valuep);
                    }
                } else {
                    m_varVals.erase(basep->text);  // Partial or conditional write: unknown
                }
            }
            return;
        }
        // A control statement or call may change any variable
        if (stmt.kind == Stmt::IF || stmt.kind == Stmt::CASE || stmt.kind == Stmt::FOR
            || stmt.kind == Stmt::WHILE || stmt.kind == Stmt::LOOP || stmt.kind == Stmt::CALL) {
            m_varVals.clear();
        }
    }
    //! Width of a slice whose bounds are not both static, when they are linear in the
    //! same dynamic term (e.g. `v(n * 8 - 1 downto (n - 1) * 8)`) so their difference is constant
    bool sliceWidth(const Expr& left, const Expr& right, bool ascending, int64_t& width) const {
        const ExprP leftCopy = substVars(left);
        const ExprP rightCopy = substVars(right);
        int64_t first = 0;
        int64_t last = 0;
        if (staticIndexes(leftCopy, rightCopy, first, last)) {
            width = (ascending ? last - first : first - last) + 1;
            return width > 0;
        }
        const Expr& hip = ascending ? *rightCopy : *leftCopy;
        const Expr& lop = ascending ? *leftCopy : *rightCopy;
        const Expr* hiAtomp = nullptr;
        const Expr* loAtomp = nullptr;
        int64_t hiCoef = 0;
        int64_t hiCon = 0;
        int64_t loCoef = 0;
        int64_t loCon = 0;
        if (!linearForm(hip, hiAtomp, hiCoef, hiCon) || !linearForm(lop, loAtomp, loCoef, loCon)) {
            return false;
        }
        if (hiCoef != loCoef || (hiCoef != 0 && !sameExpr(*hiAtomp, *loAtomp))) return false;
        width = hiCon - loCon + 1;
        return width > 0;
    }

    //! The variable a name denotes; an alias of a signal denotes its target, which is
    //! not in the scope under its own name
    AstVar* lookupVar(const Expr& nameExpr) {
        if (AstVar* const varp = visibleVar(nameExpr.text)) return varp;
        AstNodeExpr* const aliasp = lowerAlias(nameExpr, false);
        AstVarRef* const refp = VN_CAST(aliasp, VarRef);
        AstVar* const varp = refp ? refp->varp() : nullptr;
        if (aliasp) aliasp->deleteTree();
        return varp;
    }

    //! A vector mark that leaves the bounds open: the object's value fixes them
    static bool isUnconstrainedVectorMark(const TypeSpec& type) {
        if (type.hasRange || !type.constraintMark.empty()) return false;
        return type.mark == "std_logic_vector" || type.mark == "std_ulogic_vector"
               || type.mark == "bit_vector" || type.mark == "unsigned" || type.mark == "signed";
    }

    //! An unconstrained vector object whose value is a bit string: the literal fixes the
    //! width, e.g. `constant c : std_logic_vector := "0011"`
    bool isLiteralSizedVector(const TypeSpec& type, const Expr* initp) const {
        return initp && initp->kind == Expr::BITS_LIT && isUnconstrainedVectorMark(type);
    }

    //! The predefined functions that return the text of a value
    static bool isToStringFunction(const std::string& name) {
        return name == "to_string" || name == "to_bstring" || name == "to_ostring"
               || name == "to_hstring";
    }
    //! Whether values of a type are strings, whose literals are characters
    static bool isCharacterArray(const VType& type) {
        return type.typeName == "string"
               || (type.kind == VType::ARRAY && type.elemp && type.elemp->typeName == "character");
    }
    //! Whether a context is an array of a declared enumeration type
    static bool isEnumArray(const VType* typep) {
        return typep && typep->kind == VType::ARRAY && typep->elemp
               && typep->elemp->kind == VType::ENUM;
    }
    //! The type of a string of a given length: 8-bit character codes indexed from 1 up
    VType stringType(FileLine* flp, int length) const {
        VType type;
        type.kind = VType::ARRAY;
        type.elemp
            = std::make_shared<VType>(vectorType(flp, VBasicDTypeKwd::LOGIC, VSigning::NOSIGN, 8));
        type.elemp->typeName = "character";
        type.elemWidth = 8;
        type.kwd = VBasicDTypeKwd::LOGIC;
        type.signing = VSigning::NOSIGN;
        type.left = 1;
        type.right = length;
        type.ascending = true;
        type.width = 8 * length;
        type.dtp = findVectorWidth(flp, VBasicDTypeKwd::LOGIC, VSigning::NOSIGN, type.width);
        type.typeName = "string";
        return type;
    }
    //! Signing a vector mark denotes: numeric_std unsigned/signed, or a VHDL array
    static VSigning vectorSigning(const std::string& mark) {
        if (mark == "signed" || mark == "u_signed") return VSigning::SIGNED;
        if (mark == "unsigned" || mark == "u_unsigned") return VSigning::UNSIGNED;
        return VSigning::NOSIGN;
    }
    //! The type such a value has: the mark's element type and the literal's width
    VType literalVectorType(FileLine* flp, const std::string& mark, int width) const {
        const VBasicDTypeKwd kwd
            = mark == "bit_vector" ? VBasicDTypeKwd::BIT : VBasicDTypeKwd::LOGIC;
        VType type = vectorType(flp, kwd, vectorSigning(mark), width);
        type.typeName = mark == "u_signed" ? "signed" : (mark == "u_unsigned" ? "unsigned" : mark);
        return type;
    }

    //! The type a bit string gives an unconstrained vector mark: its bounds run up from the
    //! left of the natural index subtype (IEEE 1076-2008 9.3.2)
    VType sizedLiteralType(FileLine* flp, const std::string& mark, int width) {
        VType type = literalVectorType(flp, mark, width);
        type.left = 0;
        type.right = width - 1;
        type.ascending = true;
        type.dtp = findVector(flp, type.kwd, type.signing, type.left, type.right, true);
        return type;
    }

    //! Whether an expression contains a real literal, so its value is a real
    static bool hasRealLiteral(const Expr& expr) {
        if (expr.kind == Expr::REAL_LIT) return true;
        if (expr.a && hasRealLiteral(*expr.a)) return true;
        if (expr.b && hasRealLiteral(*expr.b)) return true;
        for (const ExprP& arg : expr.args) {
            if (arg && hasRealLiteral(*arg)) return true;
        }
        return false;
    }
    bool isIntrinsic(const std::string& name) const {
        static const char* const names[] = {"is_x",
                                            "is_x01",
                                            "is_x01z",
                                            "is_ux01",
                                            "to_x01",
                                            "to_01",
                                            "to_x01z",
                                            "to_ux01",
                                            "std_match",
                                            "resize",
                                            "shift_left",
                                            "shift_right",
                                            "shl",
                                            "shr",
                                            "rotate_left",
                                            "rotate_right",
                                            "minimum",
                                            "maximum",
                                            "find_leftmost",
                                            "find_rightmost",
                                            "and_reduce",
                                            "or_reduce",
                                            "xor_reduce",
                                            "nand_reduce",
                                            "nor_reduce",
                                            "xnor_reduce",
                                            "conv_integer",
                                            "conv_std_logic_vector",
                                            "conv_unsigned",
                                            "ext",
                                            "sxt",
                                            "conv_signed",
                                            "to_stdlogicvector",
                                            "to_stdulogicvector",
                                            "to_slv",
                                            "to_sulv",
                                            "to_bitvector",
                                            "to_stdulogic",
                                            "to_bit"};
        for (const char* const candidate : names) {
            if (name == candidate) return true;
        }
        return false;
    }
    AstNodeExpr* lowerIntrinsic(const Expr& expr);
    AstNodeExpr* lowerIntrinsicStdMatch(FileLine* flp, const std::vector<ExprP>& argsp);
    AstNodeExpr* lowerIntrinsicResize(FileLine* flp, const std::string& fn,
                                      const std::vector<ExprP>& argsp);
    //! Fixed-point types of ieee.fixed_pkg (V3VhdlNativeLowerFixed.cpp)
    static bool isFixedName(const std::string& name);
    static bool isFixedType(const VType& type) {
        return type.kind == VType::VECTOR
               && (type.typeName == "sfixed" || type.typeName == "ufixed");
    }
    bool fixedPackageUsed() const;
    bool isFixedFunction(const std::string& name) const;
    VType fixedType(FileLine* flp, bool isSigned, int left, int right) const;
    AstNodeExpr* noteFixed(const Expr& expr, AstNodeExpr* nodep, const VType& type);
    AstNodeExpr* fixedAlign(FileLine* flp, AstNodeExpr* valuep, const VType& type, int high,
                            int low);
    AstNodeExpr* fixedSel(FileLine* flp, AstNodeExpr* fromp, int lsb, int width);
    AstNodeExpr* fixedResize(FileLine* flp, AstNodeExpr* argp, const VType& at, int left,
                             int right, bool saturate, bool round);
    struct BinaryOperands;
    AstNodeExpr* lowerFixedBinary(FileLine* flp, const Expr& expr, const std::string& op,
                                  BinaryOperands& ops);
    AstNodeExpr* lowerFixedUnary(FileLine* flp, const Expr& expr, AstNodeExpr* operandp,
                                 const VType& type);
    //! `handled` is false when the call is not a fixed-point one (numeric_std's resize)
    AstNodeExpr* lowerFixedCall(const Expr& expr, bool& handled);
    AstNodeExpr* lowerFixedRealBinary(FileLine* flp, const Expr& expr, bool& handled);
    static constexpr int FIXED_GUARD_BITS = 3;  // fixed_pkg's fixed_guard_bits
    AstNodeExpr* fixedConstFromReal(FileLine* flp, double real, const VType& type, bool saturate,
                                    bool round, int guard);
    AstNodeExpr* fixedFromRealValue(FileLine* flp, AstNodeExpr* realp, const VType& type,
                                    bool saturate, bool round, int guard);
    //! Whether an operand is a real, static or not
    bool isRealOperand(const Expr& expr) const;
    AstNodeExpr* lowerIntrinsicFind(FileLine* flp, const std::string& fn,
                                    const std::vector<ExprP>& argsp);
    AstNodeExpr* lowerIntrinsicMinMax(FileLine* flp, const std::string& fn,
                                      const std::vector<ExprP>& argsp);
    //! Unary reduction `and`/`or`/`xor` and their negations
    AstNodeExpr* makeReduction(FileLine* flp, AstNodeExpr* operandp, const std::string& op);
    AstNodeExpr* lowerEdgeCall(const Expr& expr);
    //! The clock's level, which is its edge when the process is change sensitive
    AstNodeExpr* edgeLevel(FileLine* flp, AstVar* varp, bool rising);
    //! Whether the signal differs from its value at the previous process run
    AstVar* edgePrevVar(FileLine* flp, AstVar* varp);
    AstNodeExpr* edgeChanged(FileLine* flp, AstVar* varp);
    //! The signal's edge, from its level and whether it changed
    AstNodeExpr* edgeFromChanged(FileLine* flp, AstVar* varp, bool rising);
    AstNodeExpr* makeRotate(FileLine* flp, AstNodeExpr* valuep, AstNodeExpr* amountp, bool left);
    //! The shifted value for one direction, consuming its operands. `op` is one of
    //! sll/srl/sla/sra, already normalized to the direction the count names
    AstNodeExpr* makeShift(FileLine* flp, AstNodeExpr* valuep, AstNodeExpr* amountp,
                           const std::string& op, const VType& vt);
    AstNodeExpr* makeMod(FileLine* flp, AstNodeExpr* lp, AstNodeExpr* rp, AstNodeDType* dtp,
                         bool sign);
    AstNodeExpr* makeRem(FileLine* flp, AstNodeExpr* lp, AstNodeExpr* rp, AstNodeDType* dtp,
                         bool sign);
    bool isConversion(const std::string& name) const {
        return name == "std_logic_vector" || name == "std_ulogic_vector" || name == "bit_vector"
               || name == "unsigned" || name == "signed" || name == "u_unsigned"
               || name == "u_signed" || name == "to_integer" || name == "to_unsigned"
               || name == "to_signed" || name == "integer" || name == "natural"
               || name == "positive" || name == "time";
    }

    bool isPaddedString(const AstNodeExpr* valuep) const;
    AstAssign* newVariableAssign(FileLine* flp, AstNodeExpr* lhsp, AstNodeExpr* rhsp);
    AstNodeExpr* lowerExpr(const Expr& expr, const VType* contextp);
    AstNodeExpr* lowerExprKind(const Expr& expr, const VType* contextp);
    AstNodeExpr* lowerCharLiteral(FileLine* flp, const Expr& expr, const VType* contextp);
    AstNodeExpr* makeNow(FileLine* flp);
    static bool checkLiteralElements(FileLine* flp, const Expr& expr, const VType* contextp);
    AstNodeExpr* lowerBitStringLiteral(FileLine* flp, const Expr& expr, const VType* contextp);
    AstNodeExpr* lowerEnumArrayLiteral(FileLine* flp, const Expr& expr, VType type);
    //! Report a name that nothing visible declares
    AstNodeExpr* unknownName(const Expr& expr) const;
    AstNodeExpr* lowerName(FileLine* flp, const Expr& expr, const VType* contextp);
    AstNodeExpr* lowerQualification(FileLine* flp, const Expr& expr, const VType* contextp);
    AstNodeExpr* lowerUnary(FileLine* flp, const Expr& expr, const VType* contextp);
    AstNodeExpr* lowerIndexedCall(FileLine* flp, const Expr& expr, const VType* contextp);
    ExprP indexOfNoFormalCall(const Expr& expr) const;
    AstNodeExpr* lowerToString(FileLine* flp, const Expr& expr, const std::string& name);
    AstNodeExpr* lowerOthersAssociation(FileLine* flp, const Expr& expr, const VType* contextp);
    //! Lowered operands of a binary expression with their resolved VHDL types
    struct BinaryOperands final {
        AstNodeExpr* lp = nullptr;  // Lowered left operand
        AstNodeExpr* rp = nullptr;  // Lowered right operand
        VType lt;  // Resolved type of the left operand
        VType rt;  // Resolved type of the right operand
    };
    //! Rejects a static integer result that overflows a 32-bit integer
    bool binaryStaticFits(FileLine* flp, const Expr& expr);
    AstNodeExpr* foldRealRelation(FileLine* flp, const Expr& expr, const std::string& op);
    bool isCharacterArrayOperand(const Expr& other);
    AstNodeExpr* lowerIntExpr(const Expr& expr);
    AstNodeExpr* lowerTypedOperand(const Expr& expr, const VType* contextp);
    bool lowerBinaryOperands(const Expr& expr, const std::string& op, bool logicalOp,
                             const VType* contextp, BinaryOperands& ops);
    AstNodeExpr* lowerMatchingRelation(FileLine* flp, const Expr& expr, const std::string& op,
                                       BinaryOperands& ops);
    void reconcileRelationOperands(FileLine* flp, const Expr& expr, BinaryOperands& ops);
    void typeLiteralOperand(FileLine* flp, const Expr& side, AstNodeExpr*& operandp, VType& opType,
                            const VType& otherType, const VType* contextp);
    void reSignBitStringLiteral(FileLine* flp, const Expr& side, AstNodeExpr*& operandp,
                                VType& opType, const VType& modelType);
    AstNodeExpr* lowerRelation(FileLine* flp, const Expr& expr, const std::string& cmpOp,
                               BinaryOperands& ops, AstNodeDType* bitDtp);
    bool isNullObject(const Expr& expr) const;
    AstNodeExpr* lowerConcat(FileLine* flp, const Expr& expr, BinaryOperands& ops);
    AstNodeExpr* lowerLogicalBinary(FileLine* flp, const std::string& op, BinaryOperands& ops);
    AstNodeExpr* lowerShiftBinary(FileLine* flp, const Expr& expr, const std::string& op,
                                  BinaryOperands& ops);
    AstNodeExpr* lowerPowerBinary(FileLine* flp, const Expr& expr, BinaryOperands& ops);
    AstNodeExpr* lowerIntArithmetic(FileLine* flp, const Expr& expr, const std::string& op,
                                    BinaryOperands& ops);
    AstNodeExpr* narrowSignedQuotient(FileLine* flp, AstDivS* quotp, bool intOnLeft,
                                      const VType& to);
    AstNodeExpr* lowerVectorArithmetic(FileLine* flp, const Expr& expr, const std::string& op,
                                       BinaryOperands& ops);
    AstNodeExpr* lowerBinary(const Expr& expr, const VType* contextp);
    //! Lexicographic ordering of two VHDL arrays; consumes the operands
    AstNodeExpr* lowerArrayRelation(FileLine* flp, const std::string& cmpOp, const VType& lt,
                                    const VType& rt, AstNodeExpr*& lp, AstNodeExpr*& rp,
                                    AstNodeDType* bitDtp);
    AstNodeExpr* lowerConversion(const Expr& expr, const VType* contextp);
    //! `real(x)`: an integer converted to a double, or a real itself
    AstNodeExpr* lowerRealConversion(const Expr& expr);
    //! A call of an ieee.math_real function on doubles, from isMathRealFunction
    AstNodeExpr* lowerMathCall(const Expr& expr);
    //! An operator with a real operand, on doubles
    AstNodeExpr* lowerRealBinary(FileLine* flp, const std::string& op, BinaryOperands& ops);
    AstNodeExpr* lowerDesignator(const Expr& expr, bool write);
    AstNodeExpr* lowerSel(const Expr& expr, AstNodeExpr* basep, const VType& baseType);
    AstNodeExpr* lowerRangeAttrSlice(FileLine* flp, const Expr& rangeExpr, AstNodeExpr* basep,
                                     const VType& baseType);
    AstNodeExpr* lowerIndexChain(const Expr& expr, AstNodeExpr* basep, const VType& baseType);
    AstNodeExpr* lowerDynamicSlice(const Expr& expr, AstNodeExpr* basep, const VType& baseType);
    bool sliceBound(const ExprP& expr, const std::string& prefix, const VType& baseType,
                    int64_t& out);
    bool staticSliceRange(const Expr& expr, const VType& baseType, int64_t& hi, int64_t& lo);
    bool hasOwnDirection(const Expr& object) const;
    bool isNullSliceArg(const Expr& arg);
    AstNodeExpr* sliceOf(FileLine* flp, AstNodeExpr* basep, const VType& baseType, int elemWidth,
                         int hi, int lo, bool ascending);

    AstNodeStmt* lowerCase(const Stmt& stmt);
    //! The static bounds a choice stands for when it is a range or a subtype name
    bool choiceRangeBounds(const Expr& choice, int64_t& low, int64_t& high);
    //! A case over integer choices, some of them ranges too wide to expand, lowered as
    //! comparisons. Takes the selector.
    AstNodeStmt* lowerCaseRanges(const Stmt& stmt, AstNodeExpr* selectorp, const VType& selType,
                                 const std::map<std::string, ExprP>& entryVals);
    //! Build an AstCase; a case over an enumeration is exhaustive
    AstCase* makeCase(FileLine* flp, AstNodeExpr* selectorp, AstCaseItem* itemsp) const {
        AstCase* const casep = new AstCase{flp, VCaseType::CT_CASE, selectorp, itemsp};
        if (VN_CAST(selectorp->dtypep()->skipRefToEnump(), EnumDType)) casep->uniquePragma(true);
        return casep;
    }
    void lowerWaitProcess(const Process& process);
    //! State shared by the helpers lowering a process that suspends on a wait
    struct WaitProcessLowering final {
        const Process* processp = nullptr;  // Process being lowered
        FileLine* flp = nullptr;  // Source location of the process
        std::size_t waitIndex = 0;  // Index of the wait statement, or the body size when none
        std::size_t stopIndex = 0;  // Index of the trailing bare wait, or the body size
        const Stmt* waitp = nullptr;  // The process's wait statement
        bool singleShot = false;  // A trailing bare wait: never resumes after the first run
        bool bareWaitInBody = false;  // A bare `wait;` occurs in the body
    };
    const Stmt* findProcessWait(const Process& process, std::size_t& waitIndex) const;
    void lowerWaitWithoutWait(const Process& process, FileLine* flp);
    bool findTrailingWait(const Process& process, WaitProcessLowering& ctx) const;
    void makeWaitSuspendFlag(FileLine* flp);
    void lowerTimedWaitProcess(const WaitProcessLowering& ctx);
    AstSenItem* makeWaitSensitivity(const Expr& waitValue, const std::vector<Edge>& edges,
                                    FileLine* flp, bool edgesOnly = false) const;
    //! The variable a name denotes: a formal of an inlined subprogram bound to one, or a
    //! name in scope
    AstVar* visibleVar(const std::string& name) const;
    bool needsSequentialWaits(const Process& process);
    void countTimedWaits(const std::vector<StmtP>& stmts, std::set<const SubprogramDecl*>& seen,
                         std::size_t& count) const;
    void lowerSequentialWaitProcess(const Process& process);
    AstNodeStmt* lowerSequentialWait(const Stmt& stmt);
    AstNodeStmt* makeWaitActivationBody(const WaitProcessLowering& ctx, AstNodeExpr* condp);
    ScopeSave saveScope();
    void restoreScope(const ScopeSave& saved);
    //! Restores the enclosing declaration scope on every exit path
    class ScopeGuard final {
        Lowering& m_lowering;  // Lowering whose scope tables are restored
        const ScopeSave m_saved;  // Scope tables captured on construction

    public:
        explicit ScopeGuard(Lowering& lowering)
            : m_lowering{lowering}
            , m_saved{lowering.saveScope()} {}
        ~ScopeGuard() { m_lowering.restoreScope(m_saved); }
    };
    //! A nested declarative part: its declarations last until the end of the guard
    class LocalPart final {
        Lowering& m_lowering;  // Lowering whose part this is
        const ScopeGuard m_guard;  // Hides the part's declarations again

    public:
        explicit LocalPart(Lowering& lowering)
            : m_lowering{lowering}
            , m_guard{lowering} {
            m_lowering.m_localParts.emplace_back();
        }
        ~LocalPart() { m_lowering.m_localParts.pop_back(); }
        //! Where the part is in m_localParts, for the subprograms it declares
        int index() const { return static_cast<int>(m_lowering.m_localParts.size()) - 1; }
        //! The part's subprograms see what it has declared so far (IEEE 1076-2008 12.2)
        void declared() { m_lowering.m_localParts.back() = m_lowering.saveScope(); }
    };
    void emitProcessDecls(LocalPart& part, const Process& process);
    AstNodeStmt* lowerFor(const Stmt& stmt);
    AstNodeStmt* lowerForRuntime(const Stmt& stmt);
    //! Append the format text of one part of a report message; false when the part has
    //! no modelled text, with `failp` set to where the refusal points
    bool appendReportText(const Expr& expr, std::string& fmt, AstNodeExpr*& argsp,
                          FileLine*& failp);
    bool isPredefinedConcat(const Expr& expr) const;
    //! Append the text of a message part fixed at elaboration; false when the part is
    //! not a string, and reported when it is one the frontend cannot print
    bool appendStaticReportText(const Expr& expr, std::string& fmt);
    //! The text of a name fixed at elaboration: a string constant or generic, or a
    //! character constant
    bool staticReportNameText(const std::string& name, std::string& text) const;
    AstDisplay* reportDisplay(FileLine* flp, VDisplayType type, const Expr* messagep,
                              const char* fallback);
    //! The display type a report or an assert of this severity prints with
    static VDisplayType severityDisplayType(Stmt::Severity severity);
    AstNodeStmt* lowerReport(const Stmt& stmt);
    //! std.textio (V3VhdlNativeLowerTextio.cpp)
    static bool isTextioProcedure(const std::string& name);
    AstVar* textioVar(FileLine* flp, const char* role, AstNodeDType* dtp);
    AstVar* textioObject(const Expr& expr, VType::Kind kind, FileLine* flp);
    bool isBooleanValue(const Expr& expr);
    bool appendWriteValue(const Expr& expr, std::string& fmt, AstNodeExpr*& argsp, int field,
                          bool left);
    AstNodeStmt* lowerTextioCall(const Stmt& stmt, const std::string& name);
    AstNodeStmt* lowerTextWrite(const Stmt& stmt, const Expr& call);
    AstNodeStmt* lowerWriteline(const Stmt& stmt, const Expr& call);
    AstNodeStmt* lowerReadline(const Stmt& stmt, const Expr& call);
    AstNodeStmt* lowerTextRead(const Stmt& stmt, const Expr& call, bool hex);
    AstNodeStmt* lowerFileOpenClose(const Stmt& stmt, const Expr& call, bool open);
    AstNodeStmt* makeFileOpen(FileLine* flp, AstVar* filevarp, const Expr& nameExpr,
                              const std::string& modeName);
    AstNodeExpr* lowerEndfile(const Expr& expr);
    //! A failing assertion reports, and `severity failure` ends the run
    AstNodeStmt* lowerAssert(const Stmt& stmt);
    AstNodeStmt* assertBody(FileLine* flp, const Expr& condition, const Expr* messagep,
                            Stmt::Severity severity);
    AstNodeStmt* makeDeltaWait(FileLine* flp);
    AstNodeStmt* lowerDelay(const Expr& expr, FileLine* flp, bool zeroIsDelta = false);
    //! Hierarchical reads of the process being lowered, which sensitize a process(all)
    std::vector<AstNodeExpr*> m_externalReads;
    bool m_recordExternals = false;  // A process body is being lowered
    bool stmtsContainEdge(const std::vector<StmtP>& stmts) const;
    static void collectExprNames(const Expr& expr, std::set<std::string>& names);
    static bool usesExitNext(const std::vector<StmtP>& stmts);
    static bool usesBareWait(const std::vector<StmtP>& stmts);
    static bool usesSeverityFailure(const std::vector<StmtP>& stmts);
    AstNodeExpr* loopGuard(FileLine* flp) const;
    AstNodeStmt* lowerWhile(const Stmt& stmt);
    AstVar* newLoopFlag(FileLine* flp, const char* what);
    LoopFrame* findLoop(const std::string& label);
    AstNodeStmt* clearLoopFlag(FileLine* flp, AstVar* flagp);
    AstNodeStmt* setLoopFlag(FileLine* flp, AstVar* flagp, AstNodeExpr* condp);
    AstNodeExpr* lowerCond(const Expr& expr);
    bool containsEdgeCall(const Expr& expr, bool orEvent = false) const;
    AstNodeExpr* lowerMatching(const Expr& expr, AstNodeExpr* lp, AstNodeExpr* rp);
    //! Type information resolved for an attribute prefix
    struct AttrTypeInfo final {
        VType resolved;  // Type of the prefix when it names an object
        VType predefined;  // Predefined type when the prefix names one, e.g. integer
        const VType* typep = nullptr;  // Type the attribute applies to, null when unknown
        bool typeMark = false;  // The prefix names a type, not an object
    };
    bool lowerIndexedEventAttr(FileLine* flp, const Expr& expr, AstNodeExpr*& resultp);
    bool isFunctionCall(const Expr& expr) const;
    bool typeOfCall(const Expr& call, VType& out);
    bool resolveAttrDesignator(FileLine* flp, const Expr& prefix, AttrTypeInfo& info);
    void resolveAttrNameType(FileLine* flp, const Expr& prefix, AttrTypeInfo& info);
    AstNodeExpr* lowerEventAttr(FileLine* flp, const Expr& expr);
    AstNodeExpr* lowerLogicMarkAttr(FileLine* flp, const Expr& expr, const std::string& attribute,
                                    const VType& type);
    AstNodeExpr* lowerCharacterAttr(FileLine* flp, const Expr& expr, const std::string& attribute,
                                    const VType& type);
    AstNodeExpr* lowerEnumImage(const Expr& expr, const VType& type);
    AstNodeExpr* lowerEnumAttr(FileLine* flp, const Expr& expr, const std::string& attribute,
                               const VType& type);
    AstNodeExpr* lowerAttrWithArgs(FileLine* flp, const Expr& expr, const std::string& attribute,
                                   const VType& type);
    AstNodeExpr* lowerRangeAttr(FileLine* flp, const std::string& attribute, const VType& type);
    AstNodeExpr* lowerAttr(const Expr& expr);
    //! One run of elements covered by one associated value
    struct AggregateSegment final {
        int offset = 0;  // Bit offset of the segment
        int width = 1;  // Bit width of the segment
        const Expr* exprp = nullptr;  // Value covering the segment
    };
    bool packedBitAggregateApplies(const Expr& expr, const VType& type);
    AstNodeExpr* lowerPackedBitAggregate(FileLine* flp, const Expr& expr, const VType& type);
    bool collectRecordAggregateSegments(FileLine* flp, const Expr& expr, const VType& type,
                                        std::vector<AggregateSegment>& segments,
                                        const Expr*& othersValuep);
    bool collectArrayAggregateSegments(FileLine* flp, const Expr& expr, const VType& type,
                                       std::vector<AggregateSegment>& segments,
                                       const Expr*& othersValuep);
    void fillAggregateOthers(const VType& type, std::vector<AggregateSegment>& segments,
                             const Expr* othersValuep);
    bool verifyAggregateCoverage(FileLine* flp, const VType& type,
                                 std::vector<AggregateSegment>& segments);
    AstNodeExpr* lowerAggregateSegment(FileLine* flp, const VType& type,
                                       const AggregateSegment& segment);
    AstNodeExpr* assembleAggregate(FileLine* flp, const VType& type,
                                   const std::vector<AggregateSegment>& segments);
    AstNodeExpr* lowerAggregate(const Expr& expr, const VType& type);
    AstNodeExpr* lowerAggregateValue(const Expr& expr, const VType& type);
    //! Replicate an element value `count` times, folding a constant and chunking a
    //! run-time replication to stay below the Verilator replication limit
    AstNodeExpr* repeatValue(FileLine* flp, AstNodeExpr* valuep, int count, AstNodeDType* dtp);
    bool deriveAggregateType(const Expr& expr, VType& out);
    AstNodeExpr* lowerSelectedExpr(const Expr& expr);
    const VType* typeOfName(const Expr& expr) const;
    const VType* discreteRangeType(const Expr& expr) const;
    AstNodeExpr* elementOffset(FileLine* flp, AstNodeExpr* indexp, const VType& arrayType);
    bool dynamicSliceType(const Expr& slice, const VType& baseType, VType& out) const;
    const Expr& indexedPrefix(const Expr& expr) const;
    bool typeOfDesignator(const Expr& expr, VType& out) const;
    bool isCallPrefix(const Expr& prefix) const;
    bool isPartOfCall(const Expr& expr) const;
    bool typeOfPrefix(const Expr& prefix, VType& out) const;
    bool packageNameOf(const Expr& prefix, std::string& name) const;
    bool namesPackageFunction(const Expr& expr) const;
    AstNodeExpr* lowerAlias(const Expr& nameExpr, bool write);
    void registerAlias(const AliasDecl& alias);
    void registerSubprogramAlias(const AliasDecl& alias);
    AstNodeExpr* lowerPackageMember(const Expr& expr, const std::string& pkgName);
    VType typeOfTarget(const Expr& target, AstNodeExpr* lhsp) const;
    AstNodeExpr* lowerAlternatives(const Concurrent& conc, const VType& type);
    AstNodeStmt* lowerLatchedAlternatives(const Concurrent& conc, const VType& type,
                                          AstNodeExpr* lhsp);
    AstNodeStmt* lowerClockedAlternatives(const Concurrent& conc, const VType& type,
                                          AstNodeExpr* lhsp);
    bool concHasEdge(const Concurrent& conc) const;
    AstNodeStmt* lowerSelected(const Concurrent& conc);
    //! True when an alternative is `unaffected`, so the target holds while it is selected
    static bool selectedHolds(const Concurrent& conc);
    //! Lowered pieces of a selected assignment, shared by its conditional and case forms
    struct SelectedLowering final {
        FileLine* flp = nullptr;  // Source location
        const Concurrent* concp = nullptr;  // The selected assignment
        VType targetType;  // Resolved type of the target
        VType selectorType;  // Resolved type of the selector
        AstNodeDType* selDtp = nullptr;  // Data type of the selector
        AstNodeExpr* selectorp = nullptr;  // Lowered selector expression
        AstNodeExpr* lhsp = nullptr;  // Lowered target
        std::vector<AstNodeExpr*> values;  // Lowered value of each alternative
        bool tristate = false;  // A value is high-impedance, so the assignment is tristate

        void deleteValues(std::size_t from) const {
            for (std::size_t i = from; i < values.size(); ++i) {
                if (values[i]) values[i]->deleteTree();
            }
        }
    };
    bool lowerSelectedValues(SelectedLowering& ctx);
    AstNodeStmt* lowerSelectedTristate(SelectedLowering& ctx);
    AstNodeStmt* lowerSelectedLatch(SelectedLowering& ctx);
    AstNodeStmt* lowerSelectedCase(SelectedLowering& ctx);
    void emitConcurrent(const Concurrent& conc);
    void emitGenerateFor(const Concurrent& stmt);
    void emitLocalDecls(LocalPart& part, const std::vector<Decl>& decls,
                        const std::vector<TypeDecl>& types,
                        const std::vector<SubprogramDecl>& subprograms, const char* prefix,
                        std::set<std::string> declared = {});
    //! Values of a block's generic actuals, evaluated in the enclosing scope
    bool bindBlockGenericActuals(const Concurrent& conc, std::map<std::string, int64_t>& values);
    //! A name declared in a block hides the outer name it shares, in every table
    void hideOuterName(const std::string& folded);
    //! The names a nested declarative part declares hide outer ones when they are declared
    //! (IEEE 1076-2008 12.3). A second declaration in one part stays a duplicate, for which
    //! `declared` holds the names the part has declared so far
    void hideOuterNames(const Decl& decl, std::set<std::string>& declared);
    void emitLocalTypes(LocalPart& part, const std::vector<Decl>& decls,
                        const std::vector<TypeDecl>& types,
                        const std::vector<SubprogramDecl>& subprograms,
                        std::set<std::string>& declared);
    //! Declare a block's generics in its scope, taking unassociated ones from their defaults
    bool declareBlockGenerics(const Concurrent& conc,
                              const std::map<std::string, int64_t>& values);
    //! Check a block port's index range against its actual, which the port then is
    bool matchBlockPortRange(const PortDecl& port, const std::string& spelling,
                             const VType& actual);
    //! Resolve a block's port map to the actual signals, then name them in the block's scope
    bool bindBlockPorts(const Concurrent& conc);
    //! Integer choice ranges too wide to expand to one constant per value, as (low, high)
    using WideRanges = std::vector<std::pair<int64_t, int64_t>>;
    //! The values the choices so far cover: expanded values and the wide ranges
    struct ChoiceCover final {
        std::set<int64_t> values;
        std::set<std::string> longValues;  // Values of more than 32 bits
        WideRanges wide;
        std::pair<std::set<int64_t>::iterator, bool> insert(int64_t value) {
            return values.insert(value);
        }
        std::size_t count(int64_t value) const { return values.count(value); }
        std::size_t size() const { return values.size(); }
    };
    //! The constants of a choice list. Ranges wider than can be expanded go to `wideOut`
    //! when it is given, and are refused otherwise.
    bool lowerChoiceConsts(const std::vector<ExprP>& choices, const AstNodeExpr* selectorp,
                           const VType& selType, std::vector<AstConst*>& cops,
                           WideRanges* wideOut = nullptr);
    VType selectorType(const Expr& selector, AstNodeDType* dtp);
    //! Whether a choice list holds a range wider than can be expanded
    bool choiceListWide(const std::vector<ExprP>& choices);
    //! The condition that the selector is one of the constants or inside a wide range. The
    //! constants are consumed; null when the choice list is empty (the `others` arm).
    AstNodeExpr* choiceCond(FileLine* flp, const AstNodeExpr* selectorp,
                            std::vector<AstConst*>& cops, const WideRanges& wide);
    //! Whether a constant selector value is inside one of the ranges
    static bool wideContains(const WideRanges& wide, const AstConst* valuep);
    //! Add the values one choice list covers; a value already there is a duplicate
    //! or overlapping choice (IEEE 1076-2008 10.9)
    static bool addChoiceValues(const std::vector<AstConst*>& cops, ChoiceCover& covered,
                                const char* what);
    //! Add the wide ranges of one choice list, which must not overlap anything covered
    static bool addWideChoices(FileLine* flp, const WideRanges& wide, ChoiceCover& covered,
                               const char* what);
    //! Whether the choices cover every value the selector can take; a selector too
    //! wide to enumerate needs an `others` arm (IEEE 1076-2008 10.9)
    bool choicesComplete(AstNodeDType* selDtp, const VType& selType,
                         const ChoiceCover& covered) const;
    //! Whether a type has a resolution function: std_logic and the arrays built from
    //! it do, so several drivers are legal (IEEE 1076-2008 6.4.2.3)
    static bool isResolvedType(const VType& type) {
        if (type.typeName == "std_logic" || type.typeName == "std_logic_vector"
            || type.typeName == "unsigned" || type.typeName == "signed") {
            return true;
        }
        // A composite is resolved when every scalar subelement is (IEEE 1076-2008
        // 6.4.2.3); a record's fields and an array's element carry their own types
        if (type.isVector()) return type.elemp && isResolvedType(*type.elemp);
        if (type.kind == VType::RECORD) {
            if (type.fields.empty()) return false;
            for (const VField& field : type.fields.data()) {
                if (!isResolvedType(*field.type)) return false;
            }
            return true;
        }
        return false;
    }
    //! Emit `if (cond) $error(message); $finish;` as a module-level run-time check
    //! The statement that reports a run-time error and ends the run when `condp` holds
    AstNodeStmt* makeRuntimeErrorStmt(FileLine* flp, AstNodeExpr* condp,
                                      const std::string& message);
    void addRuntimeError(FileLine* flp, AstNodeExpr* condp, const std::string& message);
    bool aggregateBounds(const Expr& agg, int64_t& low, int64_t& high) const;
    //! Bounds an unconstrained array target takes from an aggregate's own choices
    void constrainAggregateType(const Expr& agg, VType& type) const;
    AstNodeStmt* lowerStmt(const Stmt& stmt);
    //! One concurrent assignment, with the statements an inlined call's locals produced
    void emitConcurrentAssign(const Concurrent& stmt);
    void emitClockedConcurrentAssign(const Concurrent& stmt, const VType& ltype,
                                     AstNodeExpr* lhsp);
    void emitDelayedConditional(const Concurrent& stmt, const VType& ltype, AstNodeExpr* lhsp);
    bool concurrentRunsOnce(const Concurrent& stmt);
    void emitDelayedOnce(const Concurrent& stmt, const VType& ltype, AstNodeExpr* lhsp,
                         AstNodeExpr* rhsp);
    void emitConcurrentWaveform(const Concurrent& stmt, const VType& ltype, AstNodeExpr* lhsp,
                                AstNodeExpr* rhsp);
    AstNodeStmt* lowerStmtList(const std::vector<StmtP>& stmts);
    AstNodeStmt* lowerStmtRange(const std::vector<StmtP>& stmts, std::size_t begin,
                                std::size_t end);
    AstNodeStmt* lowerIf(const Stmt& stmt);
    AstNodeStmt* lowerAssign(const Stmt& stmt, bool concurrent, bool variable = false);
    //! An assignment to a slice whose width is a run-time value: one guarded write per
    //! possible width, since a selection node needs a static width
    AstNodeStmt* lowerDynamicSliceAssign(const Stmt& stmt, bool variable);
    //! A sequential conditional assignment `v1 when c1 else ... vN` as a value expression;
    //! targetReadp supplies the value for an `unaffected` waveform (a read of the target)
    AstNodeExpr* lowerConditionalChain(FileLine* flp,
                                       const std::vector<std::pair<ExprP, ExprP>>& alternatives,
                                       const VType& type, AstNodeExpr* targetReadp);
    //! Split `(a, b) <= value` into one assignment per target, leftmost most significant
    AstNodeStmt* lowerAggregateAssign(FileLine* flp, const Expr& target, const Expr& value,
                                      bool variable, bool concurrentProc);
    void lowerProcess(const Process& process);
    bool resolveProcessSensitivity(const Process& process, std::vector<AstVar*>& sensVars);
    //! The signals a lowered process body reads, calls included, which sensitize a process(all)
    //! (IEEE 1076-2008 11.3)
    std::vector<AstVar*> bodySignals(AstNodeStmt* bodyp) const;
    //! Make the sensitivity items, none for a process(all) that reads no signal. False if one
    //! is refused
    bool buildProcessSensitivity(const Process& process, const std::vector<AstVar*>& sensVars,
                                 const std::vector<Edge>& edges, AstSenItem*& itemsp);
    //! Emit the asynchronous-reset flip-flop idiom as an edge-triggered always, whose
    //! sensitivity then carries the clock. False when the process is not that idiom.
    bool lowerFlopIdiom(const Process& process);
    void registerSubprograms(const std::vector<SubprogramDecl>& decls, int frame, int part = -1);
    void registerComponents(const std::vector<ComponentDecl>& components);
    bool subprogramMatches(const Expr& call, const SubprogramDecl& sub, std::string& why) const;
    static std::vector<std::pair<const FormalDecl*, std::string>>
    formalSlots(const SubprogramDecl& sub);
    bool markKind(const std::string& mark, VType::Kind& out) const;
    bool actualKind(const Expr& expr, VType::Kind& out) const;
    //! One expression's type as overload resolution sees it: whether it has one of its own
    //! and, when it does, that type
    struct ActualType final {
        bool known = false;
        VType type;
    };
    //! Types inferred while lowering one expression. A binary node types its whole left
    //! operand, so without this a chain of N operators infers N(N+1)/2 nodes. The map is
    //! empty whenever no expression is being lowered, and is dropped when one ends, since
    //! its entries refer to nodes of that expression.
    mutable std::map<const Expr*, ActualType> m_actualTypes;
    //! Nodes of the expression being lowered. Only these are memoized, since a synthesized
    //! expression lives on the stack or in a copy whose storage is reused.
    mutable std::set<const Expr*> m_loweredNodes;
    //! Nesting of open memos, so only the outermost one collects nodes and clears
    mutable int m_memoDepth = 0;
    //! Keeps the inference results of one expression's nodes alive, from the statement that
    //! lowers it until the last nested lowering returns. A synthesized expression is only
    //! alive while the lowering that built it runs, so it is never memoized.
    struct TypeMemo final {
        const Lowering& lower;
        //! Keep the nodes of one expression while no other memo is open
        TypeMemo(const Lowering& lowering, const Expr& expr)
            : lower{lowering} {
            if (lower.m_memoDepth++ == 0) lower.collectExprNodes(expr, lower.m_loweredNodes);
        }
        //! Keep the nodes of an expression the lowering has not reached yet
        explicit TypeMemo(const Lowering& lowering)
            : lower{lowering} {
            ++lower.m_memoDepth;
        }
        ~TypeMemo() {
            if (--lower.m_memoDepth == 0) {
                lower.m_actualTypes.clear();
                lower.m_loweredNodes.clear();
            }
        }
        VL_UNCOPYABLE(TypeMemo);
    };
    //! Record the nodes of an expression, so its inference results can be kept by address
    static void collectExprNodes(const Expr& expr, std::set<const Expr*>& nodes);
    bool actualType(const Expr& expr, VType& out) const;
    bool actualTypeUncached(const Expr& expr, VType& out) const;
    bool actualTypeUnary(const Expr& expr, VType& out) const;
    bool actualTypeBinary(const Expr& expr, VType& out) const;
    bool binaryResultType(FileLine* flp, const std::string& op, const VType& aType,
                          const VType& bType, VType& out) const;
    std::vector<VType> overloadedTypes(const Expr& expr) const;
    bool operatorTakes(FileLine* flp, const std::string& op, const VType& lhs, const VType& rhs,
                       const VType* contextp) const;
    bool pickOperandTypes(const Expr& expr, const VType* contextp, std::array<VType, 2>& types,
                          std::array<bool, 2>& overloaded) const;
    bool actualTypeName(const Expr& expr, VType& out) const;
    bool actualTypeIndex(const Expr& expr, VType& out) const;
    bool actualTypeAttr(const Expr& expr, VType& out) const;
    bool packageCallType(const Expr& name, VType& out) const;
    bool actualTypeCall(const Expr& expr, VType& out) const;
    bool formalType(const TypeSpec& spec, VType& out, const ScopeSave* scopep = nullptr) const;
    static bool typesMatch(const VType& formal, const VType& actual);
    static bool sameBaseType(const VType& lhs, const VType& rhs);
    static bool kindAccepts(VType::Kind formal, VType::Kind actual);
    //! Whether a value belongs to the target's base type, for an assignment, a return
    //! or a generic actual (IEEE 1076-2008 10.5.1, 10.5.2, 12.5)
    bool valueConforms(const VType& target, const Expr& value, const char* what,
                       bool checkShape = true) const;
    static bool isNumericLiteral(const Expr& expr);
    static bool sameShape(const VType& target, const VType& value);
    //! Whether a type conversion's target and operand types are closely related
    //! (IEEE 1076-2008 9.3.6)
    static bool conversionRelated(const VType& target, const VType& source);
    //! Whether two operands of a logical operator have the same element type
    bool logicalOperandsConform(const Expr& a, const Expr& b, const VType& aLowered,
                                const VType& bLowered) const;
    //! Whether two operands of a relational operator have related base types
    bool relationalOperandsConform(const Expr& a, const Expr& b) const;
    bool formalsAccept(const Expr& call, const SubprogramRef& ref) const;
    bool formalsExact(const Expr& call, const SubprogramRef& ref) const;
    bool userDeclarationShadows(const Expr& call) const;
    std::vector<const SubprogramRef*> visibleSubprograms(const std::string& name) const;
    const SubprogramDecl* resolveCall(const Expr& call, bool function,
                                      const SubprogramRef** foundpp = nullptr,
                                      const VType* contextp = nullptr);
    bool choosesByResult(const Expr& expr) const;
    const VType* baseContext(const Expr& expr, const TypeSpec& mark, VType& base,
                             const ScopeSave* scopep = nullptr) const;
    std::vector<const SubprogramRef*> userOperators(const Expr& expr, const VType* contextp) const;
    bool userOperatorType(const Expr& expr, VType& out, bool& decided) const;
    AstNodeExpr* lowerUserOperator(const Expr& expr, const VType* contextp, bool& found);
    //! Bind a name of the callee, over an enclosing name of the same spelling it hides
    static void bindName(InlineEnv& env, const std::string& name, InlineBinding&& binding);
    //! The formals hide what the scope of the declaration calls by their names, so a value
    //! known only at run time is not mistaken for a constant (IEEE 1076-2008 12.3)
    void hideFormals(const SubprogramDecl& subp);
    void captureBaseFor(const SubprogramRef& ref, ScopeSave& base, InlineEnv& env);
    AstNodeExpr* inlineBinding(FileLine* flp, const std::string& name, bool write) const;
    bool evalFormalDecls(const SubprogramDecl& sub, const std::set<std::string>& given,
                         const ScopeSave& base, InlineEnv& env,
                         std::map<const FormalDecl*, VType>& types, InlineEnv& defaults);
    bool bindSubprogramFormals(const Expr& call, const SubprogramDecl& sub, const ScopeSave& base,
                               InlineEnv& env, AstNodeStmt*& prologsp, AstNodeStmt*& epilogsp,
                               bool lvalueFormals, bool concurrent);
    AstNodeExpr* lowerFunctionCall(const Expr& call, const VType* contextp,
                                   const SubprogramRef* forcedp = nullptr);
    bool bindFunctionLocals(const SubprogramDecl& subp, InlineEnv& env);
    void noteReturnedType(InlineFrame& frame, const Expr& value, AstNodeExpr* valuep);
    void noteCallType(const Expr& call, AstNodeExpr* resultp, VType type);
    AstNodeExpr* adoptCallResultType(AstNodeExpr* resultp, const Expr& call,
                                     const SubprogramDecl& subp, const VType& retType,
                                     const VType* contextp);
    AstNodeExpr* evalFuncBlock(const std::vector<StmtP>& stmts, std::size_t index, InlineEnv& env,
                               const InlineCont& cont, const InlineCont* exitContp, int depth);
    bool evalFuncVarAssign(const Stmt& stmt);
    bool evalFuncElementAssign(const Stmt& stmt);
    AstNodeExpr* joinReturned(FileLine* flp, AstNodeExpr* condp, AstNodeExpr* thenp,
                              AstNodeExpr* elsep);
    AstNodeExpr* evalFuncExitNext(const std::vector<StmtP>& stmts, std::size_t i,
                                  const InlineCont& cont, const InlineCont* exitContp, int depth);
    AstNodeExpr* evalFuncBlockBody(const std::vector<StmtP>& stmts, std::size_t index,
                                   const InlineCont& cont, const InlineCont* exitContp, int depth);
    static bool isStraightLine(const std::vector<StmtP>& stmts);
    static bool isStraightIf(const Stmt& stmt);
    static bool isStraightCase(const Stmt& stmt);
    bool evalProcedureCall(const Stmt& stmt, int depth);
    bool evalStraightLine(const std::vector<StmtP>& stmts, InlineEnv& env, int depth);
    bool evalMergedBranches(const Stmt& stmt, std::size_t branchIndex, InlineEnv& env, int depth);
    bool evalMergedCase(const Stmt& stmt, InlineEnv& env, int depth);
    void mergeBranchEnvs(FileLine* flp, AstNodeExpr* condp, InlineEnv& thenEnv, InlineEnv& elseEnv,
                         InlineEnv& outEnv, std::set<std::string>& merged);
    AstNodeExpr* holdInTemp(FileLine* flp, const std::string& name, AstNodeExpr* valuep);
    void holdLargeActuals(const SubprogramDecl& subp, InlineEnv& env);
    void materializeEntries(FileLine* flp, InlineEnv& env, const std::set<std::string>& names);
    AstNodeExpr* evalFuncBranches(const Stmt& stmt, std::size_t branchIndex,
                                  const InlineCont& cont, const InlineCont* exitContp, int depth);
    AstNodeExpr* evalFuncCase(const Stmt& stmt, const InlineCont& cont,
                              const InlineCont* exitContp, int depth);
    AstNodeExpr* lowerExternalName(const Expr& expr);
    AstNodeExpr* evalFuncReturn(const Stmt& stmt);
    bool funcForBounds(const Stmt& stmt, int64_t& left, int64_t& right, bool& up);
    bool foldFuncCond(const Expr& cond, bool& taken);
    bool execFuncStatic(const Stmt& loop, const InlineCont& postCont, int depth,
                        AstNodeExpr*& resultp);
    FuncExec execFuncLoop(const Stmt& stmt, int depth);
    FuncExec execFuncIterations(const Stmt& stmt, int64_t value, int64_t right, bool up,
                                int depth);
    FuncExec execFuncStmts(const std::vector<StmtP>& stmts, int depth);
    bool execFuncCaseArm(const Stmt& stmt, const std::vector<StmtP>*& armp);
    AstNodeExpr* evalFuncFor(const Stmt& stmt, const InlineCont& postCont, int depth);
    bool conjunctFolds(const Expr& cond, bool value);
    AstNodeExpr* evalFuncWhile(const Stmt& stmt, const InlineCont& postCont, int depth);
    AstNodeExpr* updateLocalElement(FileLine* flp, AstNodeExpr* oldp, AstNodeExpr* valuep,
                                    AstNodeDType* elemDtp, AstNodeExpr* lsbp, int width);
    AstNodeStmt* lowerProcedureCall(const Expr& callExpr, bool concurrent);
    //! Result of a function expanded as statements
    struct FnExpansion final {
        AstNodeExpr* valuep = nullptr;  // Read of the result variable
    };
    AstNodeStmt* expandSubprogram(const Expr& callExpr, const SubprogramDecl& subp, InlineEnv& env,
                                  ScopeSave& base, AstNodeStmt* prologsp, FnExpansion* fnp);
    AstNodeStmt* lowerReturn(const Stmt& stmt);
    static bool containsReturn(const Stmt& stmt);
    //! What a function body needs the statement form for: a report or assert only runs when
    //! the call does, and a loop or conditional element write only stays small that way
    struct StatementBody final {
        bool reports = false;  // A report or assert, which a fold has nowhere to place
        bool bulky = false;  // A loop or conditional element write, which a fold enlarges
    };
    bool isLineOutput(const Stmt& stmt) const;
    StatementBody statementBody(const SubprogramDecl& subp) const;
    //! Bind the non-trivial actuals of a function call to variables; false if all fold
    bool materializeActuals(const SubprogramDecl& subp, InlineEnv& env, AstNodeStmt*& prologsp);
    //! `uniform` of ieee.math_real: its seed steps and the real result
    AstNodeStmt* lowerUniform(const Expr& callExpr);
    AstNodeStmt* lowerProcChain(const std::vector<const Stmt*>& stmts, std::size_t index,
                                bool& fallsThroughp);
    AstNodeStmt* lowerProcChainWithTail(const std::vector<StmtP>& stmts,
                                        const std::vector<const Stmt*>& tail, bool& fallsThroughp);
    AstNodeStmt* lowerProcIf(const Stmt& stmt, std::size_t branchIndex,
                             const std::vector<const Stmt*>& tail, bool& fallsThroughp);
    AstNodeStmt* lowerProcCase(const Stmt& stmt, const std::vector<const Stmt*>& tail,
                               bool& fallsThroughp);
    static void deleteInlineEnv(InlineEnv& env);
    static InlineEnv cloneInlineEnv(const InlineEnv& env);
    static std::vector<const Stmt*> rawPtrs(const std::vector<StmtP>& stmts);

public:
    //! Fold a static expression to a constant, or null when one operand is not static
    static AstConst* foldStatic(AstNodeExpr* exprp);
    explicit Lowering(AstNetlist* rootp, const PackageTable::Impl* packagesp = nullptr,
                      const ModuleMap* modulesp = nullptr, Design* designp = nullptr)
        : m_rootp{rootp}
        , m_modulesp{modulesp}
        , m_packagesp{packagesp}
        , m_designp{designp} {}
    ~Lowering() {
        for (AstNodeExpr* const originp : m_origins) originp->deleteTree();
    }
    VL_UNCOPYABLE(Lowering);

    bool emit(const EntityUnit& entity, const Architecture& arch, AstModule* modp,
              const GenericBindings* bindingsp = nullptr,
              const PortBoundsMap* portBoundsp = nullptr);
    AstNode* lowerInstance(const Concurrent& conc);
    //! One generic of an entity, as seen from an instance's generic map
    struct InstanceGeneric final {
        const GenericDecl* declp;  // The generic declaration
        std::string folded;  // Folded name
        std::string spelling;  // As written
    };

    //! State shared while binding one instance's port associations
    struct InstancePortBind final {
        const Concurrent& conc;  // Instance statement binding the ports
        const EntityUnit* entityp;  // Entity being instantiated, null when unknown
        const PortBoundsMap& portBounds;  // Bounds of the unconstrained ports, from the instance
        bool defaultError;  // The port default was rejected, with its error reported
        // Assignments converting outputs onto their actuals, each with the temporary it reads
        std::vector<std::pair<std::unique_ptr<Concurrent>, VarInfo>> conversions;
    };

    bool emitPrelude(const EntityUnit& entity, const Architecture& arch,
                     const GenericBindings* bindingsp);
    void emitEntityDecls(const EntityUnit& entity, const Architecture& arch);
    void emitPorts(const EntityUnit& entity, const PortBoundsMap* portBoundsp);
    //! Declare a view port: the record as an internal signal and one port per element
    void emitViewPort(const EntityUnit& entity, const PortDecl& port, int& pinNum);
    //! The view a port declares, found in this scope or in the entity's packages
    bool findPortView(const EntityUnit& entity, const PortDecl& port, VType& objType,
                      ViewInfo& view);
    //! Resolve a view name, or an alias of one, to its record type and element directions
    bool findViewByName(const EntityUnit* entityp, const std::string& name, const std::string& pkg,
                        bool converse, VType& out, int depth = 0);
    //! Replace the associations of view ports by one association per element
    bool bindConvertedPort(InstancePortBind& ctx, AstVar* portp, const PortAssoc& assoc,
                           const VType& portType, AstNodeExpr*& actualp);
    bool expandViewAssocs(const Concurrent& conc, const EntityUnit* entityp);
    const std::vector<PortAssoc>& instanceAssocs(const Concurrent& conc) const;
    void emitArchitectureDecls(const Architecture& arch);

    const Architecture* selectInstanceArchitecture(const Concurrent& conc,
                                                   const EntityUnit& entity);
    static void freeGenericBindings(GenericBindings& bindings);
    bool bindTypeGeneric(const PortAssoc& assoc, const std::string& folded,
                         GenericBindings& bindings);
    bool bindSubprogramGeneric(const PortAssoc& assoc, const std::string& folded,
                               GenericBindings& bindings);
    bool bindRealGeneric(const PortAssoc& assoc, const std::string& folded,
                         GenericBindings& bindings);
    bool bindStringGeneric(const InstanceGeneric& item, const PortAssoc& assoc,
                           GenericBindings& bindings);
    bool bindValueGeneric(const Concurrent& conc, const EntityUnit& entity,
                          const InstanceGeneric& item, const PortAssoc& assoc,
                          GenericBindings& bindings);
    bool bindOneGeneric(const Concurrent& conc, const EntityUnit& entity,
                        const InstanceGeneric& item, const PortAssoc* assocp,
                        GenericBindings& bindings);
    bool bindInstanceGenerics(const Concurrent& conc, const EntityUnit& entity,
                              GenericBindings& bindings);

    bool lookupInstanceModule(const Concurrent& conc, AstModule*& modp,
                              const EntityUnit*& entityp);
    bool checkComponentConformance(const Concurrent& conc, const EntityUnit& entity);
    bool selectInstanceArchitecture(const Concurrent& conc, const EntityUnit* entityp,
                                    AstModule*& modp);
    bool specializeInstancePorts(const Concurrent& conc, const EntityUnit* entityp,
                                 AstModule*& modp, PortBoundsMap& portBounds);
    bool collectInstancePorts(const Concurrent& conc, AstModule* modp,
                              std::vector<AstVar*>& ports);
    VType instanceRecordPortType(const EntityUnit* entityp, const AstVar* portp) const;
    static const VField* findRecordField(const VType& rec, const std::string& member);
    AstNodeExpr* instanceDeclaredDefault(const Concurrent& conc, const EntityUnit* entityp,
                                         const AstVar* portp, const VType& aggType,
                                         const VType& portType, bool& defaultError);
    bool bindRecordMemberPort(InstancePortBind& ctx, AstVar* portp,
                              const std::vector<const PortAssoc*>& assocs, const VType& recType,
                              AstNodeExpr*& actualp);
    bool bindWholePort(InstancePortBind& ctx, AstVar* portp, const PortAssoc& assoc,
                       const VType& aggType, const VType& portType, AstNodeExpr*& actualp);
    bool bindPartialPort(InstancePortBind& ctx, AstVar* portp,
                         const std::vector<const PortAssoc*>& assocs, const VType& portType,
                         const VType& partType, bool declared, AstNodeExpr*& actualp);
    bool bindInstancePort(InstancePortBind& ctx, AstVar* portp, size_t portIndex, AstPin*& pinsp);
    bool hasDeferredConsts() const { return !m_deferredConsts.empty(); }
    void scanBodyIntConsts(const std::vector<PackageUnit>& packages);
    std::string deferredOwner() const {
        return m_deferredConsts.empty() ? std::string{} : m_deferredConsts.front().owner;
    }

    void emitPackage(const PackageUnit& pkg, PackageTable::Impl& table,
                     const GenericBindings* bindingsp = nullptr,
                     const std::string& publishName = {});
    void emitPackageSignal(const PackageUnit& pkg, const Decl& decl, const std::string& pubName,
                           const PackageTable::Impl& table);
    void completeDeferredConsts();
    PackageInfo publishedInfo(const PackageUnit& pkg, const PackageInfo* specp);
    void instantiatePackage(const std::vector<PackageUnit>& packages, const PackageInstance& inst,
                            PackageTable::Impl& table);
};

// Helpers shared by the lowering translation units
bool predefinedUnit(const std::string& unit, int64_t& out);
bool physicalValue(const Design& design, const Expr& expr, int64_t& out);
void addPhysicalUnits(const TypeDecl& decl, Design& design);
bool mentionsRealValue(const Expr& expr);
//! A function of ieee.math_real that this frontend folds and lowers on doubles
bool isMathRealFunction(const std::string& name);
bool isIndexRangeAttribute(const std::string& attribute);
bool aggregateHasOthers(const Expr& expr);
VType cloneArrayChain(const VType& type);
std::string stringTextOfConst(AstConst* constp);
std::string logicTextOfConst(const AstConst* constp);
bool astHasZ(AstNode* nodep);
bool hasMetavalues(const VType& type);
void errorCaseCoverage(FileLine* flp);
bool selectedBits(AstVarRef* refp, int& lsb, int& width);
bool homograph(const SubprogramDecl& lhs, const SubprogramDecl& rhs);
bool readsFile(const SubprogramDecl& subp);
bool isUnconstrainedMark(const std::string& mark);
bool isVectorKind(const VType::Kind kind);
bool integralRealLiteral(const Expr& expr, double& value);
bool fileReadValue(const std::string& line, size_t& pos, int width, bool hex, std::string& bits);
bool unconstrainedVectorSpec(const TypeSpec& spec);
bool isBuiltinGenericMark(const std::string& mark);
bool memberTypeUnconstrained(const TypeSpec& type);

}  // namespace vhdlnative
#endif  // Guard
