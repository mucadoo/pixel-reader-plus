#include "./dictionary.h"

#include "./stardict.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

int compare_key(const std::string &word, const char *start, size_t length)
{
    size_t n = std::min(word.size(), length);
    int cmp = std::memcmp(word.data(), start, n);
    if (cmp != 0)
    {
        return cmp;
    }
    if (word.size() == length)
    {
        return 0;
    }
    return word.size() < length ? -1 : 1;
}

// Lowercase as the lookup does it: ASCII, the accented capitals of the Latin-1 block, and the OE ligature.
std::string fold_key(const std::string &word)
{
    std::string lower = word;
    for (char &c : lower)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    for (size_t i = 0; i + 1 < lower.size(); ++i)
    {
        const unsigned char lead = static_cast<unsigned char>(lower[i]);
        const unsigned char next = static_cast<unsigned char>(lower[i + 1]);
        if (lead == 0xC3 && next >= 0x80 && next <= 0x9E && next != 0x97)
        {
            lower[i + 1] = static_cast<char>(next + 0x20);
            ++i;
        }
        else if (lead == 0xC5 && next == 0x92)
        {
            lower[i + 1] = static_cast<char>(0x93);
            ++i;
        }
        else if (lead == 0xD0 && next >= 0x80 && next <= 0xAF)
        {
            // Cyrillic capitals (U+0400 to U+042F) to lowercase.
            if (next <= 0x8F)
            {
                lower[i] = static_cast<char>(0xD1);
                lower[i + 1] = static_cast<char>(next + 0x10);
            }
            else if (next <= 0x9F)
            {
                lower[i + 1] = static_cast<char>(next + 0x20);
            }
            else
            {
                lower[i] = static_cast<char>(0xD1);
                lower[i + 1] = static_cast<char>(next - 0x20);
            }
            ++i;
        }
        else if (lead >= 0xC2)
        {
            ++i;
        }
    }
    return lower;
}

const char *DICTIONARY_FOLDERS[] = {"resources/dictionary", "/mnt/SDCARD/App/PixelReader/resources/dictionary"};

// The .ifo file of a StarDict dictionary of this name: a folder of that name holding one, or name.ifo itself.
std::filesystem::path find_ifo(const std::string &name)
{
    for (const char *folder : DICTIONARY_FOLDERS)
    {
        std::error_code ec;
        const std::filesystem::path base = std::filesystem::path(folder) / name;
        if (std::filesystem::is_directory(base, ec))
        {
            for (const auto &item : std::filesystem::directory_iterator(base, ec))
            {
                std::error_code ec_file;
                if (item.is_regular_file(ec_file) && item.path().extension() == ".ifo")
                {
                    return item.path();
                }
            }
        }
        std::filesystem::path single = base;
        single += ".ifo";
        if (std::filesystem::is_regular_file(single, ec))
        {
            return single;
        }
    }
    return std::filesystem::path();
}

} // namespace

Dictionary::Dictionary(std::string name) : name(std::move(name))
{
}

std::string dictionary_name_for_language(const std::string &language)
{
    std::string code;
    for (char c : language)
    {
        if (c == '-' || c == '_')
        {
            break;
        }
        code.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    if (code == "pt" || code == "por")
    {
        return "portuguese";
    }
    if (code == "fr" || code == "fra" || code == "fre")
    {
        return "french";
    }
    if (code == "es" || code == "spa")
    {
        return "spanish";
    }
    if (code == "it" || code == "ita")
    {
        return "italian";
    }
    if (code == "de" || code == "deu" || code == "ger")
    {
        return "german";
    }
    if (code == "ru" || code == "rus")
    {
        return "russian";
    }
    return "english";
}

std::vector<std::string> all_dictionary_names()
{
    std::set<std::string> names;
    for (const char *folder : DICTIONARY_FOLDERS)
    {
        std::error_code ec;
        for (const auto &item : std::filesystem::directory_iterator(folder, ec))
        {
            std::error_code ec_file;
            if (item.is_directory(ec_file))
            {
                const std::string entry_name = item.path().filename().string();
                if (!find_ifo(entry_name).empty())
                {
                    names.insert(entry_name);
                }
            }
            else if (item.is_regular_file(ec_file) && item.path().extension() == ".ifo")
            {
                const std::string entry_name = item.path().stem().string();
                if (!find_ifo(entry_name).empty())
                {
                    names.insert(entry_name);
                }
            }
        }
    }
    return std::vector<std::string>(names.begin(), names.end());
}

namespace
{

std::string preferences_file;
std::vector<std::string> preferred_order;
std::set<std::string> hidden_names;

} // namespace

void load_dictionary_preferences(const std::string &file)
{
    preferences_file = file;
    preferred_order.clear();
    hidden_names.clear();
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (line.empty())
        {
            continue;
        }
        if (line[0] == '-')
        {
            line.erase(0, 1);
            hidden_names.insert(line);
        }
        preferred_order.push_back(line);
    }
}

