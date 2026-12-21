#include "tilemap/TileMapProject.h"

#include "platform/FileSystem.h"
#include "platform/Paths.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <map>
#include <sstream>

namespace ge {

namespace {

using json = nlohmann::json;

// ---------------------------------------------------------------------------
// Small XML reader (Tiled .tmx/.tsx): element tree with attributes and text.
// ---------------------------------------------------------------------------
struct XmlElement {
    std::string name;
    std::map<std::string, std::string> attrs;
    std::string text;
    std::vector<XmlElement> children;
};

std::string DecodeXmlEntities(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '&') {
            const size_t end = s.find(';', i);
            if (end != std::string::npos && end - i <= 8) {
                const std::string ent = s.substr(i + 1, end - i - 1);
                if (ent == "amp") { out += '&'; i = end + 1; continue; }
                if (ent == "lt") { out += '<'; i = end + 1; continue; }
                if (ent == "gt") { out += '>'; i = end + 1; continue; }
                if (ent == "quot") { out += '"'; i = end + 1; continue; }
                if (ent == "apos") { out += '\''; i = end + 1; continue; }
            }
        }
        out += s[i++];
    }
    return out;
}

bool ParseXmlRecursive(const std::string& xml, size_t& pos, XmlElement& node, std::string* err) {
    while (pos < xml.size()) {
        size_t lt = xml.find('<', pos);
        if (lt == std::string::npos) break;
        // Text before the tag (only meaningful for leaf nodes).
        if (lt > pos) node.text += xml.substr(pos, lt - pos);
        pos = lt + 1;
        if (pos >= xml.size()) break;
        if (xml.compare(pos, 3, "!--") == 0) { // comment
            size_t end = xml.find("-->", pos + 3);
            if (end == std::string::npos) { if (err) *err = "unterminated XML comment"; return false; }
            pos = end + 3;
            continue;
        }
        if (xml[pos] == '?' || xml[pos] == '!') { // declaration / doctype
            size_t gt = xml.find('>', pos);
            if (gt == std::string::npos) { if (err) *err = "unterminated XML declaration"; return false; }
            pos = gt + 1;
            continue;
        }
        const size_t nameStart = pos;
        while (pos < xml.size() && (std::isalnum(static_cast<unsigned char>(xml[pos])) ||
                                     xml[pos] == '_' || xml[pos] == '-' || xml[pos] == ':')) {
            ++pos;
        }
        node.name = xml.substr(nameStart, pos - nameStart);
        if (node.name.empty()) { if (err) *err = "invalid XML tag"; return false; }
        // Attributes until '>' or '/>'.
        bool selfClosing = false;
        while (pos < xml.size()) {
            while (pos < xml.size() && std::isspace(static_cast<unsigned char>(xml[pos]))) ++pos;
            if (pos >= xml.size()) break;
            if (xml[pos] == '>') { ++pos; break; }
            if (xml[pos] == '/') {
                if (pos + 1 < xml.size() && xml[pos + 1] == '>') { selfClosing = true; pos += 2; }
                break;
            }
            const size_t keyStart = pos;
            while (pos < xml.size() && xml[pos] != '=' && !std::isspace(static_cast<unsigned char>(xml[pos])) &&
                   xml[pos] != '>') {
                ++pos;
            }
            const std::string key = xml.substr(keyStart, pos - keyStart);
            while (pos < xml.size() && std::isspace(static_cast<unsigned char>(xml[pos]))) ++pos;
            if (pos < xml.size() && xml[pos] == '=') {
                ++pos;
                while (pos < xml.size() && std::isspace(static_cast<unsigned char>(xml[pos]))) ++pos;
                const char quote = (pos < xml.size() && (xml[pos] == '"' || xml[pos] == '\'')) ? xml[pos++] : 0;
                const size_t valStart = pos;
                while (pos < xml.size() && xml[pos] != (quote ? quote : '>')) ++pos;
                std::string val = xml.substr(valStart, pos - valStart);
                if (quote && pos < xml.size()) ++pos;
                node.attrs[key] = DecodeXmlEntities(val);
            }
        }
        if (selfClosing) return true;
        // Parse children until the matching closing tag.
        while (pos < xml.size()) {
            size_t next = xml.find('<', pos);
            if (next == std::string::npos) {
                if (pos < xml.size()) node.text += xml.substr(pos);
                break;
            }
            // Text between the previous tag and this child (leaf element content).
            if (next > pos) node.text += xml.substr(pos, next - pos);
            if (xml.compare(next, 2, "</") == 0) {
                size_t gt = xml.find('>', next);
                if (gt == std::string::npos) { if (err) *err = "unterminated closing tag"; return false; }
                pos = gt + 1;
                return true;
            }
            XmlElement child;
            if (!ParseXmlRecursive(xml, next, child, err)) return false;
            node.children.push_back(std::move(child));
            pos = next; // ParseXmlRecursive advanced pos to the closing tag end; re-scan from there.
            // The recursive call returns with pos at the end of the child element; continue.
        }
        break;
    }
    return true;
}

