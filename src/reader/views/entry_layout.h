#ifndef ENTRY_LAYOUT_H_
#define ENTRY_LAYOUT_H_

#include <cstddef>
#include <string>
#include <vector>

// Splits the text of a dictionary entry into blocks for the definition screen: the part of speech
// headings, the headword, numbered meanings, and the small print (pronunciations, etymologies,
// synonyms). Text that is not an entry, such as a message or a word list, comes out as plain blocks.
namespace entry_layout
{

enum class Kind
{
    Plain,    // text that is not part of a dictionary entry
    Note,     // "(running)": the word the entry is for, when another word was looked up
    Section,  // "[English]" in front of a dictionary's entry when several are shown
    Pos,      // a part of speech heading such as "Noun"
    Headword, // the word with its forms, such as "livre m (plural livres)"
    Sense,    // a numbered meaning
    Example,  // a usage example under a meaning
    Gloss,    // English definition under a bilingual translation (after an em dash)
    Detail,   // etymology, synonyms and other small print under a part of speech
    Pron,     // pronunciations and regional labels such as "(UK)"
    Subhead,  // a heading such as "Synonyms" or "Etymology 1"
    Blank     // space between blocks
};

struct Block
{
    Kind kind = Kind::Plain;
    std::string text;
    // Sense only: the bytes of the number ("3. ") and of the number with a leading tag such as
    // "(nautical) ". The tag is drawn in the small-print colour and is not searched for words.
    size_t number_end = 0;
    size_t dim_end = 0;
};

std::vector<Block> parse(const std::string &raw, bool compact = false);

} // namespace entry_layout

#endif
