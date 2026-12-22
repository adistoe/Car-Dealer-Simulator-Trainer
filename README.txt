Car Dealer Simulator - Vehicle Trainer (v0.19.0)
===========================================

How to start
------------
1. Put CDTrainer.exe, CDTrainerLoader.dll and CDTrainerCore.dll in the same folder.
2. Start the game, load your save and save once manually.
3. Start CDTrainer.exe. The window lists your own vehicles, the nearest ones first,
   and keeps itself up to date.

"Plates" shows the state on the license plate and whether the plate is new or old. The
game stores no plate number, so "No." shows the first six characters of the game's own
vehicle ID. It stays the same for the whole life of a vehicle.

"Location" shows where a vehicle is parked, with the space number: front parking uses
the game's own numbers; in the other areas the spaces are numbered in the order the
game's robot fills them. Vehicles for sale on a showroom turntable show "Showroom".
"Status" shows whether a vehicle can be edited. Vehicles with an automation job are
locked, like vehicles for sale, until the job is done.

Click a column title to sort: once ascending, twice descending, a third time for the
usual order. The check box in the table header ticks every vehicle that can be edited,
without the tow vehicles. Click it again to clear all ticks.

The search field above the table shows only the vehicles that contain all words you type:
name, type, color, plates, number, year, parts, location or status ("suv red front").
Ctrl+F jumps there, Esc clears it. Hidden vehicles keep their ticks. "All" always means all
vehicles; the check box in the table header ticks only the ones found.

Ticking vehicles
----------------
Ctrl+click ticks or unticks a row. Shift+click does the same for all rows between the last
click and this one. "Tick unrepaired" ticks all vehicles in the list whose condition is
below the percentage next to it; 100 means everything that is not perfect.
Vehicles for sale (blue) can be ticked too, but only for changing or removing their ads. The
check box in the header ticks them only if the list shows nothing else to tick.

Window
------
The window can be resized; on small screens the content scrolls. Size, position, column
widths and which sections are open are stored. The sections "Edit vehicles", "Trading
and balance", "Contracts and offers" and "Player and extras" fold open and shut with a
click on their title.

"Apply to" chooses which vehicles "Repair now", "Teleport now" and "Paint now" use:
the ticked vehicles, all vehicles (without the tow vehicles, after a confirmation), or
the current/last vehicle you used.

Buttons
-------
- "Repair now": does everything selected
  under "What should be done?", including the tank and the parts from the list (keep
  existing, stock, sport or race). "All" leaves out the tow truck and the tow
  transporter; tick them if you want to include them. Replaced parts are not returned
  to storage. Sport and race parts need the tuning DLC.
- "Teleport now": moves the vehicles to the chosen parking area, as far as
  there are free spaces, or one vehicle to your position with the driver's door in front
  of you. Vehicles from the underground garage are driven out this way as well.   "Tow Transporter" loads the vehicles the way the game's robot does; the trailer has to
  be attached. Vehicles on your transporter can be teleported down again the same way.
  "Transporter place behind the office" and "... at the wholesaler" are the marked places
  of the Tow Transporter. It takes its trailer and the loaded vehicles along if the
  trailer is attached. Other vehicles fit there one at a time.
  If you sit in the vehicle, you come along (choose "Current"). This does not work for
  the underground garage, the transporter and "My position".
  A distant destination is loaded first, which takes a few seconds.
  "Underground garage" stores the vehicles as long as there is room. Wait a few seconds
  after washing a vehicle or driving it out, so that its paint is stored correctly.
- "Paint now": gives the vehicles the chosen color, also in the underground
  garage. Free of charge. As in the game's paint booth, tuned vehicles are not possible.
  The special colors Lunar Silver, Royal Gold and Celestial Diamond need a condition of
  at least 95 %; the game's repair and tuning workshops refuse vehicles painted in them.
  Existing photos keep the old color.
- "Put up for sale": posts the same ad as the office computer, for the vehicles chosen under
  "Apply to". The mod uses all photos of the vehicle and sets the highest price at which the
  game's bar still shows the chosen color (blue, green, yellow or red). Leasing needs
  reputation level 12, online sale level 10 and warranty the level the game asks for; an
  option that is not available yet is left out. New vehicles from the authorized dealer
  always get the game's fixed price and no warranty.
  Vehicles have to stand on a sales space (front parking or showroom) and need photos; the
  two last options take care of that. "Own price" takes the amount you enter.
- "Change ad": gives existing ads the price and the check boxes chosen here; the photos stay.
  "Keep the price" changes only the check boxes. "Load ad" first fetches the values of one
  vehicle. As in the game, running online negotiations about the old ad end.