bool ParseXmlDocument(const std::string& xml, XmlElement& root, std::string* err) {
    size_t pos = 0;
    if (!ParseXmlRecursive(xml, pos, root, err)) return false;
    if (root.name.empty()) { if (err) *err = "no XML root element"; return false; }
    return true;
}

const XmlElement* FindChild(const XmlElement& parent, const std::string& name) {
    for (const auto& c : parent.children) {
        if (c.name == name) return &c;
    }
    return nullptr;
}

std::string AttrStr(const XmlElement& e, const char* key, const std::string& def = "") {
    auto it = e.attrs.find(key);
    return it == e.attrs.end() ? def : it->second;
}

int AttrInt(const XmlElement& e, const char* key, int def = 0) {
    auto it = e.attrs.find(key);
    if (it == e.attrs.end()) return def;
    try { return std::stoi(it->second); } catch (...) { return def; }
}

float AttrFloat(const XmlElement& e, const char* key, float def = 0.0f) {
    auto it = e.attrs.find(key);
    if (it == e.attrs.end()) return def;
    try { return std::stof(it->second); } catch (...) { return def; }
}

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

// ---------------------------------------------------------------------------
// Base64 (Tiled base64 layer data, uncompressed).
// ---------------------------------------------------------------------------
const int8_t* Base64Table() {
    static int8_t table[256];
    static bool initialized = false;
    if (!initialized) {
        for (int i = 0; i < 256; ++i) table[i] = -1;
        const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; alphabet[i]; ++i)
            table[static_cast<unsigned char>(alphabet[i])] = static_cast<int8_t>(i);
        initialized = true;
    }
    return table;
}

std::vector<uint8_t> DecodeBase64(const std::string& in) {
    const int8_t* table = Base64Table();
    std::vector<uint8_t> out;
    int buffer = 0, bits = 0;
    for (char ch : in) {
        if (ch == '=' || std::isspace(static_cast<unsigned char>(ch))) break;
        const int8_t v = table[static_cast<unsigned char>(ch)];
        if (v < 0) continue;
        buffer = (buffer << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((buffer >> bits) & 0xFF));
        }
    }
    return out;
}

std::string ResolveRelativeToFile(const std::string& baseFile, const std::string& rel) {
    if (rel.empty()) return rel;
    std::error_code ec;
    if (std::filesystem::path(rel).is_absolute()) return fs::Normalize(rel);
    return fs::Normalize(fs::JoinPath(fs::ParentPath(baseFile), rel));
}

int MaskTiledGid(int raw) { return raw & 0x1FFFFFFF; }

} // namespace

// ---------------------------------------------------------------------------
// JSON serialization
// ---------------------------------------------------------------------------
json TileMapData::ToJson() const {
    json j = json::object();
    j["format"] = format;
    j["format_version"] = formatVersion;
    j["width"] = width;
    j["height"] = height;
    j["tileWidth"] = tileWidth;
    j["tileHeight"] = tileHeight;

    json tsArr = json::array();
    for (const TileSetDef& ts : tilesets) {
        json t = json::object();
        t["name"] = ts.name;
        t["image"] = ts.image;
        t["tileWidth"] = ts.tileWidth;
        t["tileHeight"] = ts.tileHeight;
        t["columns"] = ts.columns;
        t["rows"] = ts.rows;
        t["margin"] = ts.margin;
        t["spacing"] = ts.spacing;
        t["firstGid"] = ts.firstGid;
        t["imageWidth"] = ts.imageWidth;
        t["imageHeight"] = ts.imageHeight;
        json solids = json::array();
        for (int g : ts.solidGids) solids.push_back(g);
        t["solidGids"] = std::move(solids);
        tsArr.push_back(std::move(t));
    }
    j["tilesets"] = std::move(tsArr);

    json layerArr = json::array();
    for (const TileLayer& layer : layers) {
        json l = json::object();
        l["name"] = layer.name;
        l["visible"] = layer.visible;
        l["opacity"] = layer.opacity;
        json data = json::array();
        for (int gid : layer.data) data.push_back(gid);
        l["data"] = std::move(data);
        if (!layer.collision.empty()) {
            json col = json::array();
            for (uint8_t c : layer.collision) col.push_back(static_cast<int>(c));
            l["collision"] = std::move(col);
        }
        layerArr.push_back(std::move(l));
    }
    j["layers"] = std::move(layerArr);

    json objArr = json::array();
    for (const TileObject& o : objects) {
        json oj = json::object();
        oj["name"] = o.name;
        oj["x"] = o.x;
        oj["y"] = o.y;
        oj["gid"] = o.gid;
        objArr.push_back(std::move(oj));
    }
    j["objects"] = std::move(objArr);
    return j;
}

