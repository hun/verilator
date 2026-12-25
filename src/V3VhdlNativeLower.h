// -*- mode: C++; c-file-style: "cc-mode" -*-
//*************************************************************************
// DESCRIPTION: Verilator: Self-contained VHDL frontend: lowering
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

#ifndef VERILATOR_V3VHDLNATIVELOWER_H_
#define VERILATOR_V3VHDLNATIVELOWER_H_

#include "config_build.h"
#include "verilatedos.h"

#include "V3VhdlNativeAst.h"

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class AstConst;
class AstInitialStatic;
class AstModule;
class AstNetlist;
class AstNode;
class AstVar;

namespace vhdlnative {

struct VType;

//! Module created for each entity, so instances can bind to it by name
using ModuleMap = std::map<std::string, AstModule*>;

//! Index range fixed for an unconstrained entity port by one instantiation
struct PortBounds final {
    int left = 0;  // Index range left bound
    int right = 0;  // Index range right bound
    bool ascending = false;  // Index range is `to`, not `downto`
    // A port of an unconstrained record: one member entry per element, declaration order
    bool isRecord = false;
    std::vector<std::string> memberNames;  // Record member names
    std::vector<int> memberLeft;  // Index range left bound of each member
    std::vector<int> memberRight;  // Index range right bound of each member
    std::vector<bool> memberAscending;  // Index range direction of each member
};
using PortBoundsMap = std::map<std::string, PortBounds>;

//! Cache key for one specialized entity module. Each part has a distinct meaning so
//! coverage tests never depend on a raw string prefix.
struct SpecKey final {
    std::string entity;  // Folded entity name
    std::string portPart;  // Canonical "|ports|..." text, empty when no ports were bound
    std::string arch;  // Folded architecture name
    std::string genericPart;  // Canonical "|name=value..." text
};
struct SpecKeyLess final {
    bool operator()(const SpecKey& a, const SpecKey& b) const {
        return std::tie(a.entity, a.portPart, a.arch, a.genericPart)
               < std::tie(b.entity, b.portPart, b.arch, b.genericPart);
    }
};

//! Record type mark -> the names of its unconstrained array elements
using UnconstrainedRecordMap = std::unordered_map<std::string, std::unordered_set<std::string>>;

//! Elaborated package declarations, shared by every unit that uses them
class PackageTable final {
public:
    struct Impl;  // Elaborated packages, private to the lowering stage

    PackageTable();
    ~PackageTable();
    PackageTable(const PackageTable&) = delete;
    PackageTable& operator=(const PackageTable&) = delete;

