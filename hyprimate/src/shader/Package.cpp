#include "Package.hpp"
#include "PackageValidationPrivate.hpp"
#include "wasm/WasmRuntime.hpp"
#include "window/ContinuationBroker.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <span>
#include <stdexcept>
#include <unordered_set>
#include <utility>

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <nlohmann/json.hpp>
#include <png.h>

namespace hyprimate::shader {
using namespace package_detail;
namespace {
using Json = nlohmann::json;
void fields(const Json &value, std::initializer_list<std::string_view> allowed) {
    require(value.is_object(), "expected an object");
    for (const auto &[key, unused] : value.items()) {
        (void)unused;
        require(std::find(allowed.begin(), allowed.end(), key) != allowed.end(), "unsupported field: " + key);
    }
}
void array(const Json &value, std::size_t maximum) {
    require(value.is_array() && value.size() <= maximum, "invalid array or array limit exceeded");
}
std::string text(const Json &value) {
    require(value.is_string(), "expected a string");
    auto result = value.get<std::string>();
    require(!result.empty() && result.find('\0') == std::string::npos, "empty or invalid string");
    return result;
}
std::uint64_t natural(const Json &value, std::uint64_t minimum, std::uint64_t maximum) {
    require(value.is_number_integer(), "expected an integer");
    require(!value.is_number_unsigned() ? value.get<std::int64_t>() >= 0 : true, "negative integer");
    const auto result = value.get<std::uint64_t>();
    require(result >= minimum && result <= maximum, "integer outside allowed range");
    return result;
}
float number(const Json &value) {
    require(value.is_number(), "expected a number");
    const auto result = value.get<double>();
    require(std::isfinite(result) && std::abs(result) <= std::numeric_limits<float>::max(), "nonfinite or overflowing number");
    return static_cast<float>(result);
}
double parameter_bound(const Json &value, ValueType type) {
    if (type != ValueType::Int) return number(value);
    require(value.is_number(), "expected a numeric parameter bound");
    const auto result = value.get<double>();
    require(std::isfinite(result), "nonfinite parameter bound");
    return result;
}
bool boolean(const Json &value) {
    require(value.is_boolean(), "expected a boolean");
    return value.get<bool>();
}
template <class T> T choice(const Json &value, std::initializer_list<std::pair<std::string_view, T>> choices) {
    const auto name = text(value);
    for (const auto &[key, result] : choices) if (key == name) return result;
    fail("unsupported value: " + name);
}
Json parse(std::string_view bytes) {
    require(bytes.size() <= 65536, "JSON exceeds 64 KiB");
    std::array<std::unordered_set<std::string>, 33> keys;
    return Json::parse(bytes, [&](int depth, Json::parse_event_t event, Json &value) {
        require(depth <= 32, "JSON nesting exceeds 32");
        if (event == Json::parse_event_t::object_start) {
            require(depth < 32, "JSON nesting exceeds 32");
            keys[depth + 1].clear();
        } else if (event == Json::parse_event_t::key) {
            require(keys[depth].insert(value.get<std::string>()).second, "duplicate JSON key: " + value.get<std::string>());
        } else if (event == Json::parse_event_t::array_start) {
            require(depth < 32, "JSON nesting exceeds 32");
        }
        return true;
    });
}
std::filesystem::path expand(const std::string &path) {
    if (path == "~" || path.starts_with("~/")) {
        const char *home = std::getenv("HOME");
        require(home && *home, "HOME is unavailable");
        return std::filesystem::path(home) / (path.size() > 2 ? path.substr(2) : "");
    }
    require(!path.starts_with('~'), "only ~/ home expansion is supported");
    return path;
}
std::string read_file(const std::filesystem::path &path, std::size_t maximum) {
    require(std::filesystem::is_regular_file(path), "not a regular file: " + path.string());
    std::ifstream stream(path, std::ios::binary);
    require(stream.is_open(), "cannot open: " + path.string());
    std::string result;
    std::array<char, 8192> chunk;
    while (stream) {
        stream.read(chunk.data(), chunk.size());
        auto count = static_cast<std::size_t>(stream.gcount());
        require(count <= maximum - result.size(), "file exceeds size limit: " + path.string());
        result.append(chunk.data(), count);
    }
    require(stream.eof(), "cannot read: " + path.string());
    return result;
}
template<typename Reader>
auto with_open_asset(const std::filesystem::path &base, const std::string &name,
    std::string_view label, Reader read_asset) {
    const std::filesystem::path relative(name);
    require(!relative.empty() && !relative.is_absolute() && !relative.has_root_name() &&
                !relative.has_root_directory(),
        std::string(label) + " path must be package-relative");
    for (const auto &part : relative)
        require(part != "..", std::string(label) + " path cannot traverse outside the package");

    struct File {
        int fd;
        ~File() { if (fd >= 0) ::close(fd); }
    } file{::open(base.c_str(), O_RDONLY | O_CLOEXEC | O_DIRECTORY)};
    require(file.fd >= 0, "cannot open " + std::string(label) + " package directory");
    for (auto part = relative.begin(); part != relative.end();) {
        auto next = part;
        ++next;
        const int flags = O_RDONLY | O_CLOEXEC | O_NOFOLLOW |
            (next == relative.end() ? O_NONBLOCK : O_DIRECTORY);
        const int child = ::openat(file.fd, part->c_str(), flags);
        if (child < 0) fail("cannot open package-relative " + std::string(label) + " file: " + name);
        ::close(file.fd);
        file.fd = child;
        part = next;
    }
    struct stat info{};
    require(::fstat(file.fd, &info) == 0 && S_ISREG(info.st_mode),
        std::string(label) + " asset is not a regular file");
    return read_asset(file.fd, info.st_size);
}
std::string read_wasm_asset(const std::filesystem::path &base, const std::string &name) {
    return with_open_asset(base, name, "WASM", [&](int fd, auto size) {
        constexpr auto LIMIT = wasm::MaxModuleBytes;
        constexpr auto ERROR = "WASM module exceeds 512 KiB";
        require(size >= 0 && static_cast<std::uint64_t>(size) <= LIMIT, ERROR);
        std::string result;
        result.reserve(static_cast<std::size_t>(size));
        std::array<char, 8192> chunk;
        while (true) {
            const auto count = ::read(fd, chunk.data(), chunk.size());
            if (count < 0 && errno == EINTR) continue;
            if (count < 0) fail("cannot read WASM module: " + name);
            if (count == 0) return result;
            require(static_cast<std::size_t>(count) <= LIMIT - result.size(), ERROR);
            result.append(chunk.data(), static_cast<std::size_t>(count));
        }
    });
}
Value value(const Json &json, ValueType type) {
    Value result; result.type = type;
    if (type == ValueType::Int) {
        require(json.is_number_integer(), "integer parameter requires an integer");
        if (json.is_number_unsigned()) require(json.get<std::uint64_t>() <= static_cast<std::uint64_t>(std::numeric_limits<int>::max()), "integer overflow");
        else require(json.get<std::int64_t>() >= std::numeric_limits<int>::min() && json.get<std::int64_t>() <= std::numeric_limits<int>::max(), "integer overflow");
        result.integer = json.get<int>();
    } else if (type == ValueType::Bool) result.integer = boolean(json) ? 1 : 0;
    else if (type == ValueType::Float) result.numbers[0] = number(json);
    else {
        array(json, components(type));
        require(json.size() == components(type), "parameter vector length mismatch");
        for (unsigned i = 0; i < json.size(); ++i) result.numbers[i] = number(json[i]);
    }
    return result;
}
Ref reference(const Package &package, const Json &json) {
    auto name = text(json);
    if (name == "source") return {ResourceKind::Source, 0, Side::Single};
    if (package.workspace_capture.scene == WorkspaceScene::PlanetHop) {
        constexpr std::array<std::string_view, 4> items{
            "workspace.item.image", "workspace.item.backdrop",
            "workspace.item.previous.image", "workspace.item.previous.backdrop"};
        for (std::size_t i = 0; i < items.size(); ++i)
            if (name == items[i]) return {ResourceKind::WorkspaceItem, static_cast<std::uint16_t>(i), Side::Single};
    }
    if (name == "output") return {ResourceKind::Output, 0, Side::Single};
    if (package.workspace_capture.profile != WorkspaceCaptureProfile::Legacy) {
        constexpr std::array<std::string_view, WORKSPACE_VIEW_PLANES> views{
            "composite", "before_windows", "after_windows", "after_shell", "wallpaper"};
        for (bool destination : {false, true}) {
            const std::string_view prefix = destination ? "workspace.destination." : "workspace.source.";
            if (!std::string_view(name).starts_with(prefix)) continue;
            auto plane = std::string_view(name).substr(prefix.size());
            const bool previous = plane.starts_with("previous.");
            if (previous) plane.remove_prefix(std::string_view("previous.").size());
            for (std::size_t i = 0; i < views.size(); ++i) {
                if (plane != views[i]) continue;
                const auto index = workspace_view_index(destination, static_cast<WorkspaceView>(i), previous);
                require(workspace_view_allowed(package.workspace_capture.profile, index),
                    "workspace view does not match capture profile");
                return {ResourceKind::WorkspaceView, static_cast<std::uint16_t>(index), Side::Single};
            }
        }
    }
    Side side = Side::Single;
    if (name.ends_with(".read")) { side = Side::Read; name.resize(name.size() - 5); }
    else if (name.ends_with(".write")) { side = Side::Write; name.resize(name.size() - 6); }
    constexpr std::string_view mesh_prefix = "mesh.", mesh_suffix = ".indices";
    const std::string_view resource = name;
    if (resource.size() > mesh_prefix.size() + mesh_suffix.size() &&
        resource.starts_with(mesh_prefix) && resource.ends_with(mesh_suffix)) {
        const auto mesh_name = resource.substr(mesh_prefix.size(),
            resource.size() - mesh_prefix.size() - mesh_suffix.size());
        for (std::size_t i = 0; i < package.meshes.size(); ++i) {
            const auto &mesh = package.meshes[i];
            if (!mesh.index_stream || mesh.name != mesh_name) continue;
            require(side == Side::Single, "index streams do not have resource sides");
            return {ResourceKind::MeshIndices, static_cast<std::uint16_t>(i), Side::Single};
        }
    }
    for (std::size_t i = 0; i < package.textures.size(); ++i) if (package.textures[i].name == name) return {ResourceKind::Texture, static_cast<std::uint16_t>(i), side};
    for (std::size_t i = 0; i < package.fields.size(); ++i) if (package.fields[i].name == name) return {ResourceKind::Field, static_cast<std::uint16_t>(i), side};
    for (std::size_t i = 0; i < package.buffers.size(); ++i) if (package.buffers[i].name == name) return {ResourceKind::Buffer, static_cast<std::uint16_t>(i), side};
    fail("unknown resource: " + name);
}
Lifetime lifetime(const Json &json) {
    return choice<Lifetime>(json, {{"persistent",Lifetime::Persistent},{"transient",Lifetime::Transient}});
}
void image(Texture &texture, const std::string &encoded, std::size_t remaining) {
    png_image png{}; png.version = PNG_IMAGE_VERSION;
    require(png_image_begin_read_from_memory(&png, encoded.data(), encoded.size()) != 0, "invalid PNG asset");
    struct Cleanup { png_image *image; ~Cleanup() { png_image_free(image); } } cleanup{&png};
    require(png.width && png.height && png.width <= 4096 && png.height <= 4096, "PNG dimensions exceed 4096");
    require(static_cast<std::size_t>(png.width) * png.height * 4 <= remaining,
        "decoded PNG assets exceed 64 MiB");
    png.format = PNG_FORMAT_RGBA;
    texture.image_width = png.width; texture.image_height = png.height;
    texture.image.resize(PNG_IMAGE_SIZE(png));
    require(png_image_finish_read(&png, nullptr, texture.image.data(), 0, nullptr) != 0, "cannot decode PNG asset");
    // Auxiliary assets may contain numeric data; preserve straight RGBA channels.
}
void read_asset_contents(int fd, std::span<std::byte> bytes, std::string_view length_error,
    const std::string &name) {
    while (!bytes.empty()) {
        const auto count = ::read(fd, bytes.data(), bytes.size());
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) fail("cannot read package asset: " + name);
        if (count == 0) fail(std::string(length_error));
        bytes = bytes.subspan(static_cast<std::size_t>(count));
    }
    std::byte extra;
    ssize_t count;
    do {
        count = ::read(fd, &extra, sizeof extra);
    } while (count < 0 && errno == EINTR);
    if (count < 0) fail("cannot read package asset: " + name);
    if (count != 0) fail(std::string(length_error));
}

std::vector<std::uint8_t> read_raw_texture_asset(const std::filesystem::path &base,
    const std::string &name, std::size_t expected, std::string_view length_error) {
    return with_open_asset(base, name, "texture", [&](int fd, auto size) {
        if (size < 0 || static_cast<std::uint64_t>(size) != expected) fail(std::string(length_error));
        std::vector<std::uint8_t> bytes(expected);
        read_asset_contents(fd, std::as_writable_bytes(std::span{bytes}), length_error, name);
        return bytes;
    });
}

std::vector<std::uint32_t> read_mesh_indices(const std::filesystem::path &base,
    const std::string &name, std::size_t maximum) {
    return with_open_asset(base, name, "mesh index", [&](int fd, auto size) {
        constexpr auto WORD = sizeof(std::uint32_t);
        constexpr auto LENGTH_ERROR = "invalid little-endian uint32 index asset length";
        require(size > 0 && static_cast<std::uint64_t>(size) % WORD == 0 &&
                    static_cast<std::uint64_t>(size) / WORD <= maximum,
            LENGTH_ERROR);
        std::vector<std::uint32_t> indices(static_cast<std::size_t>(size) / WORD);
        read_asset_contents(fd, std::as_writable_bytes(std::span{indices}), LENGTH_ERROR, name);
        if constexpr (std::endian::native == std::endian::big)
            for (auto &word : indices) word = std::byteswap(word);
        return indices;
    });
}

void resources(Package &package, const Json &root, const std::filesystem::path &base) {
    std::size_t storage = 0;
    if (root.contains("textures")) {
        const auto &textures = root.at("textures"); require(textures.is_object() && textures.size() <= MAX_TEXTURES, "invalid textures");
        std::size_t decoded = 0;
        for (const auto &[name, json] : textures.items()) {
            fields(json, {"path","volume","raw","format","scale","padding","width","height","ping_pong","lifetime","filter","wrap","extent"});
            Texture t; t.name = name;
            const bool has_raw = json.contains("raw");
            if (json.contains("extent")) {
                require(text(json.at("extent")) == "first_owner", "unsupported texture extent");
                require(!json.contains("path") && !json.contains("volume") && !has_raw &&
                            !json.contains("scale") && !json.contains("padding") && !json.contains("width") && !json.contains("height"),
                    "first_owner extent is exclusive with assets and other dimensions");
                t.first_owner_extent = true;
            }
            const bool has_volume = json.contains("volume");
            require(!has_raw || package.version == 2, "raw texture assets require manifest version 2");
            if (has_raw) {
                fields(json.at("raw"), {"width","height","format"});
                require(json.contains("path"), "raw texture asset requires a path");
                require(!has_volume && !json.contains("format") && !json.contains("scale") && !json.contains("padding") &&
                            !json.contains("width") && !json.contains("height") &&
                            !json.contains("ping_pong") && !json.contains("lifetime") &&
                            !json.contains("extent"),
                    "raw texture asset cannot declare mutable storage properties or conflict with volume");
                t.image_width = natural(json.at("raw").at("width"), 1, 4096);
                t.image_height = natural(json.at("raw").at("height"), 1, 4096);
                require(text(json.at("raw").at("format")) == "rgba16f", "unsupported raw texture format");
                t.format = Format::RGBA16F;
            } else if (has_volume) {
                require(package.version == 2, "volume assets require manifest version 2");
                fields(json.at("volume"), {"width","height","depth"});
                require(json.contains("path"), "volume asset requires a path");
                require(!json.contains("format") && !json.contains("scale") && !json.contains("padding") &&
                            !json.contains("width") && !json.contains("height") &&
                            !json.contains("ping_pong") && !json.contains("lifetime"),
                    "volume asset cannot declare mutable storage properties");
                t.image_width = natural(json.at("volume").at("width"), 1, 256);
                t.image_height = natural(json.at("volume").at("height"), 1, 256);
                t.image_depth = natural(json.at("volume").at("depth"), 1, 256);
                t.format = Format::R8;
            } else if (json.contains("format"))
                t.format = choice<Format>(json.at("format"), {{"r8",Format::R8},{"rg8",Format::RG8},{"rgba8",Format::RGBA8},{"r16f",Format::R16F},{"rg16f",Format::RG16F},{"rgba16f",Format::RGBA16F},{"r32f",Format::R32F},{"rg32f",Format::RG32F},{"rgba32f",Format::RGBA32F}});
            if (json.contains("scale")) {
                const auto &scale = json.at("scale");
                if (scale.is_array()) {
                    require(package.version == 2 && scale.size() == 2, "two-axis texture scale requires version 2 and two values");
                    t.size.scale = {number(scale.at(0)), number(scale.at(1))};
                } else {
                    const auto value = number(scale);
                    require(value > 0 && value <= 1, "invalid scalar texture scale");
                    t.size.scale = {value, value};
                }
            }
            if (json.contains("padding")) {
                const auto &padding = json.at("padding");
                require(package.version == 2 && padding.is_array() && padding.size() == 2,
                    "texture padding requires version 2 and two values");
                t.size.padding = {static_cast<unsigned>(natural(padding.at(0), 0, 128)),
                    static_cast<unsigned>(natural(padding.at(1), 0, 128))};
            }
            require((!json.contains("scale") && !json.contains("padding")) ||
                        (!json.contains("width") && !json.contains("height")),
                "scale and padding are exclusive with explicit dimensions");
            require(json.contains("width") == json.contains("height"), "width and height required together");
            if (json.contains("width")) { t.size.width = natural(json.at("width"),1,4096); t.size.height = natural(json.at("height"),1,4096); }
            if (json.contains("ping_pong")) t.ping_pong = boolean(json.at("ping_pong"));
            if (json.contains("lifetime")) t.lifetime = lifetime(json.at("lifetime"));
            if (json.contains("filter")) t.linear = choice<bool>(json.at("filter"), {{"nearest",false},{"linear",true}});
            if (json.contains("wrap")) t.repeat = choice<bool>(json.at("wrap"), {{"clamp",false},{"repeat",true}});
            if (json.contains("path")) {
                if (has_raw) {
                    constexpr auto LENGTH_ERROR = "RGBA16F raw texture asset has incorrect byte length";
                    const auto expected = static_cast<std::size_t>(t.image_width) * t.image_height * 8;
                    require(expected <= 64 * MiB - decoded, "decoded texture assets exceed 64 MiB");
                    t.image = read_raw_texture_asset(base, text(json.at("path")), expected, LENGTH_ERROR);
                    if constexpr (std::endian::native == std::endian::big)
                        for (std::size_t i = 0; i < t.image.size(); i += 2)
                            std::swap(t.image[i], t.image[i + 1]);
                } else if (has_volume) {
                    const auto expected = static_cast<std::size_t>(t.image_width) * t.image_height * t.image_depth;
                    require(expected <= 64 * MiB - decoded, "decoded texture assets exceed 64 MiB");
                    t.image = read_raw_texture_asset(base, text(json.at("path")), expected,
                        "R8 volume asset has incorrect byte length");
                } else {
                    require(!json.contains("scale") && !json.contains("padding") && !json.contains("width") && !json.contains("height") && !json.contains("ping_pong") && !json.contains("lifetime") && !json.contains("format"), "PNG asset cannot declare mutable storage properties");
                    image(t, read_file(base / expand(text(json.at("path"))), 16 * MiB), 64 * MiB - decoded);
                }
                decoded += t.image.size();
            }
            const auto size = t.image.empty()
                ? static_cast<std::size_t>(t.size.width) * t.size.height * pixel_bytes(t.format)
                : t.image.size();
            storage += size * (t.ping_pong ? 2 : 1);
            require(storage <= MAX_INSTANCE_BYTES, "instance storage exceeds 128 MiB");
            package.textures.push_back(std::move(t));
        }
    }
    if (root.contains("fields")) {
        const auto &items = root.at("fields");
        require(items.is_object() && items.size() <= MAX_TEXTURES, "invalid fields");
        for (const auto &[name, json] : items.items()) {
            fields(json, {"type", "domain", "scale", "ping_pong", "lifetime"});
            Field field;
            field.name = name;
            auto parsed_type = compute::parse_type(text(json.at("type")));
            require(bool(parsed_type), "invalid field type: " + name);
            field.type = *parsed_type;
            require(json.contains("domain") != json.contains("scale"),
                "field requires exactly one of domain or scale");
            if (json.contains("domain")) {
                const auto &domain = json.at("domain");
                array(domain, 3);
                require(!domain.empty(), "field domain cannot be empty");
                std::array<std::uint32_t, 3> axes{1, 1, 1};
                for (std::size_t i = 0; i < domain.size(); ++i)
                    axes[i] = natural(domain[i], 1, compute::MAX_PIXELS);
                field.domain = compute::Domain{axes[0], axes[1], axes[2]};
            } else {
                field.scale = number(json.at("scale"));
                require(*field.scale > 0 && *field.scale <= 1, "field scale must be in (0,1]");
            }
            if (json.contains("ping_pong")) field.ping_pong = boolean(json.at("ping_pong"));
            if (json.contains("lifetime")) field.lifetime = lifetime(json.at("lifetime"));
            if (field.domain) {
                auto layout = compute::field_layout({field.type, *field.domain});
                require(bool(layout), "invalid field domain or size: " + name);
                storage += layout->storage_bytes * (field.ping_pong ? 2 : 1);
                require(storage <= MAX_INSTANCE_BYTES, "instance storage exceeds 128 MiB");
            }
            package.fields.push_back(std::move(field));
        }
    }
    require(package.textures.size() + package.fields.size() <= MAX_TEXTURES,
        "texture and field count limit exceeded");
    if (root.contains("buffers")) {
        const auto &buffers = root.at("buffers"); require(buffers.is_object() && buffers.size() <= MAX_BUFFERS, "invalid buffers");
        for (const auto &[name, json] : buffers.items()) {
            fields(json, {"bytes","ping_pong","lifetime","data","path"});
            Buffer b; b.name = name; b.bytes = natural(json.at("bytes"),1,32*MiB);
            if (json.contains("ping_pong")) b.ping_pong = boolean(json.at("ping_pong"));
            if (json.contains("lifetime")) b.lifetime = lifetime(json.at("lifetime"));
            storage += b.bytes * (b.ping_pong ? 2 : 1);
            require(storage <= MAX_INSTANCE_BYTES, "instance storage exceeds 128 MiB");
            require(!(json.contains("data") && json.contains("path")), "buffer data and path are exclusive");
            if (json.contains("data")) {
                const auto &data = json.at("data"); array(data,b.bytes/sizeof(float)); b.initial.resize(data.size()*sizeof(float));
                for (std::size_t i=0; i<data.size(); ++i) { float f=number(data[i]); std::memcpy(b.initial.data()+i*sizeof(float), &f, sizeof(f)); }
            }
            if (json.contains("path")) { auto raw=read_file(base / expand(text(json.at("path"))),std::min(b.bytes,32*MiB)); b.initial.assign(raw.begin(),raw.end()); }
            package.buffers.push_back(std::move(b));
        }
    }
}
void meshes(Package &package, const Json &root, const std::filesystem::path &base) {
    if (!root.contains("meshes")) return;
    const auto &meshes = root.at("meshes"); require(meshes.is_object() && meshes.size() <= MAX_MESHES, "invalid meshes");
    auto remaining_indices = MaxInvocations;
    for (const auto &[name,json] : meshes.items()) {
        fields(json,{"primitive","count","instances","attributes","indices","index_stream","draw_count","draw_instances"});
        Mesh mesh; mesh.name=name; mesh.count=natural(json.at("count"),1,MaxInvocations);
        if (json.contains("instances")) mesh.instances=natural(json.at("instances"),1,MaxInvocations);
        for (const auto &[key, destination] : {std::pair{"draw_count", &Mesh::drawCountParameter},
                 {"draw_instances", &Mesh::drawInstancesParameter}}) {
            if (!json.contains(key)) continue;
            require(package.version == 2, "dynamic mesh counts require manifest version 2");
            const auto parameter = text(json.at(key));
            const auto found = std::find_if(package.parameters.begin(), package.parameters.end(),
                [&](const Parameter &item) { return item.name == parameter; });
            require(found != package.parameters.end(), "unknown mesh count parameter: " + parameter);
            mesh.*destination = static_cast<int>(found - package.parameters.begin());
        }
        if (json.contains("primitive")) mesh.primitive=choice<Primitive>(json.at("primitive"),{{"points",Primitive::Points},{"lines",Primitive::Lines},{"triangles",Primitive::Triangles},{"triangle_strip",Primitive::TriangleStrip}});
        if (json.contains("indices")) {
            const auto &indices = json.at("indices");
            const auto limit = std::min(remaining_indices, MaxInvocations / mesh.instances);
            if (indices.is_object()) {
                require(package.version == 2, "mesh index assets require manifest version 2");
                fields(indices, {"path"});
                mesh.indices = read_mesh_indices(base, text(indices.at("path")), limit);
            } else {
                array(indices, limit);
                require(!indices.empty(), "empty mesh indices");
                mesh.indices.reserve(indices.size());
                for (const auto &index : indices) mesh.indices.push_back(natural(index, 0, mesh.count - 1));
            }
            remaining_indices -= mesh.indices.size();
        }
        if (json.contains("index_stream")) {
            require(package.version == 2, "index_stream requires manifest version 2");
            require(!json.contains("indices"), "indices and index_stream are exclusive");
            const auto &stream = json.at("index_stream");
            fields(stream, {"format", "capacity"});
            mesh.index_stream = IndexStream{choice<IndexFormat>(stream.at("format"),
                {{"u16", IndexFormat::U16}, {"u32", IndexFormat::U32}}),
                static_cast<unsigned>(natural(stream.at("capacity"), 1, MaxInvocations))};
        }
        if (json.contains("attributes")) {
            array(json.at("attributes"),16);
            for (const auto &a : json.at("attributes")) {
                fields(a,{"location","buffer","components","stride","offset","divisor"});
                Attribute attribute; attribute.location=natural(a.at("location"),0,15); attribute.buffer=reference(package,a.at("buffer"));
                attribute.components=natural(a.at("components"),1,4); attribute.stride=attribute.components*4;
                if (a.contains("stride")) attribute.stride=natural(a.at("stride"),1,std::numeric_limits<int>::max());
                if (a.contains("offset")) attribute.offset=natural(a.at("offset"),0,32*MiB);
                if (a.contains("divisor")) attribute.divisor=natural(a.at("divisor"),0,std::numeric_limits<unsigned>::max());
                mesh.attributes.push_back(attribute);
            }
        }
        package.meshes.push_back(std::move(mesh));
    }
}
std::string stage(const Json &path, const std::filesystem::path &base, const std::string &helpers) {
    auto body = read_file(base / expand(text(path)), MiB);
    require(body.find('\0') == body.npos, "NUL in shader source");
    return helpers + "\n" + body;
}
void passes(Package &package, const Json &root, const std::filesystem::path &base) {
    std::size_t source_bytes = 0;
    std::string helpers;
    if (root.contains("helpers")) {
        array(root.at("helpers"),16);
        for (const auto &path : root.at("helpers")) {
            auto helper=read_file(base / expand(text(path)),MiB);
            require(helper.find('\0')==helper.npos,"NUL in shader helper");
            require(helper.size()+helpers.size()+1 <= MaxSource,"helpers exceed source budget");
            helpers+=helper; helpers+='\n';
        }
    }
    require(root.contains("fragment") != root.contains("passes"), "exactly one of fragment or passes is required");
    if (root.contains("fragment")) {
        Pass pass; pass.name="render"; pass.vertex=helpers+"\n"+std::string(default_vertex()); pass.fragment=stage(root.at("fragment"),base,helpers);
        pass.outputs.push_back({ResourceKind::Output,0,Side::Single}); package.passes.push_back(std::move(pass)); return;
    }
    array(root.at("passes"),MAX_PASSES);
    for (const auto &json : root.at("passes")) {
        fields(json, {"name","phase","vertex","fragment","kernel","cpu","parameters","inputs","blocks","outputs","mesh","feedback","iterations","blend","clear","depth_test","depth_attachment","workspace_items"});
        Pass pass; pass.name=text(json.at("name"));
        if (json.contains("phase")) pass.phase=choice<Phase>(json.at("phase"),{{"initialize",Phase::Initialize},{"update",Phase::Update},{"render",Phase::Render}});
        const bool compute_pass = json.contains("kernel");
        if (json.contains("workspace_items"))
            pass.workspace_items = choice<WorkspaceItems>(json.at("workspace_items"),
                {{"previews", WorkspaceItems::Previews}, {"foreground", WorkspaceItems::Foreground}});
        require(!compute_pass || (!json.contains("vertex") && !json.contains("fragment") &&
                    !json.contains("blocks") && !json.contains("mesh") && !json.contains("feedback") &&
                    !json.contains("blend") && !json.contains("clear")),
            "compute pass cannot declare raster stages or state");
        pass.compute = compute_pass;
        const bool cpu_pass = json.contains("cpu");
        require(!cpu_pass || (!compute_pass && !json.contains("vertex") &&
                    !json.contains("fragment") && !json.contains("mesh") &&
                    !json.contains("feedback") && !json.contains("blend") &&
                    !json.contains("clear")),
            "CPU pass cannot declare raster or compute state");
        if (compute_pass) pass.clear = false;
        if (compute_pass) pass.kernel = read_file(base / expand(text(json.at("kernel"))), MiB);
        pass.cpu = cpu_pass ? text(json.at("cpu")) : std::string{};
        if (cpu_pass) pass.clear = false;
        if (!compute_pass && !cpu_pass && json.contains("vertex")) pass.vertex = stage(json.at("vertex"), base, helpers);
        else if (!compute_pass && !cpu_pass) pass.vertex = helpers + "\n" + std::string(default_vertex());
        if (!compute_pass && !cpu_pass && json.contains("fragment")) pass.fragment = stage(json.at("fragment"), base, helpers);
        if (json.contains("iterations")) pass.iterations=natural(json.at("iterations"),1,MAX_ITERATIONS);
        if (json.contains("blend")) {
            pass.blend = choice<BlendMode>(json.at("blend"),
                {{"none", BlendMode::None}, {"premultiplied", BlendMode::Premultiplied},
                    {"additive", BlendMode::Additive}, {"maximum", BlendMode::Maximum},
                    {"destination_in", BlendMode::DestinationIn}, {"source_in", BlendMode::SourceIn},
                    {"destination_over", BlendMode::DestinationOver}});
            require(package.version == 2 || pass.blend == BlendMode::None ||
                        pass.blend == BlendMode::Premultiplied,
                "custom blend modes require manifest version 2");
        }
        if (json.contains("clear")) pass.clear=boolean(json.at("clear"));
        if (json.contains("depth_test")) {
            require(package.version == 2, "depth_test requires manifest version 2");
            pass.depth_test = choice<DepthTest>(json.at("depth_test"),
                {{"less", DepthTest::Less}, {"less_equal", DepthTest::LessEqual}});
        }
        if (json.contains("depth_attachment")) {
            require(package.version == 2, "depth_attachment requires manifest version 2");
            const auto &depth = json.at("depth_attachment");
            fields(depth, {"name", "load", "write"});
            DepthAttachmentOptions options;
            options.name = text(depth.at("name"));
            if (depth.contains("load"))
                options.clear = choice<bool>(depth.at("load"), {{"clear", true}, {"load", false}});
            if (depth.contains("write")) options.write = boolean(depth.at("write"));
            pass.depth_attachment = std::move(options);
        }
        if (json.contains("mesh")) {
            const auto name=text(json.at("mesh"));
            for (std::size_t i=0;i<package.meshes.size();++i) if (package.meshes[i].name==name) pass.mesh=static_cast<int>(i);
            require(pass.mesh>=0,"unknown mesh: "+name);
        }
        auto bindings=[&](const char *key,std::vector<Binding> &bindings) {
            if (!json.contains(key)) return;
            require(json.at(key).is_object() && json.at(key).size()<=32,"invalid bindings");
            for (const auto &[name,resource] : json.at(key).items()) bindings.push_back({name,reference(package,resource)});
        };
        bindings("inputs",pass.inputs); bindings("blocks",pass.blocks);
        if (json.contains("outputs")) { array(json.at("outputs"),MAX_TEXTURES); for (const auto &ref : json.at("outputs")) pass.outputs.push_back(reference(package,ref)); }
        if (json.contains("parameters")) {
            array(json.at("parameters"), MAX_PARAMETERS);
            std::unordered_set<std::string> selected;
            for (const auto &parameter : json.at("parameters")) {
                const auto name = text(parameter);
                require(selected.insert(name).second, "duplicate CPU parameter");
                const auto found = std::find_if(package.parameters.begin(), package.parameters.end(),
                    [&](const Parameter &item) { return item.name == name; });
                require(found != package.parameters.end(), "unknown CPU parameter: " + name);
                pass.cpu_parameters.push_back(static_cast<unsigned>(found - package.parameters.begin()));
            }
        }
        if (json.contains("feedback")) {
            const auto &feedback=json.at("feedback"); fields(feedback,{"buffer","varyings"});
            pass.transform_feedback=true; pass.feedback=reference(package,feedback.at("buffer"));
            array(feedback.at("varyings"),64);
            for (const auto &varying : feedback.at("varyings")) pass.varyings.push_back(text(varying));
            require(json.contains("vertex") && !json.contains("fragment") && !json.contains("outputs") && !json.contains("blend") && !json.contains("clear"),"feedback pass requires vertex only and no raster outputs/state");
        }
        source_bytes += pass.vertex.size() + pass.fragment.size() + pass.kernel.size();
        require(source_bytes <= MaxSource, "shader source exceeds 4 MiB");
        package.passes.push_back(std::move(pass));
    }
}
WindowEdgeFrame window_edge_frame(const Package &package, const Json &json, bool close) {
    fields(json, close ? std::initializer_list<std::string_view>{"bounds", "fallback", "side", "preferred_parameter"}
                       : std::initializer_list<std::string_view>{"bounds", "fallback", "preferred_parameter"});
    WindowEdgeFrame result;
    result.bounds = choice<WindowEdgeBounds>(json.at("bounds"),
        {{"screen", WindowEdgeBounds::Screen}, {"work_area", WindowEdgeBounds::WorkArea}});
    if (json.contains("preferred_parameter")) {
        require(!json.contains("side"), "preferred edge parameter cannot be combined with side");
        const auto name = text(json.at("preferred_parameter"));
        const auto found = std::find_if(package.parameters.begin(), package.parameters.end(),
            [&](const Parameter &parameter) { return parameter.name == name; });
        require(found != package.parameters.end(), "unknown edge preference parameter: " + name);
        result.preferred_parameter = static_cast<unsigned>(found - package.parameters.begin());
        result.fallback.reset();
    }
    if (json.contains("fallback"))
        result.fallback = choice<WindowEdge>(json.at("fallback"),
            {{"top", WindowEdge::Top}, {"bottom", WindowEdge::Bottom},
                {"left", WindowEdge::Left}, {"right", WindowEdge::Right}});
    else
        require(result.preferred_parameter.has_value(), "legacy edge frame requires fallback");
    if (close && json.contains("side"))
        result.side = choice<WindowCloseSide>(json.at("side"),
            {{"auto", WindowCloseSide::Auto}, {"nearest", WindowCloseSide::Nearest},
                {"origin", WindowCloseSide::Origin}, {"top", WindowCloseSide::Top},
                {"bottom", WindowCloseSide::Bottom}, {"left", WindowCloseSide::Left},
                {"right", WindowCloseSide::Right}});
    return result;
}
void window_lifecycle(Package &package, const Json &json) {
    fields(json, {"version", "drive_body", "settle_open_fade", "motion_trigger", "close_placement",
        "blur_source", "close_blur", "mapped_blur", "edge_frame", "edge_sides", "output_layout", "partial_close_source", "gpu_update", "worker", "handoff_bytes",
        "fuel_per_quantum", "presentation_checkpoints", "capture_projection"});
    require(package.version == 2, "window_lifecycle requires manifest version 2");
    WindowLifecycle profile;
    if (json.contains("mapped_blur")) profile.mapped_blur = boolean(json.at("mapped_blur"));
    if (json.contains("fuel_per_quantum"))
        profile.fuel_per_quantum = natural(json.at("fuel_per_quantum"), 1, MAX_FUEL_PER_QUANTUM);
    profile.version = static_cast<unsigned>(natural(json.at("version"), 1, 1));
    if (json.contains("drive_body")) profile.drive_body = boolean(json.at("drive_body"));
    if (json.contains("settle_open_fade"))
        profile.settle_open_fade = boolean(json.at("settle_open_fade"));
    if (json.contains("edge_sides")) profile.edge_sides = boolean(json.at("edge_sides"));
    if (json.contains("output_layout")) profile.output_layout = boolean(json.at("output_layout"));
    if (json.contains("partial_close_source")) profile.partial_close_source = boolean(json.at("partial_close_source"));
    if (json.contains("handoff_bytes"))
        profile.handoff_bytes = natural(json.at("handoff_bytes"), 1, wasm::WorkerMaxHandoffBytes);
    if (json.contains("presentation_checkpoints"))
        profile.presentation_checkpoints = natural(json.at("presentation_checkpoints"), 3, 8);
    if (json.contains("motion_trigger"))
        profile.motion_trigger = choice<WindowMotionTrigger>(json.at("motion_trigger"),
            {{"selected", WindowMotionTrigger::Selected}, {"translation", WindowMotionTrigger::Translation}});
    if (json.contains("close_placement"))
        profile.close_placement = choice<WindowClosePlacement>(json.at("close_placement"),
            {{"fixed", WindowClosePlacement::Fixed}, {"recenter", WindowClosePlacement::Recenter}});
    if (json.contains("blur_source"))
        profile.blur_source = choice<WindowBlurSource>(json.at("blur_source"),
            {{"shape", WindowBlurSource::Shape}, {"window_alpha", WindowBlurSource::WindowAlpha}});
    if (json.contains("close_blur"))
        profile.close_blur = choice<WindowCloseBlur>(json.at("close_blur"),
            {{"posed", WindowCloseBlur::Posed}, {"native_unwarped", WindowCloseBlur::NativeUnwarped}});
    if (json.contains("edge_frame")) {
        const auto &edges = json.at("edge_frame");
        fields(edges, {"open", "close"});
        if (edges.contains("open")) profile.open_edge = window_edge_frame(package, edges.at("open"), false);
        if (edges.contains("close")) profile.close_edge = window_edge_frame(package, edges.at("close"), true);
    }
    if (json.contains("worker")) {
        const auto &worker = json.at("worker");
        fields(worker, {"version", "fuel_per_quantum", "continue_open_to_close", "normalized", "obstacles"});
        profile.worker_version = natural(worker.at("version"), 1, 3);
        if (worker.contains("normalized"))
            profile.worker_normalized = boolean(worker.at("normalized"));
        if (worker.contains("obstacles"))
            profile.worker_obstacles = boolean(worker.at("obstacles"));
        if (worker.contains("continue_open_to_close"))
            profile.continue_open_to_close = boolean(worker.at("continue_open_to_close"));
        if (worker.contains("fuel_per_quantum")) {
            profile.worker_fuel_per_quantum =
                natural(worker.at("fuel_per_quantum"), 1, MAX_WORKER_FUEL_PER_QUANTUM);
        }
    }
    if (json.contains("gpu_update")) {
        const auto &update = json.at("gpu_update");
        fields(update, {"extent_parameters", "run_parameter"});
        WindowGpuUpdate options;
        const auto parameter_index = [&](const Json &value) {
            const auto name = text(value);
            const auto found = std::find_if(package.parameters.begin(), package.parameters.end(),
                [&](const Parameter &parameter) { return parameter.name == name; });
            require(found != package.parameters.end(), "unknown gpu_update parameter: " + name);
            return static_cast<unsigned>(found - package.parameters.begin());
        };
        if (update.contains("extent_parameters")) {
            const auto &extent = update.at("extent_parameters");
            array(extent, 2);
            require(extent.size() == 2, "extent_parameters requires two parameters");
            options.extent_parameters = std::array<unsigned, 2>{
                parameter_index(extent[0]), parameter_index(extent[1])};
        }
        if (update.contains("run_parameter"))
            options.run_parameter = parameter_index(update.at("run_parameter"));
        profile.gpu_update = options;
    }
    if (json.contains("capture_projection")) {
        const auto &capture = json.at("capture_projection");
        fields(capture, {"project", "model_parameters", "history_parameters"});
        WindowCaptureProjection options;
        options.project = text(capture.at("project"));
        const auto parameters = [&](const Json &values, std::vector<unsigned> &indices) {
            array(values, MAX_PARAMETERS);
            std::unordered_set<std::string> selected;
            for (const auto &value : values) {
                const auto name = text(value);
                require(selected.insert(name).second, "duplicate capture parameter: " + name);
                const auto found = std::find_if(package.parameters.begin(), package.parameters.end(),
                    [&](const Parameter &parameter) { return parameter.name == name; });
                require(found != package.parameters.end(), "unknown capture parameter: " + name);
                indices.push_back(static_cast<unsigned>(found - package.parameters.begin()));
            }
        };
        parameters(capture.at("model_parameters"), options.model_parameters);
        parameters(capture.at("history_parameters"), options.history_parameters);
        profile.capture_projection = std::move(options);
    }
    package.window_lifecycle = std::move(profile);
}
void event_capabilities(Package &package, const Json &json) {
    fields(json, {"version", "open", "close", "move", "resize", "workspace", "wallpaper"});
    EventCapabilities result;
    result.version = natural(json.at("version"), 1, 1);
    for (const auto &[name, event] : {std::pair{"open", Event::Open}, {"close", Event::Close},
             {"move", Event::Move}, {"resize", Event::Resize},
             {"workspace", Event::Workspace}, {"wallpaper", Event::Wallpaper}}) {
        if (!json.contains(name)) continue;
        const auto &declaration = json.at(name);
        fields(declaration, {"required", "optional"});
        EventCapabilityDeclaration parsed{.event = event, .required = {}, .optional = {}};
        const auto read_list = [&](const char *key, std::vector<EventCapability> &list) {
            if (!declaration.contains(key)) return;
            const auto &values = declaration.at(key);
            array(values, 64);
            for (const auto &value : values)
                list.push_back(choice<EventCapability>(value,
                    {{"retained_close_recenter", EventCapability::RetainedCloseRecenter},
                     {"live_lower_scene", EventCapability::LiveLowerScene},
                     {"posed_close_blur", EventCapability::PosedCloseBlur}}));
        };
        read_list("required", parsed.required);
        read_list("optional", parsed.optional);
        result.events.push_back(std::move(parsed));
    }
    package.event_capabilities = std::move(result);
}
void continuations(Package &package, const Json &json) {
    using namespace animation;
    array(json, ContinuationBroker::MAX_DECLARATIONS);
    require(!json.empty(), "continuations must not be empty");
    const auto index = [&](const Json &value) -> unsigned {
        const auto name = text(value);
        const auto it = std::find_if(package.passes.begin(), package.passes.end(),
            [&](const Pass &pass) { return pass.name == name; });
        require(it != package.passes.end(), "unknown continuation pass: " + name);
        return static_cast<unsigned>(it - package.passes.begin());
    };
    const auto signed_integer = [](const Json &value) -> std::int64_t {
        require(value.is_number_integer(), "expected integer lane bound");
        if (value.is_number_unsigned())
            require(value.get<std::uint64_t>() <= std::uint64_t{UINT32_MAX}, "lane bound overflow");
        return value.get<std::int64_t>();
    };
    for (const auto &item : json) {
        fields(item, {"version", "id", "ingress", "stride", "lanes", "packet_records",
            "packet_bytes", "tick_records", "tick_bytes", "begin", "end", "max_draws", "slices",
            "diagnostic_only", "observation_scope", "wallpaper"});
        ContinuationDeclaration declaration;
        declaration.version = natural(item.at("version"), 1, 1);
        declaration.id = text(item.at("id"));
        if (item.contains("diagnostic_only"))
            declaration.diagnostic_only = boolean(item.at("diagnostic_only"));
        declaration.ingress = choice<PublicationKind>(item.at("ingress"),
            {{"accepted_owner_draw", PublicationKind::AcceptedOwnerDraw},
             {"approved_prepaint_observation", PublicationKind::ApprovedPrepaintObservation}});
        if (item.contains("observation_scope"))
            declaration.observation_scope = choice<ContinuationObservationScope>(item.at("observation_scope"),
                {{"current_output", ContinuationObservationScope::CurrentOutput}});
        if (item.contains("wallpaper"))
            declaration.wallpaper = choice<ContinuationWallpaper>(item.at("wallpaper"),
                {{"original", ContinuationWallpaper::Original}});
        auto &limits = declaration.limits;
        limits.stride = natural(item.at("stride"), 4, ContinuationBroker::MAX_LANES * 4);
        limits.packet_records = natural(item.at("packet_records"), 1, ContinuationBroker::MAX_PACKET_RECORDS);
        limits.packet_bytes = natural(item.at("packet_bytes"), 1, ContinuationBroker::MAX_PACKET_BYTES);
        limits.tick_records = natural(item.at("tick_records"), 1, ContinuationBroker::MAX_TICK_RECORDS);
        limits.tick_bytes = natural(item.at("tick_bytes"), 1, ContinuationBroker::MAX_TICK_BYTES);
        declaration.begin = index(item.at("begin"));
        declaration.end = index(item.at("end")) + 1;
        declaration.max_draws = natural(item.at("max_draws"), 1, ContinuationBroker::MAX_PACKET_RECORDS);
        array(item.at("lanes"), ContinuationBroker::MAX_LANES);
        for (const auto &lane : item.at("lanes")) {
            fields(lane, {"offset", "type", "min", "max"});
            RecordLane value;
            value.offset = natural(lane.at("offset"), 0, ContinuationBroker::MAX_LANES * 4 - 4);
            value.kind = choice<RecordLaneKind>(lane.at("type"),
                {{"f32", RecordLaneKind::F32}, {"i32", RecordLaneKind::I32},
                 {"u32", RecordLaneKind::U32}, {"zero", RecordLaneKind::Zero}});
            require(lane.contains("min") == lane.contains("max"), "lane bounds require min and max");
            if (lane.contains("min")) {
                value.constrained = true;
                value.minimum = signed_integer(lane.at("min"));
                value.maximum = signed_integer(lane.at("max"));
            }
            declaration.lanes.push_back(value);
        }
        array(item.at("slices"), 3);
        for (const auto &slice : item.at("slices")) {
            fields(slice, {"placement", "begin", "end"});
            ContinuationSlice value;
            value.placement = choice<ContinuationPlacement>(slice.at("placement"),
                {{"post_wallpaper", ContinuationPlacement::PostWallpaper},
                 {"under_owner", ContinuationPlacement::UnderOwner},
                 {"post_windows", ContinuationPlacement::PostWindows}});
            value.begin = index(slice.at("begin"));
            value.end = index(slice.at("end")) + 1;
            limits.placements |= std::uint64_t{1} << static_cast<unsigned>(value.placement);
            declaration.slices.push_back(value);
        }
        package.continuations.push_back(std::move(declaration));
    }
}
// `screen_layers` is authoring shorthand for a `continuations` entry. The author declares the
// draw passes once; the loader duplicates them for each additional placement (a placement slice
// is a distinct, contiguous pass range) and derives the packet and tick limits from the record.
Json expand_screen_layers(Json root) {
    if (!root.contains("screen_layers")) return root;
    require(!root.contains("continuations"), "screen_layers and continuations are mutually exclusive");
    require(root.contains("passes") && root.at("passes").is_array(), "screen_layers require passes");
    const auto &layers = root.at("screen_layers");
    array(layers, animation::ContinuationBroker::MAX_DECLARATIONS);
    require(!layers.empty(), "screen_layers must not be empty");
    Json continuations = Json::array();
    for (const auto &layer : layers) {
        fields(layer, {"id", "begin", "draw", "record", "placements"});
        const auto &draw = layer.at("draw");
        fields(draw, {"begin", "end", "max_draws"});
        const auto &record = layer.at("record");
        fields(record, {"stride", "per_tick", "lanes"});
        auto &passes = root.at("passes");
        const auto find = [&](const Json &name) -> std::size_t {
            const auto wanted = text(name);
            for (std::size_t i = 0; i < passes.size(); ++i)
                if (passes[i].contains("name") && passes[i].at("name") == wanted) return i;
            require(false, "unknown screen layer pass: " + wanted);
            return 0;
        };
        const auto first = find(draw.at("begin")), last = find(draw.at("end"));
        require(first <= last, "screen layer draw range is reversed");
        std::vector<std::string> placements{"under_owner", "post_windows"};
        if (layer.contains("placements")) {
            array(layer.at("placements"), 3);
            placements.clear();
            for (const auto &item : layer.at("placements")) placements.push_back(text(item));
            require(!placements.empty(), "screen layer placements must not be empty");
        }
        Json slices = Json::array();
        const Json original(passes.begin() + first, passes.begin() + last + 1);
        slices.push_back({{"placement", placements[0]}, {"begin", original.front().at("name")},
            {"end", original.back().at("name")}});
        std::size_t insert = last + 1;
        std::string end = original.back().at("name");
        for (std::size_t p = 1; p < placements.size(); ++p) {
            Json copy = original;
            for (auto &pass : copy) pass["name"] = pass.at("name").get<std::string>() + "@" + placements[p];
            slices.push_back({{"placement", placements[p]}, {"begin", copy.front().at("name")},
                {"end", copy.back().at("name")}});
            end = copy.back().at("name").get<std::string>();
            passes.insert(passes.begin() + insert, copy.begin(), copy.end());
            insert += copy.size();
        }
        const auto stride = natural(record.at("stride"), 4, animation::ContinuationBroker::MAX_LANES * 4);
        const auto per_tick = natural(record.at("per_tick"), 1, animation::ContinuationBroker::MAX_PACKET_RECORDS);
        continuations.push_back({{"version", 1}, {"id", layer.at("id")}, {"ingress", "accepted_owner_draw"},
            {"stride", stride}, {"lanes", record.at("lanes")}, {"packet_records", per_tick},
            {"packet_bytes", std::size_t{stride} * per_tick}, {"tick_records", per_tick},
            {"tick_bytes", std::size_t{stride} * per_tick}, {"begin", layer.at("begin")}, {"end", end},
            {"max_draws", draw.contains("max_draws") ? draw.at("max_draws") : Json(1)}, {"slices", slices}});
    }
    root.erase("screen_layers");
    root["continuations"] = std::move(continuations);
    return root;
}
} // namespace

