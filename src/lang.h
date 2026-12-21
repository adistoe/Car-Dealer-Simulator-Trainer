// User interface languages. The code uses the English texts; T() looks up the
// translation. To add a language, add a table like GERMAN and an entry in LANGS.
#pragma once
#include <map>
#include <string>

typedef std::map<std::wstring, std::wstring> LangTable;

static const LangTable GERMAN = {
    // window
    {L"Car Dealer Simulator \u2013 Vehicle Trainer", L"Car Dealer Simulator \u2013 Fahrzeug-Trainer"},
    {L"Vehicle", L"Fahrzeug"}, {L"Year", L"Baujahr"}, {L"Distance", L"Entfernung"}, {L"Condition", L"Zustand"}, {L"Paint", L"Lack"},
    {L"Body", L"Karosserie"}, {L"Technical", L"Technik"}, {L"Parts", L"Teile"}, {L"Plates", L"Kennz."}, {L"km", L"km"}, {L"Value", L"Wert"},
    {L"Game rating", L"Spielwertung"}, {L"Status", L"Status"},
    {L"What should be done?", L"Was soll gemacht werden?"}, {L"Wash and polish", L"Waschen und polieren"}, {L"Bodywork and rust", L"Karosserie und Rost"},
    {L"Repair (parts, fluids, tires)", L"Reparieren (Teile, Fl\u00FCssigkeiten, Reifen)"}, {L"Replace license plates", L"Kennzeichen wechseln"},
    {L"Set mileage to 0", L"Kilometerstand auf 0 setzen"},
    {L"Keep existing parts", L"Vorhandene Teile behalten"}, {L"Stock parts", L"Serienteile"}, {L"Sport parts", L"Sport-Teile"}, {L"Race parts", L"Race-Teile"},
    {L"Parts only: ticked", L"Nur Teile: markierte"}, {L"Parts only: all", L"Nur Teile: alle"},
    {L"Also applies to the 100 % buttons. Replaced parts are not returned to storage.", L"Gilt auch f\u00FCr die 100-%-Kn\u00F6pfe. Ersetzte Teile kommen nicht ins Lager."},
    {L"Ticked to 100 %", L"Markierte auf 100 %"}, {L"All to 100 %", L"Alle auf 100 %"}, {L"Current/last vehicle to 100 %", L"Aktuelles/letztes Fahrzeug auf 100 %"},
    {L"Cancel", L"Abbrechen"}, {L"Refresh", L"Aktualisieren"}, {L"Diagnostics", L"Diagnose"}, {L"Reload", L"Neu laden"},
    {L"Unlimited odometer rollback (needle stays at zero)", L"Tacho unbegrenzt zur\u00FCckdrehen (Zeiger bleibt auf null)"},
    {L"Language:", L"Sprache:"}, {L"As in game", L"Wie im Spiel"},
    // values
    {L"stock", L"Serie"}, {L"mixed", L"gemischt"}, {L"new", L"neu"}, {L"old", L"alt"},
    // vehicle status
    {L"ready", L"bereit"}, {L"locked: status not readable", L"gesperrt: Status nicht lesbar"}, {L"FOR SALE - locked", L"ZUM VERKAUF \u2013 gesperrt"},
    {L"not owned by you", L"geh\u00F6rt dir nicht"}, {L"customer vehicle - locked", L"Kundenfahrzeug \u2013 gesperrt"},
    {L"in use (lift, workshop ...)", L"in Benutzung (Hebeb\u00FChne, Werkstatt \u2026)"}, {L"not on the map", L"nicht auf der Karte"},
    {L"currently moved automatically", L"wird gerade automatisch bewegt"},
    {L"garage \u2013 ready", L"Garage \u2013 bereit"}, {L"service vehicle \u2013 only when ticked", L"Dienstfahrzeug \u2013 nur wenn markiert"},
    {L"garage \u2013 wash follows after driving out", L"Garage \u2013 W\u00E4sche folgt beim Herausfahren"},
    // results
    {L"done", L"fertig"}, {L"nothing to do", L"nichts zu tun"}, {L"partly done: ", L"teilweise: "}, {L"failed: ", L"fehlgeschlagen: "},
    {L"value", L"Wert"}, {L"parts not possible for this model", L"Teile bei diesem Modell nicht m\u00F6glich"},
    {L"wash follows after driving out", L"W\u00E4sche folgt beim Herausfahren"},
    // messages
    {L"Reading vehicles \u2026", L"Lese Fahrzeuge \u2026"}, {L"Reloading mod \u2026", L"Lade Mod neu \u2026"},
    {L"The game is not responding right now (loading?). Try again in a moment.", L"Das Spiel antwortet gerade nicht (l\u00E4dt es?). Versuch es gleich noch einmal."},
    {L"No save loaded. Load your save first.", L"Kein Spielstand geladen. Lade zuerst deinen Spielstand."},
    {L"{0} own vehicles, {1} of them editable ({2} in the garage).", L"{0} eigene Fahrzeuge, davon {1} bearbeitbar ({2} in der Garage)."},
    {L" Sport and race parts are not available without the tuning DLC.", L" Sport- und Race-Teile sind ohne Tuning-DLC nicht verf\u00FCgbar."},
    {L"First choose stock, sport or race under \u201CParts\u201D.", L"W\u00E4hle zuerst unter \u201ETeile\u201C Serie, Sport oder Race."},
    {L"Sport and race parts belong to the tuning DLC, which is not active here.", L"Sport- und Race-Teile geh\u00F6ren zum Tuning-DLC, das hier nicht aktiv ist."},
    {L"No editable vehicle found.", L"Kein bearbeitbares Fahrzeug gefunden."}, {L"Tick at least one vehicle on the left.", L"Hake links mindestens ein Fahrzeug an."},
    {L"No vehicle known yet. Get into the vehicle once while the trainer is running.", L"Noch kein Fahrzeug bekannt. Steig einmal ein, w\u00E4hrend der Trainer l\u00E4uft."},
    {L"The last vehicle no longer exists in this save.", L"Das letzte Fahrzeug gibt es in diesem Spielstand nicht mehr."},
    {L"This vehicle is not touched: ", L"Dieses Fahrzeug wird nicht angefasst: "},
    {L"Current vehicle: ", L"Aktuelles Fahrzeug: "}, {L"Last vehicle: ", L"Letztes Fahrzeug: "}, {L"Current/last vehicle: unknown", L"Aktuelles/letztes Fahrzeug: unbekannt"},
    {L"All vehicles", L"Alle Fahrzeuge"},
    {L"Edit {0} vehicles?\n\nVehicles that are for sale are not touched. Tow truck and tow transporter are left out.",
     L"{0} Fahrzeuge bearbeiten?\n\nFahrzeuge, die zum Verkauf stehen, werden nicht angefasst. Tow Truck und Tow Transporter bleiben aussen vor."},
    {L"\nInstalled parts are replaced and not returned to storage.", L"\nEingebaute Teile werden ersetzt und kommen nicht ins Lager."},
    {L"\nThe mileage is set to 0.", L"\nDer Kilometerstand wird auf 0 gesetzt."},
    {L"Working on {0} ({1} of {2}) \u2026", L"Bearbeite {0} ({1} von {2}) \u2026"},
    {L"Finished", L"Fertig"}, {L"Cancelled", L"Abgebrochen"}, {L"Cancelled, the game is not responding", L"Abgebrochen, das Spiel antwortet nicht"},
    {L"{0}: {1} edited, {2} unchanged or locked, {3} with errors. Value change: {4}. The game updates the paint after a few seconds.",
     L"{0}: {1} bearbeitet, {2} unver\u00E4ndert oder gesperrt, {3} mit Fehlern. Wert\u00E4nderung: {4}. Den Lack aktualisiert das Spiel nach einigen Sekunden."},
    {L"Washed after leaving the garage: ", L"Nach dem Herausfahren gewaschen: "},
    {L"Odometer: rollback without wear is active.", L"Tacho: Zur\u00FCckdrehen ohne Verschleiss ist aktiv."},
    {L"Diagnostics saved: CDTrainer-Diagnostics.txt (in the trainer folder)", L"Diagnose gespeichert: CDTrainer-Diagnostics.txt (im Trainer-Ordner)"},
    {L"The diagnostics file cannot be written.", L"Die Diagnose-Datei l\u00E4sst sich nicht schreiben."},
};
static const LangTable ENGLISH = {};

static const struct { const wchar_t *code, *name; const LangTable* table; } LANGS[] = {
    {L"en", L"English", &ENGLISH},
    {L"de", L"Deutsch", &GERMAN},
};
static const int LANG_COUNT = sizeof(LANGS) / sizeof(LANGS[0]);
static const LangTable* g_lang = &ENGLISH;

static std::wstring T(const std::wstring& s) { auto f = g_lang->find(s); return f == g_lang->end() ? s : f->second; }
static std::wstring T(const std::wstring& s, std::initializer_list<std::wstring> args) {
    std::wstring r = T(s); int i = 0;
    for (auto& a : args) {
        std::wstring k = L"{" + std::to_wstring(i++) + L"}"; size_t p = r.find(k);
        if (p != std::wstring::npos) r.replace(p, k.size(), a);
    }
    return r;
}
// Selects the table for a language code such as "de" or "de-CH"; unknown languages use English.
static void SelectLanguage(const std::wstring& code) {
    g_lang = &ENGLISH;
    for (auto& l : LANGS) if (code.compare(0, 2, l.code) == 0) g_lang = l.table;
}
