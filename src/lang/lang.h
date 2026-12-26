// User interface languages. The code uses the English texts; T() looks up the
// translation. To add a language, add a table like GERMAN and an entry in LANGS.
#pragma once
#include <initializer_list>
#include <map>
#include <string>

typedef std::map<std::wstring, std::wstring> LangTable;

struct Language {
    const wchar_t *code, *name;
    const LangTable* table;
};

inline constexpr int LANG_COUNT = 2;
extern const Language LANGS[LANG_COUNT];

std::wstring T(const std::wstring& s);
std::wstring T(const std::wstring& s, std::initializer_list<std::wstring> args);

// Selects the table for a language code such as "de" or "de-CH"; unknown languages use English.
void SelectLanguage(const std::wstring& code);
