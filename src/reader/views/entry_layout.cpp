#include "reader/views/entry_layout.h"

#include <cctype>
#include <initializer_list>
#include <set>

namespace entry_layout
{

namespace
{

bool starts_with(const std::string &text, const char *prefix)
{
    const std::string p = prefix;
    return text.compare(0, p.size(), p) == 0;
}

bool is_one_of(const std::string &text, std::initializer_list<const char *> items)
{
    for (const char *item : items)
    {
        if (text == item)
        {
            return true;
        }
    }
    return false;
}

// The parts of speech as the StarDict articles name them.
bool is_pos_heading(const std::string &text)
{
    return is_one_of(text, {
        "Noun", "Verb", "Adjective", "Adverb", "Proper noun", "Pronoun", "Preposition", "Conjunction",
        "Interjection", "Determiner", "Article", "Numeral", "Particle", "Prefix", "Suffix", "Phrase",
        "Proverb", "Contraction", "Abbreviation", "Initialism", "Acronym", "Symbol", "Letter", "Idiom",
        "Participle", "Prepositional phrase", "Adjective phrase", "Noun phrase", "Verb phrase",
        "Ligature", "Affix", "Infix", "Circumfix", "Interfix", "Root", "Number", "Character",
        "Diacritical mark", "Pinyin", "Classifier", "Kanji", "Hiragana", "Katakana", "Romanization",
    });
}

// Headings of small print that follows the meanings of a part of speech.
bool is_subhead(const std::string &text)
{
    return is_one_of(text, {
        "Synonyms", "Synonym", "Antonyms", "Antonym", "Hypernyms", "Hyponyms", "Holonyms", "Meronyms",
        "Derived terms", "Related terms", "Alternative forms", "Alternative spellings", "Coordinate terms",
        "Descendants", "Anagrams", "Translations", "Usage notes", "Further reading", "Statistics",
        "Quotations", "References", "Notes", "Collocations", "See also", "Pronunciation", "Compounds",
        "Etymology",
    });
}

bool is_etymology_heading(const std::string &text)
{
    if (!starts_with(text, "Etymology "))
    {
        return false;
    }
    const std::string number = text.substr(10);
    if (number.empty())
    {
        return false;
    }
    for (char c : number)
    {
        if (!std::isdigit(static_cast<unsigned char>(c)))
        {
            return false;
        }
    }
    return true;
}

bool is_pronunciation(const std::string &text)
{
    static const char *const starts[] = {
        "IPA", "enPR", "Rhymes", "Homophone", "Hyphenation", "Audio", "Syllabification",
    };
    for (const char *start : starts)
    {
        if (starts_with(text, start))
        {
            return true;
        }
    }
    return text.find("IPA:") != std::string::npos || text.find("enPR:") != std::string::npos;
}

// "(General American)": a label on its own line before pronunciations and forms.
bool is_lone_label(const std::string &text)
{
    if (text.size() < 3 || text.front() != '(' || text.back() != ')')
    {
        return false;
    }
    return text.find('(', 1) == std::string::npos && text.find(')') == text.size() - 1;
}

// Inflection / form lines that are not meanings: "run (third-person singular ...)", "livre m (plural livres)".
bool looks_like_forms(const std::string &text)
{
    static const char *const markers[] = {
        "third-person", "present participle", "past participle", "simple past", "simple present",
        "uncountable", "countable", "comparative", "superlative", "feminine", "masculine",
        "plural", "singular", "past tense", "gerund", "infinitive", "conjugation",
    };
    for (const char *marker : markers)
    {
        if (text.find(marker) != std::string::npos)
        {
            return true;
        }
    }
    return false;
}

// Lines that name a related word under a part of speech: "Synonym: bouquin", "Coordinate term: walk".
bool is_related_line(const std::string &text)
{
    const size_t colon = text.find(':');
    if (colon == std::string::npos || colon == 0 || colon > 24)
    {
        return false;
    }
    for (size_t i = 0; i < colon; ++i)
    {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (!(std::isalpha(c) || c == ' ' || c == '-'))
        {
            return false;
        }
    }
    return std::isupper(static_cast<unsigned char>(text[0])) != 0;
}

std::string trim(const std::string &text)
{
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r'))
    {
        ++begin;
    }
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r'))
    {
        --end;
    }
    return text.substr(begin, end - begin);
}

} // namespace

std::vector<Block> parse(const std::string &raw, bool compact)
{
    std::vector<Block> out;
    bool pos_seen = false;      // inside a part of speech
    bool have_headword = false; // its headword line has been read
    bool in_detail = false;     // under an etymology or a subheading
    size_t sense_count = 0;

    auto add_blank = [&out]() {
        if (!out.empty() && out.back().kind != Kind::Blank)
        {
            out.push_back(Block {Kind::Blank, std::string(), 0, 0});
        }
    };
    auto add = [&out](Kind kind, const std::string &text) {
        out.push_back(Block {kind, text, 0, 0});
    };

    size_t pos = 0;
    while (pos <= raw.size())
    {
        const size_t nl = raw.find('\n', pos);
        const std::string line = trim(raw.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
        pos = nl == std::string::npos ? raw.size() + 1 : nl + 1;

        if (line.empty())
        {
            add_blank();
            continue;
        }

        // Usage examples are marked with \x02 by strip_markup().
        if (line.front() == '\x02')
        {
            const std::string ex = trim(line.substr(1));
            if (!ex.empty())
            {
                add(Kind::Example, ex);
            }
            continue;
        }

        // Headword / form lines are marked with \x03 by strip_markup().
        if (line.front() == '\x03')
        {
            const std::string hw = trim(line.substr(1));
            if (!hw.empty())
            {
                add(Kind::Headword, hw);
                have_headword = true;
                in_detail = false;
            }
            continue;
        }

        // "[English]": a dictionary's name in front of its entry.
        if (line.size() > 2 && line.front() == '[' && line.back() == ']' && line.find(']') == line.size() - 1)
        {
            add_blank();
            add(Kind::Section, line.substr(1, line.size() - 2));
            pos_seen = false;
            have_headword = false;
            in_detail = false;
            continue;
        }

        if (out.empty() && !pos_seen && is_lone_label(line))
        {
            add(Kind::Note, line);
            continue;
        }

        if (is_pos_heading(line))
        {
            add_blank();
            add(Kind::Pos, line);
            pos_seen = true;
            have_headword = false;
            in_detail = false;
            sense_count = 0;
            continue;
        }

        if (is_etymology_heading(line) || is_subhead(line))
        {
            add_blank();
            add(Kind::Subhead, line);
            in_detail = true;
            continue;
        }

        if (is_pronunciation(line) || (pos_seen && !have_headword && is_lone_label(line)))
        {
            add(Kind::Pron, line);
            continue;
        }

        if (in_detail || is_related_line(line))
        {
            add(Kind::Detail, line);
            continue;
        }

        if (!pos_seen)
        {
            // Outside an entry: a single word (the head of a word list entry) or plain text.
            add(line.find(' ') == std::string::npos && line.size() <= 40 ? Kind::Headword : Kind::Plain, line);
            continue;
        }

        // A short line, or a longer inflection line, before any meaning is the headword / forms.
        if (!have_headword && line.back() != '.' && line.find(';') == std::string::npos
            && (line.size() <= 96 || looks_like_forms(line)))
        {
            add(Kind::Headword, line);
            have_headword = true;
            continue;
        }
        if (!have_headword && looks_like_forms(line))
        {
            add(Kind::Headword, line);
            have_headword = true;
            continue;
        }

        ++sense_count;
        Block sense {Kind::Sense, std::to_string(sense_count) + ". " + line, 0, 0};
        sense.number_end = sense.text.size() - line.size();
        sense.dim_end = sense.number_end;
        if (line.front() == '(')
        {
            const size_t close = line.find(')');
            if (close != std::string::npos && close < 40)
            {
                sense.dim_end = sense.number_end + close + 1;
                if (sense.dim_end < sense.text.size() && sense.text[sense.dim_end] == ' ')
                {
                    ++sense.dim_end;
                }
            }
        }
        out.push_back(sense);
    }

    // Drop pronunciation blocks and subhead sections (such as identical etymologies) that
    // repeat verbatim in later parts of speech of the same dictionary entry.
    std::vector<Block> deduped;
    deduped.reserve(out.size());
    std::set<std::string> seen_pron;
    std::set<std::string> seen_subhead;
    for (size_t i = 0; i < out.size();)
    {
        if (out[i].kind == Kind::Section)
        {
            seen_pron.clear();
            seen_subhead.clear();
            deduped.push_back(std::move(out[i]));
            ++i;
            continue;
        }
        if (out[i].kind == Kind::Pron)
        {
            size_t j = i;
            std::string key;
            while (j < out.size() && out[j].kind == Kind::Pron)
            {
                if (!key.empty())
                {
                    key += '\n';
                }
                key += out[j].text;
                ++j;
            }
            if (!compact && seen_pron.insert(key).second)
            {
                for (size_t k = i; k < j; ++k)
                {
                    deduped.push_back(std::move(out[k]));
                }
            }
            i = j;
            continue;
        }
        if (out[i].kind == Kind::Subhead)
        {
            size_t j = i + 1;
            std::string key = out[i].text;
            while (j < out.size() && out[j].kind == Kind::Detail)
            {
                key += '\n';
                key += out[j].text;
                ++j;
            }
            if (!compact && seen_subhead.insert(key).second)
            {
                for (size_t k = i; k < j; ++k)
                {
                    deduped.push_back(std::move(out[k]));
                }
            }
            else if (!deduped.empty() && deduped.back().kind == Kind::Blank)
            {
                deduped.pop_back();
            }
            i = j;
            continue;
        }
        if (compact && (out[i].kind == Kind::Detail || out[i].kind == Kind::Example))
        {
            ++i;
            continue;
        }
        if (out[i].kind == Kind::Blank)
        {
            if (!deduped.empty() && deduped.back().kind != Kind::Blank)
            {
                deduped.push_back(std::move(out[i]));
            }
            ++i;
            continue;
        }
        deduped.push_back(std::move(out[i]));
        ++i;
    }
    while (!deduped.empty() && deduped.back().kind == Kind::Blank)
    {
        deduped.pop_back();
    }
    return deduped;
}

} // namespace entry_layout
