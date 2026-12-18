#include "blueprint/BlueprintSerializer.h"

#include "blueprint/BlueprintNodeRegistry.h"
#include "log/Logger.h"
#include "platform/FileSystem.h"

namespace ge {

using json = nlohmann::json;

namespace {

json Vec2Json(const Vec2& v) { return json::array({v.x, v.y}); }
json Vec3Json(const Vec3& v) { return json::array({v.x, v.y, v.z}); }

} // namespace

std::map<int, BlueprintSerializer::MigrationFn>& BlueprintSerializer::Migrations() {
    static std::map<int, MigrationFn> migrations;
    return migrations;
}

void BlueprintSerializer::RegisterMigration(int fromVersion, MigrationFn fn) {
    Migrations()[fromVersion] = std::move(fn);
}

void BlueprintSerializer::ClearMigrations() { Migrations().clear(); }

json BlueprintSerializer::ValueToJson(const BlueprintValue& value) {
    json j;
    j["type"] = PinTypeName(value.type);
    switch (value.type) {
        case PinType::Bool: j["value"] = value.boolValue; break;
        case PinType::Int: j["value"] = value.intValue; break;
        case PinType::Float: j["value"] = value.floatValue; break;
        case PinType::String: j["value"] = value.stringValue; break;
        case PinType::Vec2: j["value"] = Vec2Json(value.vec2Value); break;
        case PinType::Vec3: j["value"] = Vec3Json(value.vec3Value); break;
        default: j["value"] = nullptr; break;
    }
    return j;
}

BlueprintValue BlueprintSerializer::ValueFromJson(const json& j) {
    if (!j.is_object()) return BlueprintValue::Float(0.0);
    const PinType type = PinTypeFromName(j.value("type", std::string("Float")));
    if (!j.contains("value")) return BlueprintValue();
    const json& v = j["value"];
    switch (type) {
        case PinType::Bool: return BlueprintValue::Bool(v.is_boolean() ? v.get<bool>() : false);
        case PinType::Int: return BlueprintValue::Int(v.is_number() ? v.get<int64_t>() : 0);
        case PinType::Float: return BlueprintValue::Float(v.is_number() ? v.get<double>() : 0.0);
        case PinType::String: return BlueprintValue::String(v.is_string() ? v.get<std::string>() : "");
        case PinType::Vec2: {
            Vec2 vec{};
            if (v.is_array() && v.size() >= 2) {
                vec.x = v[0].get<float>();
                vec.y = v[1].get<float>();
            }
            return BlueprintValue::Vec2Value(vec);
        }
        case PinType::Vec3: {
            Vec3 vec{};
            if (v.is_array() && v.size() >= 3) {
                vec.x = v[0].get<float>();
                vec.y = v[1].get<float>();
                vec.z = v[2].get<float>();
            }
            return BlueprintValue::Vec3Value(vec);
        }
        default: return BlueprintValue();
    }
}

std::string BlueprintSerializer::SaveToString(const BlueprintGraph& graph) {
    json doc;
    doc["format_version"] = kLatestFormatVersion;
    doc["name"] = graph.Name();

    json variables = json::array();
    for (const auto& var : graph.Variables()) {
        json vj;
        vj["name"] = var.name;
        vj["type"] = PinTypeName(var.type);
        vj["default"] = ValueToJson(var.defaultValue);
        variables.push_back(std::move(vj));
    }
    doc["variables"] = std::move(variables);

    json nodes = json::array();
    for (const auto& node : graph.Nodes()) {
        json nj;
        nj["id"] = node.id;
        nj["type"] = node.type;
        nj["x"] = node.x;
        nj["y"] = node.y;
        json inputs = json::object();
        for (const auto& pin : node.inputs) {
            if (pin.isExec()) continue;
            inputs[pin.name] = ValueToJson(pin.value);
        }
        nj["inputs"] = std::move(inputs);
        nodes.push_back(std::move(nj));
    }
    doc["nodes"] = std::move(nodes);

    json links = json::array();
    for (const auto& link : graph.Links()) {
        links.push_back({{"from_node", link.fromNode},
                         {"from_pin", link.fromPin},
                         {"to_node", link.toNode},
                         {"to_pin", link.toPin}});
    }
    doc["links"] = std::move(links);
    return doc.dump(2);
}

bool BlueprintSerializer::SaveToFile(const BlueprintGraph& graph, const std::string& path,
                                     ErrorCode* outError) {
    const std::string text = SaveToString(graph);
    if (!fs::WriteTextFile(path, text)) {
        GE_ERRORF("blueprint", ErrorCode::BlueprintParseFailed, "Failed to write blueprint '%s'",
                  path.c_str());
        if (outError) *outError = ErrorCode::BlueprintParseFailed;
        return false;
    }
    if (outError) *outError = ErrorCode::Ok;
    GE_INFOF("blueprint", ErrorCode::Ok, "Saved blueprint '%s' (%llu bytes)", path.c_str(),
             static_cast<unsigned long long>(text.size()));
    return true;
}

bool BlueprintSerializer::LoadFromString(BlueprintGraph& graph, const std::string& jsonText,
                                         ErrorCode* outError) {
    json doc = json::parse(jsonText, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        GE_ERROR("blueprint", ErrorCode::BlueprintParseFailed, "Blueprint JSON parse failed");
        if (outError) *outError = ErrorCode::BlueprintParseFailed;
        return false;
    }

    int formatVersion = 1;
    if (doc.contains("format_version") && doc["format_version"].is_number_integer()) {
        formatVersion = doc["format_version"].get<int>();
    } else {
        GE_WARN("blueprint", ErrorCode::BlueprintFormatVersionUnsupported,
                "Blueprint JSON lacks format_version; assuming legacy version 1");
    }
    if (formatVersion > kLatestFormatVersion) {
        GE_ERRORF("blueprint", ErrorCode::BlueprintFormatVersionUnsupported,
                  "Blueprint format_version %d is newer than supported version %d; upgrade the engine",
                  formatVersion, kLatestFormatVersion);
        if (outError) *outError = ErrorCode::BlueprintFormatVersionUnsupported;
        return false;
    }
    if (formatVersion < kLatestFormatVersion) {
        auto& migrations = Migrations();
        for (int v = formatVersion; v < kLatestFormatVersion; ++v) {
            auto it = migrations.find(v);
            if (it == migrations.end() || !it->second(doc)) {
                GE_ERRORF("blueprint", ErrorCode::BlueprintMigrateFailed,
                          "No working migration from blueprint format_version %d to %d", v, v + 1);
                if (outError) *outError = ErrorCode::BlueprintMigrateFailed;
                return false;
            }
            doc["format_version"] = v + 1;
        }
    }

    BlueprintGraph loaded(doc.value("name", std::string("Blueprint")));
    const BlueprintNodeRegistry& registry = BlueprintNodeRegistry::Get();

    if (doc.contains("variables") && doc["variables"].is_array()) {
        for (const auto& vj : doc["variables"]) {
            if (!vj.is_object()) continue;
            BlueprintVariable var;
            var.name = vj.value("name", std::string());
            if (var.name.empty()) continue;
            var.type = PinTypeFromName(vj.value("type", std::string("Float")));
            var.defaultValue = CoerceValue(ValueFromJson(vj.value("default", json::object())), var.type);
            loaded.AddVariable(std::move(var));
        }
    }

    if (doc.contains("nodes") && doc["nodes"].is_array()) {
        for (const auto& nj : doc["nodes"]) {
            if (!nj.is_object()) continue;
            const std::string type = nj.value("type", std::string());
            const BlueprintNodeDef* def = registry.Find(type);
            if (def == nullptr) {
                GE_WARNF("blueprint", ErrorCode::BlueprintNodeUnknown,
                         "Unknown blueprint node type '%s' while loading; node skipped",
                         type.c_str());
                continue;
            }
            BlueprintNode node = registry.MakeNode(type, nj.value("x", 0.0f), nj.value("y", 0.0f));
            node.id = nj.value("id", std::string());
            if (nj.contains("inputs") && nj["inputs"].is_object()) {
                for (auto it = nj["inputs"].begin(); it != nj["inputs"].end(); ++it) {
                    BlueprintPin* pin = node.FindInput(it.key());
                    if (pin == nullptr || pin->isExec()) continue;
                    BlueprintValue value = ValueFromJson(it.value());
                    pin->value = pin->type == PinType::Any ? value : CoerceValue(value, pin->type);
                }
            }
            loaded.AddNode(std::move(node));
        }
    }

    if (doc.contains("links") && doc["links"].is_array()) {
        for (const auto& lj : doc["links"]) {
            if (!lj.is_object()) continue;
            BlueprintLink link;
            link.fromNode = lj.value("from_node", std::string());
            link.fromPin = lj.value("from_pin", std::string());
            link.toNode = lj.value("to_node", std::string());
            link.toPin = lj.value("to_pin", std::string());
            std::string why;
            if (!loaded.AddLink(link, &why)) {
                GE_WARNF("blueprint", ErrorCode::BlueprintLinkInvalid,
                         "Dropped invalid blueprint link %s.%s -> %s.%s: %s", link.fromNode.c_str(),
                         link.fromPin.c_str(), link.toNode.c_str(), link.toPin.c_str(), why.c_str());
            }
        }
    }

    graph = std::move(loaded);
    if (outError) *outError = ErrorCode::Ok;
    GE_INFOF("blueprint", ErrorCode::Ok, "Loaded blueprint '%s' (%llu nodes, %llu links)",
             graph.Name().c_str(), static_cast<unsigned long long>(graph.Nodes().size()),
             static_cast<unsigned long long>(graph.Links().size()));
    return true;
}

bool BlueprintSerializer::LoadFromFile(BlueprintGraph& graph, const std::string& path,
                                       ErrorCode* outError) {
    std::string text;
    if (!fs::Exists(path) || !fs::ReadTextFile(path, text)) {
        GE_ERRORF("blueprint", ErrorCode::BlueprintParseFailed, "Blueprint file not found: '%s'",
                  path.c_str());
        if (outError) *outError = ErrorCode::BlueprintParseFailed;
        return false;
    }
    return LoadFromString(graph, text, outError);
}

} // namespace ge
