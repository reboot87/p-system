#include "toolbox/ToolCatalog.h"

#include <algorithm>

namespace arecord {
namespace toolbox {

namespace {

bool LessItem(const ToolDescriptor& a, const ToolDescriptor& b)
{
    if (a.order != b.order) return a.order < b.order;
    return a.id < b.id;   // 同序稳定可复现，不依赖扫描顺序
}

bool LessGroup(const ToolNavGroup& a, const ToolNavGroup& b)
{
    const int aOrder = a.items.empty() ? 0 : a.items.front().order;
    const int bOrder = b.items.empty() ? 0 : b.items.front().order;
    if (aOrder != bOrder) return aOrder < bOrder;
    return a.title < b.title;
}

} // namespace

std::vector<ToolNavGroup> BuildToolNav(const ToolRegistry& registry)
{
    std::vector<ToolNavGroup> groups;

    for (const ToolEntry& entry : registry.All()) {
        if (entry.context != AIRUI_CTX_UI) continue;
        if (!entry.available) continue;
        // nav.label 是显式 opt-in：没有它就不该出现在侧栏，哪怕有 name。
        if (entry.navLabel.empty()) continue;

        ToolDescriptor item;
        item.id       = entry.id;
        item.label    = entry.navLabel;
        item.group    = entry.navGroup;
        item.order    = entry.navOrder;
        item.mode     = entry.actualMode;
        item.commands = entry.commands;

        auto groupIt = std::find_if(groups.begin(), groups.end(),
                                    [&item](const ToolNavGroup& g) {
                                        return g.title == item.group;
                                    });
        if (groupIt == groups.end()) {
            ToolNavGroup group;
            group.title = item.group;
            groups.push_back(std::move(group));
            groupIt = groups.end() - 1;
        }
        groupIt->items.push_back(std::move(item));
    }

    for (ToolNavGroup& group : groups)
        std::sort(group.items.begin(), group.items.end(), LessItem);
    std::sort(groups.begin(), groups.end(), LessGroup);

    return groups;
}

const ToolDescriptor* FindToolDescriptor(const std::vector<ToolNavGroup>& groups,
                                         const std::string& id)
{
    for (const ToolNavGroup& group : groups) {
        for (const ToolDescriptor& item : group.items) {
            if (item.id == id) return &item;
        }
    }
    return nullptr;
}

} // namespace toolbox
} // namespace arecord
