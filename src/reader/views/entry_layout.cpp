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

bool starts_with_ci(const std::string &text, const char *prefix)
{
    for (size_t i = 0; prefix[i]; ++i)
    {
        if (i >= text.size())
        {
            return false;
        }
        const unsigned char a = static_cast<unsigned char>(text[i]);
        const unsigned char b = static_cast<unsigned char>(prefix[i]);
        if (std::tolower(a) != std::tolower(b))
        {
            return false;
        }
    }
    return true;
}

// Slash IPA from bilingual packs: "/heɪ/" or "/ˈɹʌn/".
bool is_slash_pron(const std::string &text)
{
    return text.size() >= 3 && text.front() == '/' && text.back() == '/' && text.find(' ', 1) == std::string::npos;
}

bool is_quote_open(const std::string &text, size_t at, size_t &len)
{
    if (at >= text.size())
    {
        return false;
    }
    const unsigned char c = static_cast<unsigned char>(text[at]);
    if (c == '"' || c == '\'')
    {
        len = 1;
        return true;
    }
    // “ ” « » ‚
    if (at + 2 < text.size() && c == 0xE2 && static_cast<unsigned char>(text[at + 1]) == 0x80)
    {
        const unsigned char third = static_cast<unsigned char>(text[at + 2]);
        if (third == 0x9C || third == 0x9D || third == 0x98 || third == 0x99 || third == 0x9A || third == 0x9B)
        {
            len = 3;
            return true;
        }
    }
    if (at + 1 < text.size() && c == 0xC2)
    {
        const unsigned char second = static_cast<unsigned char>(text[at + 1]);
        if (second == 0xAB || second == 0xBB)
        {
            len = 2;
            return true;
        }
    }
    return false;
}

// koreader-dicts: "n. 1. livro — a written work..."
bool peel_pos_abbrev(const std::string &line, std::string &pos_name, std::string &rest)
{
    static const struct { const char *abbr; const char *name; } table[] = {
        {"interj.", "Interjection"},
        {"abbrev.", "Abbreviation"},
        {"particle.", "Particle"},
        {"adj.", "Adjective"},
        {"adv.", "Adverb"},
        {"pron.", "Pronoun"},
        {"prep.", "Preposition"},
        {"conj.", "Conjunction"},
        {"det.", "Determiner"},
        {"art.", "Article"},
        {"num.", "Numeral"},
        {"pref.", "Prefix"},
        {"suff.", "Suffix"},
        {"phr.", "Phrase"},
        {"n.", "Noun"},
        {"v.", "Verb"},
    };
    for (const auto &item : table)
    {
        const size_t n = std::char_traits<char>::length(item.abbr);
        if (!starts_with_ci(line, item.abbr))
        {
            continue;
        }
        if (line.size() > n)
        {
            const unsigned char next = static_cast<unsigned char>(line[n]);
            if (!(next == ' ' || std::isdigit(next)))
            {
                continue;
            }
        }
        pos_name = item.name;
        rest = trim(line.substr(n));
        return true;
    }
    return false;
}

bool peel_sense_number(const std::string &line, size_t &number, std::string &rest)
{
    size_t i = 0;
    while (i < line.size() && std::isdigit(static_cast<unsigned char>(line[i])))
    {
        ++i;
    }
    if (i == 0 || i >= line.size() || line[i] != '.')
    {
        return false;
    }
    if (i + 1 < line.size() && line[i + 1] != ' ')
    {
        return false;
    }
    number = 0;
    for (size_t k = 0; k < i; ++k)
    {
        number = number * 10 + static_cast<size_t>(line[k] - '0');
    }
    if (number == 0)
    {
        return false;
    }
    rest = trim(line.substr(i + 1));
    return !rest.empty();
}

