#include "lang/lang.h"

#include "lang/german.h"

static const LangTable ENGLISH = {};

const Language LANGS[LANG_COUNT] = {
    {L"en", L"English", &ENGLISH},
    {L"de", L"Deutsch", &GERMAN},
};

static const LangTable* g_lang = &ENGLISH;

std::wstring T(const std::wstring& s) {
    auto f = g_lang->find(s);
    return f == g_lang->end() ? s : f->second;
}

std::wstring T(const std::wstring& s, std::initializer_list<std::wstring> args) {
    std::wstring r = T(s);
    int i = 0;
    for (auto& a : args) {
        std::wstring k = L"{" + std::to_wstring(i++) + L"}";
        size_t p = r.find(k);
        if (p != std::wstring::npos)
            r.replace(p, k.size(), a);
    }
    return r;
}

void SelectLanguage(const std::wstring& code) {
    g_lang = &ENGLISH;
    for (auto& l : LANGS)
        if (code.compare(0, 2, l.code) == 0)
            g_lang = l.table;
}