std::vector<std::string> dictionary_names_in_order()
{
    const std::vector<std::string> found = all_dictionary_names();
    std::vector<std::string> ordered;
    for (const std::string &name : preferred_order)
    {
        if (std::find(found.begin(), found.end(), name) != found.end()
            && std::find(ordered.begin(), ordered.end(), name) == ordered.end())
        {
            ordered.push_back(name);
        }
    }
    for (const std::string &name : found)
    {
        if (std::find(ordered.begin(), ordered.end(), name) == ordered.end())
        {
            ordered.push_back(name);
        }
    }
    return ordered;
}

bool dictionary_hidden(const std::string &name)
{
    return hidden_names.count(name) > 0;
}

std::vector<std::string> dictionary_names()
{
    std::vector<std::string> shown;
    for (const std::string &name : dictionary_names_in_order())
    {
        if (!dictionary_hidden(name))
        {
            shown.push_back(name);
        }
    }
    // Never an empty list: hiding every dictionary shows them all again.
    return shown.empty() ? dictionary_names_in_order() : shown;
}

void set_dictionary_preferences(const std::vector<std::string> &order, const std::set<std::string> &hidden)
{
    preferred_order = order;
    hidden_names = hidden;
    if (preferences_file.empty())
    {
        return;
    }
    std::ofstream out(preferences_file, std::ios::trunc);
    for (const std::string &name : order)
    {
        out << (hidden.count(name) ? "-" : "") << name << '\n';
    }
}

void Dictionary::ensure_loaded(const std::function<void(int)> &progress)
{
    if (loaded)
    {
        return;
    }
    loaded = true;
    load_stardict(progress);
}

