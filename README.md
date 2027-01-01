# Car Dealer Simulator Trainer

An unofficial trainer for the single-player game **Car Dealer Simulator**. It opens its own window
next to the running game, lists all your vehicles and does the tedious work for you: repairing,
washing, painting, teleporting, taking photos and selling, for one vehicle or for many at once.

No files in the game folder are changed. The window is available in English and German.

This is a fan project and has no connection to the developer or publisher of the game. Changes to
vehicles, money and contracts become part of your save, so make a backup of it first.

![The trainer window with the sidebar, the vehicle table and two more pages](docs/screenshot.png)

## Features

| Vehicles | |
|---|---|
| Vehicle table | Lists all your vehicles with condition, value, color, location and more; search, filter, sort and tick many at once |
| Lock vehicles | Keeps vehicles such as your own car out of jobs for several vehicles, or, with a hard lock, out of everything |
| Repair | Washes, polishes, repairs bodywork, parts, fluids and tires, up to 100 % |
| Parts | Keeps the existing parts or installs stock, sport or race parts |
| Tank, plates, mileage | Fills the tank, replaces the license plates, sets the mileage to 0 or any other number |
| Undo repairs | Makes vehicles dirty, rusty or damaged again, for example for pawn shop requests |
| Underground garage | Repairs stored vehicles without driving them out |
| Photos | Takes the studio pictures of many vehicles one after another |
| Free spaces | Shows at a glance how many spaces are free in every parking area, the showroom, the garage and on the Tow Transporter |
| Teleport | Moves vehicles to parking areas, the garage, the tow transporter or yourself |
| Paint | Changes the color free of charge |
| Spawn | Creates a new vehicle of any brand, model and color: condition 100 %, full tank, 0 km |

| Trading | |
|---|---|
| Put up for sale | Posts ads with the best price for the level of interest you choose |
| Sell now | Sells vehicles at once for the price in their ad, without waiting for a customer |
| Remove vehicles | Deletes vehicles you no longer want from the save |
| Junkyard | Sells wrecks at once, or turns them into trophies on your shelf |
| Sale queue | Vehicles without a free sales space wait and go up for sale on their own as soon as there is one |
| Showroom | Fills free spaces of the showroom with your vehicles for sale, the ones you prefer first |
| Change ads | Changes the price and options of ads, or takes vehicles off sale |
| Negotiations | Makes customers accept a wider price range when buying, selling or both |
| Shop sign | Shows in the sidebar whether your shop is open and opens or closes it with a click |
| Contracts and offers | Shows and changes the time left, fetches the next one right away, or hands over the vehicles for a contract with a click |
| Automatic sale | Sells to customers on site or online on its own, at the best price they accept or above your limit |
| Automatic purchase and exchange | Accepts or turns down customers who want to sell or exchange their vehicle, by your list of vehicles |
| Balance | Sets your money to any amount |

| Tuning (UP 2 YOU DLC) | |
|---|---|
| Add tuning | Installs one part of your choice or random parts of every kind, free of charge |
| Remove tuning | Turns a tuned vehicle back into an ordinary one |
| Tuning customers | Turns them down, accepts them, or does the whole job: accept, tune, park and hand back |

| Employees and business | |
|---|---|
| Delivery trucks | Puts deliveries into the storage and loads parts for sale at once |
| Customers | Multiplies how many customers come, on site and online |
| Tow Transporter | Shortens the trips of the employee who picks up vehicles, down to about a second per vehicle |
| Employees | Makes them work faster and around the clock |
| Repair machine | Finishes damaged parts at once |
| Vehicle limit | Allows more vehicles on the map |

| Driving and races | |
|---|---|
| Endless fuel | Keeps the tank of the vehicle you are driving full |
| Driving | Multiplies the engine power, brakes and grip of the vehicle you are driving |
| Races | Wins track, off-road and drag races |

| Player, tools and time | |
|---|---|
| All apps everywhere | Adds the missing apps to the tablet and the office computer, in the same order on both |
| Safes and locks | Shows which vehicles contain a safe, takes safes into the inventory, and picks locks at once without breaking lockpicks |
| Odometer | Lets you turn the mileage back as often as you like |
| Stronger tools | Washes, waxes and polishes with ten times the strength |
| Movement | Changes walking speed and jump height, with full speed at once if you like |
| Reputation and fame | Multiplies the reputation you gain, and with the UP 2 YOU DLC also the fame |
| Teleports for you | Puts you in the office, in front of the barn find or where you middle-click on the map |
| Time | Makes the day longer or stops the clock, and jumps to another hour or to the opening time |
| Items | Changes the condition of items in the inventory and the storage, adds and deletes them |
| Trophies | Adds a trophy of any model, color and type to your shelf, or all missing ones at once |