bool TileMapData::FromJson(const json& doc, std::string* outError) {
    if (!doc.is_object()) {
        if (outError) *outError = "tile map document is not a JSON object";
        return false;
    }
    if (doc.contains("format") && doc["format"].is_string() &&
        doc["format"].get<std::string>() != "GEngine.TileMap") {
        if (outError) *outError = "unexpected format '" + doc["format"].get<std::string>() + "'";
        return false;
    }
    format = doc.value("format", std::string("GEngine.TileMap"));
    formatVersion = doc.value("format_version", 1);
    width = doc.value("width", width);
    height = doc.value("height", height);
    tileWidth = doc.value("tileWidth", tileWidth);
    tileHeight = doc.value("tileHeight", tileHeight);

    tilesets.clear();
    if (doc.contains("tilesets") && doc["tilesets"].is_array()) {
        for (const auto& tj : doc["tilesets"]) {
            if (!tj.is_object()) continue;
            TileSetDef ts;
            ts.name = tj.value("name", std::string());
            ts.image = tj.value("image", std::string());
            ts.tileWidth = tj.value("tileWidth", ts.tileWidth);
            ts.tileHeight = tj.value("tileHeight", ts.tileHeight);
            ts.columns = tj.value("columns", 0);
            ts.rows = tj.value("rows", 0);
            ts.margin = tj.value("margin", 0);
            ts.spacing = tj.value("spacing", 0);
            ts.firstGid = tj.value("firstGid", 1);
            ts.imageWidth = tj.value("imageWidth", 0);
            ts.imageHeight = tj.value("imageHeight", 0);
            if (tj.contains("solidGids") && tj["solidGids"].is_array()) {
                for (const auto& g : tj["solidGids"]) {
                    if (g.is_number_integer()) ts.solidGids.push_back(g.get<int>());
                }
            }
            tilesets.push_back(std::move(ts));
        }
    }

    layers.clear();
    if (doc.contains("layers") && doc["layers"].is_array()) {
        for (const auto& lj : doc["layers"]) {
            if (!lj.is_object()) continue;
            TileLayer layer;
            layer.name = lj.value("name", std::string("Layer"));
            layer.visible = lj.value("visible", true);
            layer.opacity = lj.value("opacity", 1.0f);
            if (lj.contains("data") && lj["data"].is_array()) {
                for (const auto& cell : lj["data"]) {
                    layer.data.push_back(cell.is_number_integer() ? cell.get<int>() : 0);
                }
            }
            if (lj.contains("collision") && lj["collision"].is_array()) {
                for (const auto& c : lj["collision"]) {
                    layer.collision.push_back(static_cast<uint8_t>(c.is_number_integer() ? c.get<int>() : 0));
                }
            }
            EnsureLayerSize(layer);
            EnsureCollisionSize(layer);
            layers.push_back(std::move(layer));
        }
    }

    objects.clear();
    if (doc.contains("objects") && doc["objects"].is_array()) {
        for (const auto& oj : doc["objects"]) {
            if (!oj.is_object()) continue;
            TileObject o;
            o.name = oj.value("name", std::string());
            o.x = oj.value("x", 0.0f);
            o.y = oj.value("y", 0.0f);
            o.gid = oj.value("gid", 0);
            objects.push_back(std::move(o));
        }
    }
    return Validate(outError);
}

bool TileMapData::SaveToFile(const std::string& path, std::string* outError) const {
    if (path.empty()) {
        if (outError) *outError = "empty map path";
        return false;
    }
    if (!fs::CreateParentDirectories(path)) {
        if (outError) *outError = "cannot create directory for " + path;
        return false;
    }
    const std::string text = ToJson().dump(2) + "\n";
    if (!fs::WriteTextFile(path, text)) {
        if (outError) *outError = "failed to write " + path;
        return false;
    }
    return true;
}

