#pragma once

#include "engine/scene/scene.hpp"
#include "projects/fps-editor/blueprint-document.hpp"
#include "projects/fps-editor/widget-snapshot.hpp"

#include <variant>
#include <vector>

namespace fps::editor {

// One editor-wide timeline. Each entry stores the pre-edit value of each captured document;
// applying history swaps that value with the live one, making the same operation redoable.
class EditorTransactions {
    using Snapshot = std::variant<scene::Scene, scene::GameObjectBlueprint, WidgetSnapshot>;

  public:
    class Scope {
      public:
        explicit Scope(EditorTransactions &owner) : owner_(owner) {}
        Scope(const Scope &) = delete;
        Scope &operator=(const Scope &) = delete;
        Scope(Scope &&) = delete;
        Scope &operator=(Scope &&) = delete;

        ~Scope() {
            if (!committed_)
                restore();
        }

        void capture(scene::Scene &value) {
            if (!hasScene_) {
                snapshots_.emplace_back(value);
                hasScene_ = true;
                scene_ = &value;
            }
        }

        void capture(BlueprintDocument &document) {
            if (document.open && !hasBlueprint_) {
                snapshots_.emplace_back(document.blueprint);
                hasBlueprint_ = true;
                blueprint_ = &document;
            }
        }

        void commit() {
            if (committed_)
                return;
            if (changed())
                owner_.push(std::move(snapshots_));
            committed_ = true;
        }

      private:
        bool changed() const {
            for (const auto &snapshot : snapshots_) {
                if (const auto *before = std::get_if<scene::Scene>(&snapshot)) {
                    if (scene_ && !scene_->sameContent(*before))
                        return true;
                } else if (const auto *blueprintBefore =
                               std::get_if<scene::GameObjectBlueprint>(&snapshot)) {
                    if (blueprint_ && blueprint_->blueprint != *blueprintBefore)
                        return true;
                }
            }
            return false;
        }

        void restore() {
            for (auto &snapshot : snapshots_) {
                if (auto *before = std::get_if<scene::Scene>(&snapshot)) {
                    if (scene_)
                        *scene_ = std::move(*before);
                } else if (auto *blueprintBefore =
                               std::get_if<scene::GameObjectBlueprint>(&snapshot)) {
                    if (blueprint_)
                        blueprint_->blueprint = std::move(*blueprintBefore);
                }
            }
            committed_ = true;
        }

        EditorTransactions &owner_;
        std::vector<Snapshot> snapshots_;
        scene::Scene *scene_ = nullptr;
        BlueprintDocument *blueprint_ = nullptr;
        bool hasScene_ = false;
        bool hasBlueprint_ = false;
        bool committed_ = false;
    };

    explicit EditorTransactions(std::size_t limit = 128) : limit_(limit) {}

    Scope begin() {
        return Scope(*this);
    }

    void recordScene(const scene::Scene &before) {
        push(Entry{before});
    }

    void recordBlueprint(const scene::GameObjectBlueprint &before) {
        push(Entry{before});
    }

    // A Widget Blueprint edit (ADR 0055): `before` is the document state prior to the change.
    void recordWidget(WidgetSnapshot before) {
        push(Entry{std::move(before)});
    }

    bool canUndo() const {
        return !undo_.empty();
    }

    bool canRedo() const {
        return !redo_.empty();
    }

    bool undo(scene::Scene &scene, BlueprintDocument &blueprint,
              WidgetSnapshotHost *widgets = nullptr) {
        return apply(undo_, redo_, scene, blueprint, widgets);
    }

    bool redo(scene::Scene &scene, BlueprintDocument &blueprint,
              WidgetSnapshotHost *widgets = nullptr) {
        return apply(redo_, undo_, scene, blueprint, widgets);
    }

    void clear() {
        undo_.clear();
        redo_.clear();
    }

  private:
    using Entry = std::vector<Snapshot>;

    void push(Entry entry) {
        undo_.push_back(std::move(entry));
        redo_.clear();
        if (undo_.size() > limit_)
            undo_.erase(undo_.begin());
    }

    static bool apply(std::vector<Entry> &source, std::vector<Entry> &destination,
                      scene::Scene &scene, BlueprintDocument &blueprint,
                      WidgetSnapshotHost *widgets) {
        if (source.empty())
            return false;
        Entry current;
        auto entry = std::move(source.back());
        source.pop_back();
        for (auto &snapshot : entry) {
            if (std::holds_alternative<scene::Scene>(snapshot)) {
                current.emplace_back(scene);
                scene = std::move(std::get<scene::Scene>(snapshot));
            } else if (auto *widget = std::get_if<WidgetSnapshot>(&snapshot)) {
                if (widgets && widgets->exchange(*widget))
                    current.emplace_back(std::move(*widget));
            } else if (blueprint.open) {
                current.emplace_back(blueprint.blueprint);
                blueprint.blueprint = std::move(std::get<scene::GameObjectBlueprint>(snapshot));
            }
        }
        destination.push_back(std::move(current));
        return true;
    }

    std::size_t limit_;
    std::vector<Entry> undo_;
    std::vector<Entry> redo_;
};

} // namespace fps::editor
