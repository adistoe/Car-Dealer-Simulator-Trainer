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
    {L"Game rating", L"Spielwertung"}, {L"Photos", L"Fotos"}, {L"Status", L"Status"},
    {L"What should be done?", L"Was soll gemacht werden?"}, {L"Wash and polish", L"Waschen und polieren"}, {L"Bodywork and rust", L"Karosserie und Rost"},
    {L"Repair (parts, exhaust, fluids, tires)", L"Reparieren (Teile, Auspuff, Fl\u00FCssigkeiten, Reifen)"},
    {L"Extras (switch the same option off in other mods)", L"Extras (dieselbe Option in anderen Mods ausschalten)"}, {L"Endless fuel (vehicle you are driving)", L"Unbegrenzter Kraftstoff (beim Fahren)"},
    {L"Stronger washing, waxing and polishing", L"St\u00E4rker waschen, wachsen, polieren"}, {L"Full speed at once (on foot)", L"Sofort volles Tempo (zu Fuss)"},
    {L"Reputation:", L"Ruf:"}, {L"Walking speed:", L"Gehtempo:"}, {L"Jump height:", L"Sprungh\u00F6he:"}, {L"Balance: ", L"Kontostand: "}, {L"Set balance", L"Kontostand setzen"},
    {L"Enter an amount between 0 and 999'999'999.", L"Gib einen Betrag zwischen 0 und 999'999'999 ein."}, {L"Change the balance from {0} to {1}?", L"Kontostand von {0} auf {1} \u00E4ndern?"},
    {L"The balance is now {0}.", L"Der Kontostand ist jetzt {0}."}, {L"The balance cannot be read", L"Der Kontostand ist nicht lesbar"}, {L"The game did not change the balance", L"Das Spiel hat den Kontostand nicht ge\u00E4ndert"}, {L"Replace license plates", L"Kennzeichen wechseln"},
    {L"Set mileage to 0", L"Kilometerstand auf 0 setzen"},
    {L"Keep existing parts", L"Vorhandene Teile behalten"}, {L"Stock parts", L"Serienteile"}, {L"Sport parts", L"Sport-Teile"}, {L"Race parts", L"Race-Teile"},
    {L"Parts:", L"Teile:"}, {L"Fill the tank", L"Volltanken"}, {L"Fuel", L"Tank"},
    {L"Repair ticked", L"Markierte reparieren"}, {L"Repair all", L"Alle reparieren"}, {L"Repair current/last vehicle", L"Aktuelles/letztes reparieren"},
    {L"Teleport", L"Teleportieren"}, {L"Take photos", L"Fotografieren"}, {L"Choose at least one thing to do.", L"W\u00E4hle mindestens eine Aufgabe aus."},
    {L"\nPhotos take about 10 seconds per vehicle and replace the old ones.", L"\nDie Fotos dauern etwa 10 Sekunden pro Fahrzeug und ersetzen die bisherigen."},
    {L"The game updates the paint after a few seconds.", L"Den Lack aktualisiert das Spiel nach einigen Sekunden."}, {L"Photographing {0} ({1} of {2}) \u2026", L"Fotografiere {0} ({1} von {2}) \u2026"}, {L"too far away", L"zu weit weg"}, {L"Reset all", L"Alles zur\u00FCcksetzen"},
    {L"Switch off all options, so that the game runs as without the mod?\n\nVehicles that were already repaired, painted or moved, the balance and changed contracts stay as they are.", L"Alle Optionen ausschalten, damit das Spiel wie ohne Mod l\u00E4uft?\n\nBereits reparierte, lackierte oder versetzte Fahrzeuge, der Kontostand und ge\u00E4nderte Auftr\u00E4ge bleiben, wie sie sind."},
    {L"All options are off. The game runs as without the mod.", L"Alle Optionen sind aus. Das Spiel l\u00E4uft wie ohne Mod."}, {L"All options are off. The game is not responding right now and takes this over later.", L"Alle Optionen sind aus. Das Spiel antwortet gerade nicht und \u00FCbernimmt das sp\u00E4ter."},
    {L"Transporter place behind the office", L"Transporterplatz B\u00FCro"}, {L"Transporter place at the wholesaler", L"Transporterplatz Wholesaler"},
    {L"far away, is loaded first", L"weit weg, wird zuerst geladen"}, {L"free", L"frei"}, {L"occupied", L"besetzt"}, {L"Loading the destination \u2026", L"Zielgebiet wird geladen \u2026"},
    {L"Computer and tablet both have all apps", L"PC und Tablet haben beide alle Apps"}, {L"Buying", L"Kauf"}, {L"Selling", L"Verkauf"}, {L"Also applies online. The customer agrees within the chosen range.", L"Gilt auch online. Der Kunde stimmt innerhalb des gew\u00E4hlten Spielraums zu."},
    // search and sales, 0.19.0
    {L"Search \u2026", L"Suchen \u2026"}, {L"{0} of {1} found", L"{0} von {1} gefunden"}, {L", {0} of them hidden", L", {0} davon ausgeblendet"}, {L"FOR SALE: {0} $", L"ZUM VERKAUF: {0} $"},
    {L"Put up for sale", L"Zum Verkauf anbieten"}, {L"Price:", L"Preis:"}, {L"Put {0} vehicles up for sale?", L"{0} Fahrzeuge zum Verkauf anbieten?"},
    {L"For the vehicles chosen under \u00ABApply to\u00BB, like the ad on the office computer. The price is the highest one within the color range.", L"Gilt f\u00FCr die Auswahl unter \u00ABAnwenden auf\u00BB, wie das Inserat am PC. Angesetzt wird der h\u00F6chste Preis im gew\u00E4hlten Farbbereich."},
    {L"Blue range (great interest)", L"Blauer Bereich (sehr grosses Interesse)"}, {L"Green range (good interest)", L"Gr\u00FCner Bereich (gutes Interesse)"}, {L"Yellow range (moderate interest)", L"Gelber Bereich (m\u00E4ssiges Interesse)"}, {L"Red range (little interest)", L"Roter Bereich (kaum Interesse)"},
    {L"Non-negotiable", L"Nicht verhandelbar"}, {L"Allow leasing (from level 12)", L"Leasing erlauben (ab Stufe 12)"}, {L"Available for online sale (from level 10)", L"Online-Verkauf erlauben (ab Stufe 10)"}, {L"Offer warranty (not for new vehicles)", L"Garantie anbieten (nicht bei Neuwagen)"},
    {L"Move to the front parking if needed", L"Bei Bedarf auf den vorderen Parkplatz stellen"}, {L"Take photos if there are none", L"Fehlende Fotos aufnehmen"},
    {L"{0}: {1} vehicles put up for sale, {2} not.", L"{0}: {1} Fahrzeuge zum Verkauf angeboten, {2} nicht."}, {L"not for sale: ", L"nicht angeboten: "}, {L"Photographing {0} \u2026", L"Fotografiere {0} \u2026"},
    {L"The game does not accept the parking position", L"Das Spiel erkennt das Fahrzeug nicht als richtig geparkt"}, {L"The tow vehicles cannot be sold here", L"Abschleppwagen und Transporter lassen sich hier nicht verkaufen"},
    {L"The sales data is not readable", L"Die Verkaufsdaten sind nicht lesbar"}, {L"The game does not allow selling this vehicle", L"Das Spiel erlaubt den Verkauf dieses Fahrzeugs nicht"}, {L"This vehicle is needed for a quest", L"Dieses Fahrzeug wird f\u00FCr einen Auftrag gebraucht"},
    {L"It is not on a sales space (front parking or showroom)", L"Es steht nicht auf einem Verkaufsplatz (vorderer Parkplatz oder Showroom)"}, {L"It has no photos", L"Es hat keine Fotos"}, {L"This price range cannot be reached", L"Dieser Preisbereich ist nicht erreichbar"},
    {L"The game reports no value for this vehicle", L"Das Spiel meldet keinen Wert f\u00FCr dieses Fahrzeug"}, {L"The game did not create the ad", L"Das Spiel hat das Inserat nicht erstellt"}, {L"This place was not found", L"Dieser Platz wurde nicht gefunden"},
    {L"Another vehicle is in the way", L"Ein anderes Fahrzeug steht im Weg"}, {L"The game did not load this area in time", L"Das Spiel hat dieses Gebiet nicht rechtzeitig geladen"},
    {L"Negotiations:", L"Verhandlungen:"}, {L"Range \u00D7 {0}", L"Spielraum \u00D7 {0}"}, {L"Every price is accepted", L"Jeder Preis wird akzeptiert"},
    {L"Applies to buying and selling, also online. The customer agrees within the chosen range.", L"Gilt f\u00FCr Kauf und Verkauf, auch online. Innerhalb des Spielraums sagt der Kunde zu."},
    {L"Negotiation: {0} is accepted.", L"Verhandlung: {0} wird akzeptiert."},
    {L"Cancelled. The current pictures are finished first \u2026", L"Abgebrochen. Die laufenden Fotos werden noch fertig gemacht \u2026"},
    {L"Photos: {0} vehicles, {1} not.", L"Fotos: {0} Fahrzeuge, {1} nicht."}, {L"photographed", L"fotografiert"}, {L"no photos: ", L"keine Fotos: "},
    {L"not possible in the garage", L"in der Garage nicht m\u00F6glich"},
    {L"The studio does not accept this vehicle", L"Das Fotostudio nimmt dieses Fahrzeug nicht an"}, {L"Photo studio not readable", L"Fotostudio nicht lesbar"},
    {L"The photo studio is not loaded right now. Go closer to it.", L"Das Fotostudio ist gerade nicht geladen. Geh n\u00E4her heran"},
    {L"The photo studio is occupied", L"Das Fotostudio ist besetzt"}, {L"The vehicle is too far away. Go closer to it", L"Das Fahrzeug ist zu weit weg. Geh n\u00E4her heran"},
    {L"The studio did not start", L"Das Fotostudio ist nicht gestartet"}, {L"The vehicle does not fit into the studio", L"Das Fahrzeug passt nicht ins Fotostudio"},
    {L"The studio did not finish", L"Das Fotostudio wurde nicht fertig"}, {L"The studio took no pictures", L"Das Fotostudio hat keine Fotos gemacht"},
    {L"Teleport ticked", L"Markierte teleportieren"}, {L"{0} of {1} free", L"{0} von {1} frei"},
    {L"My position (next to the driver's door)", L"Meine Position (neben der Fahrert\u00FCr)"},
    {L"Warehouse parking", L"Parkplatz beim Lager"}, {L"Side parking", L"Seitlicher Parkplatz"}, {L"Front parking", L"Vorderer Parkplatz"},
    {L"Tuning garage parking", L"Parkplatz bei der Tuning-Werkstatt"},
    {L"Cancel", L"Abbrechen"}, {L"Diagnostics", L"Diagnose"}, {L"Reload", L"Neu laden"},
    {L"Unlimited odometer rollback (needle stays at zero)", L"Tacho unbegrenzt zur\u00FCckdrehen (Zeiger bleibt auf null)"},
    {L"Language:", L"Sprache:"}, {L"As in game", L"Wie im Spiel"},
    // values
    {L"stock", L"Serie"}, {L"mixed", L"gemischt"}, {L"new", L"neu"}, {L"old", L"alt"},
    {L"Color", L"Farbe"}, {L"No.", L"Nr."}, {L"Black", L"Schwarz"}, {L"Silver", L"Silber"}, {L"Red", L"Rot"}, {L"Blue", L"Blau"}, {L"Purple", L"Violett"}, {L"Navy blue", L"Marineblau"}, {L"White", L"Weiss"}, {L"Gray", L"Grau"}, {L"Gold", L"Gold"}, {L"Green", L"Gr\u00FCn"}, {L"Brown", L"Braun"}, {L"Orange", L"Orange"}, {L"Yellow", L"Gelb"}, {L"Graphite", L"Graphit"}, {L"Light blue", L"Hellblau"}, {L"Olive green", L"Olivgr\u00FCn"}, {L"Lunar Silver", L"Lunar Silver"}, {L"Royal Gold", L"Royal Gold"}, {L"Celestial Diamond", L"Celestial Diamond"}, {L"Custom", L"Individuell"}, {L"Wholesaler", L"Grosshandel"},
    {L"{0} vehicles ticked.", L"{0} Fahrzeuge markiert."},
    // places
    {L"in use", L"in Benutzung"},
    {L"photo studio", L"Fotostudio"},
    {L"paint booth", L"Lackiererei"},
    {L"car wash", L"Waschanlage"},
    {L"body workshop", L"Karosseriewerkstatt"},
    {L"lift", L"Hebeb\u00FChne"},
    {L"air compressor", L"Reifenf\u00FCllstation"},
    {L"fuel dispenser", L"Zapfs\u00E4ule"},
    {L"no. {0}", L"Nr. {0}"},
    {L"garage", L"Garage"},
    {L"loading space for the transporter", L"Ladeplatz f\u00FCr den Transporter"},
    {L"Tow Transporter", L"Tow Transporter"},
    {L"tow truck", L"Abschleppwagen"},
    {L"tuning workshop", L"Tuning-Werkstatt"},
    {L"parking space", L"Parkplatz"},
    {L"without trailer", L"ohne Anh\u00E4nger"},
    {L"The transporter is in use right now", L"Der Transporter ist gerade in Benutzung"},
    {L"Tow vehicles cannot be loaded", L"Abschleppfahrzeuge lassen sich nicht aufladen"},
    {L"Your transporter is not on the map", L"Dein Transporter ist nicht auf der Karte"},
    {L"The trailer is not attached to the transporter", L"Der Anh\u00E4nger ist nicht am Transporter angeh\u00E4ngt"},
    {L"The transporter is full", L"Der Transporter ist voll"},
    {L"A vehicle on the transporter is not secured", L"Ein Fahrzeug auf dem Transporter ist nicht gesichert"},
    {L"This vehicle is too heavy for the transporter", L"Dieses Fahrzeug ist zu schwer f\u00FCr den Transporter"},
    {L"The transporter is not readable", L"Der Transporter ist nicht lesbar"},
    {L"The game did not load the vehicle", L"Das Spiel hat das Fahrzeug nicht aufgeladen"},
    {L"already there", L"steht schon dort"},
    {L"Underground garage", L"Tiefgarage (Underground Garage)"},
    {L"Tow vehicles cannot go into the garage", L"Abschleppfahrzeuge lassen sich nicht einlagern"},
    {L"The underground garage is not available", L"Die Tiefgarage ist nicht verf\u00FCgbar"},
    {L"The underground garage is full", L"Die Tiefgarage ist voll"},
    {L"The game is still updating the paint. Try again in a few seconds", L"Das Spiel aktualisiert noch den Lack. Versuch es in ein paar Sekunden noch einmal"},
    {L"The game did not store the vehicle", L"Das Spiel hat das Fahrzeug nicht eingelagert"},
    // painting
    {L"Change color", L"Farbe \u00E4ndern"},
    {L"Paint ticked", L"Markierte lackieren"},
    {L"painted", L"lackiert"},
    {L"already has this color", L"hat diese Farbe schon"},
    {L"not painted: ", L"nicht lackiert: "},
    {L"{0}: {1} vehicles painted {2}, {3} already had this color, {4} not possible.", L"{0}: {1} Fahrzeuge lackiert ({2}), {3} hatten die Farbe schon, {4} nicht m\u00F6glich."},
    {L"The tow vehicles have paints of their own", L"Die Abschleppfahrzeuge haben eigene Lackierungen"},
    {L"The color cannot be read", L"Die Farbe ist nicht lesbar"},
    {L"Tuned vehicles can only be painted in the tuning workshop", L"Getunte Fahrzeuge lassen sich nur in der Tuning-Werkstatt lackieren"},
    {L"Special colors need a condition of at least 95 %. Repair it first", L"Spezialfarben brauchen mindestens 95 % Zustand. Repariere es zuerst"},
    // contracts and offers
    {L"Contracts and offers: time left", L"Auftr\u00E4ge und Angebote: Restlaufzeit"},
    {L"Dealer contract", L"H\u00E4ndlerauftrag"},
    {L"B2B contract", L"B2B-Auftrag"},
    {L"Car fleet", L"Autoflotte"},
    {L"Junkyard fleet", L"Schrottplatzflotte"},
    {L"Pawn shop requests", L"Pfandhaus-Anfragen"},
    {L"\u22121 day", L"\u22121 Tag"},
    {L"+1 day", L"+1 Tag"},
    {L"New", L"Neu"},
    {L"Hold the time (open offers do not run out)", L"Laufzeit anhalten (offene Auftr\u00E4ge laufen nicht ab)"},
    {L"{0} d {1} left", L"noch {0} T {1}"},
    {L"new in {0} d {1}", L"neu in {0} T {1}"},
    {L"not unlocked", L"nicht freigeschaltet"},
    {L"about to change", L"wechselt gleich"},
    {L"new offer, ", L"neu, "},
    {L"{0}: replace the open offer with a new one now?", L"{0}: Das offene Angebot jetzt durch ein neues ersetzen?"},
    {L"This offer cannot be read right now", L"Das Angebot ist gerade nicht lesbar"},
    {L"Not unlocked in the game yet", L"Im Spiel noch nicht freigeschaltet"},
    {L"The longest possible time is already set", L"Die l\u00E4ngste m\u00F6gliche Laufzeit ist schon eingestellt"},
    {L"Less than a day is left. Use \"New\"", L"Es bleibt weniger als ein Tag. Nimm \u00ABNeu\u00BB"},
    {L"Less than an hour is left. Use \"New\"", L"Es bleibt weniger als eine Stunde. Nimm \u00ABNeu\u00BB"},
    {L"The game did not take over the change", L"Das Spiel hat die \u00C4nderung nicht \u00FCbernommen"},
    {L"You have accepted a request. Finish it first", L"Du hast eine Anfrage angenommen. Schliess sie zuerst ab"},
    {L"A delivery or reward is still pending. Finish it first", L"Eine Lieferung oder Belohnung steht noch aus. Schliess sie zuerst ab"},
    {L"The game did not create a new offer", L"Das Spiel hat kein neues Angebot erstellt"},
    // body types
    {L"Type", L"Typ"}, {L"Hatchback", L"Hatchback"}, {L"Sedan", L"Limousine"}, {L"SUV", L"SUV"}, {L"Coupe", L"Coup\u00E9"}, {L"Muscle Car", L"Muscle Car"}, {L"Pickup", L"Pickup"}, {L"Wagon", L"Kombi"}, {L"Van", L"Van"}, {L"Bus", L"Bus"},
    // window layout 0.16.0
    {L"Vehicles", L"Fahrzeuge"}, {L"Location", L"Standort"}, {L"{0} vehicles \u00B7 {1} editable \u00B7 {2} in the underground garage \u00B7 {3} ticked", L"{0} Fahrzeuge \u00B7 {1} bearbeitbar \u00B7 {2} in der Tiefgarage \u00B7 {3} markiert"}, {L"Edit vehicles", L"Fahrzeuge bearbeiten"}, {L"Trading and balance", L"Handel & Kontostand"}, {L"Contracts and offers", L"Auftr\u00E4ge & Angebote"}, {L"Player and extras", L"Spieler & Extras"}, {L"Apply to:", L"Anwenden auf:"}, {L"Ticked ({0})", L"Markierte ({0})"}, {L"All ({0})", L"Alle ({0})"}, {L"Current: {0}", L"Aktuelles: {0}"}, {L"Last: {0}", L"Letztes: {0}"}, {L"Care and repair", L"Pflege & Reparatur"}, {L"Repair now", L"Instand setzen"}, {L"Teleport now", L"Teleportieren"}, {L"Paint now", L"Lackieren"}, {L"Destination:", L"Ziel:"}, {L"New color:", L"Neue Farbe:"}, {L"Not for tuned vehicles. Special colors need a condition of 95 %.", L"Nicht f\u00FCr getunte Fahrzeuge. Spezialfarben brauchen 95 % Zustand."}, {L"If another mod has the same option, switch it off there.", L"Hat ein anderer Mod dieselbe Option, schalte sie dort aus."}, {L"{0} ticked", L"{0} markiert"}, {L"time is held", L"Laufzeit angehalten"}, {L"{0} active", L"{0} aktiv"}, {L"showroom", L"Showroom"}, {L"underground garage", L"Tiefgarage"}, {L"Teleport {0} vehicles to \u00AB{1}\u00BB?", L"{0} Fahrzeuge nach \u00AB{1}\u00BB teleportieren?"}, {L"Paint {0} vehicles {1}?", L"{0} Fahrzeuge {1} lackieren?"},
    // vehicle status
    {L"ready", L"bereit"}, {L"locked: status not readable", L"gesperrt: Status nicht lesbar"}, {L"FOR SALE - locked", L"ZUM VERKAUF \u2013 gesperrt"},
    {L"not owned by you", L"geh\u00F6rt dir nicht"}, {L"customer vehicle - locked", L"Kundenfahrzeug \u2013 gesperrt"},
    {L"in use (lift, workshop ...)", L"in Benutzung (Hebeb\u00FChne, Werkstatt \u2026)"}, {L"not on the map", L"nicht auf der Karte"},
    {L"automation active - locked", L"Automatisierung aktiv \u2013 gesperrt"},
    {L"garage \u2013 ready", L"Garage \u2013 bereit"}, {L"service vehicle \u2013 only when ticked", L"Dienstfahrzeug \u2013 nur wenn markiert"},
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
    {L"Only one vehicle fits at your position. Tick just one.", L"An deiner Position hat nur ein Fahrzeug Platz. Hake nur eines an."},
    {L"{0}: {1} vehicles teleported, {2} not moved.", L"{0}: {1} Fahrzeuge teleportiert, {2} nicht bewegt."},
    {L"teleported", L"teleportiert"}, {L"not moved: ", L"nicht bewegt: "},
    {L"Vehicle no longer exists", L"Fahrzeug nicht mehr vorhanden"}, {L"Player not found", L"Spieler nicht gefunden"},
    {L"Vehicle is locked in the garage", L"Fahrzeug ist in der Garage gesperrt"}, {L"The vehicle limit is reached", L"Das Fahrzeuglimit ist erreicht"},
    {L"You are sitting in this vehicle", L"Du sitzt in diesem Fahrzeug"}, {L"Vehicle is attached to a tow truck or trailer", L"Fahrzeug h\u00E4ngt an Abschleppwagen oder Anh\u00E4nger"},
    {L"Get out of your vehicle first", L"Steig zuerst aus"}, {L"Not enough space here", L"Hier ist nicht genug Platz"},
    {L"This parking area is not loaded right now. Go closer to it.", L"Dieser Parkplatz ist gerade nicht geladen. Geh n\u00E4her heran"},
    {L"No free space in this area", L"Hier ist kein Platz frei"}, {L"The game did not hand out the vehicle", L"Das Spiel hat das Fahrzeug nicht herausgegeben"},
    {L"The game did not move the vehicle", L"Das Spiel hat das Fahrzeug nicht bewegt"},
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
    {L"{0}: {1} edited, {2} unchanged or locked, {3} with errors. Value change: {4}.",
     L"{0}: {1} bearbeitet, {2} unver\u00E4ndert oder gesperrt, {3} mit Fehlern. Wert\u00E4nderung: {4}."},
    {L"Finished after leaving the garage: ", L"Nach dem Herausfahren fertiggestellt: "},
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
