#include "project/Presets.h"

#include "commands/Schema.h"
#include "project/FactoryContent.h"

namespace sonarium::Presets {

static juce::File folderFor(const juce::String& type) { return appDataFolder().getChildFile("Presets").getChildFile(type); }

std::vector<Preset> list(const juce::String& type) {
    std::vector<Preset> result;
    static const auto factory = juce::JSON::parse(FactoryContent::textAsset("presets.json"));
    if (const auto* entries = factory[juce::Identifier(type)].getArray())
        for (const auto& e : *entries)
            result.push_back({ e["name"].toString(), e["params"], {} });
    auto files = folderFor(type).findChildFiles(juce::File::findFiles, false, "*.json");
    files.sort();
    for (const auto& f : files)
        if (const auto params = juce::JSON::parse(f)["params"]; params.isObject())
            result.push_back({ f.getFileNameWithoutExtension(), params, f });
    return result;
}

static juce::var defaultsOf(const DeviceType& type) {
    auto* object = new juce::DynamicObject();
    for (const auto& p : type.params)
        object->setProperty(p.id, p.defaultValue);
    return object;
}

juce::var argsFor(const Device& device, const Preset& preset) {
    const auto* type = findDeviceType(device.type);
    jassert(type != nullptr);
    const auto params = defaultsOf(*type);
    if (const auto* given = preset.params.getDynamicObject())
        for (const auto& p : given->getProperties())
            if (type->indexOf(p.name.toString()) >= 0) // files may come from another version
                params.getDynamicObject()->setProperty(p.name, p.value);
    return makeArgs({ { "device", device.id }, { "params", params } });
}

juce::Result save(const Device& device, const juce::String& name) {
    const auto* type = findDeviceType(device.type);
    const auto fileName = juce::File::createLegalFileName(name.trim());
    if (type == nullptr || fileName.isEmpty())
        return juce::Result::fail("The preset needs a name");
    const auto params = defaultsOf(*type);
    for (size_t i = 0; i < type->params.size(); ++i)
        params.getDynamicObject()->setProperty(type->params[i].id, device.params[i]);
    const auto folder = folderFor(device.type);
    if (const auto created = folder.createDirectory(); created.failed())
        return created;
    if (! folder.getChildFile(fileName + ".json").replaceWithText(juce::JSON::toString(makeArgs({ { "device", device.type }, { "params", params } }))))
        return juce::Result::fail("The preset could not be written");
    return juce::Result::ok();
}

} // namespace sonarium::Presets