    Impl& impl() { return *m_implp; }
    const Impl& impl() const { return *m_implp; }

private:
    std::unique_ptr<Impl> m_implp;  // Elaborated package declarations
};

struct Design;

//! Elaborate the declarative parts of all packages
void lowerPackages(const DesignLibrary& library, AstNetlist* rootp, PackageTable& table,
                   Design& design) VL_MT_DISABLED;

//! Create the module of every entity, so an instance can bind before it is lowered
void createModules(const std::vector<EntityUnit>& entities, AstNetlist* rootp,
                   ModuleMap& modules) VL_MT_DISABLED;

//! Design context shared by every lowering of one run. Entities whose generics lack
//! a default get a module per generic binding; the specializations are cached by key.
struct Design final {
    std::unordered_map<std::string, const EntityUnit*> entities;  // Folded entity name -> entity
    // Folded entity name -> default architecture
    std::unordered_map<std::string, const Architecture*> archs;
    // Folded entity name -> folded architecture name -> architecture
    std::unordered_map<std::string, std::map<std::string, const Architecture*>> archsByName;
    // (entity, architecture) selected by an instance -> the module lowered with it
    std::map<std::pair<std::string, std::string>, AstModule*> archModules;
    std::map<SpecKey, AstModule*, SpecKeyLess> specializations;  // Binding key -> module
    std::unordered_set<std::string> instantiated;  // Entities named by at least one instance
    // (parent, child) entity pairs where the child also reaches the parent through its own
    // instances, so the child is not made a non-top by this instance
    std::set<std::pair<std::string, std::string>> recursiveEdges;
    // Signals whose type has no resolution function, in any unit: at most one driver across
    // the design (IEEE 1076-2008 6.4.2.3). A package signal is driven from every unit.
    std::set<AstVar*> unresolvedSignals;
    // Static initial values of package signals, which a declaration in any unit may read
    std::map<const AstVar*, AstConst*> packageSignalValues;
    // The declared type of every entity port, whose AST data type is a flat vector
    std::unordered_map<const AstVar*, std::shared_ptr<VType>> portTypes;
    std::unordered_set<std::string> baseUsed;  // Entities whose base module an instance binds to
    UnconstrainedRecordMap unconstrainedRecordMembers;  // Unconstrained record elements
    // Physical unit name -> multiple of its type's step unit, and the names two physical
    // types give different multiples to, which no literal can name without its type
    std::unordered_map<std::string, int64_t> unitFactors;
    // Unit names with conflicting multiples; no literal can name them
    std::unordered_set<std::string> ambiguousUnits;
    // The always of each process with a sensitivity list that tests no edge or event -> its
    // time-zero run
    std::unordered_map<const AstNode*, AstInitialStatic*> levelProcesses;
    // Targets of variable assignments, which are no drivers as those of a signal are
    std::unordered_set<const AstVar*> variableps;
    int specSeq = 0;  // Disambiguates the specialized module names
    // Specializations of one entity active on the lowering stack, by folded entity name
    std::unordered_map<std::string, int> specActive;
};

//! Whether a successful specialization of this entity exists. withPorts restricts the
//! test to unconstrained-port specializations; otherwise all specializations count.
inline bool specializationCovers(const Design& design, const std::string& entity, bool withPorts) {
    return std::any_of(design.specializations.begin(), design.specializations.end(),
                       [&](const auto& entry) {
                           return entry.second && entry.first.entity == entity
                                  && (!withPorts || !entry.first.portPart.empty());
                       });
}

//! Whether a port spec fixes every unconstrained element of its record type
bool recordPortFullyConstrained(const PortDecl& port, const UnconstrainedRecordMap& members);

//! Whether an entity port's index range is fixed by each instance, not the entity
bool hasUnconstrainedPorts(const EntityUnit& entity, const UnconstrainedRecordMap& members);

//! Whether an entity's base module needs an instance's generic or port bindings
bool entityNeedsSpecialization(const EntityUnit& entity, const Design& design);

//! Report why an unconstrained-port entity with no instance cannot be modelled
void reportUnspecializedPorts(const EntityUnit& entity, const UnconstrainedRecordMap& members);

//! Record the unconstrained elements of every record type declared in the library
void collectUnconstrainedRecordMembers(const DesignLibrary& library,
                                       UnconstrainedRecordMap& out) VL_MT_DISABLED;

//! Record the physical unit names declared by the packages and entities of the library
void collectPhysicalUnits(const DesignLibrary& library, Design& design) VL_MT_DISABLED;

//! Point every reference to a package signal at its package, which the references of one
//! unit cannot name themselves
void linkPackageSignalRefs(AstNetlist* rootp, const PackageTable& table) VL_MT_DISABLED;
//! Type each one-bit select as `bit`, as the optimizer does for the one-bit values it builds,
//! so two selects of one bit compare equal wherever it merges them
void normalizeBitSelects(AstNetlist* rootp) VL_MT_DISABLED;

//! Report every unresolved signal that more than one emitted statement drives
void checkDrivers(AstNetlist* rootp, const Design& design) VL_MT_DISABLED;

//! Let a variable pass on a 'Z' to a signal
void lowerHighZVariables(AstNetlist* rootp, const Design& design) VL_MT_DISABLED;

//! Make each process that drives a signal that may be 'Z' a single driver
void replaceTimeZeroRuns(AstNetlist* rootp, const Design& design) VL_MT_DISABLED;

//! Decide each comparison with 'Z' of a value that is never 'Z'
void foldHighZCompares(AstNetlist* rootp) VL_MT_DISABLED;

//! Turn each process that is provably combinational into a combinational block
void makeCombProcesses(AstNetlist* rootp, const Design& design) VL_MT_DISABLED;

//! Lower one entity/architecture pair into the module created for its entity. False
//! if the entity's generics have no defaults to elaborate, and no binding supplied
bool lower(AstNetlist* rootp, const EntityUnit& entity, const Architecture& arch, AstModule* modp,
           const PackageTable& table, const ModuleMap& modules, Design& design,
           const PortBoundsMap* portBoundsp = nullptr) VL_MT_DISABLED;

}  // namespace vhdlnative

#endif  // Guard
