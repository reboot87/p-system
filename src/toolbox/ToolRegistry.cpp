// ============================================================
// AirUI - ToolRegistry.cpp
// ============================================================
#include "toolbox/ToolRegistry.h"

#include "toolbox/ToolManifest.h"

#include <string>
#include <utility>

namespace arecord {
namespace toolbox {

namespace {

const std::string kEmpty;

std::string Describe(const ToolEntry& entry)
{
    std::string line = "[tool] ctx=";
    line += ContextName(entry.context);
    line += " id=";
    line += entry.id.empty() ? "<unknown>" : entry.id;
    line += entry.available ? " available=1" : " available=0";
    line += " mode=";
    line += LoadModeName(entry.actualMode);
    if (entry.declaredMode != entry.actualMode) {
        line += " declared=";
        line += LoadModeName(entry.declaredMode);
    }
    if (!entry.available && !entry.lastError.empty()) {
        line += " error=";
        line += entry.lastError;
    }
    return line;
}

} // namespace

const ToolEntry& ToolRegistry::Register(ToolEntry entry)
{
    for (ToolEntry& existing : m_entries) {
        if (existing.id == entry.id && existing.context == entry.context) {
            existing = std::move(entry);
            if (m_log) m_log(Describe(existing));
            return existing;
        }
    }
    m_entries.push_back(std::move(entry));
    if (m_log) m_log(Describe(m_entries.back()));
    return m_entries.back();
}

bool ToolRegistry::Available(const std::string& id, AiruiContext context) const
{
    const ToolEntry* entry = Find(id, context);
    return entry && entry->available;
}

const ToolEntry* ToolRegistry::Find(const std::string& id, AiruiContext context) const
{
    for (const ToolEntry& entry : m_entries) {
        if (entry.id == id && entry.context == context) return &entry;
    }
    return nullptr;
}

const std::string& ToolRegistry::LastError(const std::string& id, AiruiContext context) const
{
    const ToolEntry* entry = Find(id, context);
    return entry ? entry->lastError : kEmpty;
}

std::vector<ToolEntry> ToolRegistry::List(AiruiContext context) const
{
    std::vector<ToolEntry> out;
    for (const ToolEntry& entry : m_entries) {
        if (entry.context == context) out.push_back(entry);
    }
    return out;
}

std::vector<ToolEntry> ToolRegistry::All() const
{
    return m_entries;
}

void ToolRegistry::Clear()
{
    m_entries.clear();
}

} // namespace toolbox
} // namespace arecord
