#include "vocals/Catalogue.h"

#include "project/FactoryContent.h"

#include <juce_cryptography/juce_cryptography.h>

namespace sonarium {

static const juce::var& source() {
    static const auto parsed = juce::JSON::parse(FactoryContent::textAsset("catalogue.json"));
    return parsed;
}

juce::int64 Catalogue::Pack::bytes() const {
    juce::int64 total = 0;
    for (const auto& f : files)
        total += f.bytes;
    return total;
}

const std::vector<Catalogue::Pack>& Catalogue::packs() {
    static const auto all = [] {
        std::vector<Pack> list;
        for (const auto* kind : { "runtimes", "models" })
            if (const auto* items = source()[kind].getArray())
                for (const auto& v : *items) {
                    Pack p { v["id"].toString(), v["name"].toString(), v["licence"].toString(), v["backend"].toString(), v["folder"].toString(), v["engine"].toString(), v["precision"].toString(),
                             (juce::int64) v["memory"] * 1000000, (juce::int64) v["videoMemory"] * 1000000, {} };
                    if (const auto* files = v["files"].getArray())
                        for (const auto& f : *files)
                            p.files.push_back({ f["name"].toString(), f["sha256"].toString(), f["url"].toString(), (juce::int64) f["bytes"] });
                    list.push_back(std::move(p));
                }
        return list;
    }();
    return all;
}

const Catalogue::Pack* Catalogue::find(const juce::String& id) {
    for (const auto& p : packs())
        if (p.id == id)
            return &p;
    return nullptr;
}

juce::String Catalogue::version() { return source()["runtimeVersion"].toString(); }
juce::File Catalogue::folder() {
    const auto chosen = juce::SystemStats::getEnvironmentVariable("SONARIUM_VOCALS", {}); // the models are large: they may be on another drive
    return juce::File::isAbsolutePath(chosen) ? juce::File(chosen) : appDataFolder().getChildFile("vocals");
}
juce::File Catalogue::model(const Pack& p) { return folder().getChildFile("models").getChildFile(p.files.front().name); }

static juce::File runtimeFolder(const Catalogue::Pack& p) { return Catalogue::folder().getChildFile("runtime").getChildFile(p.folder); }

bool Catalogue::isInstalled(const Pack& p) {
    if (! p.isRuntime())
        return model(p).getSize() == p.files.front().bytes; // the checksum was compared when it was installed
    const auto folder = runtimeFolder(p);
    return folder.getChildFile("installed.txt").loadFileAsString().trim() == p.files.back().sha256 && folder.getChildFile("libs/audiocpp.dll").existsAsFile();
}

juce::File Catalogue::runtime(const juce::String& backend) {
    for (const auto& p : packs())
        if (p.backend == backend && isInstalled(p))
            return runtimeFolder(p).getChildFile("libs");
    if (backend == "cpu") // the Vulkan package holds the same processor code; that of the CUDA package does not run everywhere
        return runtime("vulkan");
    return {};
}

juce::Result Catalogue::import(const juce::File& file, juce::String& message) {
    for (const auto& p : packs())
        for (size_t i = 0; i < p.files.size(); ++i) {
            const auto& f = p.files[i];
            if (file.getSize() != f.bytes || juce::SHA256(file).toHexString() != f.sha256)
                continue;
            if (! p.isRuntime()) {
                const auto target = model(p);
                const juce::TemporaryFile partial(target);
                if (target.getParentDirectory().createDirectory().failed() || ! file.copyFileTo(partial.getFile()) || ! partial.overwriteTargetFileWithTemporary())
                    return juce::Result::fail("Could not copy to " + target.getParentDirectory().getFullPathName());
                message = p.name + " is installed";
                return juce::Result::ok();
            }
            const auto folder = runtimeFolder(p), libs = folder.getChildFile("libs");
            juce::ZipFile zip(file);
            if (libs.createDirectory().failed())
                return juce::Result::fail("Could not write to " + folder.getFullPathName());
            for (int k = 0; k < zip.getNumEntries(); ++k) { // everything beside the program library, whatever folders the packages have
                const auto name = zip.getEntry(k)->filename.replaceCharacter('\\', '/').fromLastOccurrenceOf("/", false, false);
                if (! name.endsWithIgnoreCase(".dll"))
                    continue;
                const std::unique_ptr<juce::InputStream> stream(zip.createStreamForEntry(k));
                const auto target = libs.getChildFile(name);
                target.deleteFile();
                juce::FileOutputStream out(target);
                if (stream == nullptr || ! out.openedOk() || out.writeFromInputStream(*stream, -1) != zip.getEntry(k)->uncompressedSize)
                    return juce::Result::fail("Could not unpack " + name);
            }
            folder.getChildFile("part" + juce::String((int) i)).replaceWithText(f.sha256);
            for (size_t k = 0; k < p.files.size(); ++k)
                if (folder.getChildFile("part" + juce::String((int) k)).loadFileAsString().trim() != p.files[k].sha256) {
                    message = p.name + " also needs " + p.files[k].name;
                    return juce::Result::ok();
                }
            if (! folder.getChildFile("installed.txt").replaceWithText(p.files.back().sha256))
                return juce::Result::fail("Could not write to " + folder.getFullPathName());
            message = p.name + " is installed";
            return juce::Result::ok();
        }
    return juce::Result::fail(file.getFileName() + " is not one of the files that Sonarium knows, or it is damaged");
}

} // namespace sonarium