- "Take off sale": removes the ad. A vehicle in the showroom moves to a free space on the
  front parking. Neither is possible while a customer is negotiating.
- "Take photos": after all repairs, puts the vehicles into the photo studio one after
  another, lets the studio take its pictures with the settings you last confirmed there,
  and puts each vehicle back. The new pictures replace the old ones. Stay near the studio
  and keep it empty. Not possible for vehicles in the underground garage. The game
  charges its usual energy costs.
- "Negotiations": how far the customer goes along with your price, in person or online.
  "Buying" and "Selling" choose where this applies; without a tick, the game decides as
  usual. "As in game" changes nothing, "Range x 2" doubles the usual range, "Every price
  is accepted" has no limit. Enter your price and make the offer as usual; the customer
  then agrees to exactly that price and you confirm the deal.
- "Unlimited odometer rollback": while this is on, the wear needle of the odometer tool
  stays at zero, so you can turn the mileage back as often as you like. It takes effect
  as soon as you open the odometer tool on a vehicle.
- "Contracts and offers": shows how long dealer contracts, B2B contracts, car fleets,
  junkyard fleets and pawn shop requests still run, or when the next one arrives.
  - "-1 day" / "+1 day" change that time. The limit is the usual running time of the game
    (B2B 14 days, all others 7), because the game would replace the offer beyond that.
  - "New" fetches the next one right away. Not possible while a delivery or a reward is
    pending or a pawn shop request is accepted.
  - "Hold the time": open offers do not run out while this is on and the mod is running.
- "Computer and tablet both have all apps" (on by default): the tablet gets the Used Cars and
  Upgrades apps, the office computer the Automation app (once you own the robots). The icons
  appear when you open the device. Map, camera and emergency refuel stay on the tablet; they
  need you to be on foot or in a vehicle.
- "Extras" (all off by default, and put back to normal when switched off or when the mod
  is unloaded):
  - "Endless fuel": keeps the tank of the vehicle you are driving full.
  - "Stronger washing, waxing and polishing": ten times the strength for these tools. The
    foam tool has a fixed strength and stays as it is.
  - "Full speed at once": no speeding up or slowing down on foot.
  - "Reputation": multiplies reputation you gain. Losses are not multiplied.
  - "Walking speed" and "Jump height": also apply to sprinting and crouching.
  - Reputation, walking speed and jump height: enter a number from 1 to 99 or use - and +.
    1 is normal. Very high walking speeds are hard to control.
  - "Set balance": sets your money to the amount you enter, after a confirmation.
  Do not use the same option in another mod at the same time.
- Language: as in the game, English or German. Other game languages show English.

Columns
-------
- Condition: everything this mod can fix. 100 % means nothing is left to do.
- Game rating: the game's own score. About 1/13 of it comes from the photos selected in
  the sales ad, so a perfect vehicle without an ad reaches at most about 92 %. Pictures
  that are only taken do not count yet. Mileage also counts.
- Photos: how many pictures of the vehicle are stored on the office computer.
- Value: the game's current vehicle value.

Underground garage
------------------
Parked vehicles are repaired, washed and refuelled too. For the paint, the mod replaces
the saved dirt images of the vehicle (Saved\WashableMasks in the game's AppData folder).
When the vehicle leaves the garage while the trainer is running, it is checked once more
after a few seconds.

Never touched
-------------
- Vehicles that are for sale (except for changing or removing the ad on request)
- Vehicles you do not own and customer vehicles
- Vehicles on the lift, in workshop zones or used by workers
This is checked again right before every change. If the status cannot be read, the
vehicle stays locked. The odometer option also ignores vehicles that are for sale.

"Reset all" switches every option off, so that the game runs as without the mod. What was
already changed in the save (vehicles, balance, contracts) stays.

Closing the window
------------------
Closing the window ends the mod: extras are switched off and offers run normally again.
Start CDTrainer.exe to open it again with the same settings. To keep the extras running,
minimize the window instead. If the photo studio is busy, the window closes when the
current pictures are done and the vehicle is back.

Updating without restarting the game
------------------------------------
Copy the new CDTrainerCore.dll over the old one and click "Reload" (or start
CDTrainer.exe again). Only a new CDTrainerLoader.dll needs a game restart.

Good to know
------------
- No files in the game folder are changed. Vehicle changes become part of your save the
  next time the game saves.
- An antivirus program may report the trainer because it attaches to the game.
- All settings and the window position are stored in CDTrainer.ini and loaded at the next
  start. Keep this file in the trainer folder when you update.
- If something does not work, click "Diagnostics" and send CDTrainer-Diagnostics.txt
  and CDTrainer.log.
- The source code is in the "source" folder (build.sh, MinGW-w64).