bool TileMapData::LoadFromFile(const std::string& path, std::string* outError) {
    if (path.empty() || !fs::IsRegularFile(path)) {
        if (outError) *outError = "map file not found: " + path;
        return false;
    }
    const std::string ext = fs::Extension(path);
    if (ext == ".tmx" || ext == ".tmj" || ext == ".json") {
        return ImportTiled(path, *this, outError);
    }
    if (ext == ".tsx") {
        if (outError) *outError = ".tsx is a tileset file, not a map";
        return false;
    }
    std::string text;
    if (!fs::ReadTextFile(path, text)) {
        if (outError) *outError = "failed to read " + path;
        return false;
    }
    json doc = json::parse(text, nullptr, false);
    if (doc.is_discarded()) {
        if (outError) *outError = "invalid JSON in " + path;
        return false;
    }
    if (!FromJson(doc, outError)) return false;
    sourcePath = path;
    return true;
}

bool TileMapData::Validate(std::string* outError) const {
    if (width <= 0 || height <= 0) {
        if (outError) *outError = "map width/height must be positive";
        return false;
    }
    if (tileWidth <= 0 || tileHeight <= 0) {
        if (outError) *outError = "tileWidth/tileHeight must be positive";
        return false;
    }
    const size_t expected = static_cast<size_t>(width) * static_cast<size_t>(height);
    for (size_t i = 0; i < layers.size(); ++i) {
        if (layers[i].data.size() != expected) {
            if (outError) {
                std::ostringstream ss;
                ss << "layer '" << layers[i].name << "' data size " << layers[i].data.size()
                   << " != width*height " << expected;
                *outError = ss.str();
            }
            return false;
        }
        if (!layers[i].collision.empty() && layers[i].collision.size() != expected) {
            if (outError) *outError = "layer '" + layers[i].name + "' collision size mismatch";
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Editing operations
// ---------------------------------------------------------------------------
void TileMapData::EnsureLayerSize(TileLayer& layer) const {
    const size_t expected = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (layer.data.size() < expected) layer.data.resize(expected, 0);
    if (layer.data.size() > expected) layer.data.resize(expected);
}

void TileMapData::EnsureCollisionSize(TileLayer& layer, bool force) const {
    const size_t expected = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (force) {
        layer.collision.resize(expected, 0);
        return;
    }
    if (!layer.collision.empty() && layer.collision.size() < expected)
        layer.collision.resize(expected, 0);
    if (layer.collision.size() > expected) layer.collision.resize(expected);
}

int TileMapData::AddLayer(const std::string& name) {
    TileLayer layer;
    layer.name = name.empty() ? ("Layer " + std::to_string(layers.size() + 1)) : name;
    layer.data.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    layers.push_back(std::move(layer));
    return static_cast<int>(layers.size()) - 1;
}

bool TileMapData::RemoveLayer(int index) {
    if (index < 0 || index >= static_cast<int>(layers.size())) return false;
    layers.erase(layers.begin() + index);
    return true;
}

bool TileMapData::RenameLayer(int index, const std::string& name) {
    if (index < 0 || index >= static_cast<int>(layers.size())) return false;
    layers[index].name = name;
    return true;
}

void TileMapData::SetLayerVisible(int index, bool visible) {
    if (index >= 0 && index < static_cast<int>(layers.size())) layers[index].visible = visible;
}

void TileMapData::SetLayerOpacity(int index, float opacity) {
    if (index >= 0 && index < static_cast<int>(layers.size()))
        layers[index].opacity = std::max(0.0f, std::min(1.0f, opacity));
}

void TileMapData::Resize(int newWidth, int newHeight) {
    if (newWidth < 1) newWidth = 1;
    if (newHeight < 1) newHeight = 1;
    if (newWidth == width && newHeight == height) return;
    const int copyW = std::min(width, newWidth);
    const int copyH = std::min(height, newHeight);
    for (TileLayer& layer : layers) {
        std::vector<int> next(static_cast<size_t>(newWidth) * newHeight, 0);
        std::vector<uint8_t> nextCol;
        const bool hasCol = !layer.collision.empty();
        if (hasCol) nextCol.assign(static_cast<size_t>(newWidth) * newHeight, 0);
        for (int r = 0; r < copyH; ++r) {
            for (int c = 0; c < copyW; ++c) {
                const size_t oldIdx = static_cast<size_t>(r) * width + c;
                const size_t newIdx = static_cast<size_t>(r) * newWidth + c;
                if (oldIdx < layer.data.size()) next[newIdx] = layer.data[oldIdx];
                if (hasCol && oldIdx < layer.collision.size()) nextCol[newIdx] = layer.collision[oldIdx];
            }
        }
        layer.data = std::move(next);
        if (hasCol) layer.collision = std::move(nextCol);
    }
    width = newWidth;
    height = newHeight;
}

int TileMapData::GetTile(int layer, int col, int row) const {
    if (layer < 0 || layer >= static_cast<int>(layers.size())) return 0;
    if (col < 0 || row < 0 || col >= width || row >= height) return 0;
    const size_t idx = static_cast<size_t>(row) * width + col;
    if (idx >= layers[layer].data.size()) return 0;
    return layers[layer].data[idx];
}

bool TileMapData::SetTile(int layer, int col, int row, int gid) {
    if (layer < 0 || layer >= static_cast<int>(layers.size())) return false;
    if (col < 0 || row < 0 || col >= width || row >= height) return false;
    EnsureLayerSize(layers[layer]);
    layers[layer].data[static_cast<size_t>(row) * width + col] = gid;
    return true;
}

bool TileMapData::SetCollision(int layer, int col, int row, uint8_t value) {
    if (layer < 0 || layer >= static_cast<int>(layers.size())) return false;
    if (col < 0 || row < 0 || col >= width || row >= height) return false;
    EnsureCollisionSize(layers[layer], true);
    layers[layer].collision[static_cast<size_t>(row) * width + col] = value;
    return true;
}

uint8_t TileMapData::GetCollisionOverride(int layer, int col, int row) const {
    if (layer < 0 || layer >= static_cast<int>(layers.size())) return 0;
    if (col < 0 || row < 0 || col >= width || row >= height) return 0;
    const TileLayer& l = layers[layer];
    const size_t idx = static_cast<size_t>(row) * width + col;
    if (idx >= l.collision.size()) return 0;
    return l.collision[idx];
}

int TileMapData::FloodFill(int layer, int col, int row, int newGid) {
    if (layer < 0 || layer >= static_cast<int>(layers.size())) return 0;
    if (col < 0 || row < 0 || col >= width || row >= height) return 0;
    TileLayer& l = layers[layer];
    EnsureLayerSize(l);
    const int oldGid = GetTile(layer, col, row);
    if (oldGid == newGid) return 0;
    std::vector<int> stack;
    stack.reserve(static_cast<size_t>(width) * height);
    stack.push_back(row * width + col);
    int changed = 0;
    while (!stack.empty()) {
        const int idx = stack.back();
        stack.pop_back();
        if (idx < 0 || idx >= static_cast<int>(l.data.size())) continue;
        if (l.data[idx] != oldGid) continue;
        l.data[idx] = newGid;
        ++changed;
        const int c = idx % width;
        const int r = idx / width;
        if (c > 0) stack.push_back(idx - 1);
        if (c + 1 < width) stack.push_back(idx + 1);
        if (r > 0) stack.push_back(idx - width);
        if (r + 1 < height) stack.push_back(idx + width);
    }
    return changed;
}

int TileMapData::FillRect(int layer, int x0, int y0, int x1, int y1, int gid) {
    if (layer < 0 || layer >= static_cast<int>(layers.size())) return 0;
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    x0 = std::max(0, x0);
    y0 = std::max(0, y0);
    x1 = std::min(width - 1, x1);
    y1 = std::min(height - 1, y1);
    if (x0 > x1 || y0 > y1) return 0;
    TileLayer& l = layers[layer];
    EnsureLayerSize(l);
    int changed = 0;
    for (int r = y0; r <= y1; ++r) {
        for (int c = x0; c <= x1; ++c) {
            const size_t idx = static_cast<size_t>(r) * width + c;
            if (l.data[idx] != gid) {
                l.data[idx] = gid;
                ++changed;
            }
        }
    }
    return changed;
}

// ---------------------------------------------------------------------------
// Atlas / collision queries
// ---------------------------------------------------------------------------
int TileMapData::TilesetIndexForGid(int gid) const {
    if (gid <= 0) return -1;
    int best = -1;
    for (int i = 0; i < static_cast<int>(tilesets.size()); ++i) {
        const TileSetDef& ts = tilesets[i];
        if (gid < ts.firstGid) continue;
        const int count = ts.TileCount();
        if (count > 0 && gid >= ts.firstGid + count) continue;
        if (best < 0 || ts.firstGid >= tilesets[best].firstGid) best = i;
    }
    return best;
}

bool TileMapData::GidToAtlas(int gid, AtlasRect& out) const {
    const int ti = TilesetIndexForGid(gid);
    if (ti < 0) return false;
    const TileSetDef& ts = tilesets[ti];
    const int count = ts.TileCount();
    if (count <= 0 || ts.columns <= 0) return false;
    const int localId = gid - ts.firstGid;
    if (localId < 0 || localId >= count) return false;
    const int col = localId % ts.columns;
    const int row = localId / ts.columns;
    out.tilesetIndex = ti;
    out.localId = localId;
    out.w = ts.tileWidth;
    out.h = ts.tileHeight;
    out.x = ts.margin + col * (ts.tileWidth + ts.spacing);
    out.y = ts.margin + row * (ts.tileHeight + ts.spacing);
    if (ts.imageWidth > 0 && ts.imageHeight > 0) {
        out.u0 = static_cast<float>(out.x) / static_cast<float>(ts.imageWidth);
        out.v0 = static_cast<float>(out.y) / static_cast<float>(ts.imageHeight);
        out.u1 = static_cast<float>(out.x + out.w) / static_cast<float>(ts.imageWidth);
        out.v1 = static_cast<float>(out.y + out.h) / static_cast<float>(ts.imageHeight);
    } else {
        out.u0 = out.v0 = 0.0f;
        out.u1 = out.v1 = 1.0f;
    }
    return true;
}

bool TileMapData::IsSolidGid(int gid) const {
    if (gid <= 0) return false;
    for (const TileSetDef& ts : tilesets) {
        for (int g : ts.solidGids) {
            if (g == gid) return true;
        }
    }
    return false;
}

bool TileMapData::IsCellSolid(int layer, int col, int row) const {
    if (layer < 0 || layer >= static_cast<int>(layers.size())) return false;
    if (col < 0 || row < 0 || col >= width || row >= height) return false;
    const uint8_t ov = GetCollisionOverride(layer, col, row);
    if (ov == 1) return true;
    if (ov == 2) return false;
    return IsSolidGid(GetTile(layer, col, row));
}

bool TileMapData::IsCellSolidUnion(int col, int row) const {
    for (int l = 0; l < static_cast<int>(layers.size()); ++l) {
        if (IsCellSolid(l, col, row)) return true;
    }
    return false;
}

int TileMapData::CountSolidCells() const {
    int count = 0;
    for (int r = 0; r < height; ++r) {
        for (int c = 0; c < width; ++c) {
            if (IsCellSolidUnion(c, r)) ++count;
        }
    }
    return count;
}

// ---------------------------------------------------------------------------
// Tiled import
// ---------------------------------------------------------------------------
bool TileMapData::ImportTiled(const std::string& path, TileMapData& out, std::string* outError) {
    const std::string ext = fs::Extension(path);
    if (ext == ".tmx") return out.ParseTmx(path, outError);
    if (ext == ".tmj" || ext == ".json") return out.ParseTiledJson(path, outError);
    if (ext == ".tsx") {
        TileSetDef ts;
        if (!out.ParseTsx(path, ts, outError)) return false;
        out.tilesets.push_back(std::move(ts));
        return true;
    }
    // Unknown extension: try JSON (some Tiled exports use .json).
    return out.ParseTiledJson(path, outError);
}

bool TileMapData::ParseTsx(const std::string& path, TileSetDef& out, std::string* outError) {
    std::string text;
    if (!fs::ReadTextFile(path, text)) {
        if (outError) *outError = "cannot read tileset: " + path;
        return false;
    }
    XmlElement root;
    if (!ParseXmlDocument(text, root, outError) || root.name != "tileset") {
        if (outError && outError->empty()) *outError = "invalid Tiled tileset XML: " + path;
        return false;
    }
    out.name = AttrStr(root, "name");
    out.tileWidth = AttrInt(root, "tilewidth", out.tileWidth);
    out.tileHeight = AttrInt(root, "tileheight", out.tileHeight);
    out.spacing = AttrInt(root, "spacing", 0);
    out.margin = AttrInt(root, "margin", 0);
    out.columns = AttrInt(root, "columns", 0);
    out.firstGid = AttrInt(root, "firstgid", out.firstGid);
    if (const XmlElement* img = FindChild(root, "image")) {
        const std::string source = AttrStr(*img, "source");
        if (!source.empty()) out.image = source; // keep authored path (relative to the .tsx)
        out.imageWidth = AttrInt(*img, "width", 0);
        out.imageHeight = AttrInt(*img, "height", 0);
    }
    // Tiled per-tile properties (e.g. solid marker) are not imported as solidGids here;
    // solid gids come from the map-level tileset definition / editor collision painting.
    return true;
}

bool TileMapData::ParseTmx(const std::string& path, std::string* outError) {
    std::string text;
    if (!fs::ReadTextFile(path, text)) {
        if (outError) *outError = "cannot read TMX: " + path;
        return false;
    }
    XmlElement root;
    if (!ParseXmlDocument(text, root, outError) || root.name != "map") {
        if (outError && outError->empty()) *outError = "invalid TMX XML: " + path;
        return false;
    }
    width = AttrInt(root, "width", width);
    height = AttrInt(root, "height", height);
    tileWidth = AttrInt(root, "tilewidth", tileWidth);
    tileHeight = AttrInt(root, "tileheight", tileHeight);
    sourcePath = path;

    for (const XmlElement& child : root.children) {
        if (child.name == "tileset") {
            const int firstGid = AttrInt(child, "firstgid", 1);
            const std::string source = AttrStr(child, "source");
            TileSetDef ts;
            ts.firstGid = firstGid;
            if (!source.empty()) {
                const std::string tsxPath = ResolveRelativeToFile(path, source);
                if (!ParseTsx(tsxPath, ts, outError)) return false;
                ts.firstGid = firstGid; // parent map wins
            } else {
                ts.name = AttrStr(child, "name");
                ts.tileWidth = AttrInt(child, "tilewidth", tileWidth);
                ts.tileHeight = AttrInt(child, "tileheight", tileHeight);
                ts.spacing = AttrInt(child, "spacing", 0);
                ts.margin = AttrInt(child, "margin", 0);
                ts.columns = AttrInt(child, "columns", 0);
                if (const XmlElement* img = FindChild(child, "image")) {
                    const std::string src = AttrStr(*img, "source");
                    if (!src.empty()) ts.image = src; // keep authored path (relative to the .tmx)
                    ts.imageWidth = AttrInt(*img, "width", 0);
                    ts.imageHeight = AttrInt(*img, "height", 0);
                }
            }
            tilesets.push_back(std::move(ts));
        } else if (child.name == "layer") {
            TileLayer layer;
            layer.name = AttrStr(child, "name", "Layer");
            layer.visible = AttrInt(child, "visible", 1) != 0;
            layer.opacity = AttrFloat(child, "opacity", 1.0f);
            if (const XmlElement* data = FindChild(child, "data")) {
                const std::string encoding = AttrStr(*data, "encoding");
                const std::string compression = AttrStr(*data, "compression");
                if (encoding == "base64") {
                    if (!compression.empty()) {
                        if (outError) *outError = "compressed TMX layer data is not supported (" + compression + ")";
                        return false;
                    }
                    const std::vector<uint8_t> bytes = DecodeBase64(Trim(data->text));
                    for (size_t i = 0; i + 4 <= bytes.size(); i += 4) {
                        const uint32_t raw = static_cast<uint32_t>(bytes[i]) |
                                             (static_cast<uint32_t>(bytes[i + 1]) << 8) |
                                             (static_cast<uint32_t>(bytes[i + 2]) << 16) |
                                             (static_cast<uint32_t>(bytes[i + 3]) << 24);
                        layer.data.push_back(MaskTiledGid(static_cast<int>(raw)));
                    }
                } else if (FindChild(*data, "tile") != nullptr) {
                    for (const XmlElement& t : data->children) {
                        if (t.name == "tile") layer.data.push_back(MaskTiledGid(AttrInt(t, "gid", 0)));
                    }
                } else {
                    const std::string csv = Trim(data->text);
                    std::string token;
                    std::istringstream ss(csv);
                    while (std::getline(ss, token, ',')) {
                        token = Trim(token);
                        if (token.empty()) continue;
                        try { layer.data.push_back(MaskTiledGid(std::stoi(token))); } catch (...) {}
                    }
                }
            }
            EnsureLayerSize(layer);
            layers.push_back(std::move(layer));
        } else if (child.name == "objectgroup") {
            for (const XmlElement& obj : child.children) {
                if (obj.name != "object") continue;
                TileObject o;
                o.name = AttrStr(obj, "name");
                o.x = AttrFloat(obj, "x", 0.0f);
                o.y = AttrFloat(obj, "y", 0.0f);
                o.gid = MaskTiledGid(AttrInt(obj, "gid", 0));
                objects.push_back(std::move(o));
            }
        }
    }
    if (layers.empty()) AddLayer("Layer");
    return Validate(outError);
}

bool TileMapData::ParseTiledJson(const std::string& path, std::string* outError) {
    std::string text;
    if (!fs::ReadTextFile(path, text)) {
        if (outError) *outError = "cannot read Tiled JSON: " + path;
        return false;
    }
    json doc = json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        if (outError) *outError = "invalid Tiled JSON: " + path;
        return false;
    }
    if (!doc.contains("tiledversion") && !doc.contains("tilesets") && !doc.contains("layers")) {
        if (outError) *outError = "not a Tiled map JSON (missing tiledversion/tilesets/layers)";
        return false;
    }
    width = doc.value("width", width);
    height = doc.value("height", height);
    tileWidth = doc.value("tilewidth", tileWidth);
    tileHeight = doc.value("tileheight", tileHeight);
    sourcePath = path;

    if (doc.contains("tilesets") && doc["tilesets"].is_array()) {
        for (const auto& tj : doc["tilesets"]) {
            if (!tj.is_object()) continue;
            const int firstGid = tj.value("firstgid", 1);
            const std::string source = tj.value("source", std::string());
            TileSetDef ts;
            ts.firstGid = firstGid;
            if (!source.empty()) {
                const std::string tsjPath = ResolveRelativeToFile(path, source);
                std::string tsText;
                if (fs::ReadTextFile(tsjPath, tsText)) {
                    json tsDoc = json::parse(tsText, nullptr, false);
                    if (!tsDoc.is_discarded() && tsDoc.is_object()) {
                        ts.name = tsDoc.value("name", std::string());
                        ts.tileWidth = tsDoc.value("tilewidth", tileWidth);
                        ts.tileHeight = tsDoc.value("tileheight", tileHeight);
                        ts.spacing = tsDoc.value("spacing", 0);
                        ts.margin = tsDoc.value("margin", 0);
                        ts.columns = tsDoc.value("columns", 0);
                        ts.imageWidth = tsDoc.value("imagewidth", 0);
                        ts.imageHeight = tsDoc.value("imageheight", 0);
                        if (tsDoc.contains("image") && tsDoc["image"].is_string())
                            ts.image = tsDoc["image"].get<std::string>();
                    }
                }
                ts.firstGid = firstGid;
            } else {
                ts.name = tj.value("name", std::string());
                ts.tileWidth = tj.value("tilewidth", tileWidth);
                ts.tileHeight = tj.value("tileheight", tileHeight);
                ts.spacing = tj.value("spacing", 0);
                ts.margin = tj.value("margin", 0);
                ts.columns = tj.value("columns", 0);
                ts.imageWidth = tj.value("imagewidth", 0);
                ts.imageHeight = tj.value("imageheight", 0);
                if (tj.contains("image") && tj["image"].is_string())
                    ts.image = tj["image"].get<std::string>();
            }
            tilesets.push_back(std::move(ts));
        }
    }

    if (doc.contains("layers") && doc["layers"].is_array()) {
        for (const auto& lj : doc["layers"]) {
            if (!lj.is_object()) continue;
            const std::string type = lj.value("type", std::string("tilelayer"));
            if (type == "objectgroup") {
                if (lj.contains("objects") && lj["objects"].is_array()) {
                    for (const auto& oj : lj["objects"]) {
                        if (!oj.is_object()) continue;
                        TileObject o;
                        o.name = oj.value("name", std::string());
                        o.x = oj.value("x", 0.0f);
                        o.y = oj.value("y", 0.0f);
                        o.gid = MaskTiledGid(oj.value("gid", 0));
                        objects.push_back(std::move(o));
                    }
                }
                continue;
            }
            TileLayer layer;
            layer.name = lj.value("name", std::string("Layer"));
            layer.visible = lj.value("visible", true);
            layer.opacity = lj.value("opacity", 1.0f);
            if (lj.contains("data")) {
                if (lj["data"].is_array()) {
                    for (const auto& cell : lj["data"]) {
                        layer.data.push_back(MaskTiledGid(cell.is_number_integer() ? cell.get<int>() : 0));
                    }
                } else if (lj["data"].is_string()) {
                    const std::string encoding = lj.value("encoding", std::string());
                    if (encoding == "base64") {
                        const std::vector<uint8_t> bytes = DecodeBase64(lj["data"].get<std::string>());
                        for (size_t i = 0; i + 4 <= bytes.size(); i += 4) {
                            const uint32_t raw = static_cast<uint32_t>(bytes[i]) |
                                                 (static_cast<uint32_t>(bytes[i + 1]) << 8) |
                                                 (static_cast<uint32_t>(bytes[i + 2]) << 16) |
                                                 (static_cast<uint32_t>(bytes[i + 3]) << 24);
                            layer.data.push_back(MaskTiledGid(static_cast<int>(raw)));
                        }
                    }
                }
            }
            EnsureLayerSize(layer);
            layers.push_back(std::move(layer));
        }
    }
    if (layers.empty()) AddLayer("Layer");
    return Validate(outError);
}

} // namespace ge
