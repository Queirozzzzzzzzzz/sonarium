#include "vocals/Phonemes.h"

#include "project/FactoryContent.h"

#include <map>

namespace sonarium::Phonemes {

using juce::String;
using juce::StringArray;

static const std::map<String, String>& sounds() { // ARPAbet to the symbols of Kokoro
    static const std::map<String, String> all = [] {
        std::map<String, String> m;
        const auto table = String::fromUTF8("AA ɑ AE æ AH ʌ AO ɔ AW W AY I EH ɛ ER ɜɹ EY A IH ɪ IY i OW O OY Y UH ʊ UW u B b CH ʧ D d DH ð F f G ɡ HH h JH ʤ K k L l M m N n NG ŋ P p R ɹ S s SH ʃ T t TH θ V v W w Y j Z z ZH ʒ");
        const auto words = StringArray::fromTokens(table, " ", {});
        for (int i = 0; i + 1 < words.size(); i += 2)
            m[words[i]] = words[i + 1];
        return m;
    }();
    return all;
}

bool isVowel(const String& p) { return p.getLastCharacter() >= '0' && p.getLastCharacter() <= '2'; }

int countVowels(const StringArray& list) {
    int count = 0;
    for (const auto& p : list)
        count += isVowel(p) ? 1 : 0;
    return count;
}

String plain(const String& word) {
    return word.replace(String::fromUTF8("’"), "'").toLowerCase().retainCharacters("abcdefghijklmnopqrstuvwxyz'").trimCharactersAtStart("'");
}

/** One line per word, sorted by bytes, so that it can be searched as it is. */
static const std::string& dictionary() {
    static const auto text = [] {
        juce::MemoryOutputStream unpacked;
        const auto packed = FactoryContent::asset("pronunciations.z");
        juce::MemoryInputStream source(packed, false);
        juce::GZIPDecompressorInputStream reader(source);
        unpacked << reader;
        return std::string((const char*) unpacked.getData(), unpacked.getDataSize());
    }();
    return text;
}

static StringArray find(const String& word) {
    const auto& text = dictionary();
    const auto wanted = word.toStdString();
    size_t low = 0, high = text.size();
    while (low < high) {
        auto start = (low + high) / 2;
        while (start > low && text[start - 1] != '\n')
            --start;
        const auto end = text.find('\n', start), space = text.find(' ', start);
        const int order = text.compare(start, space - start, wanted);
        if (order == 0)
            return StringArray::fromTokens(String::fromUTF8(text.data() + space + 1, (int) (end - space - 1)), " ", {});
        if (order < 0)
            low = end + 1;
        else
            high = start;
    }
    return {};
}

StringArray lookUp(const String& written) {
    const auto word = plain(written);
    if (word.isEmpty())
        return {};
    if (auto found = find(word); ! found.isEmpty())
        return found;
    // Forms that lyrics use and dictionaries leave out
    if (word.endsWithChar('\'')) {
        if (word.endsWith("in'"))
            if (auto found = lookUp(word.dropLastCharacters(1) + "g"); ! found.isEmpty()) { // runnin'
                found.set(found.size() - 1, "N");
                return found;
            }
        return lookUp(word.trimCharactersAtEnd("'")); // kings'
    }
    if (word.endsWith("'s"))
        if (auto found = lookUp(word.dropLastCharacters(2)); ! found.isEmpty()) {
            const auto last = found[found.size() - 1];
            if (StringArray { "S", "Z", "SH", "ZH", "CH", "JH" }.contains(last))
                found.add("IH0");
            found.add(StringArray { "P", "T", "K", "F", "TH" }.contains(last) ? "S" : "Z");
            return found;
        }
    return {};
}

StringArray parse(const String& text) {
    auto list = StringArray::fromTokens(text.toUpperCase(), " \t-", {});
    list.removeEmptyStrings();
    for (const auto& p : list) {
        const auto name = isVowel(p) ? p.dropLastCharacters(1) : p;
        const bool shouldBeVowel = String("AEIOU").containsChar(name[0]); // no consonant of ARPAbet begins with one
        if (! sounds().contains(name) || shouldBeVowel != isVowel(p))
            return {};
    }
    return countVowels(list) > 0 ? list : StringArray();
}

std::vector<StringArray> syllables(const StringArray& list) {
    static const StringArray clusters = StringArray::fromTokens("B L|B R|D R|F L|F R|G L|G R|K L|K R|K W|P L|P R|S L|S M|S N|S W|T R|T W|TH R", "|", {});
    std::vector<StringArray> result(1);
    int previous = -1;
    for (int i = 0; i < list.size(); ++i) {
        if (! isVowel(list[i]))
            continue;
        if (previous >= 0) {
            int cut = i;
            while (cut - 1 > previous && (cut == i ? list[cut - 1] != "NG" : clusters.contains(list.joinIntoString(" ", cut - 1, i - cut + 1))))
                --cut;
            result.emplace_back();
            for (int k = previous + 1; k < cut; ++k)
                result[result.size() - 2].add(list[k]);
            for (int k = cut; k < i; ++k)
                result.back().add(list[k]);
        } else {
            for (int k = 0; k < i; ++k)
                result.back().add(list[k]);
        }
        result.back().add(list[i]);
        previous = i;
    }
    for (int k = previous + 1; k < list.size(); ++k)
        result.back().add(list[k]);
    return result;
}

StringArray splitSpelling(const String& word, int parts) {
    const auto vowel = [&](int i) { return String("aeiouyAEIOUY").containsChar(word[i]); };
    std::vector<int> cuts;
    for (int i = 1; i < word.length() && (int) cuts.size() < parts - 1; ++i)
        if (vowel(i) && ! vowel(i - 1)) { // a new group of vowels, with the consonant before it
            bool earlier = false;
            for (int k = cuts.empty() ? 0 : cuts.back(); k < i - 1; ++k)
                earlier = earlier || vowel(k);
            if (earlier)
                cuts.push_back(i - 1);
        }
    for (int length = word.length(); (int) cuts.size() < parts - 1;) { // "fire" sung on two notes
        const int last = cuts.empty() ? 0 : cuts.back();
        cuts.push_back(std::min(length, last + std::max(1, (length - last) / (parts - (int) cuts.size()))));
    }
    StringArray result;
    int from = 0;
    for (const int cut : cuts) {
        result.add(word.substring(from, cut));
        from = cut;
    }
    result.add(word.substring(from));
    return result;
}

String toIpa(const StringArray& list, bool weak) {
    String result;
    for (const auto& p : list) {
        const auto stress = isVowel(p) ? p.getLastCharacter() : juce::juce_wchar(0);
        const auto name = stress != 0 ? p.dropLastCharacters(1) : p;
        if (! weak && (stress == '1' || stress == '2'))
            result << String::fromUTF8(stress == '1' ? "ˈ" : "ˌ");
        if (stress == '0' && (name == "AH" || name == "ER"))
            result << String::fromUTF8(name == "AH" ? "ə" : "əɹ");
        else if (const auto found = sounds().find(name); found != sounds().end())
            result << found->second;
    }
    return result;
}

bool isWeak(const String& word) {
    static const StringArray words { "the", "a", "an", "and", "of", "to", "in", "on", "by", "my", "that", "when", "for", "at", "as", "or", "but" };
    return words.contains(plain(word));
}

} // namespace sonarium::Phonemes
