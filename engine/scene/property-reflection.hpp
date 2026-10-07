#pragma once

#include "engine/scene/game-object-components.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace fps::scene {

using PropertyValue = std::variant<bool, std::int64_t, double, std::string, std::array<float, 4>>;

struct EnumValueDescriptor {
    const char *name;
    std::int64_t value;
};

struct PropertyFieldDescriptor {
    const char *name;
    ComponentPropertyType type;
    const char *category;
    std::optional<double> minimum;
    std::optional<double> maximum;
    const EnumValueDescriptor *enumValues;
    std::size_t enumValueCount;
    PropertyValue (*get)(const GameObjectComponent &);
    bool (*set)(GameObjectComponent &, const PropertyValue &);
};

struct PropertyTypeDescriptor {
    const char *name;
    const char *category;
    const PropertyFieldDescriptor *fields;
    std::size_t fieldCount;
};

// Descriptors and values are engine-owned runtime metadata. Editor labels/widgets live separately.
const PropertyTypeDescriptor *propertyType(const GameObjectComponent &component);
const PropertyTypeDescriptor *propertyType(std::string_view serializedName);
const PropertyFieldDescriptor *propertyField(const PropertyTypeDescriptor &type,
                                             std::string_view name);
bool validatePropertyRange(const PropertyFieldDescriptor &field, const PropertyValue &value);
bool setProperty(GameObjectComponent &component, std::string_view field,
                 const PropertyValue &value);

} // namespace fps::scene