// Split "feno, relva — grass mowed..." into translation + English gloss.
void split_translation_gloss(const std::string &body, std::string &translation, std::string &gloss)
{
    translation = body;
    gloss.clear();
    const char *marks[] = {
        " \xE2\x80\x94 ", // em dash
        " \xE2\x80\x93 ", // en dash
        " — ",
        " – ",
    };
    size_t best = std::string::npos;
    size_t mark_len = 0;
    for (const char *mark : marks)
    {
        const size_t at = body.find(mark);
        if (at != std::string::npos && (best == std::string::npos || at < best))
        {
            best = at;
            mark_len = std::char_traits<char>::length(mark);
        }
    }
    if (best == std::string::npos || best == 0)
    {
        return;
    }
    translation = trim(body.substr(0, best));
    gloss = trim(body.substr(best + mark_len));
}

bool is_example_line(const std::string &text)
{
    if (text.empty())
    {
        return false;
    }
    if (text.front() == '\x02')
    {
        return true;
    }
    size_t open_len = 0;
    if (!is_quote_open(text, 0, open_len))
    {
        return false;
    }
    // Closing quote near the end (ASCII, curly, or guillemet).
    for (size_t back = 1; back <= 3 && back <= text.size(); ++back)
    {
        size_t close_len = 0;
        if (is_quote_open(text, text.size() - back, close_len) && close_len == back)
        {
            return text.size() > open_len + close_len;
        }
    }
    return false;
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
    auto add_sense = [&out, &sense_count, &have_headword](size_t number, const std::string &body) {
        have_headword = true;
        std::string translation;
        std::string gloss;
        split_translation_gloss(body, translation, gloss);
        if (translation.empty())
        {
            translation = body;
            gloss.clear();
        }
        if (number == 0)
        {
            ++sense_count;
            number = sense_count;
        }
        else
        {
            sense_count = number;
        }
        Block sense {Kind::Sense, std::to_string(number) + ". " + translation, 0, 0};
        sense.number_end = sense.text.size() - translation.size();
        sense.dim_end = sense.number_end;
        if (!translation.empty() && translation.front() == '(')
        {
            const size_t close = translation.find(')');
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
        if (!gloss.empty())
        {
            out.push_back(Block {Kind::Gloss, gloss, 0, 0});
        }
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

        // Usage examples are marked with \x02 by strip_markup(), or are quoted lines from bilingual HTML.
        if (line.front() == '\x02' || is_example_line(line))
        {
            const std::string ex = trim(line.front() == '\x02' ? line.substr(1) : line);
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

        if (is_slash_pron(line) || is_pronunciation(line) || (pos_seen && !have_headword && is_lone_label(line)))
        {
            add(Kind::Pron, line);
            continue;
        }

        // Full Wiktionary heading, or bilingual "n. 1. translation — gloss".
        std::string pos_name;
        std::string after_pos;
        if (is_pos_heading(line) || peel_pos_abbrev(line, pos_name, after_pos))
        {
            add_blank();
            add(Kind::Pos, is_pos_heading(line) ? line : pos_name);
            pos_seen = true;
            have_headword = is_pos_heading(line) ? false : true;
            in_detail = false;
            sense_count = 0;
            if (!is_pos_heading(line) && !after_pos.empty())
            {
                size_t number = 0;
                std::string body;
                if (peel_sense_number(after_pos, number, body))
                {
                    add_sense(number, body);
                }
                else
                {
                    add_sense(0, after_pos);
                }
            }
            continue;
        }

        if (is_etymology_heading(line) || is_subhead(line))
        {
            add_blank();
            add(Kind::Subhead, line);
            in_detail = true;
            continue;
        }

        if (in_detail || is_related_line(line))
        {
            add(Kind::Detail, line);
            continue;
        }

        // Numbered bilingual sense under the current part of speech: "2. (label) feno — Grass..."
        if (pos_seen)
        {
            size_t number = 0;
            std::string body;
            if (peel_sense_number(line, number, body))
            {
                add_sense(number, body);
                continue;
            }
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

        add_sense(0, line);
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
        if (compact && (out[i].kind == Kind::Detail || out[i].kind == Kind::Example || out[i].kind == Kind::Gloss))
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
