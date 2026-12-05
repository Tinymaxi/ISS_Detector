// The jokes and riddles WITZE tells: German children's jokes of the kind told
// in every schoolyard for generations, and a few about space for a box that
// watches the ISS.
//
// The LCD has two lines of sixteen columns, and no capital umlauts and no ß
// (see app/screen.hpp), so the texts are written with ss, as in Switzerland
// anyway, and with no word that starts with Ä, Ö or Ü. wrap() breaks them
// into lines at the spaces. tests/kids_host checks that every one fits in
// kMaxLines and uses only characters the display can show.
//
// Nothing here touches the hardware, so it also compiles on the Mac.

#pragma once

namespace app {
namespace jokes {

struct Joke {
    const char *question;
    const char *answer;
};

constexpr int kMaxJokes = 100;  // room in the shuffled order JokeMode keeps
constexpr int kMaxLines = 4;    // for a question or an answer: two screens
constexpr int kWidth = 16;      // the LCD's columns
constexpr int kLineBytes = 3 * kWidth + 1;  // sixteen characters of up to three bytes

int         count();
const Joke &get(int index);

// Breaks UTF-8 text into lines of at most `width` columns, at spaces — one
// column for every character, as on the LCD. Returns the number of lines, or
// -1 if a word is wider than a line or it takes more than `max_lines`.
int wrap(const char *utf8, int width, char lines[][kLineBytes], int max_lines);

}  // namespace jokes
}  // namespace app