bool Dictionary::load_stardict(const std::function<void(int)> &progress)
{
    const std::filesystem::path ifo = find_ifo(name);
    stardict::Info info;
    if (ifo.empty() || !stardict::read_info(ifo, info))
    {
        return false;
    }
    auto report = [&progress](int pct) {
        if (progress)
        {
            progress(pct);
        }
    };
    auto index_progress = [&progress](int pct) {
        if (progress)
        {
            progress(pct / 4); // 0..25%
        }
    };

    // The folded spellings of the index and of the .syn file, one after another in one text.
    std::string spellings;
    std::vector<stardict::Entry> words;
    if (!stardict::read_index(info, fold_key, words, spellings, index_progress))
    {
        return false;
    }
    report(25);
    // The .syn file adds inflected forms and synonyms. Each shows the articles of the word it stands for.
    std::vector<stardict::Entry> synonyms;
    stardict::read_synonyms(info, words, fold_key, synonyms, spellings);
    report(45);

    const auto spelling = [&spellings](const stardict::Entry &entry) {
        return std::string_view(spellings.data() + entry.key_offset, entry.key_length);
    };
    const auto by_spelling = [&spelling](const stardict::Entry &a, const stardict::Entry &b) { return spelling(a) < spelling(b); };
    std::stable_sort(words.begin(), words.end(), by_spelling);
    report(58);
    std::sort(synonyms.begin(), synonyms.end(), by_spelling);
    report(70);

    // One line per spelling. Its places are the articles of the index words with that spelling, then the
    // articles of its synonyms, so a form such as "ran" also shows the word it is a form of. The places are
    // separated by ';' and a few are kept.
    constexpr size_t MAX_PLACES = 8;
    constexpr size_t MAX_SYNONYM_PLACES = 4;
    using Place = std::pair<uint64_t, uint32_t>;
    const auto add_place = [](std::vector<Place> &places, const stardict::Entry &entry) {
        for (const Place &place : places)
        {
            if (place.first == entry.offset && place.second == entry.size)
            {
                return;
            }
        }
        places.emplace_back(entry.offset, entry.size);
    };
    const auto append_uint = [](std::string &out, uint64_t v) {
        char buf[24];
        char *p = buf + sizeof(buf);
        do
        {
            *--p = static_cast<char>('0' + (v % 10));
            v /= 10;
        } while (v != 0);
        out.append(p, static_cast<size_t>(buf + sizeof(buf) - p));
    };

    // Reserved up front so that building the text does not copy it as it grows.
    size_t reserve_bytes = 0;
    for (const stardict::Entry &entry : words)
    {
        reserve_bytes += entry.key_length + 24;
    }
    for (const stardict::Entry &entry : synonyms)
    {
        reserve_bytes += entry.key_length + 24;
    }
    data.clear();
    data.reserve(reserve_bytes);
    lines.clear();
    lines.reserve(words.size() + synonyms.size());
    size_t h = 0;
    size_t s = 0;
    while (h < words.size() && words[h].key_length == 0)
    {
        ++h;
    }
    const size_t total_entries = words.size() + synonyms.size();
    int last_pct = 70;
    std::vector<Place> places;
    places.reserve(MAX_PLACES);
    std::vector<const stardict::Entry *> same_word;
    same_word.reserve(16);
    while (h < words.size() || s < synonyms.size())
    {
        const bool word_first = h < words.size() && (s >= synonyms.size() || spelling(words[h]) <= spelling(synonyms[s]));
        const std::string_view key = word_first ? spelling(words[h]) : spelling(synonyms[s]);

        places.clear();
        size_t h_end = h;
        while (h_end < words.size() && spelling(words[h_end]) == key)
        {
            ++h_end;
        }
        // A word spelled in lowercase in the index comes before the capitalized ones (RAN, Ran).
        same_word.clear();
        for (size_t i = h; i < h_end; ++i)
        {
            same_word.push_back(&words[i]);
        }
        if (same_word.size() > 1)
        {
            std::stable_sort(same_word.begin(), same_word.end(), [](const stardict::Entry *a, const stardict::Entry *b) { return a->lower && !b->lower; });
        }
        for (const stardict::Entry *entry : same_word)
        {
            if (places.size() >= MAX_PLACES)
            {
                break;
            }
            add_place(places, *entry);
        }
        h = h_end;

        size_t s_end = s;
        while (s_end < synonyms.size() && spelling(synonyms[s_end]) == key)
        {
            ++s_end;
        }
        size_t synonym_places = 0;
        for (size_t i = s; i < s_end && places.size() < MAX_PLACES && synonym_places < MAX_SYNONYM_PLACES; ++i)
        {
            const size_t before = places.size();
            add_place(places, synonyms[i]);
            synonym_places += places.size() - before;
        }
        s = s_end;

        lines.push_back(static_cast<uint32_t>(data.size()));
        data.append(key.data(), key.size());
        data += '\t';
        data += '\x01';
        for (size_t i = 0; i < places.size(); ++i)
        {
            if (i > 0)
            {
                data += ';';
            }
            append_uint(data, places[i].first);
            data += ',';
            append_uint(data, places[i].second);
        }
        data += '\n';

        if (progress && total_entries > 0)
        {
            const int pct = 70 + static_cast<int>(((h + s) * 30) / total_entries);
            if (pct > last_pct)
            {
                last_pct = pct;
                progress(pct);
            }
        }
    }
    report(100);
    std::vector<stardict::Entry>().swap(words);
    std::vector<stardict::Entry>().swap(synonyms);
    std::string().swap(spellings);

    articles = std::make_shared<stardict::Articles>(info);
    ok = !lines.empty();
    return ok;
}