| Trainer | |
|---|---|
| Safe by default | Never touches customer vehicles (except for tuning orders, if you want) or vehicles in use, and leaves vehicles for sale alone |
| Activity | Shows what the trainer is doing, what comes next, what it is waiting for and what happened lately |
| Reset all | Switches every option off with one click |
| Languages | English and German, following the game |

## Installation

1. Download the ZIP from the [latest release](https://github.com/adistoe/Car-Dealer-Simulator-Trainer/releases/latest)
   and unpack all files into one folder.
2. Start the game, load your save and save once manually.
3. Start `CDSTrainer.exe`. The window lists your own vehicles and keeps itself up to date.

You can also start the trainer before the game. It then waits until a save is loaded.

**Update:** close the game and the trainer, then replace all files with those from the new ZIP. Your settings are
kept, because they are stored in `%APPDATA%\Car Dealer Simulator Trainer`.

**Closing the window** ends the mod: extras are switched off and offers run normally again. To keep them running,
minimize the window instead. If the photo studio is busy, the window closes when the current pictures are done and
the vehicle is back.

## Antivirus warnings

Your antivirus program may report the trainer, even if nothing is wrong with it. The reason is how it
works: `CDSTrainer.exe` loads a DLL into the running game, which is needed to change the game while it
runs, but malware uses the same technique. The files are also not signed and hardly known.

- The trainer attaches only to `CarDealerSimulator-Win64-Shipping.exe` and contains no network code.
- The complete source code is in this repository. If you do not trust a download, build it yourself.
- Download it only from the releases of this repository.
- If the file was blocked, allow only the trainer's folder. Do not switch your antivirus off.

## Manual

### Pages

The sidebar at the left leads to the pages:

| Page | Content |
|---|---|
| Vehicles | The vehicle table, with tabs for repairing, teleporting, painting, tuning and selling |
| Spawn | [Spawn a vehicle](#spawn-a-vehicle) |
| Trading | [Negotiations, automatic sale and purchase, balance](#trading-and-balance), [contracts](#contracts-and-offers), showroom, [tuning customers](#tuning) |
| Business | [Employees and customers](#employees-and-business), [time](#time) |
| Player | [Movement, tools](#player-and-tools), [driving and races](#driving-and-races) |
| Inventory | [Inventory and storage](#inventory-and-storage), trophies |
| Activity | [Activity and sale queue](#activity-and-sale-queue) |
| Settings | Language, **Reset all**, **Reload** and **Diagnostics** |

- **Click** a page to open it instead of the last one.
- **Pin** a page to keep it open next to others: Shift+click it, or click the pin at its right end. Do the same
  again to unpin it. The trainer remembers the pins.
- A **green dot** means that something on the page is switched on or running. The title of the page tells what.
- Rest the mouse on an **ⓘ** to read an explanation.

### Shop sign

The sign in the sidebar is green while your shop is open and red while it is closed. A click opens or
closes the shop, like the sign at your office, which turns too. As in the game, closing sends waiting customers
home, and new ones come only during the opening hours. It does not work while you are negotiating.

### Vehicle table

- **Sort:** click a column title once for ascending, twice for descending, a third time for the usual
  order (vehicles locked by you, then the nearest ones). With Shift, the next column is added, so that you
  can sort by type, then by color, and so on; the numbers in the titles show the order. Vehicles for sale
  always stay at the end.
- **Columns:** right-click a column title to show or hide columns. At first, some details are hidden.
- **Search:** shows only the vehicles that contain all words you type: name, type, color, plates,
  number, year, parts, location or status (`suv red front`). Ctrl+F jumps there, Esc clears it.
  If only the inventory is open, Ctrl+F jumps to its search instead.
  Hidden vehicles keep their ticks for later, but the buttons leave them alone: **Ticked** always means
  the ticked vehicles you can see.
- **Filter:** the list next to the search shows only editable, new, for sale, locked or other vehicles, or
  those with a safe. It works together with the search, and hidden ticks are left alone in the same way. The
  × button clears both.
- **Tick:** click the check box of a vehicle to select it for the buttons below the table. Shift+click on
  another check box does the same for all rows between them; if they are all ticked already, it unticks
  them. The check box in the header ticks every vehicle found that can be edited, without the tow vehicles
  and those that are being put up for sale.
- **Highlight:** click a row next to its check box, with Ctrl or Shift for several rows. This is for quick
  actions in between and leaves the ticks alone. The buttons below the table ignore it.
- **Right-click** the highlighted vehicles to run a single action on them: teleport, change the color,
  install parts, add or remove tuning (with the DLC), one of the repairs or its [opposite](#undo-care-and-repair), set the mileage, take photos, put them up for sale with the price and options from
  the window, [sell them at once](#sell-now-junkyard-and-remove) or remove them. The menu shows only what is possible
  right now. Vehicles that cannot be edited are left out. Ticks and highlights stay, so you can choose
  the next action right away.
- **Tick …** opens a menu:
  - **Condition below … %** ticks all vehicles in the list whose condition is below that percentage; 100 means
    everything that is not perfect. The menu remembers the last percentage you entered.
  - **Current/last vehicle** ticks and highlights the vehicle you are sitting in or sat in last and scrolls to
    it. Other ticks stay. If the search or the filter hides it, they are cleared.
- **While a job is running** everything stays usable, see [Activity and sale queue](#activity-and-sale-queue).
  Vehicles of the running job are gray until it is done with them. Ticks stay as you set them, so you can
  line up the next job for the same vehicles or tick others meanwhile. Only vehicles that you put up
  for sale lose their ticks.
- **Free spaces:** the line below the table shows the free and the total number of spaces of every parking
  area, the showroom, the underground garage and the Tow Transporter, with the DLC also of the customer
  pickup for tuned vehicles; a red 0 means it is full. An area that is too far away to be loaded keeps the
  last known numbers in gray.
- **Colors:** each row has the color of its status, which stands in the last column. Vehicles that cannot be
  edited are gray. Point at a shortened status to read all of it.
- **Lock:** right-click a vehicle and choose **Lock**, for example for your own car or the one you use with
  the trailer. A locked vehicle (orange) cannot be ticked, does not count as part of **All** and is left
  alone by the automatic functions. You can still change it on its own: with its right-click menu, or as the
  **Current/last vehicle**. Both show that it is locked. If several vehicles are highlighted, the actions
  leave out the locked ones, but all of them are locked or unlocked at once.
- **Hard-lock:** also blocks these two ways, endless fuel and the odometer rollback, so the mod does not
  touch the vehicle at all until you unlock it.
- **New vehicles** (green) come from the catalog of an authorized dealership. The game sells them at a
  fixed price. It stops treating a vehicle as new once you have driven it and it is further away, or when
  your licence for the brand ends; the color then disappears.
- **Vehicles for sale** (blue) can be ticked too, but only for changing or removing their ads. The
  check box in the header ticks them only if the list shows nothing else to tick.
- **Vehicles waiting for a sales space** (purple) are treated the same way, see
  [Activity and sale queue](#activity-and-sale-queue).

| Column | Meaning |
|---|---|
| Safe | Number of unopened safes in the trunk, also for vehicles in the underground garage |
| Plates | State on the license plate, and whether the plate is new or old |
| No. | First six characters of the game's own vehicle ID; the game stores no plate number |
| Condition | Everything this mod can fix; 100 % means nothing is left to do |
| Game rating | The game's own score. About 1/13 of it comes from the photos selected in the sales ad, so a perfect vehicle without an ad reaches at most about 92 %. Mileage also counts |
| Photos | Pictures of the vehicle stored on the office computer |
| Value | The game's current vehicle value |
| Location | Where the vehicle is parked, with the space number |
| Status | Whether the vehicle can be edited |

### Apply to

Below the vehicle table are the tabs **Repair**, **Teleport**, **Change color**, **Tuning** and **Sale**. They can be
pinned like the [pages](#pages), so that several stay open, for example **Repair** and **Sale**.

The choice next to **Apply to** sets which vehicles all of them use: the ticked ones, all (without the tow vehicles,
after a confirmation), or the current/last vehicle you used. Ticking a vehicle switches back to
**Ticked**.
**All** always means all vehicles, also those hidden by the search or the filter.

### Repair

**Repair now** does everything selected above it, including the tank and the parts from the list (keep
existing, stock, sport or race). Replaced parts are not returned to storage. Sport and race parts need
the tuning DLC.

Vehicles in the underground garage are repaired, washed and refueled too. For the paint, the mod
replaces the saved dirt images of the vehicle (`Saved\WashableMasks` in the game's AppData folder).
When the vehicle leaves the garage while the trainer is running, it is checked once more after a few
seconds.

### Undo care and repair

Some requests of the pawn shop ask for a dirty or rusty vehicle. Right-click a vehicle, or several highlighted
ones, and choose the state under **Undo care and repair**:

| Action | Result |
|---|---|
| Make dirty | Fits requests for a dirty vehicle |
| Make rusty | Fits requests for a rusty vehicle, but not for a completely rusty one |
| Make completely rusty (wreck) | Fits requests for a completely rusty vehicle. It also gets dirty and counts as a wreck in the game from then on, even after a repair |
| Damage parts, exhaust, fluids and tires | Lowers parts and fluids to 30 %, and exhaust and tires may suffer too; the vehicle still drives. The windshield and the fuses stay as they are |
| Put on old license plates | The vehicle has its used plates again |
| Drain the tank to 5 % | Enough to get to a pump |

The first three are not possible in the underground garage, so teleport the vehicle out first. The game shows
the new condition after a few seconds. **Set mileage …** in the same right-click menu takes any number up to
999'999 km.

### Take photos

After all repairs, puts the vehicles into the photo studio one after another, takes the pictures with
the settings you last confirmed there, and puts each vehicle back. The new pictures replace the old
ones. Stay near the studio and keep it empty. Not possible for vehicles in the underground garage. The
game charges its usual energy costs.

### Teleport

- **Parking areas:** as many vehicles as there are free spaces. Vehicles from the underground garage
  are driven out this way as well.
- **My position:** one vehicle, with the driver's door in front of you.
- **Tow Transporter:** loads the vehicles the way the game's robot does; the trailer has to be
  attached. Vehicles on your transporter can be teleported down again the same way.
- **Transporter places** behind the office and at the wholesaler: the Tow Transporter takes its
  trailer and the loaded vehicles along if the trailer is attached. Other vehicles fit there one at a
  time.
- **Customer pickup (tuning)**, with the UP 2 YOU DLC: the spaces where customers pick up their tuned vehicles. It
  is the last destination in the list. Your own vehicles can stand there too, but nobody picks them up.
- **Underground garage:** stores the vehicles as long as there is room. Wait a few seconds after
  washing a vehicle or driving it out, so that its paint is stored correctly.

If you sit in the vehicle, you come along (choose **Current**). This does not work for the underground
garage, the transporter and "My position". A distant destination is loaded first, which takes a few
seconds.

### Change color

Free of charge, also in the underground garage. As in the game's paint booth, tuned vehicles are not
possible. Lunar Silver, Royal Gold and Celestial Diamond need a condition of at least 95 %; the game's
repair and tuning workshops refuse vehicles painted in them. Existing photos keep the old color.

With **Random**, also in the right-click menu, every vehicle gets another color than before, but never a
special one.

### Tuning

This needs the UP 2 YOU DLC. Without it, the tab is gray and the options for tuning customers are hidden.

- **Tune now** adds parts to the vehicles chosen under [Apply to](#apply-to): a kind of part and one of its
  variants, a random one, or random parts of every kind. Parts that do not exist for the model are left out. They
  are free of charge and count towards the value of the vehicle.
- The third list sets the **color**: keep it, a random one that differs from the current one, or a certain one. All
  painted parts get it, also on vehicles that were already tuned. There are no special colors here.
- **Remove all tuning** makes them ordinary vehicles again. It asks first, because you get no money for the parts.
  A vehicle with a color of its own from the workshop gets the first standard color of its model.
- Vehicles in the underground garage have to be driven out first. As in the workshop, vehicles in special colors
  cannot be tuned.

**Tuning customers**, on the **Trading** page, are the ones who want their vehicle tuned:

| Choice | What happens |
|---|---|
| Leave them to me | Nothing |
| Turn all down | They are sent away |
| Accept all | Their orders are accepted, the work is up to you |
| Accept, tune and hand back | Installs random parts of the kinds the customer wants, parks the vehicle at the customer pickup and hands it back for the full price once the customer is there |

The last one also finishes orders you accepted yourself. Vehicles you are sitting in are left alone. If the vehicle
limit is reached, a customer is left to you. Everything waits while a menu of the game is open.

### Put up for sale

- **Put up for sale** posts the same ad as the office computer. It uses all photos of the vehicle and
  sets the highest price at which the game's bar still shows the chosen color (blue, green, yellow or
  red). **Own price** takes the amount you enter.
- **Everything on the front parking** does this for every vehicle on the front parking that
  has no ad yet, no matter what is ticked. It asks first. Vehicles locked by you, in use or in the sale queue are
  left alone.
- Vehicles have to stand on a sales space (front parking or showroom) and need photos of all sides. Both are
  taken care of: a vehicle that is not on a sales space moves to the front parking, and if a side is missing,
  the studio takes all photos again, which replace the old ones. The photos are taken first if possible, then
  the vehicle is parked. Without a
  free space, it waits in the [sale queue](#activity-and-sale-queue).
- Leasing needs reputation level 12, online sale level 10 and warranty the level the game asks for; an
  option that is not available yet is left out. New vehicles from the authorized dealer always get the
  game's fixed price and no warranty.
- **Change ad** gives existing ads the price and the options chosen here; the photos stay. **Keep the
  price** changes only the options. As in the game, running online negotiations about the old ad end.
- **Load ad** fetches the values of one vehicle.
- **Take off sale** removes the ad. A vehicle in the showroom moves to a free space on the front
  parking.

Ads cannot be changed or removed while a customer is negotiating.

**Keep the showroom full** moves vehicles that are for sale on an outside space into free spaces of the
showroom, like the dialog at the turntables. As in the game, only vehicles with an ad can go there.

- **Prefer** sets which vehicle comes first: value, price in the ad, condition, model year or mileage.
  Vehicles of the chosen **model** and **color** go before all others.
- Vehicles that a customer waits for or negotiates about, also online, stay where they are, and so do
  vehicles locked by you. Vehicles that a customer is only on his way to are taken last.
- It waits while you stand on the free space. The showroom has to be loaded, so you have to be near it.

### Sell now, junkyard and remove

They are in the right-click menu of the vehicle table, ask first and cannot be undone.

- **Sell now …** sells a vehicle for the full price in its ad, without a customer and without the fee of the
  website. A vehicle without an ad goes through everything under [Put up for sale](#put-up-for-sale) first:
  photos, a free sales space and an ad with the price and options chosen there. Without a free space, it
  waits at the front of the sale queue. If the ad offers a warranty, the game holds back a part of the money as usual.
- **Junkyard → Sell to the junkyard …** removes a vehicle and pays its value. The price of the game's own junkyard
  may differ, because the game does not reveal how it is calculated.
- **Junkyard → … trophy** scraps a vehicle for free and puts a trophy of it on your shelf, like the car crusher. The
  shelf needs a free place.
- **Remove for good …** deletes a vehicle from the save, with its photos and everything in its trunk. You get
  no money for it. It also works in the underground garage. Vehicles for sale have to be taken off sale
  first. The tow vehicles and vehicles needed for a quest cannot be removed. The same goes for the junkyard.

### Spawn a vehicle

Choose brand, model, color and destination (your position or a parking area) and click **Spawn now**.
The body type (coupe, van, pickup, …) is shown next to each model.
With the brand **Random**, any vehicle can appear; with a brand and the model **Random**, any model of
that brand. It is drawn anew with every click.
With the color **Random**, every vehicle gets a random color, but never a special one.
The vehicle belongs to you right away: condition 100 %, full tank, 0 km, free of charge. After about
four seconds, when the game has set up the paint, the trainer finishes it.

It counts towards the game's vehicle limit; if that is reached, nothing is created. The vehicle is an
ordinary one, not a "new vehicle" of the authorized dealer, so its price can be negotiated. The tow
vehicles cannot be spawned.

### Trading and balance

- **Negotiations:** how far the customer goes along with your price, in person or online. **Buying**
  and **Selling** choose where this applies; without a tick, the game decides as usual. "As in game"
  changes nothing, "Range × 2" doubles the usual range, "Every price is accepted" has no limit. Enter
  your price and make the offer as usual; the customer then agrees to exactly that price.
- **Sell automatically:** serves customers who want to buy, separately for those waiting on site and for
  online offers. It waits while a menu, the tablet or the computer is open. Leasing requests are left to
  you, and vehicles you have locked are never sold.
- **Haggling:** what happens when a customer wants to negotiate.
  - **Get the best price** makes the usual number of offers, each just below the customer's hidden limit.
    This follows the rules of the game and does not use the setting under **Negotiations**. Customers
    usually end 5 to 15 % below the ad price, so choose a limit that leaves room for this, or ask for more
    in the ad.
  - **Accept the first offer** sells without haggling.
  - **Enforce the ad price** makes every customer pay the full price of the ad.
  - **I negotiate myself** leaves these customers to you. Online, only offers at the full price are
    accepted. On site, only ads with a fixed price are sold, because the game does not show the customer's
    offer before the talk has started.
- **Sell from (% of the market value):** customers who pay less are turned down; the vehicle stays for sale. The
  value is the one in the vehicle table. For online offers, the fee of the website is deducted first.
- **Buy from customers automatically** and **Exchange with customers automatically:** answer customers who
  come in to sell or exchange their vehicle. The button below each option opens its own list of vehicles:
  while the option is on, ticked ones are accepted and **all others are rejected automatically**, so the
  customer leaves. **Mark all** and **Unmark all** change the whole
  list; at first, everything is ticked.
  - Vehicles are bought at the price the customer asks for, and exchanged for the amount the customer
    offers on top, without haggling.
  - The customer is left to you if you do not have enough money, the vehicle limit is reached, or the vehicle
    they want in exchange is locked, in use or the one you are sitting in.
- **Set balance:** sets your money to the amount you enter, after a confirmation.

### Contracts and offers

Shows how long dealer contracts, B2B contracts, car fleets, junkyard fleets and pawn shop requests
still run, or when the next one arrives.

- **-1 day** / **+1 day** change that time, up to the usual running time of the game (B2B 14 days, all
  others 7).
- **New** fetches the next one right away. Not possible while a delivery or a reward is pending or a
  pawn shop request is accepted.
- **Fulfill** completes a dealer or B2B contract without the trip to the wholesaler. The trainer looks for
  vehicles that fit, lists them and asks before it hands them over. Vehicles on the transporter come
  first, then the cheapest ones, those with a safe in the trunk last.
  - While a job is running, the trainer asks right away too. The contract then lines up like any other job,
    its vehicles are reserved, and they are handed over when it is its turn. If the contract or a vehicle
    no longer fits by then, nothing is handed over.
  - Vehicles that a job still has to paint or put up for sale are not used.
  - The reward is the same as from the wholesaler: the value of the vehicles, plus fame for B2B contracts,
    and it counts towards the wholesaler level.
  - Vehicles for sale, in use, in the sale queue, in the underground garage or locked by you are not used.
- **Force fulfill** (off by default): **Fulfill** also works when vehicles are missing, even with none at all.
  Vehicles that fit are still handed over and paid; lock those you want to keep. The missing ones are skipped
  and the game pays nothing for them, but the contract counts as completed, with the full fame of a B2B
  contract. No vehicles are created for it. The trainer lists what is missing and asks first.
- **Pawn shop ignores its requirements** (off by default): the button to deliver in the game completes every
  accepted pawn shop request, whatever it asks for.
  - Vehicles: the vehicle in the delivery zone is handed over, even if it does not fit, and the game pays its
    value plus 10 % as usual. Check that the right one is there. Without a vehicle, the request counts as
    completed with its reputation, but there is no money.
  - Items: the ones you have are handed over, missing ones are skipped. The game pays the full reward.
- **Hold the time:** open offers do not run out while this is on and the mod is running.

### Employees and business

- **Load and unload delivery trucks at once:** does the work of the storage employee without waiting.
  Deliveries go into the storage as soon as the truck has parked; if the storage is full, the rest stays on
  the truck. The truck that picks up damaged parts only comes if an employee has this task, and gets the
  parts up to the condition set there. With 100 % there, it sells every part that is not locked.
- **Employees work around the clock:** if nobody is at a station, one of the employees assigned to it comes in, also
  outside of the shift. Car wash, body shop and technical inspection go on to the next vehicle on their own.
  Mechanics still need you to choose the work.
- **Repair machine finishes parts at once:** the machine is done after its first second.
- **Number of customers:** a multiplier from 1 to 99 for how often customers come during the opening hours and how
  often someone answers your online ads. The number of customers at the same time grows too, up to 40.
- **Tow Transporter speed:** a multiplier from 1 to 99 for the trips on which your employee picks up vehicles: your
  own on the map, new ones from the dealer, car fleets and those from the junkyard. At 2, a trip takes half as long.
  From about 40, only one second per vehicle is left, because the game loads one vehicle per second at most.
  The drive from the parking space to the exit is cut short as well, but takes at least 5 seconds.
- **Employee work speed:** a multiplier from 1 to 99 for the speed of the workshop, car wash and body shop.
- **Max. vehicles on map:** how many vehicles may be on the map, from 50 (the limit of the game) to 999. Many vehicles
  can slow the game down. If you lower the number, the vehicles above it stay.

### Driving and races

- **Endless fuel:** keeps the tank of the vehicle you are driving full.
- **Win races automatically:** you still drive, but you cannot lose. On a track, your opponents never finish a lap; in
  off-road races the time does not run out; in drag races at most 15 seconds count.
- **Win races instantly:** every race ends as a victory about a second after the start and pays its reward. This also
  ends a race that is already running when you switch it on.
- **Engine power, brakes, grip:** multipliers for the vehicle you are driving, in races too. They end when you get out.
  The top speed also depends on the gears. Start low: with a lot of power, more grip and brakes help. Hard-locked
  vehicles are left alone.

### Player and tools

- **Computer and tablet both have all apps** (on by default): the tablet gets the Used Cars and
  Upgrades apps, the office computer the Automation app once you own the robots. The icons appear when
  you open the device, and both devices show their apps in the same order. Map, camera and emergency
  refuel stay on the tablet.
- **Stronger washing, waxing and polishing:** ten times the strength. The foam tool stays as it is.
- **Full speed at once:** no speeding up or slowing down on foot.
- **Unlimited odometer rollback:** the wear needle of the odometer tool stays at zero. It takes effect
  as soon as you open the tool on a vehicle.
- **Take safes from vehicles into the inventory:** takes safes out of the trunks of your vehicles, wherever
  they are parked. 8 slots of the inventory stay free, because the game needs them to open a safe.
  Vehicles for sale, in use or locked by you are left alone, and so are those in the underground garage.
- **Lockpicks do not break:** with safes and vehicles, the attempt can still fail, but you keep the lockpick. A barn
  always takes one lockpick, so there the first attempt always works.
- **Pick locks at once:** no waiting when you open safes and vehicles. The chance stays the same. Barn doors
  still take their time.
- **Reputation, walking speed, jump height:** a multiplier from 1 to 99; 1 is normal. Reputation losses
  are not multiplied. Very high walking speeds are hard to control.
- **Fame** works like the reputation and needs the UP 2 YOU DLC.
- **Teleport to → Office** puts you at the desk with the computer. Get out of your vehicle first.
- **Teleport to → Barn find** puts you in front of the barn, along with the vehicle you sit in. It needs an active
  barn find, which starts with a ticket from the pawn shop.
- **Teleport with a middle click on the map:** open the map in the game and click with the mouse wheel. The vehicle
  you sit in comes along. On a building, you get to the nearest open place.
- If the area of the destination is not loaded yet, that happens first. For the office and the map, the screen is
  black meanwhile, usually for up to a second. A barn can take longer.

Do not use the same option in another mod at the same time. These options, and those for the business and for
driving, are put back to normal when they are switched off or the mod is closed. **Reset all** switches every
option off. What was already changed in the save (vehicles, balance, contracts) stays.

### Time

- **Day length:** a multiplier from 1 to 99; at 2, a day takes twice as long. **Freeze the time** stops the clock.
  Everything that follows the clock of the game, such as customers, offers and wages, slows down with it.
- **− 1 hour** and **+ 1 hour** move the clock, but not back to the day before. **Skip to opening** goes to the next
  8:00. Skipped hours count for the game as usual. None of this works during a race.

### Inventory and storage

- Choose the inventory or the storage. Items of the same kind and condition share one row; click a title to
  sort.
- **Condition** and **number:** click the value in the table, type the new one and press Enter. Esc cancels.
  A higher number adds items, a lower one deletes some.
- **Delete** removes the row, and so does the Del key. Deleted items only come back with an older save.
- If you select several rows with Ctrl or Shift, a change to one of them applies to all of them.
- **Search** filters the table and the lists for a new item: only categories with matching items are left, and in
  them only these items. The name of a category finds everything in it. **×** or Esc clears the search.
- **New item** adds any item. Not in the list are items that do something as soon as they are added
  (shop upgrades, robots, packs, trophies) and items of a DLC you do not own.
- The colors, the infinite fuel and the upgrade for the tow trucks are under **Other**. Take them from the inventory
  into your hand and use them on the tow truck, as if you had bought them.
- **New trophy:** choose a model, a color and a type. The trophy stands on your shelf and counts for the collection.
  **All missing** at the top of the models adds one of each model that your collection does not have in the chosen
  type, until the shelf is full.
  The shelf comes with an upgrade in the game and needs a free place. Steam achievements are not unlocked.
- The game sets fuses back to 100 % when it loads a save, and employees who sell parts also sell the ones
  you add.

### Activity and sale queue

The list on the left shows the running job, the vehicles that come next, the sale queue, and the automatic
functions that are waiting for something. The list on the right shows the latest results; right-click it to
clear it. Above it you can search the results and show only one kind, such as sales or teleports. **×** shows
all of them again.

Serving customers and taking safes wait while the tablet, the PC or another menu of the game is open. The
list then shows what they wait for, for example "paused by the tablet".

The status bar at the bottom of the window always shows the latest message and the progress of the running job.
Click its text to open this page.

**Jobs line up:** if you start a job while another one is running, it runs afterwards, with the options
chosen when you clicked. You can start the next job for the same vehicles right away, for example repair
them and then teleport them. Your jobs go before the sale queue. **Put first**, **Put last** and
**Remove from the queue** in the right-click menu of the list work for lined up jobs too, and **Cancel** ends
only the running one. **Reload** waits until the running and lined up jobs are done, and asks first
if paused ones would be lost. Closing the trainer ends all jobs.

**Pause all** in the header of the list stops everything in it: jobs, the sale queue and the automatic
functions. The vehicle in work is finished first, and new jobs only line up until you click **Continue all**.
To pause only some entries, select them and choose **Pause** or **Continue** in the right-click menu; the
others go on meanwhile. Vehicles that come next in the running job then get a paused job of their own.

If **Put up for sale** finds no free space on the front parking, the remaining vehicles go into the **sale
queue**. They lose their ticks and turn purple. As soon as a space is free, the next vehicle that fits is
photographed if needed, parked and put up for sale, with the price range and options chosen when it was
added.

- **Add** vehicles with **Put up for sale** or **Sell now**. Those added with **Sell now** go before the
  others and are sold as soon as they have a space.
- **Remove** them with a right-click and **Remove from the queue** or the Del key in the list, by
  right-clicking them in the vehicle table, or with **Take off sale**. Locking a vehicle removes it too.
- **Put first** and **Put last** in the same right-click menu move the selected vehicles to the top or the end.
- **Pause sale queue** in the header of the list stops only the sale queue until you click **Continue sale
  queue**.
- **Change ad** gives waiting vehicles the price and options chosen now.
- The automatic functions, such as selling to customers, the showroom and the faster transporter, go on during
  jobs. They only leave the vehicles of running and lined up jobs alone.
- The queue only takes its turn when none of your own jobs is running or ready to run.
- If a vehicle cannot be put up for sale, for example because you are sitting in it, it stays in the queue,
  the reason is shown and the next attempt follows after a minute or more. The others go first meanwhile.
- **Cancel** while a vehicle from the queue is being put up for sale pauses the queue; **Continue sale
  queue** resumes it.
- The front parking has to be loaded, so the queue waits while you are far away. It is kept when you close
  the trainer.

### Never touched

- Vehicles that are for sale, except for changing or removing the ad on request and for the automatic
  sale and the showroom, if you switch them on
- Vehicles in the sale queue, except for putting them up for sale
- Vehicles you have hard-locked
- Vehicles you do not own and customer vehicles, except for tuning orders if you choose **Accept, tune and hand back**
- Vehicles on the lift, in workshop zones, used by workers or with an automation job

This is checked again right before every change. If the status cannot be read, the vehicle stays locked.

### Something does not work?

Click **Diagnostics** and add `CDSTrainer-Diagnostics.txt` and `CDSTrainer.log` to your issue. After a
game update, the trainer may need an update too.

## Build

Needs [Rust](https://rustup.rs) on Windows with the MSVC toolchain and the C++ build tools of Visual Studio:

```powershell
cargo build --release
```

The EXE and both DLLs are in `target/release`.

An example draws the window with invented vehicles for the screenshot:

```powershell
$env:PINNED = "34"; cargo run --example demo -- <existing folder> 1500 1420 en
```

`PAGE`, `PINNED`, `TAB` and `PINNED_TABS` choose the pages and tabs by their numbers, starting at 0.

### Tests and static analysis

The unit tests cover the parts that work without the game:

```powershell
cargo test --workspace
```

Clippy checks the code for typical mistakes, and `rustfmt` formats it:

```powershell
cargo clippy --workspace --all-targets
```

```powershell
cargo fmt --all
```

### Source code

| Folder | |
|---|---|
| `crates/injector` | `CDSTrainer.exe`: finds the game and loads the mod into it |
| `crates/loader` | `CDSTrainerLoader.dll`: stays in the game and loads or replaces the core |
| `crates/core` | `CDSTrainerCore.dll`: the mod itself |
| `crates/common` | What the others share, such as the interface between loader and core |

| Module of the core | |
|---|---|
| `ue` | Access to the reflection system of Unreal Engine |
| `game` | Everything that reads or changes the game, one module per topic |
| `jobs` | Jobs, the sale queue and locked vehicles |
| `ui` | The window: controls, layout, drawing and the pages |
| `lang` | Translations |
| `win` | Wrappers for windows, controls and drawing |

The code follows the [Rust Style Guide](https://doc.rust-lang.org/style-guide/) and the
[Rust API Guidelines](https://rust-lang.github.io/api-guidelines/). Every `unsafe` block says why it is sound.

## License

[GNU General Public License v3.0](LICENSE)

The window uses the font [Lato](crates/core/assets/lato), which is under the
[SIL Open Font License 1.1](crates/core/assets/lato/OFL.txt).
