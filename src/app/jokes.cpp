#include "app/jokes.hpp"

#include <cstddef>
#include <cstring>

namespace app {
namespace jokes {
namespace {

// New ones can go anywhere: the order is shuffled every time round.
constexpr Joke kJokes[] = {
    {"Was ist grün und klopft an die Tür?", "Ein Klopfsalat!"},
    {"Was ist orange und wandert über die Berge?", "Eine Wanderine!"},
    {"Was sagt der grosse Stift zum kleinen Stift?", "Wachs mal, Stift!"},
    {"Was liegt am Strand und redet undeutlich?", "Eine Nuschel!"},
    {"Was ist braun und schwimmt im Meer?", "Ein U-Brot!"},
    {"Was ist ein Keks unter einem Baum?", "Ein schattiges Plätzchen!"},
    {"Wie nennt man ein Schaf ohne Beine?", "Eine Wolke!"},
    {"Was ist grün und rennt durch den Wald?", "Ein Rudel Gurken!"},
    {"Was sagt der Igel zum Kaktus?", "Bist du es, Mama?"},
    {"Was machen zwei wütende Schafe?", "Sie kriegen sich in die Wolle!"},
    {"Was ist weiss und fliegt über die Wiese?", "Eine Biene im Nachthemd!"},
    {"Was fliegt herum und macht: mmus, mmus?", "Eine Biene im Rückwärtsgang!"},
    {"Warum summen Bienen?", "Weil sie den Text vergessen haben!"},
    {"Was sitzt auf dem Baum und ruft: Aha?", "Ein Uhu mit Sprachfehler!"},
    {"Wie kommt ein Elefant auf einen Baum?", "Er setzt sich auf einen Samen und wartet!"},
    {"Warum haben Giraffen so lange Hälse?", "Weil ihre Füsse so stinken!"},
    {"Was ist grün und sitzt in der Ecke?", "Eine Gurke, die etwas angestellt hat!"},
    {"Was sagt die Null zur Acht?", "Schicker Gürtel!"},
    {"Wer kann höher springen als ein Haus?", "Jeder! Häuser können nicht springen."},
    {"Welches Tier ist am stärksten?", "Die Schnecke. Sie trägt ihr Haus!"},
    {"Warum legen Hühner Eier?", "Wenn sie sie werfen, gehen sie kaputt!"},
    {"Was ist rot und schlecht für die Zähne?", "Ein Ziegelstein!"},
    {"Was ist weiss und stört beim Essen?", "Eine Lawine!"},
    {"Wie nennt man einen Bumerang, der nicht zurückkommt?", "Einen Stock!"},
    {"Was ist ein Cowboy ohne Pferd?", "Ein Sattelschlepper!"},
    {"Welche Hand ist besser zum Umrühren?", "Keine. Nimm lieber einen Löffel!"},
    {"Wohin gehen Kühe am Sonntag?", "Ins Muhseum!"},
    {"Wie heisst ein Dinosaurier, der schnarcht?", "Ein Schnarchosaurus!"},
    {"Wie nennt man einen Schneemann im Sommer?", "Eine Pfütze!"},
    {"Was ist braun, klebrig und läuft durch die Wüste?", "Ein Karamell!"},
    {"Was ist rot und sitzt auf dem Klo?", "Eine Klomate!"},
    {"Was macht ein Pirat am Computer?", "Er drückt die Enter-Taste!"},
    {"Welcher Bus ist über das Meer gefahren?", "Kolumbus!"},

    // Up there.
    {"Wo wohnen die Kühe im Weltall?", "In der Milchstrasse!"},
    {"Wann hat der Mond keinen Hunger?", "Wenn er voll ist!"},
    {"Warum ist der Mond manchmal so dünn?", "Weil er gerade abnimmt!"},
    {"Was sagt der Mond zur Sonne?", "So gross und darfst nachts nicht raus!"},
    {"Was essen Astronauten am liebsten?", "Sternchennudeln!"},
    {"Woraus trinken Ausserirdische?", "Aus fliegenden Untertassen!"},
    {"Welcher Stern scheint am Tag?", "Die Sonne! Sie ist auch ein Stern."},

    // Riddles.
    {"Was hat einen Hals, aber keinen Kopf?", "Eine Flasche!"},
    {"Was hat Zähne, kann aber nicht beissen?", "Ein Kamm!"},
    {"Was wird nass, wenn es trocknet?", "Ein Handtuch!"},
    {"Was läuft und läuft und kommt nie an?", "Eine Uhr!"},
    {"Was hat Augen, kann aber nicht sehen?", "Ein Würfel!"},
    {"Welcher Monat hat 28 Tage?", "Alle!"},
    {"Was ist schwerer: ein Kilo Federn oder ein Kilo Steine?", "Beide gleich: ein Kilo!"},
    {"Wo ist das Meer am tiefsten?", "Ganz unten!"},
};

constexpr int kCount = sizeof(kJokes) / sizeof(kJokes[0]);
static_assert(kCount <= kMaxJokes, "more jokes than JokeMode has room to shuffle");

// One column for every character: every byte but the ones that carry on a
// character begun before them.
int columns(const char *p, const char *end) {
    int n = 0;
    for (; p < end; p++) {
        if ((static_cast<unsigned char>(*p) & 0xC0) != 0x80) n++;
    }
    return n;
}

}  // namespace

int count() { return kCount; }

const Joke &get(int index) { return kJokes[((index % kCount) + kCount) % kCount]; }

int wrap(const char *text, int width, char lines[][kLineBytes], int max_lines) {
    int    n = 0;     // lines begun
    int    col = 0;   // columns used on the last of them
    size_t used = 0;  // ...and bytes
    const char *p = text;
    while (*p) {
        while (*p == ' ') p++;
        if (*p == '\0') break;
        const char *end = p;
        while (*end != '\0' && *end != ' ') end++;
        const int    wc = columns(p, end);
        const size_t wb = static_cast<size_t>(end - p);
        if (wc > width) return -1;

        if (n == 0 || col + 1 + wc > width) {
            if (n == max_lines) return -1;
            n++;
            col = 0;
            used = 0;
        } else {
            if (used + 1 >= kLineBytes) return -1;
            lines[n - 1][used++] = ' ';
            col++;
        }
        if (used + wb >= kLineBytes) return -1;
        memcpy(&lines[n - 1][used], p, wb);
        used += wb;
        col += wc;
        lines[n - 1][used] = '\0';
        p = end;
    }
    return n;
}

}  // namespace jokes
}  // namespace app