// The text for a stored line: a plain gloss as it is, or the articles of a StarDict line, one after another.
std::optional<std::string> Dictionary::resolve(std::string gloss) const
{
    if (gloss.empty() || gloss[0] != '\x01' || !articles)
    {
        return gloss;
    }
    std::string text;
    size_t at = 1;
    while (at <= gloss.size())
    {
        size_t end = gloss.find(';', at);
        if (end == std::string::npos)
        {
            end = gloss.size();
        }
        const std::string place = gloss.substr(at, end - at);
        at = end + 1;
        const size_t comma = place.find(',');
        if (comma == std::string::npos)
        {
            continue;
        }
        const std::string article = articles->text(std::strtoull(place.c_str(), nullptr, 10), static_cast<uint32_t>(std::strtoul(place.c_str() + comma + 1, nullptr, 10)));
        if (article.empty())
        {
            continue;
        }
        if (!text.empty())
        {
            text += "\n\n";
        }
        text += article;
    }
    if (text.empty())
    {
        return std::nullopt;
    }
    return text;
}

void Dictionary::load(const std::function<void(int)> &progress)
{
    ensure_loaded(progress);
}
std::optional<std::string> Dictionary::find_exact(const std::string &key) const
{
    if (!ok || key.empty())
    {
        return std::nullopt;
    }

    size_t lo = 0;
    size_t hi = lines.size();
    while (lo < hi)
    {
        size_t mid = lo + (hi - lo) / 2;
        size_t start = lines[mid];
        size_t tab = data.find('\t', start);
        size_t eol = data.find('\n', start);
        if (tab == std::string::npos || (eol != std::string::npos && tab > eol))
        {
            return std::nullopt;
        }
        int cmp = compare_key(key, data.data() + start, tab - start);
        if (cmp == 0)
        {
            size_t gloss_end = eol == std::string::npos ? data.size() : eol;
            if (gloss_end > 0 && data[gloss_end - 1] == '\r')
            {
                --gloss_end;
            }
            return resolve(data.substr(tab + 1, gloss_end - (tab + 1)));
        }
        if (cmp < 0)
        {
            hi = mid;
        }
        else
        {
            lo = mid + 1;
        }
    }
    return std::nullopt;
}

std::optional<std::string> Dictionary::lookup(const std::string &key)
{
    ensure_loaded();
    if (auto found = find_exact(key))
    {
        return found;
    }
    if (key.size() > 2 && key.compare(key.size() - 2, 2, "'s") == 0)
    {
        if (auto found = find_exact(key.substr(0, key.size() - 2)))
        {
            return found;
        }
    }
    if (key.size() > 3 && key.back() == 's')
    {
        if (auto found = find_exact(key.substr(0, key.size() - 1)))
        {
            return found;
        }
    }
    // l'homme, qu'il: try the part after the apostrophe.
    const size_t apostrophe = key.rfind('\'');
    if (apostrophe != std::string::npos && apostrophe + 1 < key.size())
    {
        if (auto found = find_exact(key.substr(apostrophe + 1)))
        {
            return found;
        }
    }
    return std::nullopt;
}

namespace
{

// Whether the words differ by at most one letter added, dropped, changed, or two letters swapped.
bool within_one_edit(const std::string &a, const std::string &b)
{
    const size_t la = a.size();
    const size_t lb = b.size();
    if (la > lb + 1 || lb > la + 1)
    {
        return false;
    }
    size_t i = 0;
    while (i < la && i < lb && a[i] == b[i])
    {
        ++i;
    }
    if (i == la && i == lb)
    {
        return true;
    }
    if (la == lb)
    {
        if (a.compare(i + 1, std::string::npos, b, i + 1, std::string::npos) == 0)
        {
            return true; // one letter changed
        }
        return i + 1 < la && a[i] == b[i + 1] && a[i + 1] == b[i] && a.compare(i + 2, std::string::npos, b, i + 2, std::string::npos) == 0;
    }
    const std::string &longer = la > lb ? a : b;
    const std::string &shorter = la > lb ? b : a;
    return longer.compare(i + 1, std::string::npos, shorter, i, std::string::npos) == 0;
}

} // namespace

