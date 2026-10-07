#pragma once

#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fps::editor {

enum class AssetEditorKind { Scene, Blueprint };

struct AssetEditorDocument {
    std::string id;
    std::string label;
    AssetEditorKind kind = AssetEditorKind::Scene;
    bool dirty = false;
};

// The host owns tab identity and focus only. Typed documents keep their existing data/save
// lifecycle.
class AssetEditorHost {
  public:
    void upsert(AssetEditorDocument document) {
        if (document.id.empty() || document.label.empty())
            throw std::invalid_argument("asset editor documents require an id and label");
        const auto found = find(document.id);
        if (found == documents_.end()) {
            documents_.push_back(std::move(document));
        } else {
            *found = std::move(document);
        }
        if (activeId_.empty())
            activeId_ = documents_.front().id;
    }

    void close(std::string_view id) {
        const auto found = find(id);
        if (found == documents_.end())
            return;
        const bool wasActive = found->id == activeId_;
        documents_.erase(found);
        if (wasActive)
            activeId_ = documents_.empty() ? std::string{} : documents_.front().id;
    }

    bool activate(std::string_view id) {
        if (find(id) == documents_.end())
            return false;
        activeId_ = id;
        return true;
    }

    const AssetEditorDocument *active() const {
        const auto found = find(activeId_);
        return found == documents_.end() ? nullptr : &*found;
    }
    const std::vector<AssetEditorDocument> &documents() const {
        return documents_;
    }

  private:
    auto find(std::string_view id) {
        return std::find_if(documents_.begin(), documents_.end(),
                            [id](const auto &document) { return document.id == id; });
    }
    auto find(std::string_view id) const {
        return std::find_if(documents_.begin(), documents_.end(),
                            [id](const auto &document) { return document.id == id; });
    }

    std::vector<AssetEditorDocument> documents_;
    std::string activeId_;
};

} // namespace fps::editor
