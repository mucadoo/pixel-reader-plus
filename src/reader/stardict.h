#ifndef STARDICT_H_
#define STARDICT_H_

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

// Reading dictionaries in the StarDict format: a .ifo file that describes it, a .idx file of words with
// where each article is, and a .dict (or dictzip .dict.dz) file with the articles.
namespace stardict
{

struct Info
{
    std::filesystem::path idx;
    std::filesystem::path dict; // .dict or .dict.dz
    std::filesystem::path syn;  // .syn, which may be missing
    bool compressed = false;
    std::string types;          // sametypesequence, empty when each article names its parts
    int offset_bits = 32;
    std::string name;           // bookname
};

// Reads a .ifo file. False when it is not a StarDict description or the other files are missing.
bool read_info(const std::filesystem::path &ifo, Info &out);

// A word of the index or of the .syn file. Its folded spelling is kept in a text shared by all the entries,
// at key_offset with key_length bytes, which keeps the entries small.
struct Entry
{
    uint32_t key_offset = 0;
    uint32_t key_length = 0;
    bool lower = false; // the word was lowercase already, before folding
    uint64_t offset = 0;
    uint32_t size = 0;
};

// The words of the index, in the order of the file, with their folded spellings appended to keys. An entry
// with an empty spelling is kept so that the positions still match the .syn file. progress gets 0 to 100.
bool read_index(const Info &info, const std::function<std::string(const std::string &)> &fold,
                std::vector<Entry> &out, std::string &keys, const std::function<void(int)> &progress = {});

// The .syn file: inflected forms and synonyms, each with the place of a word of the index. The entries
// take the place of that word, and their spellings are appended to keys. False when there is no .syn file.
bool read_synonyms(const Info &info, const std::vector<Entry> &headwords,
                   const std::function<std::string(const std::string &)> &fold, std::vector<Entry> &out,
                   std::string &keys);

// Gives the text of articles, reading from the file as needed.
class Articles
{
    Info info;
    std::ifstream file;
    // dictzip
    uint32_t chunk_length = 0;
    std::vector<uint64_t> chunk_start; // in the file
    std::vector<uint32_t> chunk_size;  // compressed
    bool ready = false;

    bool open_compressed();
    bool read_raw(uint64_t offset, uint32_t size, std::string &out);

public:
    explicit Articles(Info info);
    // The article at the place the index gives, as plain text. Empty when it cannot be read.
    std::string text(uint64_t offset, uint32_t size);
};

// An article's bytes as readable text, following the types: plain text stays, markup is stripped.
std::string article_to_text(const std::string &raw, const std::string &types);

} // namespace stardict

#endif