std::vector<std::string> Dictionary::suggest(const std::string &key, size_t max_count)
{
    ensure_loaded();
    std::vector<std::string> found;
    if (!ok || key.size() < 2)
    {
        return found;
    }
    const auto add = [&](const std::string &word) {
        if (found.size() < max_count && word != key && std::find(found.begin(), found.end(), word) == found.end())
        {
            found.push_back(word);
        }
    };
    const auto key_at = [this](size_t index) {
        const size_t start = lines[index];
        size_t tab = data.find('\t', start);
        const size_t eol = data.find('\n', start);
        if (tab == std::string::npos || (eol != std::string::npos && tab > eol))
        {
            tab = eol == std::string::npos ? data.size() : eol;
        }
        return std::string(data, start, tab - start);
    };

    // 1. The key without an ending: running -> run, studies -> study, loved -> love.
    static const char *endings[] = {"ing", "ed", "es", "s", "ly", "er", "est", "ment", "ness", "ful", "al", "ion"};
    for (const char *ending : endings)
    {
        const std::string suffix = ending;
        if (key.size() > suffix.size() + 2 && key.compare(key.size() - suffix.size(), suffix.size(), suffix) == 0)
        {
            const std::string stem = key.substr(0, key.size() - suffix.size());
            for (const std::string &candidate : {stem, stem + "e", stem + "y", stem.substr(0, stem.size() - 1), stem.substr(0, stem.size() - 1) + "y"})
            {
                if (candidate.size() > 2 && find_exact(candidate))
                {
                    add(candidate);
                }
            }
        }
    }

    // 2. Words that start with the key, then with the key cut short by one or two letters.
    for (size_t cut = 0; cut <= 2 && key.size() > cut + 3 && found.size() < max_count; ++cut)
    {
        const std::string prefix = key.substr(0, key.size() - cut);
        size_t lo = 0;
        size_t hi = lines.size();
        while (lo < hi)
        {
            const size_t mid = lo + (hi - lo) / 2;
            if (key_at(mid) < prefix)
            {
                lo = mid + 1;
            }
            else
            {
                hi = mid;
            }
        }
        for (size_t i = lo; i < lines.size() && found.size() < max_count; ++i)
        {
            const std::string word = key_at(i);
            if (word.compare(0, prefix.size(), prefix) != 0)
            {
                break;
            }
            if (word.size() <= key.size() + 4)
            {
                add(word);
            }
        }
    }

    // 3. One slip of the finger away. Only the first letters are trusted to be right in a
    // misspelling, so only words with the same first letter are looked at.
    if (found.size() < max_count && key.size() >= 4)
    {
        size_t lo = 0;
        size_t hi = lines.size();
        const std::string first(1, key[0]);
        while (lo < hi)
        {
            const size_t mid = lo + (hi - lo) / 2;
            if (key_at(mid) < first)
            {
                lo = mid + 1;
            }
            else
            {
                hi = mid;
            }
        }
        for (size_t i = lo; i < lines.size() && found.size() < max_count; ++i)
        {
            const std::string word = key_at(i);
            if (word.empty() || word[0] != key[0])
            {
                break;
            }
            if (within_one_edit(key, word))
            {
                add(word);
            }
        }
    }
    return found;
}
std::vector<std::string> Dictionary::words_with_prefix(const std::string &prefix, size_t max_count)
{
    ensure_loaded();
    std::vector<std::string> found;
    if (!ok)
    {
        return found;
    }
    const auto key_at = [this](size_t index) {
        const size_t start = lines[index];
        size_t tab = data.find('\t', start);
        const size_t eol = data.find('\n', start);
        if (tab == std::string::npos || (eol != std::string::npos && tab > eol))
        {
            tab = eol == std::string::npos ? data.size() : eol;
        }
        return std::string(data, start, tab - start);
    };
    size_t lo = 0;
    size_t hi = lines.size();
    while (lo < hi)
    {
        const size_t mid = lo + (hi - lo) / 2;
        if (key_at(mid) < prefix)
        {
            lo = mid + 1;
        }
        else
        {
            hi = mid;
        }
    }
    for (size_t i = lo; i < lines.size() && found.size() < max_count; ++i)
    {
        const std::string word = key_at(i);
        if (word.compare(0, prefix.size(), prefix) != 0)
        {
            break;
        }
        if (word.empty() || (!found.empty() && found.back() == word))
        {
            continue;
        }
        found.push_back(word);
    }
    return found;
}

bool Dictionary::available()
{
    ensure_loaded();
    return ok;
}
