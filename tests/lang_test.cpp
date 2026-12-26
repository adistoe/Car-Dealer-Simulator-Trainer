#include <set>
#include <string>

#include "check.h"
#include "lang/lang.h"

static std::multiset<std::wstring> Placeholders(const std::wstring& s) {
    std::multiset<std::wstring> r;
    for (size_t i = 0; i + 2 < s.size(); i++)
        if (s[i] == L'{' && s[i + 2] == L'}')
            r.insert(s.substr(i, 3));
    return r;
}

TEST(lang, placeholders_match) {
    for (auto& l : LANGS)
        for (auto& t : *l.table)
            if (Placeholders(t.first) != Placeholders(t.second))
                test::Fail(__FILE__, __LINE__,
                           test::Show(t.first) + " has other placeholders in " + test::Show(l.code));
}

TEST(lang, no_empty_translations) {
    for (auto& l : LANGS)
        for (auto& t : *l.table)
            if (!t.first.empty() && t.second.empty())
                test::Fail(__FILE__, __LINE__, test::Show(t.first) + " is empty in " + test::Show(l.code));
}

TEST(lang, selection) {
    SelectLanguage(L"de-CH");
    EQUAL(T(L"Vehicle"), L"Fahrzeug");
    EQUAL(T(L"not translated"), L"not translated");
    SelectLanguage(L"fr");
    EQUAL(T(L"Vehicle"), L"Vehicle");
    SelectLanguage(L"");
    EQUAL(T(L"Vehicle"), L"Vehicle");
}

TEST(lang, arguments) {
    SelectLanguage(L"en");
    EQUAL(T(L"{1} of {0}", {L"5", L"2"}), L"2 of 5");
    EQUAL(T(L"{0} left", {L"{1}", L"x"}), L"x left");
}
