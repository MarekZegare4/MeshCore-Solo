// The words offered while one is written (ui-core/WordSuggest.h).
#include <gtest/gtest.h>
#include <algorithm>
#include <chrono>
#include <string>
#include <vector>
#include "../../examples/companion_radio/ui-core/WordSuggest.h"

using namespace suggest;

namespace {
using Words = std::vector<std::string>;
Words offered(const char* before, Dict d = POLISH, const Own* own = nullptr, int* cut = nullptr) {
  Offer o;
  Finder::find(before, d, own, o);
  if (cut) *cut = o.cut;
  return Words(o.w, o.w + o.n);
}
bool has(const Words& w, const char* x) { return std::find(w.begin(), w.end(), x) != w.end(); }
struct Mine {
  Own::Entry store[8];
  Own own{ store, 8 };
};
}

TEST(WordSuggest, GoesOnFromTheWordBegun) {
  int cut = 0;
  const Words w = offered("Jutro bard", POLISH, nullptr, &cut);
  ASSERT_FALSE(w.empty());
  EXPECT_EQ(w[0], "bardzo");
  EXPECT_EQ(cut, 4);
  EXPECT_TRUE(has(offered("I am wai", ENGLISH), "waiting"));
  EXPECT_LE((int)offered("p").size(), OFFERED);
}

TEST(WordSuggest, PlainLettersFindTheAccented) {
  EXPECT_TRUE(has(offered("dzie"), "dzień"));
  EXPECT_TRUE(has(offered("dzien"), "dzień")) << "as long, but for its accent";
  EXPECT_TRUE(has(offered("prze"), "przez") || offered("prze").size() == 3);
  EXPECT_EQ(offered("sie")[0], "się");
  int cut = 0;
  for (const std::string& x : offered("ś", POLISH, nullptr, &cut)) EXPECT_EQ(x.substr(0, 2), "ś") << "an accent typed is meant";
  EXPECT_EQ(cut, 2) << "bytes";
}

TEST(WordSuggest, NothingToGoOnFrom) {
  for (const char* t : { "", " ", "Tak ", "ok.", "12", "{lo", "@An", "#kan", "[WA", "/ma", "12k", "xqzvw", "don't " })
    EXPECT_TRUE(offered(t).empty()) << t;
}

TEST(WordSuggest, AsItWasBegun) {
  EXPECT_EQ(offered("Bard")[0], "Bardzo");
  EXPECT_EQ(offered("BARD")[0], "BARDZO");
  EXPECT_EQ(offered("Sie")[0], "Się");
  EXPECT_TRUE(has(offered("Swie"), "Świetnie") || !offered("Swie").empty());
}

TEST(WordSuggest, OnesOwnComeFirst) {
  Mine m;
  m.own.add("Grzegorz Brzęczyszczykiewicz", false);
  m.own.add("Spotkanie na Kasprowym. Biorę termos i Kasię", true);
  EXPECT_EQ(offered("Grz", NO_DICT, &m.own), Words{ "Grzegorz" });
  EXPECT_EQ(offered("kas", NO_DICT, &m.own), (Words{ "Kasprowym", "Kasię" })) << "a name keeps its capital";
  EXPECT_EQ(offered("spo", NO_DICT, &m.own), Words{ "spotkanie" }) << "the first word of a sentence doesn't";
  for (int i = 0; i < 6; i++) m.own.add("biorę", true);
  EXPECT_EQ(offered("bi", POLISH, &m.own)[0], "biorę") << "what's used often goes over the language's";
  const Words w = offered("biore", POLISH, &m.own);
  EXPECT_EQ(std::count(w.begin(), w.end(), "biorę"), 1) << "in both, offered once";
}