bool Package::supports(Event event) const noexcept {
    return std::find(events.begin(),events.end(),event)!=events.end();
}
bool Package::requires_retained_close_recenter() const noexcept {
    if (!event_capabilities) return false;
    for (const auto &event : event_capabilities->events)
        if (event.event == Event::Close && std::ranges::find(event.required, EventCapability::RetainedCloseRecenter) != event.required.end())
            return true;
    return false;
}
bool Package::requires_posed_close_blur() const noexcept {
    if (!event_capabilities) return false;
    for (const auto &event : event_capabilities->events)
        if (event.event == Event::Close && std::ranges::find(event.required, EventCapability::PosedCloseBlur) != event.required.end())
            return true;
    return false;
}
bool Package::requests_retained_close_recenter() const noexcept {
    if (requires_retained_close_recenter()) return true;
    if (!event_capabilities) return false;
    for (const auto &event : event_capabilities->events)
        if (event.event == Event::Close && std::ranges::find(event.optional, EventCapability::RetainedCloseRecenter) != event.optional.end())
            return true;
    return false;
}
bool Package::requests_live_lower_scene(Event event) const noexcept {
    if (!event_capabilities) return false;
    for (const auto &declaration : event_capabilities->events)
        if (declaration.event == event &&
            std::ranges::find(declaration.optional, EventCapability::LiveLowerScene) != declaration.optional.end())
            return true;
    return false;
}
std::expected<Package,std::string> load_package(const std::string &path) {
    try {
        Package package; const auto file=std::filesystem::absolute(expand(path)).lexically_normal();package.path=file.string();
        const auto root=expand_screen_layers(parse(read_file(file,65536)));
        fields(root, {"version","events","bounds","blur_mask","helpers","parameters","textures","fields","buffers","meshes","fragment","passes","environment","wasm","workspace_capture","window_lifecycle","continuations","event_capabilities"});
        package.version = natural(root.at("version"),SPEC_VERSION,2);
        if (root.contains("wasm")) {
            const auto &wasm = root.at("wasm");
            fields(wasm, {"path","abi"});
            require(package.version == 2, "WASM requires manifest version 2");
            require(natural(wasm.at("abi"),1,1) == 1, "unsupported WASM ABI");
            package.wasm = read_wasm_asset(file.parent_path(), text(wasm.at("path")));
            require(!package.wasm.empty(), "WASM module is empty");
        }
        if(root.contains("events")) {
            array(root.at("events"),6);package.events.clear();
            for(const auto &e:root.at("events"))package.events.push_back(choice<Event>(e,{{"open",Event::Open},{"close",Event::Close},{"move",Event::Move},{"resize",Event::Resize},{"workspace",Event::Workspace},{"wallpaper",Event::Wallpaper}}));
        }
        if (root.contains("event_capabilities")) event_capabilities(package, root.at("event_capabilities"));
        if (root.contains("window_lifecycle")) {
            const bool original_environment = root.contains("environment") &&
                root.at("environment").is_object() && root.at("environment").contains("original") &&
                root.at("environment").at("original").is_boolean() &&
                root.at("environment").at("original").get<bool>();
            require(!root.contains("bounds") && (!root.contains("environment") || original_environment),
                "window_lifecycle cannot declare bounds or environment without original wallpaper continuation");
        }
        if (root.contains("workspace_capture")) {
            const auto &capture = root.at("workspace_capture");
            fields(capture, {"profile", "timing", "live_boundary", "live_layers", "scene"});
            require(!root.contains("bounds") && !root.contains("blur_mask") && !root.contains("environment"),
                "workspace capture cannot specify bounds, blur mask or environment");
            package.workspace_capture.profile = choice<WorkspaceCaptureProfile>(capture.at("profile"),
                {{"composite", WorkspaceCaptureProfile::Composite},
                    {"window_coverage", WorkspaceCaptureProfile::WindowCoverage},
                    {"scene_stack", WorkspaceCaptureProfile::SceneStack}});
            if (capture.contains("timing"))
                package.workspace_capture.timing = choice<WorkspaceCaptureTiming>(capture.at("timing"),
                    {{"configured", WorkspaceCaptureTiming::Configured}, {"native", WorkspaceCaptureTiming::Native}});
            if (capture.contains("live_boundary")) {
                require(package.workspace_capture.profile == WorkspaceCaptureProfile::SceneStack &&
                            capture.at("live_boundary").is_number(),
                    "live_boundary requires a scene_stack number in [0,1]");
                package.workspace_capture.live_boundary = capture.at("live_boundary").get<double>();
            }
            if (capture.contains("live_layers")) {
                require(package.workspace_capture.profile == WorkspaceCaptureProfile::SceneStack,
                    "live_layers requires scene_stack");
                package.workspace_capture.live_layers = boolean(capture.at("live_layers"));
            }
            if (capture.contains("scene"))
                package.workspace_capture.scene = choice<WorkspaceScene>(capture.at("scene"),
                    {{"planet_hop", WorkspaceScene::PlanetHop}});
        }
        if(root.contains("bounds")) {array(root.at("bounds"),4);require(root.at("bounds").size()==4,"bounds requires four fractions");for(unsigned i=0;i<4;++i)package.bounds[i]=number(root.at("bounds")[i]);}
        if (root.contains("blur_mask")) package.blur_mask = root.at("blur_mask").get<bool>();
        if(root.contains("parameters")) {
            const auto &parameters=root.at("parameters");require(parameters.is_object() && parameters.size()<=MAX_PARAMETERS,"invalid parameters");
            for(const auto &[name,json]:parameters.items()) {
                fields(json,{"type","default","min","max"});Parameter parameter;parameter.name=name;
                const auto type=choice<ValueType>(json.at("type"),{{"float",ValueType::Float},{"int",ValueType::Int},{"bool",ValueType::Bool},{"vec2",ValueType::Vec2},{"vec3",ValueType::Vec3},{"vec4",ValueType::Vec4}});
                parameter.initial=value(json.at("default"),type);
                require(type!=ValueType::Bool || (!json.contains("min") && !json.contains("max")),"boolean parameters do not accept ranges");
                if(json.contains("min"))parameter.minimum=parameter_bound(json.at("min"),type);
                if(json.contains("max"))parameter.maximum=parameter_bound(json.at("max"),type);
                package.parameters.push_back(std::move(parameter));
            }
        }
        if (root.contains("window_lifecycle"))
            window_lifecycle(package, root.at("window_lifecycle"));
        resources(package, root, file.parent_path());
        meshes(package, root, file.parent_path());
        passes(package, root, file.parent_path());
        if (root.contains("continuations"))
            continuations(package, root.at("continuations"));
        if (root.contains("environment")) {
            const auto &e = root.at("environment");
            fields(e,{"original","processed","interactions","publish","settle_ms","channel","state","sample_state","emit"});
            auto &env = package.environment;
            for (auto [key, member] : {std::pair{"original", &Environment::original},
                     {"processed", &Environment::processed}, {"interactions", &Environment::interactions},
                     {"publish", &Environment::publish}, {"sample_state", &Environment::sample_state}}) {
                if (e.contains(key)) env.*member = boolean(e.at(key));
            }
            if (e.contains("settle_ms")) env.settle_ms = natural(e.at("settle_ms"), 1, 60000);
            if (e.contains("channel")) env.channel = text(e.at("channel"));
            if (e.contains("state")) env.state = reference(package, e.at("state"));
            if (e.contains("emit")) env.emit = reference(package, e.at("emit"));
        }
        validate(package);
        return package;
    } catch(const std::exception &error) {return std::unexpected("package "+path+": "+error.what());}
}
std::expected<Values,std::string> parameter_values(const Package &package,std::string_view overrides) {
    try {
        const auto json=parse(overrides);require(json.is_object(),"parameter overrides must be an object");
        Values result;result.reserve(package.parameters.size());
        for(const auto &[key,unused]:json.items()) {(void)unused;require(std::any_of(package.parameters.begin(),package.parameters.end(),[&](const Parameter &p){return p.name==key;}),"unknown parameter: "+key);}
        for(const auto &p:package.parameters) {auto v=json.contains(p.name)?value(json.at(p.name),p.initial.type):p.initial;range(p,v);result.push_back(v);}
        return result;
    }catch(const std::exception &error){return std::unexpected(error.what());}
}
compute::KernelDesc kernel_descriptor(const Package &package, const Pass &pass) {
    compute::KernelDesc descriptor;
    descriptor.name = pass.name;
    descriptor.source = pass.kernel;
    for (const auto &binding : pass.inputs)
        descriptor.inputs.push_back({binding.name, package.fields[binding.resource.index].type});
    for (const auto &output : pass.outputs) {
        std::string name = "output" + std::to_string(descriptor.outputs.size());
        const auto used = [&](std::string_view candidate) {
            return std::ranges::any_of(descriptor.inputs, [&](const compute::Slot &slot) {
                       return slot.name == candidate;
                   }) ||
                   std::ranges::any_of(package.parameters, [&](const Parameter &parameter) {
                       return parameter.name == candidate;
                   }) ||
                   std::ranges::any_of(descriptor.outputs, [&](const compute::Slot &slot) {
                       return slot.name == candidate;
                   });
        };
        while (used(name)) name += '_';
        descriptor.outputs.push_back({std::move(name), package.fields[output.index].type});
    }
    for (const auto &parameter : package.parameters) {
        compute::Type type{compute::Element::Float, 1};
        switch (parameter.initial.type) {
            case ValueType::Float: type = {compute::Element::Float, 1}; break;
            case ValueType::Int:
            case ValueType::Bool: type = {compute::Element::Int, 1}; break;
            case ValueType::Vec2: type = {compute::Element::Float, 2}; break;
            case ValueType::Vec3: type = {compute::Element::Float, 3}; break;
            case ValueType::Vec4: type = {compute::Element::Float, 4}; break;
        }
        descriptor.parameters.push_back({parameter.name, type});
    }
    descriptor.parameters.push_back({"hypr_delta", {compute::Element::Float, 1}});
    descriptor.parameters.push_back({"hypr_elapsed", {compute::Element::Float, 1}});
    descriptor.parameters.push_back({"hypr_progress", {compute::Element::Float, 1}});
    descriptor.parameters.push_back({"hypr_iteration", {compute::Element::Int, 1}});
    descriptor.parameters.push_back({"hypr_iterations", {compute::Element::Int, 1}});
    descriptor.parameters.push_back({"hypr_seed", {compute::Element::Float, 4}});
    return descriptor;
}
} // namespace hyprimate::shader