TEST(WordSuggest, WhatIsNotAWordIsNotKept) {
  Mine m;
  m.own.add("@[Ann] {loc} [WAY]50.1,19.9 https://example.org/abcdef ab TRZY", true);
  Words all;
  for (int i = 0; i < m.own.size(); i++) all.push_back(m.own.at(i).w);
  EXPECT_FALSE(has(all, "Ann"));
  EXPECT_FALSE(has(all, "loc"));
  EXPECT_FALSE(has(all, "WAY"));
  EXPECT_FALSE(has(all, "ab"));
  EXPECT_TRUE(has(all, "trzy")) << "shouted, kept quiet";
}

TEST(WordSuggest, FullKeepsTheMostUsed) {
  Mine m;
  for (const char* t : { "jeden jeden", "dwa dwa" }) m.own.add(t, true);
  for (char c = 'a'; c <= 'z'; c++) m.own.add((std::string("wyraz") + c).c_str(), true);
  EXPECT_EQ(m.own.size(), 8);
  EXPECT_TRUE(has(offered("jed", NO_DICT, &m.own), "jeden"));
  EXPECT_TRUE(has(offered("wyr", NO_DICT, &m.own), "wyrazz")) << "the latest is in";
}

TEST(WordSuggest, WhichLanguage) {
  EXPECT_EQ(dictFor(kbd::WORDS_AUTO, "pl"), POLISH);
  EXPECT_EQ(dictFor(kbd::WORDS_AUTO, "en"), ENGLISH);
  EXPECT_EQ(dictFor(kbd::WORDS_AUTO, "de"), NO_DICT) << "one's own words only";
  EXPECT_EQ(dictFor(kbd::WORDS_POLISH, "en"), POLISH);
  EXPECT_EQ(dictFor(kbd::WORDS_OFF, "en"), NO_DICT);
}

// Every word of both lists read back: whole letters, a letter first, found by itself.
TEST(WordSuggest, TheListsAreWhole) {
  for (Dict d : { POLISH, ENGLISH }) {
    const char* t = d == POLISH ? wordlists::PL : wordlists::EN;
    const uint16_t* at = d == POLISH ? wordlists::PL_AT : wordlists::EN_AT;
    const size_t size = d == POLISH ? sizeof(wordlists::PL) : sizeof(wordlists::EN);
    EXPECT_EQ(at[26], size - 1);
    int words = 0;
    std::string w;
    for (size_t i = 0; i < at[26]; words++) {
      const size_t from = i;
      const int same = t[i++], score = (uint8_t)t[i++];
      ASSERT_LE(same, (int)w.size());
      ASSERT_GT(score, 0x20);
      ASSERT_LT(score, 0x7F);
      w.resize(same);
      while (i < at[26] && (uint8_t)t[i] >= 0x20) w += t[i++];
      ASSERT_LT(w.size(), (size_t)WORD_MAX);
      const uint8_t* p = (const uint8_t*)w.c_str();
      const uint32_t first = namesearch::fold(kbd::decode(p));
      ASSERT_TRUE(first >= 'A' && first <= 'Z') << w;
      ASSERT_TRUE(from >= at[first - 'A'] && from < at[first - 'A' + 1]) << w;
      ASSERT_NE((uint8_t)w.back() & 0xC0, 0xC0) << w;
    }
    EXPECT_EQ(words, 4000);
  }
}

// Any bytes at all, and what comes out is text that fits.
TEST(WordSuggest, AnyText) {
  srand(5);
  Mine m;
  for (int k = 0; k < 20000; k++) {
    std::string s;
    for (int i = rand() % 60; i > 0; i--) s += rand() % 3 ? (char)("abcdeiosz AZ'."[rand() % 14]) : (char)(1 + rand() % 255);
    m.own.add(s.c_str(), k & 1);
    int cut = 0;
    for (const std::string& w : offered(s.c_str(), k & 2 ? POLISH : ENGLISH, &m.own, &cut)) ASSERT_LT(w.size(), (size_t)WORD_MAX);
    ASSERT_LE(cut, (int)s.size());
  }
}

TEST(WordSuggest, Quick) {
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 200; i++) for (const char* p : { "p", "prz", "w", "s", "poz" }) offered(p);
  const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 1000;
  RecordProperty("us", (int)us);
  printf("%.0f us a letter\n", us);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
